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
    EdCropToggle = 115,
    EdCropReset,
    EdOpBase = 120,
    EdOptBase = 140,
    EdCropHandleBase = 160,
    EdCropAspectBase = 168,
    EdSegBase = 200
};

// The eight grabbable places of the crop box, clockwise from the top left.
enum CropZone { CropNW, CropN, CropNE, CropE, CropSE, CropS, CropSW, CropW, CropZones };

struct EditorState {
    enum class Stage { Empty, Probing, Ready };
    enum class Run { Idle, Running, Done, Failed };
    enum Drag { NoDrag, DragStart, DragEnd, DragHead, DragSeg, DragMove, DragCrop };

    static constexpr double kGap = 8, kHandleGrab = 14;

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

    vid::Op op = vid::kTrim;
    int sel[vid::kOpCount][2] = {{0, 0}, {0, 0}, {0, 0}, {1, 0}, {1, 0}, {0, 0}};

    // Crop (project-wide, kept out of the file until export: it can be changed or reset at any time).
    bool cropMode = false;
    vid::Crop crop, dragCrop;
    int cropAspect = 0, cropHandle = -1;

    vid::Media media;  // filmstrip thumbnails only; live preview comes from libmpv
    vid::Proc probe, exporter;
    std::vector<std::unique_ptr<vid::Proc>> helpers;

    double progress = 0, runLen = 0;
    long long outSize = 0;
    double scrubPos = 0, scrubOutPos = 0;
    double dragOrigX = 0, dragOrigY = 0, dragOrigEdge = 0, dragPxPerSec = 1, dragLen = 0, dragSrc = 0;
    bool dragMoved = false;
    Clock::time_point seekLockUntil{};

    Rect previewRect, strip, videoRect;
    std::vector<Rect> segRects;
} g_ed;

bool edActive() { return g_ed.active; }

void edSetMsg(const std::string& m, bool isErr = false) {
    g_ed.message = m;
    g_ed.messageIsError = isErr;
    say(m);
    g.dirty = true;
}

