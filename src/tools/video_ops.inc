namespace vid {
struct Info {
    double dur = 0;
    long long size = 0;
    int w = 0, h = 0;
    std::string vcodec, acodec;
    bool video = false, audio = false;
};

std::vector<std::string> probeArgs(const std::string& file) {
    return {"ffprobe", "-v", "error", "-show_entries", "format=duration,size:stream=codec_type,codec_name,width,height", "-of", "flat", "-i", file};
}

bool parseProbe(const std::string& flat, Info& info) {
    std::map<int, std::map<std::string, std::string>> streams;
    std::map<std::string, std::string> format;
    std::stringstream ss(flat);
    std::string line;
    while (std::getline(ss, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        if (val.size() >= 2 && val.front() == '"') val = val.substr(1, val.size() - 2);
        if (key.rfind("format.", 0) == 0) format[key.substr(7)] = val;
        else if (key.rfind("streams.stream.", 0) == 0) {
            const size_t dot = key.find('.', 15);
            if (dot != std::string::npos) streams[std::atoi(key.substr(15, dot - 15).c_str())][key.substr(dot + 1)] = val;
        }
    }
    info = Info{};
    info.dur = std::atof(format["duration"].c_str());
    info.size = std::atoll(format["size"].c_str());
    for (auto& [idx, s] : streams) {
        if (s["codec_type"] == "video" && !info.video && s["width"] != "") {
            info.video = true;
            info.vcodec = s["codec_name"];
            info.w = std::atoi(s["width"].c_str());
            info.h = std::atoi(s["height"].c_str());
        } else if (s["codec_type"] == "audio" && !info.audio) {
            info.audio = true;
            info.acodec = s["codec_name"];
        }
    }
    return info.dur > 0 && info.video;
}

enum Op { kTrim, kConvert, kAudio, kGif, kCompress, kMute, kOpCount };

const char* const kConvExt[] = {"mp4", "webm", "mkv", "mp4"};
const char* const kAudExt[] = {"opus", "mp3", "m4a"};
const int kGifWidth[] = {320, 480, 640};
const int kCrf[] = {28, 23, 18};
const int kMaxHeight[] = {0, 1080, 720, 480};

std::string outExt(Op op, const int* sel, const std::string& srcExt) {
    switch (op) {
        case kTrim: return sel[0] == 1 && !srcExt.empty() ? srcExt : "mp4";
        case kConvert: return kConvExt[sel[0]];
        case kAudio: return kAudExt[sel[0]];
        case kGif: return "gif";
        case kCompress: return "mp4";
        case kMute: return srcExt.empty() ? "mp4" : srcExt;
        default: return "mp4";
    }
}

std::string fmtSec(double s) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", s);
    return b;
}
void add(std::vector<std::string>& a, std::initializer_list<const char*> more) { for (const char* m : more) a.push_back(m); }

void convertArgs(std::vector<std::string>& a, int fmt) {
    if (fmt == 0) add(a, {"-c:v", "libx264", "-crf", "23", "-c:a", "aac", "-movflags", "+faststart"});
    else if (fmt == 1) add(a, {"-c:v", "libvpx-vp9", "-crf", "32", "-b:v", "0", "-c:a", "libopus"});
    else if (fmt == 2) add(a, {"-c", "copy"});
    else add(a, {"-c:v", "libsvtav1", "-crf", "35", "-c:a", "aac", "-movflags", "+faststart"});
}
void audioArgs(std::vector<std::string>& a, int fmt, const Info& info) {
    add(a, {"-vn"});
    if (fmt == 0) add(a, {"-c:a", "libopus", "-b:a", "128k"});
    else if (fmt == 1) add(a, {"-c:a", "libmp3lame", "-q:a", "2"});
    else if (info.acodec == "aac") add(a, {"-c:a", "copy"});
    else add(a, {"-c:a", "aac", "-b:a", "192k"});
}
void gifArgs(std::vector<std::string>& a, int width) {
    add(a, {"-an", "-vf"});
    a.push_back("fps=10,scale=" + std::to_string(width) + ":-1:flags=lanczos,split[a][b];[a]palettegen[p];[b][p]paletteuse");
}
void compressArgs(std::vector<std::string>& a, const int* sel) {
    add(a, {"-c:v", "libx264", "-preset", "medium"});
    a.push_back("-crf");
    a.push_back(std::to_string(kCrf[sel[0]]));
    if (kMaxHeight[sel[1]] > 0) {
        a.push_back("-vf");
        a.push_back("scale=-2:'min(" + std::to_string(kMaxHeight[sel[1]]) + ",ih)'");
    }
    add(a, {"-c:a", "aac", "-b:a", "128k", "-movflags", "+faststart"});
}

std::vector<std::string> ffmpegArgs(Op op, const int* sel, const Info& info, const std::string& in, const std::string& out, bool partial, double start, double len) {
    std::vector<std::string> a = {"ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-n", "-progress", "pipe:1", "-nostats"};
    if (partial) { a.push_back("-ss"); a.push_back(fmtSec(start)); a.push_back("-t"); a.push_back(fmtSec(len)); }
    a.push_back("-i");
    a.push_back(in);
    switch (op) {
        case kTrim:
            if (sel[0] == 1) add(a, {"-c", "copy", "-avoid_negative_ts", "make_zero"});
            else {
                add(a, {"-c:v", "libx264", "-crf", "20"});
                if (info.audio) add(a, {"-af", "aresample=async=1:first_pts=0", "-c:a", "aac"});
            }
            break;
        case kConvert: convertArgs(a, sel[0]); break;
        case kAudio: audioArgs(a, sel[0], info); break;
        case kGif: gifArgs(a, kGifWidth[sel[0]]); break;
        case kCompress: compressArgs(a, sel); break;
        case kMute:
            if (partial) add(a, {"-c:v", "libx264", "-crf", "20", "-an"});
            else add(a, {"-c", "copy", "-an"});
            break;
        default: break;
    }
    a.push_back(out);
    return a;
}

struct Segment {
    double start = 0;
    double end = 0;
    double len() const { return std::max(0.0, end - start); }
};
constexpr double kMinSegLen = 0.1;

double totalDuration(const std::vector<Segment>& segs) {
    double sum = 0;
    for (const Segment& s : segs) sum += s.len();
    return sum;
}

bool isFullSingle(const std::vector<Segment>& segs, double dur) {
    return segs.size() == 1 && segs[0].start <= 0.001 && segs[0].end >= dur - 0.001;
}

bool exportNeedsReencode(Op op, const int* sel, const std::vector<Segment>& segs) {
    return segs.size() > 1 && ((op == kTrim && sel[0] == 1) || (op == kConvert && sel[0] == 2));
}

bool resizeSegment(std::vector<Segment>& segs, int idx, bool isStart, double t, double dur) {
    if (idx < 0 || idx >= static_cast<int>(segs.size())) return false;
    Segment& s = segs[static_cast<size_t>(idx)];
    if (isStart) s.start = std::clamp(t, 0.0, std::max(0.0, s.end - kMinSegLen));
    else s.end = std::clamp(t, std::min(dur, s.start + kMinSegLen), dur);
    return true;
}

int splitSegmentByIndex(std::vector<Segment>& segs, int idx, double t) {
    if (idx < 0 || idx >= static_cast<int>(segs.size())) return -1;
    const Segment cur = segs[static_cast<size_t>(idx)];
    if (t < cur.start + kMinSegLen || t > cur.end - kMinSegLen) return -1;
    segs[static_cast<size_t>(idx)].end = t;
    segs.insert(segs.begin() + idx + 1, {t, cur.end});
    return idx + 1;
}

int splitSegmentAt(std::vector<Segment>& segs, double t, int preferred = -1) {
    if (preferred >= 0) {
        const int r = splitSegmentByIndex(segs, preferred, t);
        if (r >= 0) return r;
    }
    for (int i = 0; i < static_cast<int>(segs.size()); i++) {
        const int r = splitSegmentByIndex(segs, i, t);
        if (r >= 0) return r;
    }
    return -1;
}

bool removeSegment(std::vector<Segment>& segs, int idx) {
    if (segs.size() <= 1 || idx < 0 || idx >= static_cast<int>(segs.size())) return false;
    segs.erase(segs.begin() + idx);
    return true;
}

bool moveSegment(std::vector<Segment>& segs, int from, int to) {
    const int n = static_cast<int>(segs.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
    if (from < to) std::rotate(segs.begin() + from, segs.begin() + from + 1, segs.begin() + to + 1);
    else std::rotate(segs.begin() + to, segs.begin() + from, segs.begin() + from + 1);
    return true;
}

double outputPosFor(const std::vector<Segment>& segs, int segIdx, double srcPos) {
    if (segs.empty()) return 0;
    const int idx = std::clamp(segIdx, 0, static_cast<int>(segs.size()) - 1);
    double out = 0;
    for (int i = 0; i < idx; i++) out += segs[static_cast<size_t>(i)].len();
    const Segment& cur = segs[static_cast<size_t>(idx)];
    return out + std::clamp(srcPos - cur.start, 0.0, cur.len());
}

bool sourcePosFor(const std::vector<Segment>& segs, double outPos, int& segIdx, double& srcPos) {
    if (segs.empty()) return false;
    const double total = totalDuration(segs);
    double rem = std::clamp(outPos, 0.0, total);
    for (int i = 0; i < static_cast<int>(segs.size()); i++) {
        const Segment& s = segs[static_cast<size_t>(i)];
        const double l = s.len();
        if (rem <= l || i == static_cast<int>(segs.size()) - 1) {
            segIdx = i;
            srcPos = s.start + std::clamp(rem, 0.0, l);
            return true;
        }
        rem -= l;
    }
    return false;
}

// Output-order timeline args: single segment reuses ffmpegArgs() verbatim (preserving fast copy); multiple segments concat via filter_complex.
std::vector<std::string> ffmpegSegmentsArgs(Op op, const int* sel, const Info& info, const std::string& in, const std::string& out, const std::vector<Segment>& segs) {
    if (segs.empty()) return {};
    if (op == kAudio && !info.audio) return {};
    if (segs.size() == 1)
        return ffmpegArgs(op, sel, info, in, out, !isFullSingle(segs, info.dur), segs[0].start, segs[0].len());

    const int n = static_cast<int>(segs.size());
    const bool wantVideo = op != kAudio;
    const bool wantAudio = op == kAudio || (info.audio && op != kGif && op != kMute);
    std::string fc;
    for (int i = 0; i < n; i++) {
        const std::string s = fmtSec(segs[static_cast<size_t>(i)].start), e = fmtSec(segs[static_cast<size_t>(i)].end);
        const std::string id = std::to_string(i);
        // Explicit first video/audio streams + PTS reset + async audio resample keeps A/V synced across split/reordered cuts.
        if (wantVideo) fc += "[0:v:0]trim=start=" + s + ":end=" + e + ",setpts=PTS-STARTPTS[v" + id + "];";
        if (wantAudio) fc += "[0:a:0]atrim=start=" + s + ":end=" + e + ",asetpts=PTS-STARTPTS,aresample=async=1:first_pts=0[a" + id + "];";
    }
    for (int i = 0; i < n; i++) {
        const std::string id = std::to_string(i);
        if (wantVideo) fc += "[v" + id + "]";
        if (wantAudio) fc += "[a" + id + "]";
    }
    fc += "concat=n=" + std::to_string(n) + ":v=" + (wantVideo ? "1" : "0") + ":a=" + (wantAudio ? "1" : "0");
    if (wantVideo) fc += "[vout]";
    if (wantAudio) fc += "[aout]";

    std::string vmap = "[vout]";
    if (op == kGif) {
        fc += ";[vout]fps=10,scale=" + std::to_string(kGifWidth[sel[0]]) + ":-1:flags=lanczos,split[ga][gb];[ga]palettegen[gp];[gb][gp]paletteuse[gout]";
        vmap = "[gout]";
    } else if (op == kCompress && kMaxHeight[sel[1]] > 0) {
        fc += ";[vout]scale=-2:'min(" + std::to_string(kMaxHeight[sel[1]]) + ",ih)'[vscaled]";
        vmap = "[vscaled]";
    }

    std::vector<std::string> a = {"ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-n", "-progress", "pipe:1", "-nostats", "-i", in, "-filter_complex", fc};
    if (wantVideo) { a.push_back("-map"); a.push_back(vmap); }
    if (wantAudio) { a.push_back("-map"); a.push_back("[aout]"); }
    switch (op) {
        case kTrim:
            add(a, {"-c:v", "libx264", "-crf", "20"});
            if (wantAudio) add(a, {"-c:a", "aac"});
            break;
        case kConvert:
            if (sel[0] == 2) {  // stream copy cannot run after filter_complex
                add(a, {"-c:v", "libx264", "-crf", "20"});
                if (wantAudio) add(a, {"-c:a", "aac"});
            } else convertArgs(a, sel[0]);
            break;
        case kAudio: audioArgs(a, sel[0], info); break;
        case kGif: add(a, {"-an"}); break;
        case kCompress:
            add(a, {"-c:v", "libx264", "-preset", "medium", "-crf"});
            a.push_back(std::to_string(kCrf[sel[0]]));
            if (wantAudio) add(a, {"-c:a", "aac", "-b:a", "128k"});
            add(a, {"-movflags", "+faststart"});
            break;
        case kMute: add(a, {"-c:v", "libx264", "-crf", "20", "-an"}); break;
        default: break;
    }
    a.push_back(out);
    return a;
}
}
