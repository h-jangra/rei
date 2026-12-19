// Tools page: Phone Share. The phone and this computer send files to each other over the local network: the page runs
// a small HTTP server (src/phone_share.h), shows the QR code of its address and session token, lists what arrives in
// Downloads and what is offered to the phone. Nothing is installed on the phone: its camera scans the code and its
// browser opens the page. Included by src/tools.cpp (inside its anonymous namespace).

std::string phT(const char* s) { return std::string((s)); }

// The program as an absolute path: PATH first, then the folders a desktop session often leaves out of it.
std::string phFind(const char* bin) {
    std::vector<std::string> dirs;
    if (const char* path = std::getenv("PATH")) {
        std::istringstream in(path);
        for (std::string dir; std::getline(in, dir, ':');)
            if (!dir.empty()) dirs.push_back(dir);
    }
    for (const char* d : {"/usr/local/bin", "/usr/bin", "/usr/sbin", "/bin", "/sbin"}) dirs.emplace_back(d);
    for (const std::string& d : dirs)
        if (access((d + "/" + bin).c_str(), X_OK) == 0) return d + "/" + bin;
    return "";
}

std::string phSize(uint64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024 && u < 4) {
        v /= 1024;
        u++;
    }
    char out[32];
    std::snprintf(out, sizeof out, u == 0 ? "%.0f %s" : "%.1f %s", v, units[u]);
    return out;
}

// Copy without ever waiting: wl-copy forks a server that owns the clipboard, so the click must not wait for it
// (waiting killed it at the timeout, and the clipboard went with it).
bool phCopy(const std::string& s) {
    static const bool ignoreSigpipe = (signal(SIGPIPE, SIG_IGN), true);
    (void)ignoreSigpipe;
    const std::string exe = phFind("wl-copy");
    if (exe.empty()) return false;
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0) return false;
    const pid_t first = fork();
    if (first < 0) { close(p[0]); close(p[1]); return false; }
    if (first == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        dup2(p[0], 0);
        const int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
        execl(exe.c_str(), "wl-copy", nullptr);
        _exit(127);
    }
    close(p[0]);
    size_t off = 0;
    while (off < s.size()) {
        const ssize_t n = write(p[1], s.data() + off, s.size() - off);
        if (n <= 0) break;
        off += static_cast<size_t>(n);
    }
    close(p[1]);
    waitpid(first, nullptr, 0);
    return true;
}