bool edTimeLocked() {
    return g_ed.drag == EditorState::DragStart || g_ed.drag == EditorState::DragEnd || g_ed.drag == EditorState::DragHead ||
           g_ed.drag == EditorState::DragMove || Clock::now() < g_ed.seekLockUntil;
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

// ---- crop -------------------------------------------------------------------------------------------------------------------------------
constexpr int kCropPresets = 5;
const double kCropAspect[] = {0.0, 16.0 / 9.0, 9.0 / 16.0, 1.0, 4.0 / 3.0};
const char* const kCropAspectName[] = {"Free", "16:9", "9:16", "1:1", "4:3"};

void edCropReset() {
    g_ed.crop.reset();
    g_ed.cropAspect = 0;
    g.dirty = true;
}

// Centres the largest box of that aspect inside the frame; Free only unlocks the aspect and keeps the box.
void edCropPreset(int idx) {
    auto& e = g_ed;
    if (idx < 0 || idx >= kCropPresets) return;
    e.cropAspect = idx;
    if (idx > 0) e.crop = vid::cropCentered(kCropAspect[idx], e.info.w, e.info.h);
    g.dirty = true;
}

// Keeps the locked aspect after a handle moved: the opposite edges stay put and the box shrinks to fit the frame.
void edCropFit(vid::Crop& c, int handle, double aspect, bool driveWidth) {
    const auto& e = g_ed;
    const double W = e.info.w, H = e.info.h;
    if (W <= 0 || H <= 0 || aspect <= 0) return;
    double x0 = c.l * W, x1 = (1 - c.r) * W, y0 = c.t * H, y1 = (1 - c.b) * H;
    const bool left = handle == CropNW || handle == CropW || handle == CropSW;
    const bool right = handle == CropNE || handle == CropE || handle == CropSE;
    const bool top = handle == CropNW || handle == CropN || handle == CropNE;
    const bool bottom = handle == CropSW || handle == CropS || handle == CropSE;
    double cw = std::max(4.0, x1 - x0), ch = std::max(4.0, y1 - y0);
    if (driveWidth) ch = cw / aspect;
    else cw = ch * aspect;
    const double ax = left ? x1 : right ? x0 : (x0 + x1) / 2;
    const double ay = top ? y1 : bottom ? y0 : (y0 + y1) / 2;
    const double maxW = left ? ax : right ? W - ax : 2 * std::min(ax, W - ax);
    const double maxH = top ? ay : bottom ? H - ay : 2 * std::min(ay, H - ay);
    const double k = std::min({1.0, maxW / cw, maxH / ch});
    cw = std::max(2.0, cw * k);
    ch = std::max(2.0, ch * k);
    if (left) { x1 = ax; x0 = ax - cw; } else if (right) { x0 = ax; x1 = ax + cw; } else { x0 = ax - cw / 2; x1 = ax + cw / 2; }
    if (top) { y1 = ay; y0 = ay - ch; } else if (bottom) { y0 = ay; y1 = ay + ch; } else { y0 = ay - ch / 2; y1 = ay + ch / 2; }
    c = {std::clamp(x0 / W, 0.0, 0.98), std::clamp(y0 / H, 0.0, 0.98), std::clamp((W - x1) / W, 0.0, 0.98), std::clamp((H - y1) / H, 0.0, 0.98)};
}

void edCropDrag(double x, double y) {
    auto& e = g_ed;
    if (e.cropHandle < 0 || e.videoRect.w <= 0 || e.videoRect.h <= 0) return;
    const double dx = (x - e.dragOrigX) / e.videoRect.w;
    const double dy = (y - e.dragOrigY) / e.videoRect.h;
    vid::Crop c = e.dragCrop;
    const int h = e.cropHandle;
    const double minX = std::min(0.45, 24.0 / std::max(1, e.info.w));
    const double minY = std::min(0.45, 24.0 / std::max(1, e.info.h));
    const bool left = h == CropNW || h == CropW || h == CropSW;
    const bool right = h == CropNE || h == CropE || h == CropSE;
    const bool top = h == CropNW || h == CropN || h == CropNE;
    const bool bottom = h == CropSW || h == CropS || h == CropSE;
    if (left) c.l = std::clamp(c.l + dx, 0.0, std::max(0.0, 1.0 - c.r - minX));
    if (right) c.r = std::clamp(c.r - dx, 0.0, std::max(0.0, 1.0 - c.l - minX));
    if (top) c.t = std::clamp(c.t + dy, 0.0, std::max(0.0, 1.0 - c.b - minY));
    if (bottom) c.b = std::clamp(c.b - dy, 0.0, std::max(0.0, 1.0 - c.t - minY));
    if (e.cropAspect > 0) {
        bool driveWidth = h != CropN && h != CropS;
        if ((left || right) && (top || bottom)) {  // a corner: follow the axis that moved most, relatively
            const double W = std::max(1, e.info.w), H = std::max(1, e.info.h);
            const double baseW = std::max(1.0, (1 - e.dragCrop.l - e.dragCrop.r) * W);
            const double baseH = std::max(1.0, (1 - e.dragCrop.t - e.dragCrop.b) * H);
            const double relW = std::abs((1 - c.l - c.r) * W - baseW) / baseW;
            const double relH = std::abs((1 - c.t - c.b) * H - baseH) / baseH;
            driveWidth = relW >= relH;
        }
        edCropFit(c, h, kCropAspect[e.cropAspect], driveWidth);
    }
    e.crop = c;
    g.dirty = true;
}

// Where the source frame is drawn: mpv fits it into the stage keeping its aspect ratio.
// shortcut: uses the coded size, so a rotation matrix or non-square pixels can offset the box; upgrade when probe reports display dimensions.
Rect edVideoRect(const Rect& stage) {
    const auto& e = g_ed;
    if (e.info.w <= 0 || e.info.h <= 0 || stage.w <= 0 || stage.h <= 0) return stage;
    const double ar = static_cast<double>(e.info.w) / e.info.h;
    double w = stage.w, h = w / ar;
    if (h > stage.h) { h = stage.h; w = h * ar; }
    return {stage.x + (stage.w - w) / 2, stage.y + (stage.h - h) / 2, w, h};
}
Rect edCropBox(const Rect& vr) {
    const auto& c = g_ed.crop;
    return {vr.x + c.l * vr.w, vr.y + c.t * vr.h, std::max(1.0, (1 - c.l - c.r) * vr.w), std::max(1.0, (1 - c.t - c.b) * vr.h)};
}

void edDrawCrop(cairo_t* cr, const Rect& vr) {
    auto& e = g_ed;
    if (vr.w < 4 || vr.h < 4) return;
    const Rect c = edCropBox(vr);
    src(cr, Color{0, 0, 0}, 0.55);  // what is cut is dimmed
    cairo_rectangle(cr, vr.x, vr.y, vr.w, c.y - vr.y);
    cairo_rectangle(cr, vr.x, c.y + c.h, vr.w, vr.y + vr.h - (c.y + c.h));
    cairo_rectangle(cr, vr.x, c.y, c.x - vr.x, c.h);
    cairo_rectangle(cr, c.x + c.w, c.y, vr.x + vr.w - (c.x + c.w), c.h);
    cairo_fill(cr);
    src(cr, Color{1, 1, 1}, 0.28);  // thirds
    cairo_set_line_width(cr, 1);
    for (int i = 1; i < 3; i++) {
        cairo_move_to(cr, c.x + c.w * i / 3, c.y);
        cairo_line_to(cr, c.x + c.w * i / 3, c.y + c.h);
        cairo_move_to(cr, c.x, c.y + c.h * i / 3);
        cairo_line_to(cr, c.x + c.w, c.y + c.h * i / 3);
    }
    cairo_stroke(cr);
    src(cr, color("primary"));
    cairo_set_line_width(cr, 2);
    cairo_rectangle(cr, c.x + 1, c.y + 1, std::max(1.0, c.w - 2), std::max(1.0, c.h - 2));
    cairo_stroke(cr);
    static const double hx[CropZones] = {0, 0.5, 1, 1, 1, 0.5, 0, 0};
    static const double hy[CropZones] = {0, 0, 0, 0.5, 1, 1, 1, 0.5};
    for (int i = 0; i < CropZones; i++) {
        const double hs = 10, x = c.x + hx[i] * c.w - hs / 2, y = c.y + hy[i] * c.h - hs / 2;
        src(cr, color("primary"));
        rrect(cr, x, y, hs, hs, 3);
        cairo_fill(cr);
        src(cr, color("on_primary"), 0.9);
        rrect(cr, x + 3, y + 3, hs - 6, hs - 6, 1.5);
        cairo_fill(cr);
        hot({x - 6, y - 6, hs + 12, hs + 12}, EdCropHandleBase + i);
    }
    const vid::CropRect p = vid::cropPixels(e.crop, e.info);
    if (p.w > 0) {
        const std::string dim = std::to_string(p.w) + "×" + std::to_string(p.h);
        const double tw = vid::textWidth(dim, 11, true) + 14;
        const double tx = std::clamp(c.x + c.w - tw - 8, vr.x + 6, vr.x + vr.w - tw - 6);
        const double ty = std::clamp(c.y + c.h - 26, vr.y + 6, vr.y + vr.h - 26);
        src(cr, Color{0, 0, 0}, 0.65);
        rrect(cr, tx, ty, tw, 20, 6);
        cairo_fill(cr);
        vid::label(cr, dim, tx + 7, ty + 10, 11, true, Color{1, 1, 1});
    }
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
    e.crop.reset();
    e.cropAspect = 0;
    e.cropMode = false;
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
    const std::string ext = vid::outExt(e.op, e.sel[e.op], vid::extOf(e.probedPath), &e.crop);
    e.outPath = vid::uniquePath(vid::dirName(e.probedPath), vid::stemOf(e.probedPath), ext);
    e.runLen = vid::totalDuration(e.segs);
    e.errLine.clear();
    e.progress = 0;
    e.message.clear();
    std::vector<vid::Segment> ordered = e.segs;
    std::stable_sort(ordered.begin(), ordered.end(), [](const vid::Segment& a, const vid::Segment& b) { return a.pos < b.pos; });
    const auto argv = vid::ffmpegSegmentsArgs(e.op, e.sel[e.op], e.info, e.probedPath, e.outPath, ordered, &e.crop);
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
    int at = -1;
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        const vid::Segment& s = e.segs[static_cast<size_t>(i)];
        if (g.pos >= s.start && g.pos < s.end) { at = i; break; }
    }
    if (at < 0) {
        double bestD = 1e18;
        for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
            const vid::Segment& s = e.segs[static_cast<size_t>(i)];
            const double d = g.pos < s.start ? s.start - g.pos : g.pos - s.end;
            if (d < bestD) { bestD = d; at = i; }
        }
    }
    if (at >= 0) e.playSeg = at;
    const auto& cur = e.segs[static_cast<size_t>(e.playSeg)];
    if (g.pos < cur.start - 0.05 || g.pos >= cur.end - 0.05) {
        if (g.ended && e.playSeg == static_cast<int>(e.segs.size()) - 1) e.playSeg = 0;  // (at the end: again from the top)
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

double edPxPerSec() { return std::max(1.0, g_ed.strip.w / edDur()); }
double edTimelineAt(double x) { return std::clamp((x - g_ed.strip.x) / edPxPerSec(), 0.0, edDur()); }

void edLayoutSegs(Rect s) {
    auto& e = g_ed;
    e.segRects.clear();
    if (e.segs.empty() || s.w <= 0) return;
    const double pxPerSec = s.w / edDur();
    for (const vid::Segment& seg : e.segs)
        e.segRects.push_back({s.x + seg.pos * pxPerSec, s.y, std::max(0.0, seg.len() * pxPerSec), s.h});
}

double edPlayheadX() {
    const double px = edPxPerSec(), t = edPlayheadPos();
    double bestX = g_ed.strip.x, bestD = 1e18;
    for (int i = 0; i < static_cast<int>(g_ed.segs.size()) && i < static_cast<int>(g_ed.segRects.size()); i++) {
        const vid::Segment& s = g_ed.segs[static_cast<size_t>(i)];
        const double ct = std::clamp(t, s.start, s.end), d = std::abs(t - ct);
        if (d < bestD) { bestD = d; bestX = g_ed.segRects[static_cast<size_t>(i)].x + (ct - s.start) * px; }
    }
    return bestX;
}

void edResizeSegment(int idx, bool isStart, double t) {
    auto& e = g_ed;
    const vid::Segment& cur = e.segs[static_cast<size_t>(idx)];
    double left = 0, right = edDur(), srcLo = 0, srcHi = edDur();
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        if (i == idx) continue;
        const vid::Segment& o = e.segs[static_cast<size_t>(i)];
        if (o.pos + o.len() <= cur.pos + 1e-6) left = std::max(left, o.pos + o.len());
        else if (o.pos >= cur.pos + cur.len() - 1e-6) right = std::min(right, o.pos);
        if (o.end <= cur.start + 1e-6) srcLo = std::max(srcLo, o.end);
        else if (o.start >= cur.end - 1e-6) srcHi = std::min(srcHi, o.start);
    }
    if (isStart) {
        const double lo = std::max({0.0, srcLo, cur.start - (cur.pos - left)});
        const double ns = std::clamp(t, lo, std::max(lo, cur.end - vid::kMinSegLen));
        const double d = ns - cur.start;
        vid::resizeSegment(e.segs, idx, true, ns, e.info.dur);
        e.segs[static_cast<size_t>(idx)].pos += d;
    } else {
        const double hi = std::max(cur.start + vid::kMinSegLen,
                                   std::min({edDur(), srcHi, cur.start + (right - cur.pos)}));
        vid::resizeSegment(e.segs, idx, false, std::min(t, hi), e.info.dur);
    }
}

