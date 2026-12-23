// Compositor blur behind the shell's translucent surfaces (ext-background-effect-v1). The blur covers what a surface paints as its
// background and nothing else: the surface paints that shape into a coverage mask, with the same code that paints it on screen, and
// the opaque runs of the mask become the rectangles of the wl_region. So the rounded corners, the island pills, the hug curves and the
// notch flares are blurred exactly, while the transparent margins, the shadows and the surface's empty room are not (the layer rule
// blurred the whole surface rectangle).
// Included by main.cpp after 02_layout_data.inc (wmKind) and before 04_theme_config.inc (setSource honours the shape-only flag below).

inline bool gShapeOnlyPaint = false;

// Gives a shell surface its fractional scale (src/hidpi.h): call right after wl_compositor_create_surface, and hidpi::detach before
// wl_surface_destroy. `redraw` runs when the compositor asks for a different scale (the surface moved to another screen).
void attachScale(App& app, hidpi::SurfaceScale& s, wl_surface* surface, std::function<void()> redraw = {}) {
    hidpi::attach(s, surface, app.viewporter, app.fscaleMgr, std::move(redraw));
}

// The scale of the screens (the last one the compositor told, src/hidpi.h): pictures are decoded at their box size times this, and
// painted scaled down to the box (the painters scale by the picture's pixel width), so they stay sharp on a fractionally scaled screen.
double pictureScale() { return std::max(1.0, hidpi::g_seed / static_cast<double>(hidpi::kBase)); }
int picturePx(int size) { return hidpi::bufferExtent(size, pictureScale()); }

struct ShapeOnlyScope {
    ShapeOnlyScope() { gShapeOnlyPaint = true; }
    ~ShapeOnlyScope() { gShapeOnlyPaint = false; }
    ShapeOnlyScope(const ShapeOnlyScope&) = delete;
    ShapeOnlyScope& operator=(const ShapeOnlyScope&) = delete;
};

constexpr unsigned char kBlurCoverage = 128;
constexpr size_t kBlurMaxRects = 256;

bool blurAvailable(const App& app) {
    return app.bgEffectManager != nullptr && app.blurCapable;
}

void blurRowRuns(const unsigned char* row, int width, std::vector<std::pair<int, int>>& runs) {
    runs.clear();
    int x = 0;
    while (x < width) {
        while (x < width && row[x] < kBlurCoverage) x++;
        const int start = x;
        while (x < width && row[x] >= kBlurCoverage) x++;
        if (x > start) runs.emplace_back(start, x);
    }
}

std::vector<BlurRect> blurRectsOf(cairo_surface_t* mask, int width, int height) {
    if (width <= 0 || height <= 0) return {};
    cairo_surface_flush(mask);
    const unsigned char* px = cairo_image_surface_get_data(mask);
    const int stride = cairo_image_surface_get_stride(mask);
    struct OpenRun { int x0, x1, y0; };
    std::vector<OpenRun> open, next;
    std::vector<std::pair<int, int>> runs, prevRuns;
    std::vector<BlurRect> done;
    const unsigned char* prevRow = nullptr;
    for (int y = 0; y <= height; y++) {
        if (y < height) {
            const unsigned char* row = px + y * stride;
            if (prevRow && std::memcmp(row, prevRow, static_cast<size_t>(width)) == 0) {
                prevRow = row;
                continue;
            }
            blurRowRuns(row, width, runs);
            if (prevRow && runs == prevRuns) {
                prevRow = row;
                continue;
            }
            prevRow = row;
            prevRuns = runs;
        } else {
            runs.clear();
        }
        next.clear();
        size_t oi = 0, ri = 0;
        while (ri < runs.size() && oi < open.size()) {
            const auto [rx0, rx1] = runs[ri];
            const OpenRun& o = open[oi];
            if (o.x0 == rx0 && o.x1 == rx1) {
                next.push_back(o);
                oi++;
                ri++;
            } else if (o.x0 < rx0 || (o.x0 == rx0 && o.x1 < rx1)) {
                done.push_back({o.x0, o.y0, o.x1 - o.x0, y - o.y0});
                oi++;
            } else {
                next.push_back({rx0, rx1, y});
                ri++;
            }
        }
        while (oi < open.size()) {
            const OpenRun& o = open[oi++];
            done.push_back({o.x0, o.y0, o.x1 - o.x0, y - o.y0});
        }
        while (ri < runs.size()) {
            const auto [rx0, rx1] = runs[ri++];
            next.push_back({rx0, rx1, y});
        }
        open.swap(next);
    }
    if (done.size() <= kBlurMaxRects) return done;
    int left = width, top = height, right = 0, bottom = 0;
    for (const BlurRect& r : done) {
        left = std::min(left, r.x);
        top = std::min(top, r.y);
        right = std::max(right, r.x + r.w);
        bottom = std::max(bottom, r.y + r.h);
    }
    return {BlurRect{left, top, right - left, bottom - top}};
}

