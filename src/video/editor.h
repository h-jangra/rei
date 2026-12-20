// Unified, minimal video editor integrated directly into Videos: reuses src/tools/video_*.inc and live libmpv preview.
// Included once by videos.cpp, inside its anonymous namespace.
#pragma once

void say(const std::string& msg);
void touch();
void cmd(std::initializer_list<const char*> args);
void setFlag(const char* name, bool on);
void togglePause();
void toggleMute();
void toggleFullscreen();
void openPath(const std::string& given);

enum EdHit {
    EdPreview = 100,
    EdTimeline,
    EdStart,
    EdEnd,
    EdSplit,
    EdMoveL,
    EdMoveR,
    EdRemove,
    EdReset,
    EdRun,
    EdCancel,
    EdDismiss,
    EdFolder,
    EdPlayOut,
    EdOpBase = 120,
    EdOptBase = 140,
    EdSegBase = 200
};

struct EditorState {
    enum class Stage { Empty, Probing, Ready };
    enum class Run { Idle, Running, Done, Failed };
    enum Drag { NoDrag, DragStart, DragEnd, DragHead, DragSeg };

    static constexpr double kGap = 10, kHandleGrab = 14;

    bool active = false;
    Stage stage = Stage::Empty;
    Run run = Run::Idle;
    Drag drag = NoDrag;

    std::string probedPath, outPath, errLine, message;
    bool messageIsError = false;
    vid::Info info;
    std::vector<vid::Segment> segs;
    int selSeg = 0, playSeg = 0;
    int dragSegFrom = -1, dragSegOver = -1;
    int editingTime = -1;  // 0: start, 1: end
    std::string editBuf;
    bool editFresh = false;

    vid::Op op = vid::kTrim;
    int sel[vid::kOpCount][2] = {{0, 0}, {0, 0}, {0, 0}, {1, 0}, {1, 0}, {0, 0}};

    vid::Media media;  // filmstrip thumbnails only; live preview comes from libmpv
    vid::Proc probe, exporter;
    std::vector<std::unique_ptr<vid::Proc>> helpers;

    double progress = 0, runLen = 0;
    long long outSize = 0;
    double scrubPos = 0, scrubOutPos = 0;
    double dragOrigX = 0, dragOrigEdge = 0, dragPxPerSec = 1;
    Clock::time_point seekLockUntil{};

    Rect previewRect, strip;
    std::vector<Rect> segRects, labelRects;
} g_ed;

bool edActive() { return g_ed.active; }

void edSetMsg(const std::string& m, bool isErr = false) {
    g_ed.message = m;
    g_ed.messageIsError = isErr;
    say(m);
    g.dirty = true;
}

bool edTimeLocked() {
    return g_ed.drag == EditorState::DragStart || g_ed.drag == EditorState::DragEnd ||
           g_ed.drag == EditorState::DragHead || Clock::now() < g_ed.seekLockUntil;
}
double edPlayheadPos() { return edTimeLocked() ? g_ed.scrubPos : g.pos; }
double edPlayheadOutPos() {
    if (g_ed.segs.empty()) return 0;
    return edTimeLocked() ? g_ed.scrubOutPos : vid::outputPosFor(g_ed.segs, g_ed.playSeg, g.pos);
}

void edSeekSec(double sec, bool exact = true) {
    if (!g.loaded) return;
    const double dur = g_ed.info.dur > 0 ? g_ed.info.dur : g.dur;
    const double t = dur > 0 ? std::clamp(sec, 0.0, dur) : std::max(0.0, sec);
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", t);
    cmd({"seek", b, exact ? "absolute+exact" : "absolute+keyframes"});
    g_ed.scrubPos = t;
    if (!g_ed.segs.empty()) g_ed.scrubOutPos = vid::outputPosFor(g_ed.segs, g_ed.playSeg, t);
    g_ed.seekLockUntil = Clock::now() + std::chrono::milliseconds(exact ? 220 : 140);
    g.pos = t;
    g.ended = false;
    g.dirty = true;
}

void edClampSel() {
    if (g_ed.segs.empty()) { g_ed.selSeg = 0; g_ed.playSeg = 0; return; }
    const int maxIdx = static_cast<int>(g_ed.segs.size()) - 1;
    g_ed.selSeg = std::clamp(g_ed.selSeg, 0, maxIdx);
    g_ed.playSeg = std::clamp(g_ed.playSeg, 0, maxIdx);
}

void edResetRun() {
    if (g_ed.run != EditorState::Run::Running) g_ed.run = EditorState::Run::Idle;
    g_ed.message.clear();
}

void edResetTimeline() {
    if (g_ed.info.dur <= 0) return;
    g_ed.segs = {{0.0, g_ed.info.dur}};
    g_ed.selSeg = 0;
    g_ed.playSeg = 0;
    edResetRun();
    g.dirty = true;
}

void edEnsureProbed() {
    auto& e = g_ed;
    if (!g.loaded || g.path.empty()) { e.stage = EditorState::Stage::Empty; return; }
    if (e.probedPath == g.path && (e.stage == EditorState::Stage::Ready || e.stage == EditorState::Stage::Probing)) return;
    e.media.clear();
    e.probedPath = g.path;
    e.stage = EditorState::Stage::Probing;
    e.message.clear();
    e.segs.clear();
    e.editingTime = -1;
    if (e.run != EditorState::Run::Running) e.run = EditorState::Run::Idle;
    if (!e.probe.start(vid::probeArgs(g.path), true)) {
        e.stage = EditorState::Stage::Empty;
        edSetMsg("ffprobe not found", true);
    }
    g.dirty = true;
}

void edProbeDone() {
    auto& e = g_ed;
    if (e.probe.code != 0 || !vid::parseProbe(e.probe.out, e.info)) {
        e.stage = EditorState::Stage::Empty;
        edSetMsg("Could not read video metadata", true);
        return;
    }
    e.stage = EditorState::Stage::Ready;
    e.segs = {{0.0, e.info.dur}};
    e.selSeg = 0;
    e.playSeg = 0;
    e.media.open(g.path, e.info.dur);
    g.dirty = true;
}

void edDiscardOutput() {
    g_ed.exporter.stop();
    if (!g_ed.outPath.empty() && unlink(g_ed.outPath.c_str()) != 0 && errno != ENOENT)
        std::fprintf(stderr, "rei-videos: cannot remove %s\n", g_ed.outPath.c_str());
}