void edRealignSlots() {
    std::vector<double> ps;
    for (const vid::Segment& s : g_ed.segs) ps.push_back(s.pos);
    std::sort(ps.begin(), ps.end());
    for (size_t i = 0; i < g_ed.segs.size(); i++) g_ed.segs[i].pos = ps[i];
}

bool edHasOverlap() {
    const auto& segs = g_ed.segs;
    for (int i = 0; i < static_cast<int>(segs.size()); i++)
        for (int j = i + 1; j < static_cast<int>(segs.size()); j++) {
            const vid::Segment& a = segs[static_cast<size_t>(i)];
            const vid::Segment& b = segs[static_cast<size_t>(j)];
            if (a.pos < b.pos + b.len() - 1e-6 && b.pos < a.pos + a.len() - 1e-6) return true;
        }
    return false;
}

int edSettlePositions(int keep, double wantCenter) {
    auto& e = g_ed;
    int target = 0;
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++)
        if (i != keep && e.segs[static_cast<size_t>(i)].pos + e.segs[static_cast<size_t>(i)].len() / 2 < wantCenter) target++;
    const bool moved = target != keep;
    if (moved && vid::moveSegment(e.segs, keep, target)) keep = target;
    if (moved) edRealignSlots();
    if (edHasOverlap()) {
        double p = 0;
        for (vid::Segment& s : e.segs) { s.pos = p; p += s.len(); }
    }
    return keep;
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
    const int from = e.selSeg, to = from + delta;
    if (!vid::moveSegment(e.segs, from, to)) return;
    edRealignSlots();
    e.selSeg = to;
    e.playSeg = to;
    edResetRun();
    g.dirty = true;
}