void sendBlurRegion(App& app, wl_surface* surface, BlurSurface& blur, const std::vector<BlurRect>& rects) {
    if (rects.empty()) {
        if (blur.object) ext_background_effect_surface_v1_set_blur_region(blur.object, nullptr);
    } else {
        if (!blur.object) blur.object = ext_background_effect_manager_v1_get_background_effect(app.bgEffectManager, surface);
        if (!blur.object) return;
        wl_region* region = wl_compositor_create_region(app.compositor);
        for (const BlurRect& r : rects) wl_region_add(region, r.x, r.y, r.w, r.h);
        ext_background_effect_surface_v1_set_blur_region(blur.object, region);
        wl_region_destroy(region);
    }
    blur.sent = rects;
}

void updateBlurRegion(App& app, wl_surface* surface, BlurSurface& blur, int w, int h, const std::function<void(cairo_t*)>& paintShape) {
    if (!blurAvailable(app) || surface == nullptr || w <= 0 || h <= 0) return;
    cairo_surface_t* mask = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
    cairo_t* cr = mkcr(mask);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_set_source_rgba(cr, 0, 0, 0, 1);
    {
        ShapeOnlyScope shapeOnly;
        paintShape(cr);
    }
    cairo_destroy(cr);
    const std::vector<BlurRect> rects = blurRectsOf(mask, w, h);
    cairo_surface_destroy(mask);
    if (rects == blur.sent) return;
    sendBlurRegion(app, surface, blur, rects);
}

void updateBlurRegionCached(App& app, wl_surface* surface, BlurSurface& blur, const std::string& sig, int w, int h, const std::function<void(cairo_t*)>& paintShape) {
    if (!blurAvailable(app) || surface == nullptr || w <= 0 || h <= 0) return;
    if (!sig.empty() && sig == blur.lastSig) return;
    updateBlurRegion(app, surface, blur, w, h, paintShape);
    blur.lastSig = sig;
}

// The blur region of a popup that grows with the pop: the shape is only transformed each frame, so
// measure it once and scale its rectangles about the origin instead of re-rasterising and scanning
// the whole mask every frame. `sig` names the shape: when it changes the measurement is redone.
void updateBlurRegionPop(App& app, wl_surface* surface, BlurSurface& blur, const std::string& sig, double rev, double ox, double oy, int w, int h, const std::function<void(cairo_t*)>& paintShape) {
    if (!blurAvailable(app) || surface == nullptr || w <= 0 || h <= 0) return;
    if (rev <= 0.001) {
        if (!blur.sent.empty()) sendBlurRegion(app, surface, blur, {});
        return;
    }
    if (!blur.baseValid || sig != blur.lastSig) {
        blur.lastSig = sig;
        blur.baseValid = true;
        cairo_surface_t* mask = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
        cairo_t* cr = mkcr(mask);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgba(cr, 0, 0, 0, 0);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        cairo_set_source_rgba(cr, 0, 0, 0, 1);
        {
            ShapeOnlyScope shapeOnly;
            paintShape(cr);
        }
        cairo_destroy(cr);
        blur.base = blurRectsOf(mask, w, h);
        cairo_surface_destroy(mask);
        blur.sent.clear();
    }
    std::vector<BlurRect> rects;
    rects.reserve(blur.base.size());
    for (const BlurRect& r : blur.base) {
        const int x0 = static_cast<int>(std::floor(rev * r.x + ox * (1 - rev)));
        const int y0 = static_cast<int>(std::floor(rev * r.y + oy * (1 - rev)));
        const int x1 = static_cast<int>(std::ceil(rev * (r.x + r.w) + ox * (1 - rev)));
        const int y1 = static_cast<int>(std::ceil(rev * (r.y + r.h) + oy * (1 - rev)));
        if (x1 > x0 && y1 > y0) rects.push_back({x0, y0, x1 - x0, y1 - y0});
    }
    if (rects != blur.sent) sendBlurRegion(app, surface, blur, rects);
}

// Fast path for full-rectangle blur masks (e.g. full-screen scrims): avoids allocating and scanning an A8 mask.
void updateBlurRegionRect(App& app, wl_surface* surface, BlurSurface& blur, const std::string& sig, bool active, int x, int y, int w, int h) {
    if (!blurAvailable(app) || surface == nullptr || w <= 0 || h <= 0) return;
    if (!sig.empty() && sig == blur.lastSig) return;
    const std::vector<BlurRect> rects = active ? std::vector<BlurRect>{{x, y, w, h}} : std::vector<BlurRect>{};
    if (rects != blur.sent) sendBlurRegion(app, surface, blur, rects);
    blur.lastSig = sig;
}

// Destroys the blur object of a surface. Call it before the surface's wl_surface is destroyed (the protocol forbids the other order).
void releaseBlurSurface(BlurSurface& blur) {
    if (blur.object) ext_background_effect_surface_v1_destroy(blur.object);
    blur.object = nullptr;
    blur.sent.clear();
    blur.base.clear();
    blur.baseValid = false;
    blur.lastSig.clear();
}