void edStartExport() {
    auto& e = g_ed;
    if (e.stage != EditorState::Stage::Ready || e.run == EditorState::Run::Running || e.segs.empty()) return;
    if (e.op == vid::kAudio && !e.info.audio) { edSetMsg("This video has no audio", true); return; }
    const std::string ext = vid::outExt(e.op, e.sel[e.op], vid::extOf(e.probedPath));
    e.outPath = vid::uniquePath(vid::dirName(e.probedPath), vid::stemOf(e.probedPath), ext);
    e.runLen = vid::totalDuration(e.segs);
    e.errLine.clear();
    e.progress = 0;
    e.message.clear();
    const auto argv = vid::ffmpegSegmentsArgs(e.op, e.sel[e.op], e.info, e.probedPath, e.outPath, e.segs);
    if (argv.empty() || !e.exporter.start(argv, true)) {
        e.run = EditorState::Run::Failed;
        e.errLine = argv.empty() ? "Nothing to export" : "Could not start ffmpeg";
        g.dirty = true;
        return;
    }
    e.run = EditorState::Run::Running;
    g.dirty = true;
}

void edCancelExport() {
    if (g_ed.run != EditorState::Run::Running) return;
    edDiscardOutput();
    g_ed.run = EditorState::Run::Idle;
    edSetMsg("Canceled");
}

void edParseExportLines() {
    auto& e = g_ed;
    size_t nl;
    while ((nl = e.exporter.out.find('\n')) != std::string::npos) {
        const std::string line = e.exporter.out.substr(0, nl);
        e.exporter.out.erase(0, nl + 1);
        const size_t eq = line.find('=');
        const bool kv = eq != std::string::npos && line.find(' ') > eq;
        if (!kv) { if (!line.empty()) e.errLine = line; continue; }
        if (line.compare(0, eq, "out_time_us") == 0 || line.compare(0, eq, "out_time_ms") == 0) {
            char* end = nullptr;
            const double us = std::strtod(line.c_str() + eq + 1, &end);
            if (end != line.c_str() + eq + 1 && e.runLen > 0) e.progress = std::clamp(us / 1e6 / e.runLen, 0.0, 1.0);
        }
    }
}

void edExportDone() {
    auto& e = g_ed;
    if (e.exporter.code == 0 && vid::fileSize(e.outPath) > 0) {
        e.run = EditorState::Run::Done;
        e.progress = 1;
        e.outSize = vid::fileSize(e.outPath);
        if (!e.active) say("Exported " + vid::baseName(e.outPath));
        return;
    }
    if (unlink(e.outPath.c_str()) != 0 && errno != ENOENT)
        std::fprintf(stderr, "rei-videos: cannot remove %s\n", e.outPath.c_str());
    e.run = EditorState::Run::Failed;
    if (e.exporter.code == 127) e.errLine = "ffmpeg not found";
    else if (e.errLine.empty()) e.errLine = "Export failed";
    if (!e.active) say(e.errLine);
}

void edOpenFolder(const std::string& file) {
    auto p = std::make_unique<vid::Proc>();
    if (p->start({"xdg-open", vid::dirName(file)}, false)) g_ed.helpers.push_back(std::move(p));
    else edSetMsg("Could not open folder", true);
}

// Plays through the edited segment order (skipping removed gaps and following rearranged order).
void edTogglePlay() {
    auto& e = g_ed;
    if (!g.loaded || e.segs.empty()) { togglePause(); return; }
    if (!g.paused) { setFlag("pause", true); touch(); return; }
    edClampSel();
    const auto& cur = e.segs[static_cast<size_t>(e.playSeg)];
    if (g.ended || g.pos < cur.start - 0.05 || g.pos >= cur.end - 0.05) {
        if (g.ended || (e.playSeg == static_cast<int>(e.segs.size()) - 1 && g.pos >= cur.end - 0.05)) e.playSeg = 0;
        e.selSeg = e.playSeg;
        edSeekSec(e.segs[static_cast<size_t>(e.playSeg)].start, true);
    }
    setFlag("pause", false);
    g.ended = false;
    touch();
}

void edStepPlayback() {
    auto& e = g_ed;
    if (!e.active || e.stage != EditorState::Stage::Ready || g.paused || e.segs.empty() || e.drag != EditorState::NoDrag) return;
    edClampSel();
    const auto& cur = e.segs[static_cast<size_t>(e.playSeg)];
    if (g.pos >= cur.end - 0.05) {
        if (e.playSeg + 1 < static_cast<int>(e.segs.size())) {
            const auto& next = e.segs[static_cast<size_t>(e.playSeg + 1)];
            const bool contiguous = std::fabs(next.start - cur.end) < 0.05;
            e.playSeg++;
            e.selSeg = e.playSeg;
            // Contiguous split: advance without seeking so audio plays seamlessly with zero pop/stutter.
            if (!contiguous) edSeekSec(next.start, true);
            else g.dirty = true;
        } else {
            setFlag("pause", true);
            g.paused = true;
            g.ended = true;
            g.dirty = true;
        }
    }
}

bool edTick() {
    auto& e = g_ed;
    bool changed = false;
    if (e.probe.pump() && e.probe.exited) { edProbeDone(); changed = true; }
    if (e.exporter.pump()) {
        edParseExportLines();
        if (e.exporter.exited) edExportDone();
        changed = true;
    }
    for (size_t i = 0; i < e.helpers.size();) {
        if (e.helpers[i]->pump() && e.helpers[i]->exited) e.helpers.erase(e.helpers.begin() + static_cast<long>(i));
        else i++;
    }
    if (e.stage == EditorState::Stage::Ready && e.active) changed |= e.media.tick();
    edStepPlayback();
    return changed;
}

bool edBusy() {
    const auto& e = g_ed;
    return e.probe.running() || e.exporter.running() || e.drag != EditorState::NoDrag || (e.active && e.stage == EditorState::Stage::Ready && e.media.busy());
}

void toggleEditor() {
    if (!g.loaded && !g_ed.active) return;
    g_ed.active = !g_ed.active;
    g_ed.editingTime = -1;
    g_ed.drag = EditorState::NoDrag;
    if (g_ed.active) {
        if (g.fullscreen) toggleFullscreen();
        setFlag("pause", true);
        g.paused = true;
        edEnsureProbed();
    }
    touch();
}