void edSetEdge(bool isStart, double t) {
    auto& e = g_ed;
    if (e.segs.empty()) return;
    edClampSel();
    edResizeSegment(e.selSeg, isStart, t);
    const auto& s = e.segs[static_cast<size_t>(e.selSeg)];
    edSeekSec(isStart ? s.start : s.end, false);
    edResetRun();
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
        e.dragPxPerSec = edPxPerSec();
        return h == 1 ? EditorState::DragStart : EditorState::DragEnd;
    }
    const double tl = edTimelineAt(x);
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        const vid::Segment& s = e.segs[static_cast<size_t>(i)];
        if (tl >= s.pos && tl <= s.pos + s.len()) {
            e.selSeg = i;
            e.playSeg = i;
            e.dragOrigX = x;
            e.dragOrigEdge = s.pos;
            e.dragLen = s.len();
            e.dragSrc = s.start + (tl - s.pos);
            e.dragPxPerSec = edPxPerSec();
            e.dragMoved = false;
            return EditorState::DragMove;
        }
    }
    return EditorState::DragHead;
}

void edDragTo(double x) {
    auto& e = g_ed;
    if (e.drag == EditorState::DragCrop) { edCropDrag(x, g.py); return; }
    if (e.drag == EditorState::DragSeg) {
        int over = e.dragSegFrom;
        for (int i = 0; i < static_cast<int>(e.segRects.size()); i++) {
            const Rect& r = e.segRects[static_cast<size_t>(i)];
            if (x >= r.x && x < r.x + r.w) { over = i; break; }
        }
        if (over != e.dragSegOver) { e.dragSegOver = over; g.dirty = true; }
        return;
    }
    double srcT = 0, outT = 0;
    if (e.drag == EditorState::DragStart || e.drag == EditorState::DragEnd) {
        const bool isStart = e.drag == EditorState::DragStart;
        const double edge = e.dragOrigEdge + (x - e.dragOrigX) / std::max(1.0, e.dragPxPerSec);
        edResizeSegment(e.selSeg, isStart, edge);
        const vid::Segment& s = e.segs[static_cast<size_t>(e.selSeg)];
        srcT = isStart ? s.start : s.end;
        outT = vid::outputPosFor(e.segs, e.selSeg, srcT);
        edResetRun();
    } else if (e.drag == EditorState::DragMove) {
        const double delta = (x - e.dragOrigX) / std::max(1.0, e.dragPxPerSec);
        if (!e.dragMoved && std::abs(x - e.dragOrigX) < 4) {
            srcT = e.dragSrc;
        } else {
            e.dragMoved = true;
            vid::Segment& s = e.segs[static_cast<size_t>(e.selSeg)];
            s.pos = std::clamp(e.dragOrigEdge + delta, 0.0, std::max(0.0, edDur() - e.dragLen));
            srcT = e.dragSrc;
            edResetRun();
        }
        outT = vid::outputPosFor(e.segs, e.selSeg, srcT);
    } else {
        const double tl = edTimelineAt(x);
        int idx = -1;
        double t = 0, bestD = 1e18;
        for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
            const vid::Segment& s = e.segs[static_cast<size_t>(i)];
            const double ct = std::clamp(tl, s.pos, s.pos + s.len()), d = std::abs(tl - ct);
            if (d < bestD) { bestD = d; idx = i; t = s.start + (ct - s.pos); }
        }
        if (idx >= 0) { e.selSeg = idx; e.playSeg = idx; }
        srcT = idx >= 0 ? t : 0;
        outT = vid::outputPosFor(e.segs, e.selSeg, srcT);
    }
    // Keep scrubPos/scrubOutPos locked to the pointer so mpv keyframe seeks never snap the playhead back.
    e.scrubPos = srcT;
    e.scrubOutPos = outT;
    g.pos = srcT;
    g.ended = false;  // (the playhead is no longer at the end: Space plays on from here)
    const auto now = Clock::now();
    if (now - g.lastSeek > std::chrono::milliseconds(75)) {
        edSeekSec(srcT, false);
        e.scrubOutPos = outT;
        g.lastSeek = now;
    }
    g.dirty = true;
}

