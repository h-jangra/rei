// Git in Files: a folder that is the root of a repository opens as a dashboard (src/files/gitui.h draws it). This file reads the repository
// with `git` in a thread of its own (never through a shell) and runs the buttons of the dashboard (pull, push, fetch, new branch).
// Included once by files.cpp, inside its anonymous namespace (after the App, before ui.h).
#pragma once

struct GitSnapshot {
    gitm::Info info;
    std::string refs, head;
    Clock::time_point historyAt{};
};

struct GitState {
    std::mutex mutex;
    std::map<std::string, GitSnapshot> repos;          // by the folder of the repository
    std::map<std::string, Clock::time_point> asked;   // when each was last read (or is being read)
    std::set<std::string> reading;
    unsigned long actionRevision = 0;
    std::string running;                              // the action in progress ("pull"...), empty when none
    std::string finished;                             // what to say when it is over, said by the window
} g_git;

constexpr int kGitReadMs = 8000, kGitActionMs = 120000;
constexpr std::chrono::seconds kGitRefreshEvery{3};

bool isRepoRoot(const std::string& folder) {
    std::error_code ec;
    return !folder.empty() && fs::exists(fs::path(folder) / ".git", ec);
}

std::vector<std::string> gitCommand(const std::string& root, std::vector<std::string> args) {
    std::vector<std::string> argv = {"env", "GIT_OPTIONAL_LOCKS=0", "LC_ALL=C", "git", "-C", root, "--no-pager",
                                     "-c", "core.fsmonitor=false", "-c", "core.hooksPath=/dev/null",
                                     "-c", "diff.external=", "-c", "core.pager=cat"};
    argv.insert(argv.end(), args.begin(), args.end());
    return argv;
}
std::string gitOutput(const std::string& root, std::vector<std::string> args, bool* ok = nullptr) {
    bool good = false;
    std::string out = runCapture(gitCommand(root, std::move(args)), kGitReadMs, good);
    if (ok) *ok = good;
    return good ? out : std::string();
}

long todayInDays() {
    const time_t now = time(nullptr);
    tm local{};
    localtime_r(&now, &local);
    return gitm::daysFromCivil(local.tm_year + 1900, static_cast<unsigned>(local.tm_mon + 1), static_cast<unsigned>(local.tm_mday));
}

gitm::Info readRepositoryHistory(const std::string& root) {
    gitm::Info info;
    info.name = fs::path(root).filename().string();
    info.branch = gitm::trimmed(gitOutput(root, {"symbolic-ref", "--short", "-q", "HEAD"}));
    if (info.branch.empty()) info.branch = gitm::trimmed(gitOutput(root, {"rev-parse", "--short", "HEAD"}));  // detached: the commit
    info.remoteUrl = gitm::webUrl(gitOutput(root, {"remote", "get-url", "origin"}));
    info.hasUpstream = gitm::parseAheadBehind(gitOutput(root, {"rev-list", "--left-right", "--count", "@{u}...HEAD"}), info.ahead, info.behind);
    info.commits = gitm::parseCommits(gitOutput(root, {"log", "-" + std::to_string(gitm::kRecentCommits), "--format=%h%x1f%s%x1f%an%x1f%cr%x1f%D%x1e"}));
    info.total = std::atoi(gitm::trimmed(gitOutput(root, {"rev-list", "--count", "HEAD"})).c_str());
    info.branches = gitm::parseBranches(gitOutput(root, {"for-each-ref", "--format=%(refname:short)%1f%(HEAD)", "refs/heads"}), false);
    for (gitm::Branch& b : gitm::parseBranches(gitOutput(root, {"for-each-ref", "--format=%(refname:short)%1f%(HEAD)", "refs/remotes"}), true)) info.branches.push_back(std::move(b));
    std::vector<gitm::Person> people = gitm::parseShortlog(gitOutput(root, {"shortlog", "-sn", "HEAD"}));
    info.authors = static_cast<int>(people.size());
    if (people.size() > static_cast<size_t>(gitm::kTopPeople)) people.resize(gitm::kTopPeople);
    info.people = std::move(people);
    info.heat = gitm::parseHeat(gitOutput(root, {"log", "--since=" + std::to_string(gitm::kHeatDays + 7) + ".days.ago", "--format=%ad", "--date=short"}), todayInDays());
    info.activeDays = static_cast<int>(info.heat.size());
    info.stashes = static_cast<int>(gitm::lines(gitOutput(root, {"stash", "list"})).size());
    info.tags = static_cast<int>(gitm::lines(gitOutput(root, {"tag"})).size());
    info.loaded = true;
    return info;
}