// ---- timeline math & actions -----------------------------------------------------------------------------------------------------------
double edDur() { return std::max(g_ed.info.dur, 0.001); }
double edTotal() { return std::max(vid::totalDuration(g_ed.segs), 0.001); }

void edLayoutSegs(Rect s) {
    auto& e = g_ed;
    e.segRects.clear();
    if (e.segs.empty() || s.w <= 0) return;
    const double total = edTotal();
    const int n = static_cast<int>(e.segs.size());
    double x = s.x;
    for (int i = 0; i < n; i++) {
        const double l = e.segs[static_cast<size_t>(i)].len();
        const double w = i == n - 1 ? std::max(0.0, s.x + s.w - x) : std::max(0.0, (l / total) * s.w);
        e.segRects.push_back({x, s.y, w, s.h});
        x += w;
    }
}

double edOutTimeAt(double x) {
    return std::clamp((x - g_ed.strip.x) / std::max(1.0, g_ed.strip.w), 0.0, 1.0) * edTotal();
}
double edOutXAt(double outT) {
    return g_ed.strip.x + std::clamp(outT / edTotal(), 0.0, 1.0) * g_ed.strip.w;
}

void edSplit() {
    auto& e = g_ed;
    if (e.segs.empty()) return;
    const int idx = vid::splitSegmentAt(e.segs, edPlayheadPos(), e.selSeg);
    if (idx < 0) { edSetMsg("Move playhead inside a segment to split", true); return; }
    e.selSeg = idx;
    e.playSeg = idx;
    edResetRun();
    say("Split into " + std::to_string(e.segs.size()) + " clips");
    g.dirty = true;
}

void edRemoveSeg() {
    auto& e = g_ed;
    if (!vid::removeSegment(e.segs, e.selSeg)) { edSetMsg("At least one segment must remain", true); return; }
    edClampSel();
    e.playSeg = e.selSeg;
    edSeekSec(e.segs[static_cast<size_t>(e.selSeg)].start, true);
    edResetRun();
    g.dirty = true;
}

void edMoveSeg(int delta) {
    auto& e = g_ed;
    const int to = e.selSeg + delta;
    if (!vid::moveSegment(e.segs, e.selSeg, to)) return;
    e.selSeg = to;
    e.playSeg = to;
    edResetRun();
    g.dirty = true;
}

void edSetEdge(bool isStart, double t) {
    auto& e = g_ed;
    if (e.segs.empty()) return;
    edClampSel();
    vid::resizeSegment(e.segs, e.selSeg, isStart, t, e.info.dur);
    const auto& s = e.segs[static_cast<size_t>(e.selSeg)];
    edSeekSec(isStart ? s.start : s.end, false);
    edResetRun();
    g.dirty = true;
}

void edStartTimeEdit(int which) {
    auto& e = g_ed;
    if (e.segs.empty()) return;
    edClampSel();
    const auto& s = e.segs[static_cast<size_t>(e.selSeg)];
    e.editingTime = which;
    e.editBuf = vid::fmtClock(which == 0 ? s.start : s.end);
    e.editFresh = true;
    g.dirty = true;
}

void edCommitTimeEdit() {
    auto& e = g_ed;
    if (e.editingTime < 0) return;
    double t = 0;
    if (vid::parseClock(e.editBuf, t)) edSetEdge(e.editingTime == 0, t);
    else edSetMsg("Use hh:mm:ss.ms", true);
    e.editingTime = -1;
    g.dirty = true;
}

int edHitHandle(double x) {
    auto& e = g_ed;
    if (e.segs.empty() || e.segRects.size() != e.segs.size()) return 0;
    edClampSel();
    const Rect& sr = e.segRects[static_cast<size_t>(e.selSeg)];
    const double ds = std::abs(x - sr.x), de = std::abs(x - (sr.x + sr.w));
    if (std::min(ds, de) <= EditorState::kHandleGrab)
        return ds < de || (ds == de && x < sr.x) ? 1 : 2;
    return 0;
}

EditorState::Drag edGrab(double x) {
    auto& e = g_ed;
    edClampSel();
    if (const int h = edHitHandle(x)) {
        const auto& s = e.segs[static_cast<size_t>(e.selSeg)];
        // Freeze time-to-pixel scale while dragging a handle so trimming never fights the cursor.
        e.dragOrigX = x;
        e.dragOrigEdge = h == 1 ? s.start : s.end;
        e.dragPxPerSec = std::max(1.0, e.strip.w / edTotal());
        return h == 1 ? EditorState::DragStart : EditorState::DragEnd;
    }
    int segIdx = e.selSeg;
    double srcPos = 0;
    if (vid::sourcePosFor(e.segs, edOutTimeAt(x), segIdx, srcPos)) {
        e.selSeg = segIdx;
        e.playSeg = segIdx;
    }
    return EditorState::DragHead;
}

void edDragTo(double x) {
    auto& e = g_ed;
    if (e.drag == EditorState::DragSeg) {
        int over = e.dragSegFrom;
        for (int i = 0; i < static_cast<int>(e.labelRects.size()); i++) {
            const Rect& r = e.labelRects[static_cast<size_t>(i)];
            if (x >= r.x && x < r.x + r.w) { over = i; break; }
        }
        if (over != e.dragSegOver) { e.dragSegOver = over; g.dirty = true; }
        return;
    }
    double t = 0, outT = 0;
    if (e.drag == EditorState::DragStart || e.drag == EditorState::DragEnd) {
        const bool isStart = e.drag == EditorState::DragStart;
        const double nextEdge = e.dragOrigEdge + (x - e.dragOrigX) / std::max(1.0, e.dragPxPerSec);
        vid::resizeSegment(e.segs, e.selSeg, isStart, nextEdge, e.info.dur);
        const auto& s = e.segs[static_cast<size_t>(e.selSeg)];
        t = isStart ? s.start : s.end;
        outT = vid::outputPosFor(e.segs, e.selSeg, t);
        edResetRun();
    } else {
        outT = edOutTimeAt(x);
        int segIdx = e.selSeg;
        if (vid::sourcePosFor(e.segs, outT, segIdx, t)) { e.selSeg = segIdx; e.playSeg = segIdx; }
    }
    // Keep scrubPos/scrubOutPos locked to the pointer so mpv keyframe seeks never snap the playhead back.
    e.scrubPos = t;
    e.scrubOutPos = outT;
    g.pos = t;
    const auto now = Clock::now();
    if (now - g.lastSeek > std::chrono::milliseconds(75)) {
        edSeekSec(t, false);
        e.scrubOutPos = outT;
        g.lastSeek = now;
    }
    g.dirty = true;
}