// The page the phone opens: a picker to send files here, the list of what this computer offers, a bar per file.
// No external anything (the phone may have no internet).
std::string phSharePage() {
    return R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Rei Phone Share</title>
<style>
:root { color-scheme: dark; --bg:#141218; --surface:#211f26; --surface2:#2b2930; --primary:#d0bcff; --on-primary:#381e72; --text:#e6e0e9; --dim:#938f99; --ok:#b5ccb5; --err:#f2b8b5; }
* { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
body { margin:0; min-height:100vh; background:var(--bg); color:var(--text); font:15px/1.45 system-ui, -apple-system, "Segoe UI", Roboto, sans-serif; display:flex; flex-direction:column; }
header { display:flex; align-items:center; gap:10px; padding:20px 20px 6px; font-weight:600; font-size:17px; max-width:560px; width:100%; margin:0 auto; }
header .dot { width:12px; height:12px; border-radius:50%; background:var(--primary); }
main { flex:1; display:flex; flex-direction:column; gap:14px; padding:12px 20px 28px; max-width:560px; width:100%; margin:0 auto; }
h2 { font-size:13px; font-weight:600; letter-spacing:.4px; text-transform:uppercase; color:var(--dim); margin:6px 6px -4px; }
.pick { display:flex; align-items:center; justify-content:center; min-height:132px; border-radius:28px; background:var(--primary); color:var(--on-primary); font-size:19px; font-weight:600; cursor:pointer; user-select:none; }
.pick:active { filter:brightness(.92); }
.drop { border:2px dashed var(--surface2); border-radius:28px; padding:26px 16px; text-align:center; color:var(--dim); transition:border-color .15s, color .15s; }
.drop.over { border-color:var(--primary); color:var(--text); }
ul { list-style:none; margin:0; padding:0; display:flex; flex-direction:column; gap:10px; }
li { background:var(--surface); border-radius:20px; padding:14px 16px; }
#offers li { display:flex; align-items:baseline; justify-content:space-between; gap:12px; }
#offers a { color:var(--primary); text-decoration:none; font-weight:500; overflow-wrap:anywhere; }
.row { display:flex; justify-content:space-between; align-items:baseline; gap:12px; }
.row .name { font-weight:500; overflow-wrap:anywhere; }
.row .size, #offers .size { color:var(--dim); font-size:13px; white-space:nowrap; }
.bar { height:6px; border-radius:3px; background:var(--surface2); overflow:hidden; margin-top:10px; }
.bar > div { height:100%; width:0; background:var(--primary); transition:width .12s linear; }
.state { margin-top:8px; font-size:13px; color:var(--dim); }
li.ok .state { color:var(--ok); }
li.err .state, li.err .bar > div { color:var(--err); background:var(--err); }
</style>
</head>
<body>
<header><span class="dot"></span>Rei Phone Share</header>
<main>
  <label class="pick">Select files<input id="files" type="file" multiple hidden></label>
  <div class="drop" id="drop">or drop files here</div>
  <section id="from-laptop" hidden>
    <h2>From the laptop</h2>
    <ul id="offers"></ul>
  </section>
  <ul id="list"></ul>
</main>
<script>
const TOKEN = "{{TOKEN}}";
const list = document.getElementById('list');
const input = document.getElementById('files');
const drop = document.getElementById('drop');
const offers = document.getElementById('offers');
const offersBox = document.getElementById('from-laptop');

function size(n) {
  const units = ['B', 'KB', 'MB', 'GB', 'TB'];
  let i = 0;
  while (n >= 1024 && i < units.length - 1) { n /= 1024; i++; }
  return (i ? n.toFixed(1) : n) + ' ' + units[i];
}

async function refresh() {
  try {
    const res = await fetch('/' + TOKEN + '/list', { cache: 'no-store' });
    const files = await res.json();
    offers.textContent = '';
    offersBox.hidden = files.length === 0;
    for (const f of files) {
      const li = document.createElement('li');
      const a = document.createElement('a');
      a.href = '/' + TOKEN + '/file/' + f.id;
      a.setAttribute('download', f.name);
      a.textContent = f.name;
      const sz = document.createElement('span');
      sz.className = 'size';
      sz.textContent = size(f.size);
      li.append(a, sz);
      offers.append(li);
    }
  } catch (e) { /* the server went away */ }
}

function add(file) {
  const li = document.createElement('li');
  const row = document.createElement('div');
  row.className = 'row';
  const name = document.createElement('span');
  name.className = 'name';
  name.textContent = file.name;
  const sz = document.createElement('span');
  sz.className = 'size';
  sz.textContent = size(file.size);
  row.append(name, sz);
  const bar = document.createElement('div');
  bar.className = 'bar';
  const fill = document.createElement('div');
  bar.append(fill);
  const state = document.createElement('div');
  state.className = 'state';
  state.textContent = 'Uploading\u2026';
  li.append(row, bar, state);
  list.prepend(li);

  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/' + TOKEN + '/upload?size=' + file.size);
  xhr.upload.onprogress = (e) => {
    if (e.lengthComputable) fill.style.width = (100 * e.loaded / e.total).toFixed(1) + '%';
  };
  xhr.onload = () => {
    if (xhr.status === 200) {
      li.classList.add('ok');
      fill.style.width = '100%';
      state.textContent = 'Saved';
    } else {
      li.classList.add('err');
      state.textContent = 'Failed (' + xhr.status + ')';
    }
  };
  xhr.onerror = () => {
    li.classList.add('err');
    state.textContent = 'Connection lost';
  };
  const body = new FormData();
  body.append('file', file, file.name);
  xhr.send(body);
}

input.addEventListener('change', () => {
  for (const file of input.files) add(file);
  input.value = '';
});
drop.addEventListener('dragover', (e) => { e.preventDefault(); drop.classList.add('over'); });
drop.addEventListener('dragleave', () => drop.classList.remove('over'));
drop.addEventListener('drop', (e) => {
  e.preventDefault();
  drop.classList.remove('over');
  for (const file of e.dataTransfer.files) add(file);
});
refresh();
setInterval(refresh, 5000);
</script>
</body>
</html>
)HTML";
}

struct PhonePage final : ToolPage {
    enum Id { None, Toggle, Copy, Apply, PortField, AddrChip, AddFiles, RemoveFile };
    struct Hit { Rect r; int id, arg = 0; };

    phone_share::ShareServer server;
    phone_share::ShareServer::Snapshot shown;
    std::vector<Hit> hits;
    int hover = None, hoverArg = 0;
    cairo_surface_t* qrImage = nullptr;
    int qrModules = 0;
    std::string qrUrl, qrFile, qrError;
    TrJob qrJob;  // qrencode runs in the background: the window never waits for it
    std::string toast;
    Clock::time_point toastUntil{};
    std::vector<std::string> addrs;
    size_t addrIndex = 0;
    Clock::time_point addrsAt{};  // when the address list was last read (the network can change while the page is open)

    // The port field: the port to share on (empty: any), and the firewall button for it.
    std::string portText;
    size_t portCur = 0;
    bool portFocus = false;
    Rect portBox{};
    Clock::time_point lastKey = Clock::now();
    std::string fwTool, fwStatus;
    bool fwFailed = false;
    int appliedPort = 0, fwPort = 0;  // appliedPort: the port the firewall was last opened for (it is removed before the next one)
    TrJob fwJob;

    conv::Proc picker;  // the Files app as a file dialog, as the other Tools pages start it
    bool dirty = true;

    const char* name() const override { return "Phone"; }
    const char* icon() const override { return "smartphone"; }
    ~PhonePage() override {
        server.stop();
        if (qrImage) cairo_surface_destroy(qrImage);
    }
    void init() override {
        std::ifstream f(portConf());
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("port=", 0) == 0) portText = line.substr(5);
            else if (line.rfind("applied=", 0) == 0) appliedPort = std::atoi(line.substr(8).c_str());
        }
        portCur = portText.size();
        addrs = phone_share::ShareServer::localAddresses();
        for (const char* t : {"ufw", "firewall-cmd", "nft", "iptables"})
            if (!phFind(t).empty()) { fwTool = t; break; }
    }
    // While files arrive (or the QR is being made) the window redraws at full rate, so the bars move with the bytes.
    bool animating() const override {
        return !shown.active.empty() || !toast.empty() || qrJob.running() || fwJob.running() || portFocus || picker.active();
    }
    bool grabsKeys() const override { return portFocus; }
    void blur() override { portFocus = false; }
    void say(const std::string& s) {
        toast = s;
        toastUntil = Clock::now() + std::chrono::seconds(4);
    }

    static std::string portConf() { return stateDir() + "/phone.conf"; }
    void savePort() const {
        mkdir(stateDir().c_str(), 0755);
        std::ofstream f(portConf(), std::ios::trunc);
        f << "port=" << portText << "\napplied=" << appliedPort << "\n";
    }

    // The URL for the address chosen among the local ones (a phone may reach one interface and not another).
    std::string displayUrl() const {
        if (!shown.running) return "";
        if (addrs.empty() || shown.token.empty()) return shown.url;
        return "http://" + addrs[addrIndex % addrs.size()] + ":" + std::to_string(shown.port) + "/" + shown.token + "/";
    }

    bool tick() override {
        bool changed = dirty;
        dirty = false;
        // Another WiFi, a VPN coming up: the address the phone must open changes too. Read the list again now and then
        // (getifaddrs is cheap but not free), and make the QR follow when it does.
        if (Clock::now() - addrsAt > std::chrono::seconds(3)) {
            addrsAt = Clock::now();
            std::vector<std::string> now = phone_share::ShareServer::localAddresses();
            if (now != addrs) {
                addrs = std::move(now);
                if (addrIndex >= addrs.size()) addrIndex = 0;
                makeQr(displayUrl());
                changed = true;
            }
        }
        if (server.running()) {
            auto now = server.snapshot();
            if (now.revision != shown.revision || now.running != shown.running) changed = true;
            shown = std::move(now);
        } else if (shown.running) {
            shown = {};
            changed = true;
        }
        if (qrJob.running() && qrJob.poll()) {
            // The file is the truth, not the exit status: qrencode can be reaped elsewhere and still have written it.
            qrImage = cairo_image_surface_create_from_png(qrFile.c_str());
            if (cairo_surface_status(qrImage) != CAIRO_STATUS_SUCCESS) {
                cairo_surface_destroy(qrImage);
                qrImage = nullptr;
                qrError = phT("Could not make the QR code");
            } else {
                qrModules = cairo_image_surface_get_width(qrImage);
            }
            std::remove(qrFile.c_str());
            changed = true;
        }
        if (fwJob.running() && fwJob.poll()) {
            std::string first = trClean(fwJob.out), line;
            std::istringstream in(first);
            while (std::getline(in, line) && (line = trTrim(line)).empty()) {}
            // lost: the exit status went to another reaper; the command's own output is all that is left to judge by.
            const bool ok = fwJob.ok || (fwJob.lost && fwJob.out.empty());
            fwFailed = !ok;
            fwStatus = ok ? phT("Port opened") : (line.empty() ? phT("The command failed") : line);
            if (ok && fwPort > 0) { appliedPort = fwPort; savePort(); }
            changed = true;
        }
        if (picker.active() && picker.finished()) {
            // The output is the truth, not the exit code: the code can be lost to another reaper of the child.
            for (const std::string& p : conv::parsePaths(picker.output()))
                if (conv::fileSize(p) >= 0) server.addFile(p);
            changed = true;
        }
        if (!toast.empty() && Clock::now() >= toastUntil) { toast.clear(); changed = true; }
        return changed;
    }

    // The QR code of the address, made in the background: qrencode writes one pixel per module, drawn scaled with no smoothing.
    void makeQr(const std::string& url) {
        if (url == qrUrl) return;
        if (qrImage) { cairo_surface_destroy(qrImage); qrImage = nullptr; }
        qrModules = 0;
        qrError.clear();
        qrUrl = url;
        if (url.empty()) return;
        const std::string qrencode = phFind("qrencode");
        if (qrencode.empty()) { qrError = phT("Install qrencode to show the QR code."); return; }
        qrFile = runtimeDir() + "/rei-phone-share-qr.png";
        std::remove(qrFile.c_str());  // a previous attempt may have left one
        if (!qrJob.start({qrencode, "-s", "1", "-m", "0", "-l", "M", "-o", qrFile, "--", url}, "", 3000, false))
            qrError = phT("Could not make the QR code");
    }

    int portValue() const { return portText.empty() ? 0 : std::atoi(portText.c_str()); }

    void toggle() {
        if (server.running()) {
            server.stop();
            shown = {};
            dirty = true;
            return;
        }
        const int port = portValue();
        if (!portText.empty() && (port < 1 || port > 65535)) {
            say(phT("The port must be between 1 and 65535"));
            return;
        }
        // The destination is the Downloads folder the shell's Files window knows (no picker: one place, found again).
        if (!server.start(homeDir() + "/Downloads", phSharePage(), "", static_cast<uint16_t>(port))) {
            const auto s = server.snapshot();
            say(s.error.empty() ? phT("Could not start sharing") : std::string((s.error.c_str())));
            return;
        }
        shown = server.snapshot();
        if (portText.empty()) {  // the port the server picked is shown (and kept), so the firewall can be opened for it
            portText = std::to_string(shown.port);
            portCur = portText.size();
        }
        savePort();
        makeQr(displayUrl());
        dirty = true;
    }

    void copy() {
        const std::string url = displayUrl();
        if (url.empty()) return;
        if (!phCopy(url)) { say(phT("Could not copy")); return; }
        say(phT("Copied to the clipboard"));
    }

    // The port the firewall should open: the one typed, or the one the running server got.
    int firewallPort() const {
        if (!portText.empty()) return portValue();
        return shown.running ? shown.port : 0;
    }

    void applyFirewall() {
        if (fwJob.running()) return;
        const int port = firewallPort();
        if (port <= 0) { say(phT("Set a port first")); return; }
        if (fwTool.empty() || phFind(fwTool.c_str()).empty()) { say(phT("No firewall program found")); return; }
        const std::string pkexec = phFind("pkexec");
        if (pkexec.empty()) { say(phT("pkexec is not installed")); return; }
        const std::string p = std::to_string(port), old = std::to_string(appliedPort);
        // One prompt for both steps: the rule of the port applied before goes, the new one comes in the same privileged command.
        std::string script;
        if (fwTool == "ufw") {
            if (appliedPort > 0) script += "ufw delete allow " + old + "/tcp >/dev/null 2>&1; ";
            script += "ufw allow " + p + "/tcp";
        } else if (fwTool == "firewall-cmd") {
            if (appliedPort > 0) script += "firewall-cmd --remove-port=" + old + "/tcp >/dev/null 2>&1; ";
            script += "firewall-cmd --add-port=" + p + "/tcp";
        } else if (fwTool == "nft") {
            // The rule says rei-share, so it is found by handle and deleted before the new one: applying again changes nothing twice.
            // -a prints the handle ("# handle 12") at the end of each rule line: without it the last word is the comment, not a number.
            script += "for h in $(nft -a list chain inet filter input 2>/dev/null | awk '/rei-share/ {print $NF}'); do nft delete rule inet filter input handle $h; done; ";
            script += "nft insert rule inet filter input tcp dport " + p + " accept comment \"rei-share\"";
        } else if (fwTool == "iptables") {
            if (appliedPort > 0) script += "while iptables -D INPUT -p tcp --dport " + old + " -j ACCEPT 2>/dev/null; do :; done; ";
            script += "iptables -I INPUT -p tcp --dport " + p + " -j ACCEPT";
        } else {
            say(phT("No firewall program found"));
            return;
        }
        // pkexec gives root a secure PATH: the sbin folders (where nft, iptables and ufw live) are put back.
        script = "PATH=\"$PATH:/usr/sbin:/sbin\"; " + script;
        fwStatus.clear();
        fwPort = port;
        // `sh -s` reads the script from stdin, so the command line is the same every time: polkit keeps the
        // authorization for a few minutes and the next Apply does not ask for the password again.
        if (!fwJob.start({pkexec, "/bin/sh", "-s"}, script, 120000, true, true)) say(phT("Could not start"));
    }

    void startPick() {
        if (picker.active() || !shown.running) return;
        const std::string files = filesProgram();
        if (files.empty()) { say(phT("The Files app is not installed")); return; }
        if (!picker.start({files, "--pick", "--multiple", "--title", ("Send files to the phone"), "--", homeDir()}, false))
            say(phT("No file dialog found"));
    }

    // ---- drawing --------------------------------------------------------------------------------------------------------------
    bool hot(Rect r, int id, int arg = 0) {
        hits.push_back({r, id, arg});
        return hover == id && (arg == 0 || hoverArg == arg);
    }
    void card(cairo_t* cr, Rect r) {
        src(cr, g.color("surface_container"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_fill(cr);
    }
    double pillW(const std::string& s, bool ic) const {
        double tw = 0, th = 0;
        measure(s, 15, true, 0, tw, th);
        return 30 + (ic ? 26 : 0) + tw;
    }
    void pill(cairo_t* cr, Rect r, const std::string& label, const char* ic, bool filled, bool hov, double alpha = 1) {
        const Color bg = filled ? g.color("primary") : g.color("secondary_container"), fg = filled ? g.color("on_primary") : g.color("on_secondary_container");
        src(cr, hov ? mix(fg, bg, 0.14) : bg, alpha);
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
        cairo_fill(cr);
        double tw = 0, th = 0;
        measure(label, 15, true, 0, tw, th);
        double x = r.x + (r.w - (ic ? 26 : 0) - tw) / 2;
        if (ic) { ::icon(cr, ic, x, r.y + (r.h - 18) / 2, 18, fg); x += 26; }
        text(cr, label, x, r.y + (r.h - th) / 2, 15, true, fg, 0, alpha);
    }
    void line(cairo_t* cr, const std::string& s, double x, double y, double px, bool bold, const Color& c, double wrap = 0) {
        text(cr, s, x, y, px, bold, c, wrap);
    }
    void bar(cairo_t* cr, Rect r, double frac) {
        src(cr, g.color("surface_container_highest"));
        rrect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        cairo_fill(cr);
        if (frac <= 0) return;
        src(cr, g.color("primary"));
        rrect(cr, r.x, r.y, std::max(r.h, r.w * std::min(1.0, frac)), r.h, r.h / 2);
        cairo_fill(cr);
    }
    void drawQr(cairo_t* cr, Rect box) {
        src(cr, {1, 1, 1});
        rrect(cr, box.x, box.y, box.w, box.h, uimetric::kWindow);
        cairo_fill(cr);
        if (!qrImage || qrModules <= 0) return;
        const double side = box.w - 20;
        cairo_save(cr);
        cairo_translate(cr, box.x + 10, box.y + 10);
        cairo_scale(cr, side / qrModules, side / qrModules);
        cairo_set_source_surface(cr, qrImage, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
        cairo_paint(cr);
        cairo_restore(cr);
    }

    void drawPort(cairo_t* cr, Rect r) {
        portBox = r;
        const bool hv = hot(r, PortField);
        src(cr, g.color(hv || portFocus ? "surface_container_highest" : "surface_container_high"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
        cairo_fill(cr);
        if (portFocus) {
            src(cr, g.color("primary"));
            rrect(cr, r.x + 1, r.y + 1, r.w - 2, r.h - 2, uimetric::kControl - 1);
            cairo_set_line_width(cr, 2);
            cairo_stroke(cr);
        }
        const std::string s = portText.empty() ? phT("Auto") : portText;
        double tw = 0, th = 0;
        measure(s, 15, false, 0, tw, th);
        const double x = r.x + 14, y = r.y + (r.h - th) / 2;
        text(cr, s, x, y, 15, false, g.color(portText.empty() ? "on_surface_variant" : "on_surface"));
        if (!portFocus) return;
        const auto idle = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - lastKey).count();
        if (idle >= 1000 && idle % 1000 >= 600) return;
        double cw = 0, ch = 0;
        measure(portText.substr(0, portCur), 15, false, 0, cw, ch);
        src(cr, g.color("primary"));
        cairo_rectangle(cr, x + cw, r.y + (r.h - 20) / 2, 2, 20);
        cairo_fill(cr);
    }

    void drawShare(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        ::icon(cr, "smartphone", c.x + 24, c.y + 22, 28, primary);
        line(cr, phT("Phone Share"), c.x + 62, c.y + 22, 20, true, fg);
        line(cr, phT("Send files from your phone to this computer over the local network."), c.x + 62, c.y + 50, 14, false, dim, c.w - 90);

        const double qy = c.y + 108, qrSide = 190;
        const Rect qr{c.x + 24, qy, qrSide, qrSide};
        if (shown.running && qrImage && qrModules > 0) {
            drawQr(cr, qr);
        } else {
            src(cr, g.color("surface_container_high"));
            rrect(cr, qr.x, qr.y, qr.w, qr.h, uimetric::kWindow);
            cairo_fill(cr);
            ::icon(cr, "qr-code", qr.x + (qr.w - 56) / 2, qr.y + (qr.h - 56) / 2 - 8, 56, dim);
            const std::string hint = !shown.running ? "" : qrJob.running() ? phT("Making the QR code") + "\xE2\x80\xA6" : qrError;
            if (!hint.empty()) {
                double tw = 0, th = 0;
                measure(hint, 12, false, qr.w - 24, tw, th);
                text(cr, hint, qr.x + 12, qr.y + qr.h - 12 - th, 12, false, dim, qr.w - 24);
            }
        }
        const double tx = qr.x + qr.w + 20, tw = c.x + c.w - 24 - tx;
        src(cr, shown.running ? primary : dim);
        cairo_arc(cr, tx + 5, qy + 9, 5, 0, 2 * M_PI);
        cairo_fill(cr);
        line(cr, phT(shown.running ? "Sharing" : "Not sharing"), tx + 18, qy, 16, true, shown.running ? primary : dim);
        if (shown.running) {
            line(cr, displayUrl(), tx, qy + 28, 12, false, fg, tw);
            double chipX = tx, chipY = qy + 92;
            for (size_t i = 0; i < addrs.size() && i < 4 && addrs.size() > 1; i++) {  // one address needs no choice
                const std::string& a = addrs[i];
                double aw = 0, ah = 0;
                measure(a, 12, false, 0, aw, ah);
                const Rect chip{chipX, chipY, aw + 20, 24};
                if (chip.x + chip.w > tx + tw) break;
                const bool sel = i == addrIndex;
                src(cr, sel ? primary : g.color("surface_container_high"));
                rrect(cr, chip.x, chip.y, chip.w, chip.h, uimetric::kControl);
                cairo_fill(cr);
                text(cr, a, chip.x + 10, chip.y + (chip.h - ah) / 2, 12, sel, sel ? g.color("on_primary") : dim);
                hot(chip, AddrChip, static_cast<int>(i));
                chipX += chip.w + 6;
            }
            const std::string copyLabel = phT("Copy");
            const Rect cb{tx, qy + 128, pillW(copyLabel, true), 36};
            pill(cr, cb, copyLabel, "copy", false, hot(cb, Copy));
            line(cr, phT("Scan the code with the phone's camera."), tx, qy + 170, 12, false, dim, tw);
        } else {
            line(cr, phT("Start sharing to show the QR code."), tx, qy + 30, 13, false, dim, tw);
            line(cr, phT("Files are saved in Downloads."), tx, qy + 80, 13, false, dim, tw);
        }

        const double py = qr.y + qr.h + 26;
        line(cr, phT("Port"), c.x + 24, py + 11, 14, false, dim);
        drawPort(cr, {c.x + 72, py, 104, 40});
        const std::string applyLabel = phT(fwJob.running() ? "Applying" : "Apply");
        const Rect ab{c.x + 184, py, pillW(applyLabel, false) + 6, 40};
        pill(cr, ab, applyLabel, nullptr, false, !fwJob.running() && hot(ab, Apply), fwJob.running() ? 0.5 : 1);
        const std::string fw = !fwStatus.empty() ? fwStatus : fwTool.empty() ? phT("No firewall program found") : fwTool;
        line(cr, fw, ab.x + ab.w + 14, py + 10, 13, false, !fwStatus.empty() && fwFailed ? g.color("error") : dim, c.x + c.w - 24 - (ab.x + ab.w + 14));

        const std::string label = phT(shown.running ? "Stop sharing" : "Start sharing");
        const Rect b{c.x + 24, c.y + c.h - 64, pillW(label, true), 44};
        pill(cr, b, label, shown.running ? "stop-circle" : "play-circle", true, hot(b, Toggle));
        if (!toast.empty())
            line(cr, toast, b.x + b.w + 16, b.y + 14, 14, true, primary, c.x + c.w - 24 - (b.x + b.w + 16));
    }

    void drawRow(cairo_t* cr, Rect c, double& y, const std::string& name, const std::string& detail, double frac, bool done) {
        const Rect r{c.x + 12, y, c.w - 24, 52};
        src(cr, g.color("surface_container_high"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
        cairo_fill(cr);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant");
        ::icon(cr, done ? "check-circle" : "file-send", r.x + 16, r.y + 14, 24, done ? g.color("primary") : dim);
        line(cr, name, r.x + 52, r.y + 8, 15, true, fg, r.w - 52 - 110);
        double tw = 0, th = 0;
        measure(detail, 13, false, 0, tw, th);
        text(cr, detail, r.x + r.w - 16 - tw, r.y + 9, 13, false, dim);
        if (!done) bar(cr, {r.x + 52, r.y + 38, r.w - 68, 4}, frac);
        y += 60;
    }

    void drawLog(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        ::icon(cr, "download-minimalistic", c.x + 24, c.y + 22, 28, primary);
        line(cr, phT("Transfers"), c.x + 62, c.y + 22, 20, true, fg);

        double y = c.y + 92;
        line(cr, phT("To the phone"), c.x + 24, y, 14, true, dim);
        const std::string addLabel = phT("Add files");
        const Rect ab{c.x + c.w - 24 - pillW(addLabel, true), y - 9, pillW(addLabel, true), 32};
        pill(cr, ab, addLabel, "add-circle", false, shown.running && hot(ab, AddFiles), shown.running ? 1 : 0.4);
        y += 38;
        int rows = 0;
        for (const auto& [id, path] : shown.files) {
            if (rows++ >= 4 || y + 44 > c.y + c.h - 180) break;
            const Rect r{c.x + 12, y, c.w - 24, 44};
            src(cr, g.color("surface_container_high"));
            rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
            cairo_fill(cr);
            ::icon(cr, "file", r.x + 14, r.y + 10, 24, dim);
            line(cr, conv::baseName(path), r.x + 48, r.y + 12, 14, false, fg, r.w - 48 - 110);
            const std::string size = conv::humanSize(conv::fileSize(path));
            double tw = 0, th = 0;
            measure(size, 13, false, 0, tw, th);
            text(cr, size, r.x + r.w - 50 - tw, r.y + 13, 13, false, dim);
            const Rect xb{r.x + r.w - 38, r.y + 8, 28, 28};
            if (hot(xb, RemoveFile, static_cast<int>(id))) {
                src(cr, fg, 0.10);
                rrect(cr, xb.x, xb.y, xb.w, xb.h, 14);
                cairo_fill(cr);
            }
            ::icon(cr, "close-circle", xb.x + 6, xb.y + 6, 16, dim);
            y += 50;
        }
        if (shown.files.empty()) {
            line(cr, phT("Nothing yet: add files to send them to the phone."), c.x + 24, y, 13, false, dim, c.w - 48);
            y += 34;
        }
        y += 10;
        line(cr, phT("From the phone") + "  \xC2\xB7  ~/Downloads", c.x + 24, y, 14, true, dim);
        y += 30;
        for (const auto& a : shown.active) {
            if (y + 52 > c.y + c.h) return;
            const double frac = a.total > 0 ? static_cast<double>(a.received) / static_cast<double>(a.total) : 0;
            drawRow(cr, c, y, a.name, phSize(a.received), frac, false);
        }
        for (const auto& [name, bytes] : shown.recent) {
            if (y + 52 > c.y + c.h) return;
            drawRow(cr, c, y, name, phSize(bytes), 1, true);
        }
        if (shown.active.empty() && shown.recent.empty())
            line(cr, shown.running ? phT("No uploads yet") : phT("Start sharing to receive files."), c.x + 24, y, 15, false, dim, c.w - 48);
        if (!shown.error.empty())
            line(cr, shown.error, c.x + 24, c.y + c.h - 40, 13, false, g.color("error"), c.w - 48);
    }

    void draw(cairo_t* cr, Rect r) override {
        hits.clear();
        constexpr double gap = 12;
        const double w = std::clamp(r.w * 0.48, 380.0, 560.0);
        drawShare(cr, {0, 0, w, r.h});
        drawLog(cr, {w + gap, 0, r.w - w - gap, r.h});
    }

    // ---- input ----------------------------------------------------------------------------------------------------------------
    std::pair<int, int> hitAt(double x, double y) const {
        for (auto it = hits.rbegin(); it != hits.rend(); ++it)
            if (it->r.contains(x, y)) return {it->id, it->arg};
        return {None, 0};
    }
    bool motion(double x, double y) override {
        const auto [id, arg] = hitAt(x, y);
        const bool changed = id != hover || arg != hoverArg;
        hover = id;
        hoverArg = arg;
        return changed;
    }
    bool leave() override {
        const bool was = hover != None;
        hover = None;
        return was;
    }
    Cursor cursor(double x, double y) const override {
        const auto [id, arg] = hitAt(x, y);
        if (id == PortField) return Cursor::Text;
        return id != None ? Cursor::Pointer : Cursor::Default;
    }
    bool click(double x, double y, bool press) override {
        if (!press) return false;
        const auto [id, arg] = hitAt(x, y);
        if (id == PortField) {
            portFocus = true;
            portCur = tbCaretAt(portText, 15, x - (portBox.x + 14));
            lastKey = Clock::now();
            return true;
        }
        const bool had = portFocus;
        portFocus = false;
        if (had) savePort();
        if (id == Toggle) toggle();
        else if (id == Copy) copy();
        else if (id == Apply) applyFirewall();
        else if (id == AddrChip && arg >= 0 && arg < static_cast<int>(addrs.size())) {
            addrIndex = static_cast<size_t>(arg);
            makeQr(displayUrl());
            dirty = true;
        } else if (id == AddFiles) startPick();
        else if (id == RemoveFile) { server.removeFile(static_cast<uint64_t>(arg)); dirty = true; }
        return id != None || had;
    }

    bool key(const KeyEvent& k) override {
        if (!portFocus) return false;
        lastKey = Clock::now();
        if (k.ctrl) return false;
        switch (k.sym) {
            case XKB_KEY_Escape:
            case XKB_KEY_Return:
            case XKB_KEY_KP_Enter:
            case XKB_KEY_Tab:
                portFocus = false;
                savePort();
                return true;
            case XKB_KEY_BackSpace:
                if (portCur > 0) { portText.erase(portCur - 1, 1); portCur--; }
                return true;
            case XKB_KEY_Delete:
                if (portCur < portText.size()) portText.erase(portCur, 1);
                return true;
            case XKB_KEY_Left: if (portCur > 0) portCur--; return true;
            case XKB_KEY_Right: if (portCur < portText.size()) portCur++; return true;
            case XKB_KEY_Home: portCur = 0; return true;
            case XKB_KEY_End: portCur = portText.size(); return true;
            default: break;
        }
        for (const char ch : k.text)
            if (ch >= '0' && ch <= '9' && portText.size() < 5) portText.insert(portCur++, 1, ch);
        return true;
    }
};