void edRelease() {
    auto& e = g_ed;
    if (e.drag == EditorState::NoDrag) return;
    if (e.drag == EditorState::DragCrop) {
        e.cropHandle = -1;
    } else if (e.drag == EditorState::DragSeg) {
        if (e.dragSegFrom >= 0 && e.dragSegOver >= 0 && e.dragSegOver != e.dragSegFrom) {
            if (vid::moveSegment(e.segs, e.dragSegFrom, e.dragSegOver)) {
                edRealignSlots();
                e.selSeg = e.dragSegOver;
                e.playSeg = e.dragSegOver;
                edResetRun();
            }
        } else if (e.dragSegFrom >= 0 && e.dragSegFrom < static_cast<int>(e.segs.size())) {
            e.playSeg = e.dragSegFrom;
            edSeekSec(e.segs[static_cast<size_t>(e.dragSegFrom)].start, true);
        }
        e.dragSegFrom = e.dragSegOver = -1;
    } else if (e.drag == EditorState::DragMove) {
        if (e.dragMoved) {
            const double want = e.dragOrigEdge + (g.px - e.dragOrigX) / std::max(1.0, e.dragPxPerSec);
            e.selSeg = e.playSeg = edSettlePositions(e.selSeg, want + e.dragLen / 2);
            edSeekSec(e.segs[static_cast<size_t>(e.selSeg)].start, true);
            edResetRun();
        }
        e.dragMoved = false;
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
    if (id >= EdCropHandleBase && id < EdCropHandleBase + CropZones) {
        e.drag = EditorState::DragCrop;
        e.cropHandle = id - EdCropHandleBase;
        e.dragCrop = e.crop;
        e.dragOrigX = g.px;
        e.dragOrigY = g.py;
        if (!g.paused) { setFlag("pause", true); g.paused = true; }
        g.dirty = true;
        return true;
    }
    if (id >= EdCropAspectBase && id < EdCropAspectBase + kCropPresets) {
        edCropPreset(id - EdCropAspectBase);
        return true;
    }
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
    if (id >= EdOptBase && id < EdCropHandleBase) {
        e.sel[e.op][(id - EdOptBase) / 10] = (id - EdOptBase) % 10;
        edResetRun();
        g.dirty = true;
        return true;
    }
    switch (id) {
        case EdPreview: edTogglePlay(); return true;
        case EdTimeline: e.drag = edGrab(x); edDragTo(x); return true;
        case EdSplit: edSplit(); return true;
        case EdMoveL: edMoveSeg(-1); return true;
        case EdMoveR: edMoveSeg(1); return true;
        case EdRemove: edRemoveSeg(); return true;
        case EdReset: edResetTimeline(); return true;
        case EdCropToggle:
            e.cropMode = !e.cropMode;
            if (e.cropMode) { setFlag("pause", true); g.paused = true; }
            g.dirty = true;
            return true;
        case EdCropReset: edCropReset(); return true;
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

bool edHandleKey(xkb_keysym_t sym, bool shift, uint32_t) {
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
        case XKB_KEY_c: case XKB_KEY_C:
            g_ed.cropMode = !g_ed.cropMode;
            if (g_ed.cropMode) { setFlag("pause", true); g.paused = true; }
            g.dirty = true;
            return false;
        case XKB_KEY_r: case XKB_KEY_R:
            if (g_ed.cropMode) edCropReset();
            return false;
        case XKB_KEY_Escape:
            if (g_ed.cropMode) { g_ed.cropMode = false; g.dirty = true; }
            else if (g_ed.run == EditorState::Run::Running) edCancelExport();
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

constexpr double kEdPad = 14, kEdTransportH = 42;

Rect edComputeLayout(int W, int H) {
    const double pad = kEdPad, topH = 54;
    const double body = std::max(260.0, H - topH - pad - 2 * EditorState::kGap);
    const double hT = std::clamp(H * 0.20, 104.0, 140.0);
    const double hO = std::clamp(H * 0.15, 100.0, 116.0);
    const double availH = std::max(80.0, body - hT - hO);
    g_ed.previewRect = {pad, topH, W - 2 * pad, availH};
    return {pad, topH + availH + EditorState::kGap, W - 2 * pad, hT};
}

void edStageSize(int W, int H, double& sw, double& sh) {
    edComputeLayout(W, H);
    sw = std::max(1.0, g_ed.previewRect.w);
    sh = std::max(40.0, g_ed.previewRect.h - kEdTransportH);
}

void drawEdPreview(cairo_t* cr, Rect r, cairo_surface_t* video) {
    vid::card(cr, r, color("surface_container_lowest"), uimetric::kControl);
    const Rect stage = {r.x, r.y, r.w, std::max(40.0, r.h - kEdTransportH)};
    cairo_save(cr);
    rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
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
    if (g_ed.stage == EditorState::Stage::Ready) {
        g_ed.videoRect = edVideoRect(stage);
        if (g_ed.cropMode) edDrawCrop(cr, g_ed.videoRect);
        else if (g_ed.crop.active()) {  // a quiet outline when the editor is not in crop mode
            const Rect c = edCropBox(g_ed.videoRect);
            src(cr, color("primary"), 0.8);
            cairo_set_line_width(cr, 1.5);
            cairo_rectangle(cr, c.x, c.y, c.w, c.h);
            cairo_stroke(cr);
        }
    }
    cairo_restore(cr);
    if (!g_ed.cropMode) hot(stage, EdPreview);

    const double cy = r.y + r.h - kEdTransportH / 2;
    src(cr, color("surface_container_highest"), 0.6);
    cairo_rectangle(cr, r.x, r.y + r.h - kEdTransportH, r.w, 1);
    cairo_fill(cr);

    const Rect pb = {r.x + 10, cy - 17, 34, 34};
    const bool phov = hot(pb, BtnPlay);
    src(cr, color("primary"));
    shapePath(cr, g.paused ? "Cookie9Sided" : "Circle", pb.x, pb.y, pb.w);
    cairo_fill(cr);
    if (phov) { src(cr, color("on_primary"), 0.14); shapePath(cr, g.paused ? "Cookie9Sided" : "Circle", pb.x, pb.y, pb.w); cairo_fill(cr); }
    icon(cr, g.paused ? "play" : "pause", pb.x + 8, pb.y + 8, 18, color("on_primary"));

    const Rect mb = {pb.x + pb.w + 4, cy - 15, 30, 30};
    flatButton(cr, mb, BtnMute, g.muted || g.volume <= 0 ? "volume-cross" : "volume-loud", color("on_surface"), true, 18);

    const Rect sb = {mb.x + mb.w + 2, cy - 15, 30, 30};
    flatButton(cr, sb, BtnShot, "camera", color("on_surface"), g.loaded && g.hasVideo, 18);

    const double total = g_ed.segs.empty() ? (g_ed.info.dur > 0 ? g_ed.info.dur : g.dur) : vid::totalDuration(g_ed.segs);
    const std::string timeStr = vid::fmtClock(edPlayheadOutPos()) + "  /  " + vid::fmtShort(total);
    const double timeX = sb.x + sb.w + 8;
    const double timeW = vid::label(cr, timeStr, timeX, cy, 13, true, color("on_surface"));

    const vid::Segment* sel = nullptr;
    if (g_ed.stage == EditorState::Stage::Ready && !g_ed.segs.empty()) { edClampSel(); sel = &g_ed.segs[static_cast<size_t>(g_ed.selSeg)]; }
    if (sel) {
        const std::string badge = "Clip " + std::to_string(g_ed.selSeg + 1) + "/" + std::to_string(g_ed.segs.size()) +
                                  "  ·  " + vid::fmtShort(sel->len()) + "  ·  " + std::to_string(g_ed.info.w) + "×" + std::to_string(g_ed.info.h);
        const double avail = r.x + r.w - 12 - timeX - timeW - 16;
        const double bw = std::min(vid::textWidth(badge, 12, true), avail);
        if (bw > 0) vid::label(cr, badge, r.x + r.w - 12 - bw, cy, 12, true, color("on_surface_variant"), bw);
    }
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
        const vid::Crop& c = g_ed.crop;  // the strip shows the crop too
        const double sx = c.l * iw, sy = c.t * ih;
        const double sw = std::max(1.0, (1 - c.l - c.r) * iw), sh = std::max(1.0, (1 - c.t - c.b) * ih);
        const double k = std::max(cw / sw, clip.h / sh);
        cairo_save(cr);
        cairo_rectangle(cr, tx, clip.y, cw + 0.5, clip.h);
        cairo_clip(cr);
        cairo_translate(cr, tx + (cw - sw * k) / 2, clip.y + (clip.h - sh * k) / 2);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, t, -sx, -sy);
        cairo_paint(cr);
        cairo_restore(cr);
    }
}

void drawEdStrip(cairo_t* cr, Rect s) {
    auto& e = g_ed;
    edLayoutSegs(s);
    const double pxPerSec = s.w / edDur();

    cairo_save(cr);
    rrect(cr, s.x, s.y, s.w, s.h, 10);
    cairo_clip(cr);
    src(cr, color("surface_container_lowest"));
    cairo_paint(cr);
    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        const vid::Segment& seg = e.segs[static_cast<size_t>(i)];
        const Rect& sr = e.segRects[static_cast<size_t>(i)];
        if (sr.w <= 0.5) continue;
        cairo_save(cr);
        cairo_rectangle(cr, sr.x, sr.y, sr.w, sr.h);
        cairo_clip(cr);
        drawFilmstripSlice(cr, sr, sr.x - seg.start * pxPerSec, s.w);
        if (i != e.selSeg) { src(cr, color("secondary"), 0.18); cairo_paint(cr); }
        cairo_restore(cr);
    }
    cairo_restore(cr);

    for (int i = 0; i < static_cast<int>(e.segs.size()); i++) {
        const Rect& sr = e.segRects[static_cast<size_t>(i)];
        if (sr.w <= 1.0) continue;
        const bool isSel = i == e.selSeg;
        const bool isDrop = e.drag == EditorState::DragSeg && e.dragSegOver == i && e.dragSegFrom != i;
        if (isDrop) {
            src(cr, color("primary"), 0.14);
            rrect(cr, sr.x, sr.y, sr.w, sr.h, 4);
            cairo_fill(cr);
        }
        const double lw = isSel || isDrop ? 1.5 : 1.0;
        src(cr, isSel || isDrop ? color("primary") : color("on_surface_variant"), isSel || isDrop ? 0.9 : 0.35);
        cairo_set_line_width(cr, lw);
        rrect(cr, sr.x + lw / 2, sr.y + lw / 2, std::max(1.0, sr.w - lw), std::max(1.0, sr.h - lw), 4);
        cairo_stroke(cr);
        if (sr.w > 26) {
            const std::string num = std::to_string(i + 1);
            const double tw = vid::textWidth(num, 10, true);
            rrect(cr, sr.x + 5, sr.y + 5, tw + 8, 14, 4);
            src(cr, Color{0, 0, 0}, 0.45);
            cairo_fill(cr);
            vid::label(cr, num, sr.x + 9, sr.y + 12, 10, true, Color{1, 1, 1});
        }
    }

    const double hx = e.drag == EditorState::DragHead ? std::clamp(g.px, s.x, s.x + s.w) : edPlayheadX();
    src(cr, color("tertiary"), 0.85);
    cairo_set_line_width(cr, 1.5);
    cairo_move_to(cr, hx, s.y);
    cairo_line_to(cr, hx, s.y + s.h);
    cairo_stroke(cr);
    cairo_arc(cr, hx, s.y, 4, 0, 2 * M_PI);
    cairo_fill(cr);
}

void drawEdTimeline(cairo_t* cr, Rect r) {
    auto& e = g_ed;
    vid::card(cr, r, color("surface_container"), uimetric::kControl);
    const double pad = 10;
    e.strip = {r.x + pad, r.y + pad, std::max(20.0, r.w - 2 * pad), std::max(44.0, r.h - 2 * pad)};
    drawEdStrip(cr, e.strip);
    hot({e.strip.x - 12, e.strip.y - 8, e.strip.w + 24, e.strip.h + 16}, EdTimeline);
    for (int i = 0; i < static_cast<int>(e.segRects.size()); i++) {
        const Rect& sr = e.segRects[static_cast<size_t>(i)];
        if (sr.w > 28) hot({sr.x + 5, sr.y + 5, 20, 18}, EdSegBase + i);
    }
}

void edTooltip(cairo_t* cr, const Rect& anchor, const std::string& s) {
    const double right = anchor.x + anchor.w;
    const double tw = std::min(right - kEdPad, vid::textWidth(s, 12, true) + 20);
    if (tw <= 24) return;
    const Rect t = {right - tw, anchor.y - 30, tw, 24};
    src(cr, color("inverse_surface"), 0.96);
    rrect(cr, t.x, t.y, t.w, t.h, uimetric::kControl);
    cairo_fill(cr);
    vid::label(cr, s, t.x + 10, t.y + t.h / 2, 12, true, color("inverse_on_surface"), t.w - 20);
}

void drawEdOps(cairo_t* cr, Rect r) {
    auto& e = g_ed;
    vid::card(cr, r, color("surface_container_low"), uimetric::kControl);
    const double pad = 12, rowH = 34, gap = EditorState::kGap, optH = 28;
    const double y = r.y + (r.h - (2 * rowH + gap)) / 2;
    const Rect row1 = {r.x + pad, y, r.w - 2 * pad, rowH};
    const Rect row2 = {row1.x, y + rowH + gap, row1.w, rowH};

    const bool canMoveL = e.selSeg > 0, canMoveR = e.selSeg + 1 < static_cast<int>(e.segs.size());
    const bool canRemove = e.segs.size() > 1, canReset = !vid::isFullSingle(e.segs, e.info.dur);

    double rx = row1.x + row1.w;
    auto btn = [&](int id, const char* ic, const char* cap, bool en, bool warn = false, bool on = false) {
        const double w = vid::pillWidth(ic, cap, rowH, cap[0] ? 11 : 8);
        const Rect b = {rx - w, row1.y, w, rowH};
        const bool isHov = en && hot(b, id);
        const Color bg = en ? (warn ? color("error_container") : on ? color("primary") : color("secondary_container")) : color("surface_container_highest");
        const Color fg = en ? (warn ? color("on_error_container") : on ? color("on_primary") : color("on_secondary_container")) : color("on_surface_variant");
        vid::pill(cr, b, ic, cap, {bg, en ? fg : mix(fg, bg, 0.45), isHov});
        rx = b.x - 6;
    };
    btn(EdRemove, "trash-bin-trash", "", canRemove, canRemove);
    btn(EdMoveR, "arrow-right", "", canMoveR);
    btn(EdMoveL, "arrow-left", "", canMoveL);
    btn(EdSplit, "scissors", "Split", !e.segs.empty());
    btn(EdCropToggle, "crop", "Crop", !e.segs.empty(), false, e.cropMode);
    if (canReset) btn(EdReset, "undo-left", "", true);

    static const struct { const char* icon; const char* name; } ops[vid::kOpCount] = {
        {"scissors", "Trim"}, {"transfer-horizontal", "Convert"}, {"music-note", "Extract audio"},
        {"gallery", "GIF"}, {"zip-file", "Compress"}, {"muted", "Mute"}};
    const double chipW = std::max(40.0, rx - row1.x - gap);
    double widths[vid::kOpCount], total = 0;
    for (int i = 0; i < vid::kOpCount; i++) { widths[i] = vid::pillWidth(ops[i].icon, ops[i].name, rowH, 12); total += widths[i]; }
    total += gap * (vid::kOpCount - 1);
    const bool compact = total > chipW;
    if (compact) for (int i = 0; i < vid::kOpCount; i++) widths[i] = i == e.op ? vid::pillWidth(ops[i].icon, ops[i].name, rowH, 12) : rowH;
    double x = row1.x;
    for (int i = 0; i < vid::kOpCount; i++) {
        const bool on = i == e.op;
        const Rect c = {x, row1.y, widths[i], rowH};
        const bool isHov = hot(c, EdOpBase + i);
        vid::pill(cr, c, ops[i].icon, compact && !on ? "" : ops[i].name,
                  {on ? color("primary") : color("surface_container_highest"), on ? color("on_primary") : color("on_surface_variant"), isHov});
        x += widths[i] + gap;
    }

    double x2 = row2.x;
    if (e.run != EditorState::Run::Running) {
        if (e.cropMode) {
            for (int i = 0; i < kCropPresets; i++) {
                const double w = vid::pillWidth(nullptr, kCropAspectName[i], optH, 12);
                const bool on = e.cropAspect == i;
                const Rect c = {x2, row2.y + (rowH - optH) / 2, w, optH};
                const bool isHov = hot(c, EdCropAspectBase + i);
                vid::pill(cr, c, nullptr, kCropAspectName[i],
                          {on ? color("secondary_container") : color("surface_container"), on ? color("on_secondary_container") : color("on_surface_variant"), isHov});
                x2 += w + 6;
            }
            if (e.crop.active()) {
                const double w = vid::pillWidth("undo-left", "Reset", optH, 12);
                const Rect c = {x2 + 4, row2.y + (rowH - optH) / 2, w, optH};
                vid::pill(cr, c, "undo-left", "Reset", {color("surface_container"), color("on_surface_variant"), hot(c, EdCropReset)});
                x2 += w + 10;
            }
        } else {
            const auto gs = edGroups(e.op);
            for (size_t gi = 0; gi < gs.size(); gi++) {
                for (size_t i = 0; i < gs[gi].labels.size(); i++) {
                    const double w = vid::pillWidth(nullptr, gs[gi].labels[i], optH, 12);
                    const bool on = e.sel[e.op][gi] == static_cast<int>(i);
                    const Rect c = {x2, row2.y + (rowH - optH) / 2, w, optH};
                    const bool isHov = hot(c, EdOptBase + static_cast<int>(gi) * 10 + static_cast<int>(i));
                    vid::pill(cr, c, nullptr, gs[gi].labels[i],
                              {on ? color("secondary_container") : color("surface_container"),
                               on ? color("on_secondary_container") : color("on_surface_variant"), isHov});
                    x2 += w + 6;
                }
                x2 += 8;
            }
            if (gs.empty()) vid::label(cr, "Removes the audio track", x2, row2.y + rowH / 2, 12, false, color("on_surface_variant"));
        }
    }

    if (e.run == EditorState::Run::Running) {
        const double cw = vid::pillWidth("close-circle", "Cancel", rowH, 14);
        const Rect cb = {row2.x + row2.w - cw, row2.y, cw, rowH};
        vid::pill(cr, cb, "close-circle", "Cancel", {color("error_container"), color("on_error_container"), hot(cb, EdCancel)});
        const Rect bar = {row2.x, row2.y, cb.x - row2.x - gap, rowH};
        vid::card(cr, bar, color("surface_container_highest"), uimetric::kControl);
        cairo_save(cr);
        rrect(cr, bar.x, bar.y, bar.w, bar.h, uimetric::kControl);
        cairo_clip(cr);
        src(cr, color("primary"));
        cairo_rectangle(cr, bar.x, bar.y, std::max(bar.h, bar.w * e.progress), bar.h);
        cairo_fill(cr);
        cairo_restore(cr);
        char pc[16];
        std::snprintf(pc, sizeof pc, "%d%%", static_cast<int>(e.progress * 100));
        vid::label(cr, pc, bar.x + bar.w / 2 - vid::textWidth(pc, 13, true) / 2, bar.y + bar.h / 2, 13, true,
                   bar.w * e.progress > bar.w / 2 + 20 ? color("on_primary") : color("on_surface"));
        return;
    }
    if (e.run == EditorState::Run::Done) {
        const Rect xb = {row2.x + row2.w - rowH, row2.y, rowH, rowH};
        vid::pill(cr, xb, "close-circle", "", {color("surface_container_highest"), color("on_surface_variant"), hot(xb, EdDismiss)});
        const double fw = vid::pillWidth("folder-open", "Open folder", rowH, 14);
        const Rect fb = {xb.x - gap - fw, row2.y, fw, rowH};
        vid::pill(cr, fb, "folder-open", "Open folder", {color("secondary_container"), color("on_secondary_container"), hot(fb, EdFolder)});
        double rightX = fb.x;
        if (e.op != vid::kAudio && e.op != vid::kGif) {
            const double pw = vid::pillWidth("play", "Play", rowH, 14);
            const Rect pb = {fb.x - gap - pw, row2.y, pw, rowH};
            vid::pill(cr, pb, "play", "Play", {color("primary"), color("on_primary"), hot(pb, EdPlayOut)});
            rightX = pb.x;
        }
        icon(cr, "check-circle", row2.x + 2, row2.y + (rowH - 20) / 2, 20, color("primary"));
        const std::string meta = vid::humanSize(e.outSize);
        vid::label(cr, meta, rightX - 12 - vid::textWidth(meta, 13, true), row2.y + rowH / 2, 13, true, color("on_surface"));
        return;
    }
    const char* cap = e.run == EditorState::Run::Failed ? "Try again" : "Export";
    const double ew = vid::pillWidth("export", cap, rowH, 18);
    const Rect eb = {row2.x + row2.w - ew, row2.y, ew, rowH};
    const bool ehov = hot(eb, EdRun);
    vid::pill(cr, eb, "export", cap, {color("primary"), color("on_primary"), ehov});

    const bool bad = e.run == EditorState::Run::Failed || (!e.message.empty() && e.messageIsError);
    std::string line = e.run == EditorState::Run::Failed ? e.errLine : e.message;
    if (line.empty() && e.cropMode) line = "Drag the handles in the preview";
    else if (line.empty() && !e.segs.empty()) {
        line = e.segs.size() > 1 ? std::to_string(e.segs.size()) + " clips · " + vid::fmtShort(vid::totalDuration(e.segs))
             : !vid::isFullSingle(e.segs, e.info.dur) ? vid::fmtShort(e.segs[0].start) + " – " + vid::fmtShort(e.segs[0].end)
             : "";
        if (e.crop.active()) line += (line.empty() ? "Cropped" : " · cropped");
        if (vid::exportNeedsReencode(e.op, e.sel[e.op], e.segs, &e.crop)) line += " (re-encodes)";
    }
    const double lineX = x2 + 4, lineMax = eb.x - gap - lineX;
    if (!line.empty() && lineMax > 24) {
        icon(cr, bad ? "close-circle" : "info-circle", lineX, row2.y + (rowH - 16) / 2, 16, bad ? color("error") : color("on_surface_variant"));
        vid::label(cr, line, lineX + 22, row2.y + rowH / 2, 12, false, bad ? color("error") : color("on_surface_variant"), lineMax - 22);
    }
    if (ehov) edTooltip(cr, eb, vid::stemOf(e.probedPath) + "_edit." + vid::outExt(e.op, e.sel[e.op], vid::extOf(e.probedPath), &e.crop));
}

void drawEditorWindow(cairo_t* cr, int W, int H, cairo_surface_t* video) {
    // Top bar
    const Color ink = color("on_surface");
    double x = kEdPad, y = 8;
    shapePath(cr, "Cookie12Sided", x, y, 40);
    src(cr, color("primary_container"));
    cairo_fill(cr);
    icon(cr, "video-frame-cut", x + 9, y + 9, 22, color("on_primary_container"));
    x += 50;
    const double nw = textWidth("Edit", 18, true);
    text(cr, "Edit", x, y + (40 - textHeight("Edit", 18, true)) / 2, 18, true, ink);
    x += nw + 14;

    double rx = W - kEdPad - 40;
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
        drawEdOps(cr, {tl.x, tl.y + tl.h + EditorState::kGap, tl.w, H - kEdPad - (tl.y + tl.h + EditorState::kGap)});
    } else {
        vid::card(cr, tl, color("surface_container"), uimetric::kControl);
        const std::string msg = g_ed.stage == EditorState::Stage::Probing ? "Reading video…" : "Open a video to edit";
        vid::label(cr, msg, tl.x + (tl.w - vid::textWidth(msg, 15, false)) / 2, tl.y + tl.h / 2, 15, false, color("on_surface_variant"));
    }
}