void edRelease() {
    auto& e = g_ed;
    if (e.drag == EditorState::NoDrag) return;
    if (e.drag == EditorState::DragSeg) {
        if (e.dragSegFrom >= 0 && e.dragSegOver >= 0 && e.dragSegOver != e.dragSegFrom) {
            if (vid::moveSegment(e.segs, e.dragSegFrom, e.dragSegOver)) {
                e.selSeg = e.dragSegOver;
                e.playSeg = e.dragSegOver;
                edResetRun();
            }
        } else if (e.dragSegFrom >= 0 && e.dragSegFrom < static_cast<int>(e.segs.size())) {
            e.playSeg = e.dragSegFrom;
            edSeekSec(e.segs[static_cast<size_t>(e.dragSegFrom)].start, true);
        }
        e.dragSegFrom = e.dragSegOver = -1;
    } else {
        const double target = e.drag == EditorState::DragStart ? e.segs[static_cast<size_t>(e.selSeg)].start
                            : e.drag == EditorState::DragEnd ? e.segs[static_cast<size_t>(e.selSeg)].end : e.scrubPos;
        edSeekSec(target, true);
    }
    e.drag = EditorState::NoDrag;
    g.dirty = true;
}

bool edHandleClick(int id, double x) {
    auto& e = g_ed;
    if (id >= EdSegBase && id < EdSegBase + static_cast<int>(e.segs.size())) {
        const int idx = id - EdSegBase;
        e.selSeg = idx;
        e.drag = EditorState::DragSeg;
        e.dragSegFrom = idx;
        e.dragSegOver = idx;
        g.dirty = true;
        return true;
    }
    if (id >= EdOpBase && id < EdOpBase + static_cast<int>(vid::kOpCount)) {
        e.op = static_cast<vid::Op>(id - EdOpBase);
        edResetRun();
        g.dirty = true;
        return true;
    }
    if (id >= EdOptBase && id < EdSegBase) {
        e.sel[e.op][(id - EdOptBase) / 10] = (id - EdOptBase) % 10;
        edResetRun();
        g.dirty = true;
        return true;
    }
    switch (id) {
        case EdPreview: edTogglePlay(); return true;
        case EdTimeline: e.drag = edGrab(x); edDragTo(x); return true;
        case EdStart: edStartTimeEdit(0); return true;
        case EdEnd: edStartTimeEdit(1); return true;
        case EdSplit: edSplit(); return true;
        case EdMoveL: edMoveSeg(-1); return true;
        case EdMoveR: edMoveSeg(1); return true;
        case EdRemove: edRemoveSeg(); return true;
        case EdReset: edResetTimeline(); return true;
        case EdRun: edStartExport(); return true;
        case EdCancel: edCancelExport(); return true;
        case EdDismiss: e.run = EditorState::Run::Idle; g.dirty = true; return true;
        case EdFolder: edOpenFolder(e.run == EditorState::Run::Done ? e.outPath : e.probedPath); return true;
        case EdPlayOut:
            if (e.run == EditorState::Run::Done && !e.outPath.empty()) {
                e.active = false;
                openPath(e.outPath);
            }
            return true;
        default: return false;
    }
}

bool edHandleKey(xkb_keysym_t sym, bool shift, uint32_t key) {
    auto& e = g_ed;
    if (e.editingTime >= 0) {
        if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) edCommitTimeEdit();
        else if (sym == XKB_KEY_Escape) e.editingTime = -1;
        else if (sym == XKB_KEY_BackSpace) {
            if (e.editFresh) e.editBuf.clear();
            else if (!e.editBuf.empty()) e.editBuf.pop_back();
            e.editFresh = false;
        } else if (g.xkbState) {
            char buf[16] = {};
            const int n = xkb_state_key_get_utf8(g.xkbState, key + 8, buf, sizeof buf - 1);
            if (n > 0 && std::string(buf).find_first_not_of("0123456789:.") == std::string::npos) {
                if (e.editFresh) e.editBuf.clear();
                if (e.editBuf.size() < 12) e.editBuf += buf;
                e.editFresh = false;
            }
        }
        g.dirty = true;
        return false;
    }
    const double step = shift ? 0.1 : 1.0;
    switch (sym) {
        case XKB_KEY_space: edTogglePlay(); return false;
        case XKB_KEY_Left: edSeekSec(g.pos - step, true); return true;
        case XKB_KEY_Right: edSeekSec(g.pos + step, true); return true;
        case XKB_KEY_bracketleft: case XKB_KEY_i: edSetEdge(true, g.pos); return false;
        case XKB_KEY_bracketright: case XKB_KEY_o: edSetEdge(false, g.pos); return false;
        case XKB_KEY_s: case XKB_KEY_S: edSplit(); return false;
        case XKB_KEY_Delete: case XKB_KEY_BackSpace: edRemoveSeg(); return false;
        case XKB_KEY_m: case XKB_KEY_M: toggleMute(); return false;
        case XKB_KEY_e: case XKB_KEY_E: toggleEditor(); return false;
        case XKB_KEY_Escape:
            if (e.run == EditorState::Run::Running) edCancelExport();
            else toggleEditor();
            return false;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: edStartExport(); return false;
        default: return false;
    }
}

// ---- drawing ---------------------------------------------------------------------------------------------------------------------------
struct EdOptGroup { std::vector<const char*> labels; };
std::vector<EdOptGroup> edGroups(vid::Op op) {
    switch (op) {
        case vid::kTrim: return {{{"Exact", "Fast copy"}}};
        case vid::kConvert: return {{{"MP4", "WebM", "MKV", "AV1"}}};
        case vid::kAudio: return {{{"Opus", "MP3", "M4A"}}};
        case vid::kGif: return {{{"320 px", "480 px", "640 px"}}};
        case vid::kCompress: return {{{"Small", "Medium", "High"}}, {{"Original", "1080p", "720p", "480p"}}};
        default: return {};
    }
}