void refreshRepository(const std::string& root, GitSnapshot& snapshot) {
    bool refsOk = false;
    std::string refs = gitOutput(root, {"for-each-ref", "--format=%(HEAD) %(objectname) %(refname) %(upstream)"}, &refsOk);
    std::string head = gitOutput(root, {"rev-parse", "--verify", "HEAD"});
    const auto now = Clock::now();
    // Refresh occasionally even if refs are unchanged, for relative dates and Git config edits.
    if (!snapshot.info.loaded || !refsOk || refs != snapshot.refs || head != snapshot.head ||
        now - snapshot.historyAt >= std::chrono::minutes(5)) {
        snapshot.info = readRepositoryHistory(root);
        snapshot.refs = std::move(refs);
        snapshot.head = std::move(head);
        snapshot.historyAt = now;
    }
    gitm::Info& info = snapshot.info;
    gitm::parseStatus(gitOutput(root, {"status", "--porcelain"}), info);
    gitm::parseShortstat(gitOutput(root, {"diff", "HEAD", "--no-ext-diff", "--no-textconv", "--shortstat"}), info);
}

void gitWake() { const char c = 1; if (g_wakeFd >= 0 && write(g_wakeFd, &c, 1) < 0) {} }

// Reads the repository in the background (at most once every few seconds for the same folder).
void gitRefresh(const std::string& root, bool force = false) {
    GitSnapshot snapshot;
    unsigned long revision;
    {
        std::lock_guard<std::mutex> lock(g_git.mutex);
        const auto now = Clock::now();
        const auto at = g_git.asked.find(root);
        if (!g_git.running.empty() || g_git.reading.count(root) || (!force && at != g_git.asked.end() && now - at->second < kGitRefreshEvery)) return;
        g_git.reading.insert(root);
        g_git.asked[root] = now;
        revision = g_git.actionRevision;
        if (const auto cached = g_git.repos.find(root); cached != g_git.repos.end()) snapshot = cached->second;
    }
    std::thread([root, revision, snapshot = std::move(snapshot)]() mutable {
        refreshRepository(root, snapshot);
        {
            std::lock_guard<std::mutex> lock(g_git.mutex);
            g_git.reading.erase(root);
            if (revision == g_git.actionRevision) {
                g_git.repos[root] = std::move(snapshot);
                g_git.asked[root] = Clock::now();
            }
        }
        gitWake();
    }).detach();
}

// A button of the dashboard: runs `git` in the background and says how it went when it is over.
void gitRun(const std::string& root, const std::string& label, std::vector<std::string> args, const std::string& done, const std::string& failed) {
    {
        std::lock_guard<std::mutex> lock(g_git.mutex);
        if (!g_git.running.empty()) return;
        g_git.running = label;
        ++g_git.actionRevision;
    }
    std::thread([root, args = std::move(args), done, failed] {
        bool ok = false;
        runCapture(gitCommand(root, args), kGitActionMs, ok);
        GitSnapshot snapshot;
        refreshRepository(root, snapshot);
        {
            std::lock_guard<std::mutex> lock(g_git.mutex);
            g_git.repos[root] = std::move(snapshot);
            g_git.asked[root] = Clock::now();
            g_git.running.clear();
            g_git.finished = ok ? done : failed;
        }
        gitWake();
    }).detach();
}

enum class GitAct { Pull, Push, Fetch, NewBranch, Terminal, Web, Files };

// A marker saves the file-list choice for one canonical folder. Separate files
// let different Files windows change different folders without overwriting each other.
fs::path gitFilesPreference(const std::string& cwd) {
    gchar* key = g_compute_checksum_for_string(G_CHECKSUM_SHA256, cwd.c_str(), -1);
    const fs::path path = fs::path(dataDir()) / "files-git-files" / key;
    g_free(key);
    return path;
}

bool gitDashboardPreferred(const std::string& cwd) {
    std::error_code ec;
    return !fs::exists(gitFilesPreference(cwd), ec);
}

void setGitDashboard(const std::string& cwd, bool dashboard) {
    const fs::path pref = gitFilesPreference(cwd);
    std::error_code ec;
    if (dashboard) {
        fs::remove(pref, ec);
    } else {
        fs::create_directories(pref.parent_path(), ec);
        if (!ec && !g_file_set_contents(pref.c_str(), "", 0, nullptr))
            ec = std::make_error_code(std::errc::io_error);
    }
    if (ec) say(("Could not save the Git view preference"));
    g.dirty = true;
}

void gitPoll() {
    std::string say_;
    {
        std::lock_guard<std::mutex> lock(g_git.mutex);
        say_.swap(g_git.finished);
    }
    if (!say_.empty()) say(say_);
}