Rect edComputeLayout(int W, int H) {
    const double pad = kPad, topH = 60;
    const double body = std::max(280.0, H - topH - pad - 2 * EditorState::kGap);
    const double hO = std::clamp(H * 0.24, std::min(144.0, body * 0.36), 168.0);
    const double hT = std::clamp(H * 0.25, std::min(148.0, body * 0.36), 182.0);
    const double availH = std::max(80.0, body - hT - hO);
    g_ed.previewRect = {pad, topH, W - 2 * pad, availH};
    return {pad, topH + availH + EditorState::kGap, W - 2 * pad, hT};
}

void edStageSize(int W, int H, double& sw, double& sh) {
    edComputeLayout(W, H);
    sw = std::max(1.0, g_ed.previewRect.w);
    sh = std::max(40.0, g_ed.previewRect.h - 52.0);
}

void drawEdPreview(cairo_t* cr, Rect r, cairo_surface_t* video) {
    vid::card(cr, r, color("surface_container_lowest"));
    const double barH = 52;
    const Rect stage = {r.x, r.y, r.w, std::max(40.0, r.h - barH)};
    cairo_save(cr);
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
    cairo_clip(cr);
    cairo_rectangle(cr, stage.x, stage.y, stage.w, stage.h);
    cairo_clip(cr);
    if (video && g.hasVideo) {
        cairo_set_source_surface(cr, video, stage.x, stage.y);
        cairo_paint(cr);
    } else {
        icon(cr, g_ed.stage == EditorState::Stage::Probing ? "clock-circle" : "video-frame",
             stage.x + stage.w / 2 - 28, stage.y + stage.h / 2 - 28, 56, color("on_surface_variant"));
    }
    cairo_restore(cr);
    hot(stage, EdPreview);

    // Compact transport strip anchored cleanly inside the preview card.
    const double cy = r.y + r.h - barH / 2;
    const Rect pb = {r.x + 12, cy - 20, 40, 40};
    const bool phov = hot(pb, BtnPlay);
    src(cr, color("primary"));
    shapePath(cr, g.paused ? "Cookie9Sided" : "Circle", pb.x, pb.y, pb.w);
    cairo_fill(cr);
    if (phov) { src(cr, color("on_primary"), 0.14); shapePath(cr, g.paused ? "Cookie9Sided" : "Circle", pb.x, pb.y, pb.w); cairo_fill(cr); }
    icon(cr, g.paused ? "play" : "pause", pb.x + 10, pb.y + 10, 20, color("on_primary"));

    const Rect mb = {pb.x + pb.w + 6, cy - 18, 36, 36};
    flatButton(cr, mb, BtnMute, g.muted || g.volume <= 0 ? "volume-cross" : "volume-loud", color("on_surface"), true, 20);

    const Rect sb = {mb.x + mb.w + 2, cy - 18, 36, 36};
    flatButton(cr, sb, BtnShot, "camera", color("on_surface"), g.loaded && g.hasVideo, 20);

    const double total = g_ed.segs.empty() ? (g_ed.info.dur > 0 ? g_ed.info.dur : g.dur) : vid::totalDuration(g_ed.segs);
    const std::string timeStr = vid::fmtClock(edPlayheadOutPos()) + "  /  " + vid::fmtShort(total);
    vid::label(cr, timeStr, sb.x + sb.w + 8, cy, 14, true, color("on_surface"));

    if (g_ed.stage == EditorState::Stage::Ready && !g_ed.segs.empty()) {
        const auto& seg = g_ed.segs[static_cast<size_t>(g_ed.selSeg)];
        const std::string badge = "Clip " + std::to_string(g_ed.selSeg + 1) + "/" + std::to_string(g_ed.segs.size()) +
                                  "  ·  " + vid::fmtShort(seg.len()) + "  ·  " + std::to_string(g_ed.info.w) + "×" + std::to_string(g_ed.info.h);
        const double bw = vid::textWidth(badge, 13, true);
        vid::label(cr, badge, r.x + r.w - 16 - bw, cy, 13, true, color("on_surface_variant"));
    }
}

void drawEdHandle(cairo_t* cr, double x, const Rect& strip, bool isHot) {
    const double w = 12;
    rrect(cr, x - w / 2, strip.y - 5, w, strip.h + 10, 6);
    src(cr, isHot ? mix(color("on_primary"), color("primary"), 0.2) : color("primary"));
    cairo_fill(cr);
    rrect(cr, x - 1, strip.y + strip.h / 2 - 9, 2, 18, 1);
    src(cr, color("on_primary"));
    cairo_fill(cr);
}

// Draws filmstrip thumbnails for time range mapped across `fullW` starting at `originX`, clipped to `clip`.
void drawFilmstripSlice(cairo_t* cr, const Rect& clip, double originX, double fullW) {
    const double cw = fullW / vid::kThumbs;
    for (int i = 0; i < vid::kThumbs; i++) {
        cairo_surface_t* t = g_ed.media.thumbs[i];
        if (!t) continue;
        const double tx = originX + i * cw;
        if (tx + cw <= clip.x || tx >= clip.x + clip.w) continue;
        const double iw = cairo_image_surface_get_width(t), ih = cairo_image_surface_get_height(t);
        if (iw <= 0 || ih <= 0) continue;
        const double k = std::max(cw / iw, clip.h / ih);
        cairo_save(cr);
        cairo_rectangle(cr, tx, clip.y, cw + 0.5, clip.h);
        cairo_clip(cr);
        cairo_translate(cr, tx + (cw - iw * k) / 2, clip.y + (clip.h - ih * k) / 2);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, t, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    }
}

void drawEdStrip(cairo_t* cr, Rect s) {
    auto& e = g_ed;
    edLayoutSegs(s);
    const double pxPerSec = s.w / edTotal();
    const double fullW = edDur() * pxPerSec;

    // Single unified gapless timeline: each retained clip renders its exact source frames flush edge-to-edge.
    cairo_save(cr);
    rrect(cr, s.x, s.y, s.w, s.h, 12);
    cairo_clip(cr);
    src(cr, color("surface_container_highest"));
    cairo_paint(cr);
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        const auto& seg = e.segs[static_cast<size_t>(i)];
        const Rect& sr = e.segRects[static_cast<size_t>(i)];
        if (sr.w <= 0.5) continue;
        cairo_save(cr);
        cairo_rectangle(cr, sr.x, sr.y, sr.w, sr.h);
        cairo_clip(cr);
        drawFilmstripSlice(cr, sr, sr.x - seg.start * pxPerSec, fullW);
        if (i != e.selSeg) { src(cr, color("secondary"), 0.20); cairo_paint(cr); }
        cairo_restore(cr);
    }
    cairo_restore(cr);

    // Flush clip borders, top-left index badge, and selected clip outline on top.
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
            const bool isSel = i == e.selSeg;
            if ((pass == 0) == isSel) continue;
            const Rect& sr = e.segRects[static_cast<size_t>(i)];
            if (sr.w <= 1.0) continue;
            const bool isDrop = e.drag == EditorState::DragSeg && e.dragSegOver == i && e.dragSegFrom != i;
            if (isSel || isDrop) {
                src(cr, color("primary"));
                cairo_set_line_width(cr, 3.0);
                rrect(cr, sr.x + 1, sr.y + 1, std::max(1.0, sr.w - 2), std::max(1.0, sr.h - 2), 6);
                cairo_stroke(cr);
            } else if (i > 0) {
                src(cr, color("surface_container"), 0.95);
                cairo_rectangle(cr, sr.x, sr.y, 1.5, sr.h);
                cairo_fill(cr);
            }
            if (sr.w > 28) {
                const std::string num = std::to_string(i + 1);
                rrect(cr, sr.x + 5, sr.y + 5, 20, 18, 6);
                src(cr, isSel ? color("primary") : Color{0, 0, 0}, isSel ? 0.95 : 0.65);
                cairo_fill(cr);
                vid::label(cr, num, sr.x + 15 - vid::textWidth(num, 11, true) / 2, sr.y + 14, 11, true, isSel ? color("on_primary") : Color{1, 1, 1});
            }
        }
    }
    if (!e.segs.empty()) {
        const Rect& sel = e.segRects[static_cast<size_t>(e.selSeg)];
        drawEdHandle(cr, sel.x, s, e.drag == EditorState::DragStart);
        drawEdHandle(cr, sel.x + sel.w, s, e.drag == EditorState::DragEnd);
    }
    const double hx = std::clamp(edOutXAt(edPlayheadOutPos()), s.x, s.x + s.w);
    src(cr, color("tertiary"));
    cairo_rectangle(cr, hx - 1, s.y - 7, 2, s.h + 11);
    cairo_fill(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, hx, s.y - 7, 5.5, 0, 2 * M_PI);
    cairo_fill(cr);
}

// Inline per-clip timestamp/duration labels aligned right beneath each clip's thumbnails (draggable to reorder).
void drawEdClipLabels(cairo_t* cr, Rect r) {
    auto& e = g_ed;
    e.labelRects.clear();
    if (e.segs.empty() || e.segRects.size() != e.segs.size()) return;
    cairo_save(cr);
    cairo_rectangle(cr, r.x, r.y, r.w, r.h);
    cairo_clip(cr);
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        const auto& seg = e.segs[static_cast<size_t>(i)];
        const Rect& sr = e.segRects[static_cast<size_t>(i)];
        const Rect lr = {sr.x, r.y, sr.w, r.h};
        e.labelRects.push_back(lr);
        if (lr.w < 12) continue;
        const bool isSel = i == e.selSeg, isHov = hot(lr, EdSegBase + i);
        const bool isDrop = e.drag == EditorState::DragSeg && e.dragSegOver == i && e.dragSegFrom != i;
        if (isSel || isHov || isDrop) {
            rrect(cr, lr.x + 1, lr.y, std::max(1.0, lr.w - 2), lr.h, 6);
            src(cr, isDrop ? color("primary") : isSel ? color("primary_container") : color("surface_container_highest"), isDrop ? 0.35 : 0.9);
            cairo_fill(cr);
        }
        const std::string cap = lr.w > 120 ? vid::fmtShort(seg.start) + "–" + vid::fmtShort(seg.end) + " (" + vid::fmtShort(seg.len()) + ")"
                              : lr.w > 66 ? vid::fmtShort(seg.start) + "–" + vid::fmtShort(seg.end)
                              : vid::fmtShort(seg.len());
        const double tw = vid::textWidth(cap, 11.5, isSel);
        const Color fg = isSel ? color("on_primary_container") : color("on_surface_variant");
        vid::label(cr, cap, lr.x + std::max(4.0, (lr.w - tw) / 2), lr.y + lr.h / 2, 11.5, isSel, fg, std::max(4.0, lr.w - 8));
    }
    cairo_restore(cr);
}

void drawEdTimeField(cairo_t* cr, Rect f, const char* key, int which, const std::string& val) {
    const bool edit = which >= 0 && g_ed.editingTime == which;
    const bool isHov = which >= 0 && hot(f, which == 0 ? EdStart : EdEnd);
    src(cr, isHov ? color("surface_bright") : color("surface_container_highest"));
    rrect(cr, f.x, f.y, f.w, f.h, uimetric::kControl);
    cairo_fill(cr);
    if (edit) {
        rrect(cr, f.x + 1, f.y + 1, f.w - 2, f.h - 2, uimetric::kControl);
        src(cr, color("primary"));
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
    }
    const double lw = vid::label(cr, key, f.x + 12, f.y + f.h / 2, 12, false, color("on_surface_variant"));
    vid::label(cr, edit ? g_ed.editBuf + "|" : val, f.x + 12 + lw + 6, f.y + f.h / 2, 13, true, color("on_surface"));
}

void drawEdTimeline(cairo_t* cr, Rect r) {
    auto& e = g_ed;
    vid::card(cr, r, color("surface_container"));
    cairo_save(cr);
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
    cairo_clip(cr);
    const double pad = 16, labelH = 22, toolH = 34;
    const double stripH = std::max(44.0, r.h - 14 - labelH - toolH - 22);
    e.strip = {r.x + pad + 6, r.y + 14, std::max(20.0, r.w - 2 * (pad + 6)), stripH};
    drawEdStrip(cr, e.strip);
    hot({e.strip.x - 12, e.strip.y - 8, e.strip.w + 24, e.strip.h + 16}, EdTimeline);

    drawEdClipLabels(cr, {e.strip.x, e.strip.y + e.strip.h + 5, e.strip.w, labelH});

    const Rect tr = {r.x + pad, r.y + r.h - 10 - toolH, std::max(20.0, r.w - 2 * pad), toolH};
    double x = tr.x;
    const double vw = vid::textWidth("00:00:00.000|", 13, true);
    const auto& seg = e.segs.empty() ? vid::Segment{0, 0} : e.segs[static_cast<size_t>(e.selSeg)];
    const struct { const char* key; int which; double t; } fields[3] = {
        {"Start", 0, seg.start}, {"End", 1, seg.end}, {"Total", -1, vid::totalDuration(e.segs)}};
    const bool canMoveL = e.selSeg > 0, canMoveR = e.selSeg + 1 < static_cast<int>(e.segs.size());
    const bool canRemove = e.segs.size() > 1, canReset = !vid::isFullSingle(e.segs, e.info.dur);
    const double rightReserve = (canReset ? 86.0 : 0.0) + 216.0;
    for (const auto& f : fields) {
        const double w = 12 + vid::textWidth(f.key, 12, false) + 6 + vw + 10;
        if (x + w > tr.x + tr.w - rightReserve) break;
        drawEdTimeField(cr, {x, tr.y, w, tr.h}, f.key, f.which, vid::fmtClock(f.t));
        x += w + 8;
    }

    // Right: Split, Move Left, Move Right, Remove, Reset
    double rx = tr.x + tr.w;
    auto btn = [&](int id, const char* ic, const char* cap, bool en, bool warn = false) {
        const double w = vid::pillWidth(ic, cap, tr.h, cap[0] ? 12 : 9);
        const Rect b = {rx - w, tr.y, w, tr.h};
        const bool isHov = en && hot(b, id);
        const Color bg = en ? (warn ? color("error_container") : color("secondary_container")) : color("surface_container_highest");
        const Color fg = en ? (warn ? color("on_error_container") : color("on_secondary_container")) : color("on_surface_variant");
        vid::pill(cr, b, ic, cap, {bg, en ? fg : mix(fg, bg, 0.45), isHov});
        rx = b.x - 6;
    };
    if (canReset) btn(EdReset, "undo-left", "Reset", true);
    btn(EdRemove, "trash-bin-trash", "", canRemove, canRemove);
    btn(EdMoveR, "arrow-right", "", canMoveR);
    btn(EdMoveL, "arrow-left", "", canMoveL);
    btn(EdSplit, "scissors", "Split", !e.segs.empty());
    cairo_restore(cr);
}

void drawEdOps(cairo_t* cr, Rect r) {
    auto& e = g_ed;
    vid::card(cr, r, color("surface_container_low"));
    const double chipH = 38, optH = 32, actH = 42, pad = 16;
    const double rest = r.h - chipH - optH - actH;
    const double edge = std::clamp(rest / 4, 8.0, 14.0), gap = std::max(4.0, (rest - 2 * edge) / 2);

    // Row 1: Operation chips
    const Rect cr1 = {r.x + pad, r.y + edge, r.w - 2 * pad, chipH};
    static const struct { const char* icon; const char* name; } ops[vid::kOpCount] = {
        {"scissors", "Trim"}, {"transfer-horizontal", "Convert"}, {"music-note", "Extract audio"},
        {"gallery", "GIF"}, {"zip-file", "Compress"}, {"muted", "Mute"}};
    double widths[vid::kOpCount], total = 0;
    for (int i = 0; i < vid::kOpCount; i++) { widths[i] = vid::pillWidth(ops[i].icon, ops[i].name, chipH, 16); total += widths[i]; }
    total += EditorState::kGap * (vid::kOpCount - 1);
    const bool compact = total > cr1.w;
    if (compact) for (int i = 0; i < vid::kOpCount; i++) widths[i] = i == e.op ? vid::pillWidth(ops[i].icon, ops[i].name, chipH, 16) : chipH;
    double x = cr1.x;
    for (int i = 0; i < vid::kOpCount; i++) {
        const bool on = i == e.op;
        const Rect c = {x, cr1.y, widths[i], chipH};
        const bool isHov = hot(c, EdOpBase + i);
        vid::pill(cr, c, ops[i].icon, compact && !on ? "" : ops[i].name,
                  {on ? color("primary") : color("surface_container_highest"), on ? color("on_primary") : color("on_surface_variant"), isHov});
        x += widths[i] + (compact ? 6 : EditorState::kGap);
    }

    // Row 2: Option pills + sequence hint
    const Rect cr2 = {r.x + pad, cr1.y + chipH + gap, r.w - 2 * pad, optH};
    x = cr2.x;
    const auto gs = edGroups(e.op);
    for (size_t gi = 0; gi < gs.size(); gi++) {
        for (size_t i = 0; i < gs[gi].labels.size(); i++) {
            const double w = vid::pillWidth(nullptr, gs[gi].labels[i], optH, 14);
            const bool on = e.sel[e.op][gi] == static_cast<int>(i);
            const Rect c = {x, cr2.y, w, optH};
            const bool isHov = hot(c, EdOptBase + static_cast<int>(gi) * 10 + static_cast<int>(i));
            vid::pill(cr, c, nullptr, gs[gi].labels[i],
                      {on ? color("secondary_container") : color("surface_container"),
                       on ? color("on_secondary_container") : color("on_surface_variant"), isHov});
            x += w + 8;
        }
        x += 12;
    }
    if (gs.empty()) vid::label(cr, "Removes the audio track", cr2.x, cr2.y + optH / 2, 14, false, color("on_surface_variant"));
    if (!e.segs.empty()) {
        std::string hint = e.segs.size() > 1 ? std::to_string(e.segs.size()) + " clips · " + vid::fmtShort(vid::totalDuration(e.segs))
                         : !vid::isFullSingle(e.segs, e.info.dur) ? vid::fmtShort(e.segs[0].start) + " – " + vid::fmtShort(e.segs[0].end)
                         : "";
        if (vid::exportNeedsReencode(e.op, e.sel[e.op], e.segs)) hint += " (re-encodes)";
        if (!hint.empty()) vid::label(cr, hint, cr2.x + cr2.w - vid::textWidth(hint, 13, true), cr2.y + optH / 2, 13, true, color("on_surface_variant"));
    }

    // Row 3: Action bar (Idle/Failed, Running, Done)
    const Rect a = {r.x + pad, cr2.y + optH + gap, r.w - 2 * pad, actH};
    if (e.run == EditorState::Run::Running) {
        const double cw = vid::pillWidth("close-circle", "Cancel", a.h, 20);
        const Rect cb = {a.x + a.w - cw, a.y, cw, a.h};
        vid::pill(cr, cb, "close-circle", "Cancel", {color("error_container"), color("on_error_container"), hot(cb, EdCancel)});
        const Rect bar = {a.x, a.y, cb.x - a.x - EditorState::kGap, a.h};
        vid::card(cr, bar, color("surface_container_highest"), a.h / 2);
        cairo_save(cr);
        rrect(cr, bar.x, bar.y, bar.w, bar.h, bar.h / 2);
        cairo_clip(cr);
        src(cr, color("primary"));
        cairo_rectangle(cr, bar.x, bar.y, std::max(bar.h, bar.w * e.progress), bar.h);
        cairo_fill(cr);
        cairo_restore(cr);
        char pc[16];
        std::snprintf(pc, sizeof pc, "%d%%", static_cast<int>(e.progress * 100));
        vid::label(cr, pc, bar.x + bar.w / 2 - vid::textWidth(pc, 14, true) / 2, bar.y + bar.h / 2, 14, true,
                   bar.w * e.progress > bar.w / 2 + 20 ? color("on_primary") : color("on_surface"));
    } else if (e.run == EditorState::Run::Done) {
        const Rect xb = {a.x + a.w - a.h, a.y, a.h, a.h};
        vid::pill(cr, xb, "close-circle", "", {color("surface_container_highest"), color("on_surface_variant"), hot(xb, EdDismiss)});
        const double fw = vid::pillWidth("folder-open", "Open folder", a.h, 18);
        const Rect fb = {xb.x - 8 - fw, a.y, fw, a.h};
        vid::pill(cr, fb, "folder-open", "Open folder", {color("secondary_container"), color("on_secondary_container"), hot(fb, EdFolder)});
        double rightX = fb.x;
        if (e.op != vid::kAudio && e.op != vid::kGif) {
            const double pw = vid::pillWidth("play", "Play", a.h, 18);
            const Rect pb = {fb.x - 8 - pw, a.y, pw, a.h};
            vid::pill(cr, pb, "play", "Play", {color("primary"), color("on_primary"), hot(pb, EdPlayOut)});
            rightX = pb.x;
        }
        icon(cr, "check-circle", a.x + 4, a.y + (a.h - 24) / 2, 24, color("primary"));
        const std::string meta = vid::humanSize(e.outSize);
        const double mw = vid::textWidth(meta, 14, true);
        vid::label(cr, meta, rightX - 14 - mw, a.y + a.h / 2, 14, true, color("on_surface"));
        vid::label(cr, vid::baseName(e.outPath), a.x + 36, a.y + a.h / 2, 14, false, color("on_surface_variant"), rightX - 14 - mw - a.x - 48);
    } else {
        const char* cap = e.run == EditorState::Run::Failed ? "Try again" : "Export";
        const double ew = vid::pillWidth("export", cap, a.h, 22);
        const Rect eb = {a.x + a.w - ew, a.y, ew, a.h};
        vid::pill(cr, eb, "export", cap, {color("primary"), color("on_primary"), hot(eb, EdRun)});
        const bool bad = e.run == EditorState::Run::Failed || (!e.message.empty() && e.messageIsError);
        const std::string preview = vid::stemOf(e.probedPath) + "_edit." + vid::outExt(e.op, e.sel[e.op], vid::extOf(e.probedPath));
        const std::string line = e.run == EditorState::Run::Failed ? e.errLine : (!e.message.empty() ? e.message : preview);
        icon(cr, bad ? "close-circle" : "file-right", a.x + 4, a.y + (a.h - 20) / 2, 20, bad ? color("error") : color("on_surface_variant"));
        vid::label(cr, line, a.x + 32, a.y + a.h / 2, 14, false, bad ? color("error") : color("on_surface_variant"), eb.x - a.x - 48);
    }
}

void drawEditorWindow(cairo_t* cr, int W, int H, cairo_surface_t* video) {
    // Top bar
    const Color ink = color("on_surface");
    double x = kPad, y = 10;
    shapePath(cr, "Cookie12Sided", x, y, 40);
    src(cr, color("primary_container"));
    cairo_fill(cr);
    icon(cr, "video-frame-cut", x + 9, y + 9, 22, color("on_primary_container"));
    x += 50;
    const double nw = textWidth("Edit", 18, true);
    text(cr, "Edit", x, y + (40 - textHeight("Edit", 18, true)) / 2, 18, true, ink);
    x += nw + 14;

    double rx = W - kPad - 40;
    flatButton(cr, {rx, y, 40, 40}, BtnClose, "close-circle", ink, true, 22);
    rx -= 46;
    flatButton(cr, {rx, y, 40, 40}, BtnOpen, "folder-open", ink, true, 22);
    rx -= 10;
    const double bw = vid::pillWidth("play-stream", "Player", 36, 14);
    const Rect back = {rx - bw, y + 2, bw, 36};
    vid::pill(cr, back, "play-stream", "Player", {color("secondary_container"), color("on_secondary_container"), hot(back, BtnEdit)});
    rx = back.x - 14;
    if (rx - x > 80) vid::label(cr, titleOfFile(), x, y + 20, 15, true, color("on_surface_variant"), rx - x);

    const Rect tl = edComputeLayout(W, H);
    drawEdPreview(cr, g_ed.previewRect, video);
    if (g_ed.stage == EditorState::Stage::Ready) {
        drawEdTimeline(cr, tl);
        drawEdOps(cr, {tl.x, tl.y + tl.h + EditorState::kGap, tl.w, H - kPad - (tl.y + tl.h + EditorState::kGap)});
    } else {
        vid::card(cr, tl, color("surface_container"));
        const std::string msg = g_ed.stage == EditorState::Stage::Probing ? "Reading video…" : "Open a video to edit";
        vid::label(cr, msg, tl.x + (tl.w - vid::textWidth(msg, 15, false)) / 2, tl.y + tl.h / 2, 15, false, color("on_surface_variant"));
    }
}
