

int g_wpWakeFd = -1;
int g_wpWakeWrite = -1;
void paintWallpaperCover(cairo_t* cr, const std::string& path, int w, int h);

// w x h logical; the picture has w x h times `scale` pixels and that device scale, so it paints at w x h (src/hidpi.h).
cairo_surface_t* renderWallpaperSurface(const std::string& path, int w, int h, double scale, double r, double g, double b, const PatternParams& pat) {
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, hidpi::bufferExtent(w, scale), hidpi::bufferExtent(h, scale));
    cairo_surface_set_device_scale(surf, scale, scale);
    cairo_t* cr = mkcr(surf);
    if (pat.on) {
        patternPaint(cr, w, h, pat);
    } else {
        cairo_set_source_rgb(cr, r, g, b);
        cairo_paint(cr);
        paintWallpaperCover(cr, path, w, h);
    }
    cairo_destroy(cr);
    return surf;
}

double easeInOutCubic(double t) { return rei::anim::easeInOutCubic(t); }

void paintWallpaperFrame(Bar& bar, App& app, cairo_surface_t* from, cairo_surface_t* to, const std::string& kind, double e) {
    const int w = bar.wpW, h = bar.wpH;
    hidpi::FrameSlot* slot = hidpi::acquire(bar.wpFrames, app.shm, w, h, bar.wpScale.factor(), "rei-wallpaper-frame");
    hidpi::Frame temporary;  // every frame is painted, even when both slots are still with the compositor
    cairo_t* cr = slot ? mkcr(slot->frame.surface) : hidpi::begin(temporary, w, h, bar.wpScale.factor(), "rei-wallpaper-frame") ? mkcr(temporary.surface) : nullptr;
    if (!cr) return;
    const double W = w, H = h, feather = 180;
    if (e >= 1.0) {
        cairo_set_source_surface(cr, to, 0, 0);
        cairo_paint(cr);
    } else {
        cairo_set_source_surface(cr, from, kind == "slide" ? -e * W : 0, 0);
        cairo_paint(cr);
        if (kind == "slide") {
            cairo_set_source_surface(cr, to, W - e * W, 0);
            cairo_paint(cr);
        } else if (kind == "blinds") {
            constexpr int kSlats = 12;
            const double sw = W / kSlats;
            for (int i = 0; i < kSlats; i++) cairo_rectangle(cr, i * sw, 0, sw * e, H);
            cairo_clip(cr);
            cairo_set_source_surface(cr, to, 0, 0);
            cairo_paint(cr);
        } else if (kind == "diamond") {
            const double cx = W / 2, cy = H / 2, k = 2 * e;
            cairo_move_to(cr, cx - k * cx, cy);
            cairo_line_to(cr, cx, cy - k * cy);
            cairo_line_to(cr, cx + k * cx, cy);
            cairo_line_to(cr, cx, cy + k * cy);
            cairo_close_path(cr);
            cairo_clip(cr);
            cairo_set_source_surface(cr, to, 0, 0);
            cairo_paint(cr);
        } else if (kind == "split") {
            cairo_rectangle(cr, W / 2 - e * W / 2, 0, e * W, H);
            cairo_clip(cr);
            cairo_set_source_surface(cr, to, 0, 0);
            cairo_paint(cr);
        } else if (kind == "wipe") {
            const double x = e * (W + feather) - feather;
            if (x > 0) {
                cairo_save(cr);
                cairo_rectangle(cr, 0, 0, std::min(x, W), H);
                cairo_clip(cr);
                cairo_set_source_surface(cr, to, 0, 0);
                cairo_paint(cr);
                cairo_restore(cr);
            }
            const double x0 = std::max(x, 0.0), x1 = std::min(x + feather, W);
            if (x1 > x0) {
                cairo_save(cr);
                cairo_rectangle(cr, x0, 0, x1 - x0, H);
                cairo_clip(cr);
                cairo_pattern_t* grad = cairo_pattern_create_linear(x, 0, x + feather, 0);
                cairo_pattern_add_color_stop_rgba(grad, 0, 0, 0, 0, 1);
                cairo_pattern_add_color_stop_rgba(grad, 1, 0, 0, 0, 0);
                cairo_pattern_set_extend(grad, CAIRO_EXTEND_PAD);
                cairo_set_source_surface(cr, to, 0, 0);
                cairo_mask(cr, grad);
                cairo_pattern_destroy(grad);
                cairo_restore(cr);
            }
        } else if (kind == "circle") {
            const double cx = W / 2, cy = H / 2, maxR = std::hypot(cx, cy) + feather;
            const double R = e * maxR, r0 = std::max(0.0, R - feather);
            if (r0 > 0) {
                cairo_save(cr);
                cairo_arc(cr, cx, cy, r0, 0, 2 * M_PI);
                cairo_clip(cr);
                cairo_set_source_surface(cr, to, 0, 0);
                cairo_paint(cr);
                cairo_restore(cr);
            }
            cairo_save(cr);
            cairo_new_path(cr);
            cairo_arc(cr, cx, cy, R, 0, 2 * M_PI);
            cairo_new_sub_path(cr);
            cairo_arc(cr, cx, cy, r0, 0, 2 * M_PI);
            cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
            cairo_clip(cr);
            cairo_pattern_t* grad = cairo_pattern_create_radial(cx, cy, r0, cx, cy, R);
            cairo_pattern_add_color_stop_rgba(grad, 0, 0, 0, 0, 1);
            cairo_pattern_add_color_stop_rgba(grad, 1, 0, 0, 0, 0);
            cairo_pattern_set_extend(grad, CAIRO_EXTEND_PAD);
            cairo_set_source_surface(cr, to, 0, 0);
            cairo_mask(cr, grad);
            cairo_pattern_destroy(grad);
            cairo_restore(cr);
        } else if (kind == "ripple" || kind == "dissolve" || kind == "glitch") {
            cairo_surface_flush(from);
            cairo_surface_flush(to);
            cairo_surface_t* dstSurf = slot ? slot->frame.surface : temporary.surface;
            cairo_surface_flush(dstSurf);
            const int pw = cairo_image_surface_get_width(dstSurf), ph = cairo_image_surface_get_height(dstSurf);
            const int fw = cairo_image_surface_get_width(from), fh = cairo_image_surface_get_height(from);
            const int tw = cairo_image_surface_get_width(to), th = cairo_image_surface_get_height(to);
            if (pw == fw && ph == fh && pw == tw && ph == th) {
                const int dstride = cairo_image_surface_get_stride(dstSurf) / 4;
                const int fstride = cairo_image_surface_get_stride(from) / 4;
                const int tstride = cairo_image_surface_get_stride(to) / 4;
                auto* dst = reinterpret_cast<uint32_t*>(cairo_image_surface_get_data(dstSurf));
                const auto* srcA = reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(from));
                const auto* srcB = reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(to));
                const Color acc = app.color("primary");
                const uint32_t ar = static_cast<uint32_t>(std::clamp(acc.r, 0.0, 1.0) * 255.0 + 0.5);
                const uint32_t ag = static_cast<uint32_t>(std::clamp(acc.g, 0.0, 1.0) * 255.0 + 0.5);
                const uint32_t ab = static_cast<uint32_t>(std::clamp(acc.b, 0.0, 1.0) * 255.0 + 0.5);
                auto lerpPx = [](uint32_t a, uint32_t b, uint32_t m) -> uint32_t {
                    const uint32_t inv = 256u - m;
                    const uint32_t r = ((((a >> 16) & 255u) * inv + ((b >> 16) & 255u) * m) >> 8);
                    const uint32_t g = ((((a >> 8) & 255u) * inv + ((b >> 8) & 255u) * m) >> 8);
                    const uint32_t bl = (((a & 255u) * inv + (b & 255u) * m) >> 8);
                    return 0xFF000000u | (r << 16) | (g << 8) | bl;
                };
                auto hash2 = [](int x, int y) -> float {
                    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
                    h = (h ^ (h >> 13)) * 1274126177u;
                    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
                };
                const uint32_t accPx = 0xFF000000u | (ar << 16) | (ag << 8) | ab;
                if (kind == "glitch") {
                    const int bands = 36;
                    const float strength = std::sin(static_cast<float>(e) * 3.14159265f);
                    const int frameId = static_cast<int>(e * 14.0);
                    const int split = std::max(0, static_cast<int>(0.012f * strength * pw));
                    for (int y = 0; y < ph; y++) {
                        const int row = (y * bands) / std::max(1, ph);
                        const int shift = static_cast<int>((hash2(row, frameId) - 0.5f) * 2.0f * 0.08f * strength * pw);
                        const bool useNew = hash2(row, 7) <= static_cast<float>(e);
                        const uint32_t* srow = (useNew ? srcB : srcA) + y * (useNew ? tstride : fstride);
                        uint32_t* drow = dst + y * dstride;
                        for (int x = 0; x < pw; x++) {
                            const int ax = std::clamp(x + shift, 0, pw - 1);
                            const int rx = std::clamp(ax + split, 0, pw - 1);
                            const int bx = std::clamp(ax - split, 0, pw - 1);
                            drow[x] = 0xFF000000u | (srow[rx] & 0x00FF0000u) | (srow[ax] & 0x0000FF00u) | (srow[bx] & 0x000000FFu);
                        }
                    }
                } else if (kind == "dissolve") {
                    // Cell-interpolated noise avoids per-pixel sin/floor cost at 1080p.
                    constexpr int kCell = 16;
                    const int gw = (pw + kCell - 1) / kCell + 1;
                    const int gh = (ph + kCell - 1) / kCell + 1;
                    std::vector<float> grid(static_cast<size_t>(gw) * gh);
                    for (int gy = 0; gy < gh; gy++)
                        for (int gx = 0; gx < gw; gx++)
                            grid[gy * gw + gx] = hash2(gx, gy) * 0.7f + hash2(gx * 3 + 17, gy * 3 + 31) * 0.3f;
                    const float edge = 0.07f;
                    const float cut = static_cast<float>(e) * (1.0f + 2.0f * edge) - edge;
                    const uint32_t mBase = static_cast<uint32_t>(std::clamp(e, 0.0, 1.0) * 256.0);
                    (void)mBase;
                    for (int y = 0; y < ph; y++) {
                        const int gy = y / kCell;
                        const float fy = static_cast<float>(y - gy * kCell) / kCell;
                        const uint32_t* ra = srcA + y * fstride;
                        const uint32_t* rb = srcB + y * tstride;
                        uint32_t* rd = dst + y * dstride;
                        for (int x = 0; x < pw; x++) {
                            const int gx = x / kCell;
                            const float fx = static_cast<float>(x - gx * kCell) / kCell;
                            const float n00 = grid[gy * gw + gx], n10 = grid[gy * gw + gx + 1];
                            const float n01 = grid[(gy + 1) * gw + gx], n11 = grid[(gy + 1) * gw + gx + 1];
                            const float n = (n00 + (n10 - n00) * fx) * (1.0f - fy) + (n01 + (n11 - n01) * fx) * fy;
                            if (n < cut - edge) rd[x] = rb[x];
                            else if (n > cut + edge) rd[x] = ra[x];
                            else {
                                const float t = (n - (cut - edge)) / (2.0f * edge);
                                const uint32_t base = lerpPx(rb[x], ra[x], static_cast<uint32_t>(std::clamp(t, 0.0f, 1.0f) * 256.0f));
                                const float burn = 1.0f - std::fabs(t * 2.0f - 1.0f);
                                rd[x] = lerpPx(base, accPx, static_cast<uint32_t>(burn * burn * 220.0f));
                            }
                        }
                    }
                } else {
                    const float aspect = static_cast<float>(pw) / std::max(1, ph);
                    const float ox = 0.5f * aspect, oy = 0.5f;
                    const float invW = 1.0f / std::max(1, pw), invH = 1.0f / std::max(1, ph);
                    const float ef = static_cast<float>(e);
                    const float amp = 0.022f * (1.0f - ef) * std::clamp(ef * 5.0f, 0.0f, 1.0f);
                    const float waveR = ef * 1.3f;
                    const float phase = ef * 18.0f;
                    const uint32_t mixM = static_cast<uint32_t>(std::clamp(ef, 0.0f, 1.0f) * 256.0f);
                    for (int y = 0; y < ph; y++) {
                        const float dy = y * invH - oy;
                        const uint32_t* ra = srcA;
                        const uint32_t* rb = srcB;
                        uint32_t* rd = dst + y * dstride;
                        for (int x = 0; x < pw; x++) {
                            const float dx = x * invW * aspect - ox;
                            const float d = std::sqrt(dx * dx + dy * dy);
                            const float s = std::sin(d * 44.0f - phase) * amp;
                            const float invD = 1.0f / (d + 0.0001f);
                            const int sx = std::clamp(x + static_cast<int>(dx * invD * s * ph), 0, pw - 1);
                            const int sy = std::clamp(y + static_cast<int>(dy * invD * s * ph), 0, ph - 1);
                            const uint32_t c = lerpPx(ra[sy * fstride + sx], rb[sy * tstride + sx], mixM);
                            const float distRing = std::fabs(d - waveR);
                            if (distRing < 0.10f) {
                                const float ring = std::exp(-distRing * 26.0f) * (1.0f - ef) * 1.2f;
                                rd[x] = lerpPx(c, accPx, static_cast<uint32_t>(std::clamp(ring, 0.0f, 1.0f) * 256.0f));
                            } else rd[x] = c;
                        }
                    }
                }
                cairo_surface_mark_dirty(dstSurf);
            } else {
                cairo_set_source_surface(cr, to, 0, 0);
                cairo_paint_with_alpha(cr, e);
            }
        } else {
            cairo_set_source_surface(cr, to, 0, 0);
            cairo_paint_with_alpha(cr, e);
        }
    }
    cairo_destroy(cr);
    if (slot) {
        cairo_surface_flush(slot->frame.surface);
        slot->busy = true;
        hidpi::present(bar.wpSurface, slot->output, slot->frame, bar.wpScale);
    } else if (wl_buffer* buffer = hidpi::buffer(temporary, app.shm)) {
        wl_buffer_add_listener(buffer, &kBufferListener, &bar);
        hidpi::present(bar.wpSurface, buffer, temporary, bar.wpScale);
    }
}

void onWpFrameDone(void* data, wl_callback* cb, uint32_t) {
    auto* bar = static_cast<Bar*>(data);
    wl_callback_destroy(cb);
    if (bar->wpFrameCb == cb) bar->wpFrameCb = nullptr;
    bar->wpFramePending = false;
}
const wl_callback_listener kWpFrameListener = {onWpFrameDone};

void requestWallpaperFrame(Bar& bar, std::chrono::steady_clock::time_point now) {
    if (bar.wpFrameCb) { wl_callback_destroy(bar.wpFrameCb); bar.wpFrameCb = nullptr; }
    if (!bar.wpSurface) { bar.wpFramePending = false; return; }
    bar.wpFrameCb = wl_surface_frame(bar.wpSurface);
    if (bar.wpFrameCb) {
        wl_callback_add_listener(bar.wpFrameCb, &kWpFrameListener, &bar);
        bar.wpFramePending = true;
        bar.wpFrameAt = now;
    } else {
        bar.wpFramePending = false;
    }
}

void cancelWallpaperAnim(Bar& bar) {
    if (bar.animFrom || bar.animTo) bar.wpFramesRelease = true;
    if (bar.wpFrameCb) { wl_callback_destroy(bar.wpFrameCb); bar.wpFrameCb = nullptr; }
    bar.wpFramePending = false;
    bar.wpJob.reset();
#ifdef REI_HAVE_WALLPAPER_EGL
    bar.wpTransition.reset();
#endif
    if (bar.animFrom) { cairo_surface_destroy(bar.animFrom); bar.animFrom = nullptr; }
    if (bar.animTo) { cairo_surface_destroy(bar.animTo); bar.animTo = nullptr; }
}

void collectWallpaperJobs(App& app) {
    std::map<std::tuple<std::string, std::string, int, int, double>, std::pair<cairo_surface_t*, cairo_surface_t*>> sharedSurfaces;
    for (auto& b : app.bars) {
        Bar& bar = *b;
        if (!bar.wpJob || bar.wpJob->pending.load() != 0) continue;
        std::shared_ptr<WpJob> job = std::move(bar.wpJob);
        bar.wpJob.reset();
        if (job->serial != app.wpSerial || !job->from || !job->to) {
            if (job->serial == app.wpSerial) drawWallpaper(bar, app);
            continue;
        }
        {   // monitors showing the same transition at the same size share the decoded pictures instead of keeping a copy each
            const auto key = std::make_tuple(job->fromPath, job->toPath, job->w, job->h, job->scale);
            if (const auto seen = sharedSurfaces.find(key); seen != sharedSurfaces.end()) {
                cairo_surface_destroy(job->from);
                cairo_surface_destroy(job->to);
                job->from = cairo_surface_reference(seen->second.first);
                job->to = cairo_surface_reference(seen->second.second);
            } else {
                sharedSurfaces[key] = {job->from, job->to};  // borrowed: the earlier bar owns a reference throughout this pass
            }
        }
        cancelWallpaperAnim(bar);
        bar.animFrom = job->from;
        bar.animTo = job->to;
        job->from = job->to = nullptr;
        bar.animKind = job->kind;
        bar.animMs = job->ms;
#ifdef REI_HAVE_WALLPAPER_EGL
        // (ripple, dissolve and glitch only exist on the GPU, so they use it even with the rendering optimizations off)
        if ((app.cfg.renderOptimizations || wallpaper::EglRenderer::gpuOnly(bar.animKind)) && std::cmp_equal(bar.wpW, job->w) &&
            std::cmp_equal(bar.wpH, job->h) && bar.wpScale.factor() == job->scale) {
            if (!app.wallpaperEgl) app.wallpaperEgl = std::make_unique<wallpaper::EglRenderer>(app.display);
            const Color accent = app.color("primary");
            const float accentRgb[3] = {static_cast<float>(accent.r), static_cast<float>(accent.g), static_cast<float>(accent.b)};
            bar.wpTransition = app.wallpaperEgl->begin(bar.wpSurface, bar.animFrom, bar.animTo, bar.animKind, job->w, job->h, accentRgb);
            if (bar.wpTransition && bar.wpScale.viewport) wp_viewport_set_destination(bar.wpScale.viewport, job->w, job->h);
        }
#endif
        bar.animStart = bar.animNext = std::chrono::steady_clock::now();
    }
}

bool stepWallpaperAnim(App& app, Bar& bar, std::chrono::steady_clock::time_point now) {
    if (bar.wpFramesRelease) {  // the transition is over: give the buffers back when the compositor is done with them
        bool busy = false;
        for (auto& s : bar.wpFrames) busy = busy || s.busy;
        if (!busy) {
            for (auto& s : bar.wpFrames) s.clear();
            bar.wpFramesRelease = false;
        }
    }
    if (!bar.animTo || !bar.animFrom) return false;
    const double t = std::chrono::duration<double, std::milli>(now - bar.animStart).count() / bar.animMs;
    if (t >= 1.0) {
#ifdef REI_HAVE_WALLPAPER_EGL
        bar.wpTransition.reset();
#endif
        paintWallpaperFrame(bar, app, bar.animFrom, bar.animTo, bar.animKind, 1.0);
        cancelWallpaperAnim(bar);
        malloc_trim(0);
        return false;
    }
    // Pace with the compositor's frame callback so both EGL and SHM transitions align with vblank;
    // fall back to a display-cadence timer if a callback is delayed past 100 ms.
    if (bar.wpFramePending && now - bar.wpFrameAt < std::chrono::milliseconds(100)) return true;
    bar.wpFramePending = false;
    const auto step = std::chrono::microseconds(app.refreshHz > 30 ? 1000000 / app.refreshHz : 16667);
    bar.animNext = std::max(now + step, bar.animNext + step);
    const double progress = easeInOutCubic(std::max(0.0, t));
#ifdef REI_HAVE_WALLPAPER_EGL
    if (bar.wpTransition) {
        requestWallpaperFrame(bar, now);
        if (bar.wpTransition->paint(static_cast<float>(progress))) return true;
        if (bar.wpFrameCb) { wl_callback_destroy(bar.wpFrameCb); bar.wpFrameCb = nullptr; }
        bar.wpFramePending = false;
        bar.wpTransition.reset();
    }
#endif
    requestWallpaperFrame(bar, now);
    paintWallpaperFrame(bar, app, bar.animFrom, bar.animTo, bar.animKind, progress);
    return true;
}

std::string wallpaperTransitionKind(const App& app) {
    if (app.cfg.wallpaperTransition != "random") return app.cfg.wallpaperTransition;
    const size_t n = sizeof(kWallpaperTransitions) / sizeof(kWallpaperTransitions[0]);
    return kWallpaperTransitions[1 + std::rand() % (n - 1)];
}

// At most two wallpaper decodes at once, however many monitors transition together: each holds full-screen pixbuf+cairo copies.
struct WpDecodeGate {
    std::mutex mutex;
    std::condition_variable cv;
    int active = 0;
    void acquire() {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&] { return active < 2; });
        active++;
    }
    void release() {
        { std::lock_guard<std::mutex> lock(mutex); active--; }
        cv.notify_all();
    }
} g_wpDecodeGate;

void transitionWallpaperOnBar(App& app, Bar& bar, const std::string& fromPath, const std::string& toPath, const std::string& kind) {
    if (!bar.wpSurface || bar.wpW == 0 || bar.wpH == 0) return;
    cancelWallpaperAnim(bar);
    if (patternParams(app).on || kind == "none" || fromPath.empty() || fromPath == toPath || g_wpWakeWrite < 0) {
        drawWallpaper(bar, app);
        return;
    }
    const Color bg = app.color("surface");
    auto job = std::make_shared<WpJob>();
    job->fromPath = fromPath;
    job->toPath = toPath;
    job->w = bar.wpW;
    job->h = bar.wpH;
    job->scale = bar.wpScale.factor();
    job->pattern = patternParams(app);
    job->bgR = bg.r; job->bgG = bg.g; job->bgB = bg.b;
    job->serial = app.wpSerial;
    job->kind = kind;
    job->ms = app.cfg.wallpaperTransitionMs;
    bar.wpJob = job;
    for (int which = 0; which < 2; which++)
        std::thread([job, which] {
            const bool isOld = which == 0;
            g_wpDecodeGate.acquire();
            cairo_surface_t* surf = renderWallpaperSurface(isOld ? job->fromPath : job->toPath, job->w, job->h, job->scale, job->bgR, job->bgG, job->bgB, job->pattern);
            g_wpDecodeGate.release();
            (isOld ? job->from : job->to) = surf;
            job->pending--;
            (void)!write(g_wpWakeWrite, "x", 1);
        }).detach();
}

void transitionWallpaper(App& app, const std::string& oldPath, const std::string& kind) {
    ++app.wpSerial;
    for (auto& bar : app.bars) {
        const auto& from = app.cfg.perMonitorWallpapers
            ? monitor_wallpapers::resolve(app.monitorWallpapers, bar->connector, oldPath) : oldPath;
        if (from != wallpaperForOutput(app, bar->connector))
            transitionWallpaperOnBar(app, *bar, from, wallpaperForOutput(app, bar->connector), kind);
    }
}

bool wallpaperTargetAvailable(const App& app, const std::string& connector) {
    return app.cfg.perMonitorWallpapers && !connector.empty() &&
        (app.outputs.size() > 1 || app.monitorWallpapers.contains(connector));
}

bool setMonitorWallpaper(App& app, const std::string& connector, const std::string& path) {
    if (!app.cfg.perMonitorWallpapers || connector.empty()) return false;
    const std::string previous = wallpaperForOutput(app, connector);
    auto next = app.monitorWallpapers;
    next[connector] = path;
    if (next == app.monitorWallpapers) return true;
    if (!monitor_wallpapers::save(stateDir() + "/wallpapers-by-monitor.txt", next)) return false;
    app.monitorWallpapers = std::move(next);
    const auto& current = wallpaperForOutput(app, connector);
    if (previous != current) {
        for (auto& bar : app.bars)
            if (bar->connector == connector)
                transitionWallpaperOnBar(app, *bar, previous, current, wallpaperTransitionKind(app));
    }
    syncWallpaperPalette(app);
    return true;
}

void changeWallpaper(App& app, const std::string& path) {
    const std::string old = app.wallpaper;
    app.wallpaper = path;
    transitionWallpaper(app, old, wallpaperTransitionKind(app));
}

void onConfigure(void* userData, zwlr_layer_surface_v1* layerSurface, uint32_t serial, uint32_t width, uint32_t height) {
    auto* bar = static_cast<Bar*>(userData);
    if (sideBar(*bar->app)) {
        bar->width = height;
        if (width > 0) bar->height = width - bar->extra;
    } else {
        bar->width = width;
        if (height > 0) bar->height = height - bar->extra;
    }
    zwlr_layer_surface_v1_ack_configure(layerSurface, serial);
    bar->configured = true;
    draw(*bar);
}

void destroyStrip(Strip& st);

// Gives a bar-related surface its fractional scale (src/hidpi.h). A new scale from the compositor redraws them all from the main loop.
void attachBarScale(App& app, hidpi::SurfaceScale& s, wl_surface* surface) {
    hidpi::attach(s, surface, app.viewporter, app.fscaleMgr, [&app] { app.scaleChanged = true; });
}

void destroyBar(Bar& bar) {
    bar.rendering.clear();
    if (bar.app->dmenu.open() && bar.app->dmenu.connector == bar.connector) closeDesktopMenu(*bar.app);
    for (auto& st : bar.strips) destroyStrip(st);
    for (auto& st : bar.rounds) destroyStrip(st);
    for (auto& st : bar.corners) destroyStrip(st);
    if (bar.app->hoverBar == &bar) bar.app->hoverBar = nullptr;
    cancelWallpaperAnim(bar);
    for (auto& s : bar.wpFrames) s.clear();  // the bar is going away: nothing will release them later
    bar.wpFramesRelease = false;
    if (bar.wpLayer) zwlr_layer_surface_v1_destroy(bar.wpLayer);
    hidpi::detach(bar.wpScale);
    if (bar.wpSurface) wl_surface_destroy(bar.wpSurface);
    if (bar.layerSurface) zwlr_layer_surface_v1_destroy(bar.layerSurface);
    releaseBlurSurface(bar.blur);
    hidpi::detach(bar.scale);
    if (bar.surface) wl_surface_destroy(bar.surface);
    if (bar.shLayer) zwlr_layer_surface_v1_destroy(bar.shLayer);
    for (auto& s : bar.shFrames) s.clear();
    hidpi::detach(bar.shScale);
    if (bar.shSurface) wl_surface_destroy(bar.shSurface);
    if (bar.output) wl_output_destroy(bar.output);
}

void onWpConfigure(void* userData, zwlr_layer_surface_v1* layerSurface, uint32_t serial, uint32_t width, uint32_t height) {
    auto* bar = static_cast<Bar*>(userData);
    zwlr_layer_surface_v1_ack_configure(layerSurface, serial);
    if (width == bar->wpW && height == bar->wpH) return;
    if (bar->app->dmenu.open() && bar->app->dmenu.connector == bar->connector) closeDesktopMenu(*bar->app);
    bar->wpW = width;
    bar->wpH = height;
    drawWallpaper(*bar, *bar->app);
}
void onWpClosed(void*, zwlr_layer_surface_v1*) {}
const zwlr_layer_surface_v1_listener kWpListener = {onWpConfigure, onWpClosed};

void onClosed(void* userData, zwlr_layer_surface_v1*) {
    auto* bar = static_cast<Bar*>(userData);
    App& app = *bar->app;
    destroyBar(*bar);
    std::erase_if(app.bars, [&](const auto& b) { return b.get() == bar; });
}

const zwlr_layer_surface_v1_listener kLayerSurfaceListener = {onConfigure, onClosed};

void drawStrip(Strip& st, App& app) {
    if (!st.surface || st.w == 0 || st.h == 0) return;
    const int stride = st.w * 4, size = stride * st.h;
    int fd = memfd_create("rei-frame", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { if (fd >= 0) close(fd); return; }
    void* data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) { close(fd); return; }
    std::memset(data, 0, size);
    uint32_t* px = static_cast<uint32_t*>(data);
    const Color fc = frameColorOf(app);
    const uint32_t opaque = 0xFF000000u | (static_cast<uint32_t>(std::lround(fc.r * 255)) << 16) | (static_cast<uint32_t>(std::lround(fc.g * 255)) << 8) | static_cast<uint32_t>(std::lround(fc.b * 255));
    for (size_t i = 0; i < static_cast<size_t>(st.w) * st.h; i++) px[i] = opaque;
    munmap(data, size);
    wl_shm_pool* pool = wl_shm_create_pool(app.shm, fd, size);
    wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, st.w, st.h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(buffer, &kBufferListener, st.bar);
    wl_surface_attach(st.surface, buffer, 0, 0);
    wl_surface_damage_buffer(st.surface, 0, 0, st.w, st.h);
    wl_surface_commit(st.surface);
}

void onStripConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
    auto* st = static_cast<Strip*>(d);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    st->w = w;
    st->h = h;
    drawStrip(*st, *st->bar->app);
}
void onCornerRelease(void*, wl_buffer* buffer) { wl_buffer_destroy(buffer); }
const wl_buffer_listener kCornerBufferListener = {onCornerRelease};
void paintHotCorner(cairo_t* cr, const App& app, int w, int h) {
    const Color c = app.color("primary");
    roundedRect(cr, 0.75, 0.75, w - 1.5, h - 1.5, std::min(8.0, std::min(w, h) / 3.0));
    cairo_set_source_rgba(cr, c.r, c.g, c.b, 0.3);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, c.r, c.g, c.b, 0.85);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
}
// One hot corner: an invisible region of the configured size, or a translucent one in the color of the theme (to see where it is).
void drawCorner(Strip& st) {
    const App& app = *st.bar->app;
    const int w = app.cfg.hotCornerWidth, h = app.cfg.hotCornerHeight, stride = w * 4, size = stride * h;
    const int fd = memfd_create("rei-corner", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { if (fd >= 0) close(fd); return; }  // a fresh memfd is zero-filled: transparent
    if (app.cfg.cornerHighlighted(st.corner, app.outputs.size() > 1 ? st.bar->connector : "")) {
        void* data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (data != MAP_FAILED) {
            cairo_surface_t* surf = cairo_image_surface_create_for_data(static_cast<unsigned char*>(data), CAIRO_FORMAT_ARGB32, w, h, stride);
            cairo_t* cr = mkcr(surf);
            paintHotCorner(cr, app, w, h);
            cairo_destroy(cr);
            cairo_surface_destroy(surf);
            munmap(data, size);
        }
    }
    wl_shm_pool* pool = wl_shm_create_pool(app.shm, fd, size);
    wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(buffer, &kCornerBufferListener, nullptr);
    wl_surface_attach(st.surface, buffer, 0, 0);
    wl_surface_damage_buffer(st.surface, 0, 0, w, h);
    wl_surface_commit(st.surface);
}
void onCornerConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
    auto* st = static_cast<Strip*>(d);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    st->w = st->bar->app->cfg.hotCornerWidth;
    drawCorner(*st);
}
// The size or the look of the corners changed: every corner is resized and drawn again.
void applyCorners(App& app, bool force = false) {
    static std::string last;
    std::string now = std::to_string(app.cfg.hotCornerWidth) + "x" + std::to_string(app.cfg.hotCornerHeight) + ":" + std::to_string(app.cfg.hotCorners) + ":" + std::to_string(app.cfg.hotCornerVisible);
    for (int corner = 0; corner < 4; ++corner)
        now += ":" + std::string(app.cfg.cornerAction(corner));
    now += app.outputs.size() > 1 ? ":multi:" + app.cfg.hotCornerActions : ":single";
    if (now == last && !force) return;
    last = now;
    for (auto& bar : app.bars)
        for (Strip& st : bar->corners) {
            if (!st.layer || !st.surface) continue;
            zwlr_layer_surface_v1_set_size(st.layer, app.cfg.hotCornerWidth, app.cfg.hotCornerHeight);
            if (st.w > 0) drawCorner(st);
            else wl_surface_commit(st.surface);
        }
}
void onCornerClosed(void*, zwlr_layer_surface_v1*) {}
const zwlr_layer_surface_v1_listener kCornerListener = {onCornerConfigure, onCornerClosed};

void onStripClosed(void*, zwlr_layer_surface_v1*) {}
const zwlr_layer_surface_v1_listener kStripListener = {onStripConfigure, onStripClosed};

void destroyStrip(Strip& st) {
    if (st.layer) zwlr_layer_surface_v1_destroy(st.layer);
    hidpi::detach(st.scale);
    if (st.surface) wl_surface_destroy(st.surface);
    st = Strip{};
}

// (Re)builds the frame and the bar, in that order. The compositor stacks layer surfaces by creation order, and each
// one's exclusive zone shrinks the area the next gets; so frame strips first, then the bar inside them.
//   top (full width)  ->  bottom (full width)  ->  left, right (between them)  ->  bar (inside everything)
// The fake rounding pieces: a square with a quarter circle cut from its inner corner, in opaque black, drawn once.
void drawRound(Strip* st) {
    const int W = st->w, H = st->h;
    if (!st->surface || W <= 0 || H <= 0) return;
    hidpi::Frame frame;
    if (!hidpi::begin(frame, W, H, st->scale.factor(), "rei-round")) return;
    cairo_t* cr = mkcr(frame.surface);
    const double cx = (st->corner == 0 || st->corner == 2) ? W : 0, cy = (st->corner == 0 || st->corner == 1) ? H : 0;
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_arc(cr, cx, cy, W, 0, 2 * M_PI);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    const Color fc = frameColorOf(*st->bar->app);
    cairo_set_source_rgba(cr, fc.r, fc.g, fc.b, 1);
    cairo_fill(cr);
    cairo_destroy(cr);
    wl_buffer* buffer = hidpi::buffer(frame, st->bar->app->shm);
    if (!buffer) return;
    wl_buffer_add_listener(buffer, &kCornerBufferListener, nullptr);
    hidpi::present(st->surface, buffer, frame, st->scale);
}
void onRoundConfigure(void* d, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t w, uint32_t h) {
    auto* st = static_cast<Strip*>(d);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    st->w = static_cast<int>(w);
    st->h = static_cast<int>(h);
    drawRound(st);
}
const zwlr_layer_surface_v1_listener kRoundListener = {onRoundConfigure, onCornerClosed};

void redrawFrames(App& app) {
    for (auto& b : app.bars) {
        for (auto& st : b->strips) drawStrip(st, app);
        for (auto& st : b->rounds) if (st.surface) drawRound(&st);
    }
}

// A whole number out of MangoWC's own config (a top-level `key = N`): the bar's hug radius and gaps follow the window's.
int mangoOptionInt(const char* key, int fallback) {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const std::string dir = std::string(xdg && *xdg ? xdg : homeDir() + "/.config") + "/mango/";
    int value = fallback;
    for (const char* name : {"rei.toml", "config.toml"}) {  // rei.toml is sourced last: it wins
        std::ifstream in(dir + name);
        for (std::string line; std::getline(in, line);) {
            const size_t e = line.find('=');
            if (e == std::string::npos) continue;
            std::string k = line.substr(0, e);
            k.erase(std::remove_if(k.begin(), k.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) || c == '"'; }), k.end());
            if (k != key) continue;
            value = std::atoi(line.c_str() + e + 1);
            break;
        }
    }
    return value;
}

bool nameInList(const std::string& list, const std::string& name) {
    size_t from = 0;
    while (from <= list.size()) {
        size_t end = list.find(',', from);
        if (end == std::string::npos) end = list.size();
        if (list.compare(from, end - from, name) == 0) return true;
        from = end + 1;
    }
    return false;
}
bool barWanted(const App& app, const Bar& bar) {
    if (app.cfg.barScreens.empty() || bar.connector.empty()) return true;
    if (nameInList(app.cfg.barScreens, bar.connector)) return true;
    for (const auto& o : app.outputs)
        if (!o->connector.empty() && nameInList(app.cfg.barScreens, o->connector)) return false;
    return true;
}
void applyFrame(Bar& bar);

// The bar's layer surface (with its widgets) exists unless the bar is hidden by hand (`barHidden`).
bool barSurfaceWanted(const App& app, const Bar& bar) {
    if (!barWanted(app, bar)) return false;
    if (app.cfg.barHidden) return false;
    return true;
}

// Re-applies the bar's surface setup for the bars whose visibility changed (applyFrame rebuilds them).
void refreshBarVisibility(App& app) {
    for (auto& b : app.bars) {
        const bool want = barSurfaceWanted(app, *b);
        if (want != b->visible) {
            b->visible = want;
            applyFrame(*b);
        }
    }
}

Bar* mainBar(App& app) {
    for (auto& b : app.bars) if (b->surface) return b.get();
    return app.bars.empty() ? nullptr : app.bars.front().get();
}
Bar* widgetBar(App& app) {
    if (!app.cfg.widgetScreen.empty())
        for (auto& b : app.bars) if (b->connector == app.cfg.widgetScreen) return b.get();
    return app.bars.empty() ? nullptr : app.bars.front().get();
}

void onShadowConfigure(void* userData, zwlr_layer_surface_v1* layerSurface, uint32_t serial, uint32_t width, uint32_t height) {
    auto* bar = static_cast<Bar*>(userData);
    zwlr_layer_surface_v1_ack_configure(layerSurface, serial);
    bar->shW = width;
    bar->shH = height;
    bar->shSig.clear();
    refreshBarShadow(*bar);
}
void onShadowClosed(void*, zwlr_layer_surface_v1*) {}
const zwlr_layer_surface_v1_listener kShadowListener = {onShadowConfigure, onShadowClosed};

void createBarShadow(Bar& bar, bool side, bool atBottom) {
    App& app = *bar.app;
    constexpr uint32_t T = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP, B = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM,
                       L = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT, R = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    const int gap = app.cfg.frame + ((app.cfg.barStyle == "float" || app.cfg.barStyle == "island") ? kBarGap : 0);
    bar.shSurface = wl_compositor_create_surface(app.compositor);
    attachBarScale(app, bar.shScale, bar.shSurface);
    app.layerGen++;
    bar.shLayer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, bar.shSurface, bar.output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "rei-shadow-bar");
    zwlr_layer_surface_v1_set_anchor(bar.shLayer, side ? (T | B | (atBottom ? R : L)) : ((atBottom ? B : T) | L | R));
    if (side) {
        zwlr_layer_surface_v1_set_size(bar.shLayer, kSideBarW + bar.extra, 0);
        zwlr_layer_surface_v1_set_margin(bar.shLayer, gap, atBottom ? gap : 0, gap, atBottom ? 0 : gap);
    } else {
        zwlr_layer_surface_v1_set_size(bar.shLayer, 0, kBarHeight + bar.extra);
        zwlr_layer_surface_v1_set_margin(bar.shLayer, atBottom ? 0 : gap, gap, atBottom ? gap : 0, gap);
    }
    zwlr_layer_surface_v1_set_exclusive_zone(bar.shLayer, -1);
    wl_region* none = wl_compositor_create_region(app.compositor);
    wl_surface_set_input_region(bar.shSurface, none);
    wl_region_destroy(none);
    zwlr_layer_surface_v1_add_listener(bar.shLayer, &kShadowListener, &bar);
    wl_surface_commit(bar.shSurface);
}

void applyFrame(Bar& bar) {
    App& app = *bar.app;
    if (app.dmenu.open() && app.dmenu.connector == bar.connector) closeDesktopMenu(app);
    const int f = app.cfg.frame;
    constexpr uint32_t T = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP, B = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM,
                       L = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT, R = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    struct Edge { uint32_t anchor; bool horizontal; };
    const Edge edges[4] = {{T | L | R, true}, {B | L | R, true}, {L | T | B, false}, {R | T | B, false}};

    bar.rendering.clear();
    if (bar.layerSurface) { zwlr_layer_surface_v1_destroy(bar.layerSurface); bar.layerSurface = nullptr; }
    releaseBlurSurface(bar.blur);
    hidpi::detach(bar.scale);
    if (bar.surface) { wl_surface_destroy(bar.surface); bar.surface = nullptr; }
    if (bar.shLayer) { zwlr_layer_surface_v1_destroy(bar.shLayer); bar.shLayer = nullptr; }
    for (auto& s : bar.shFrames) s.clear();
    hidpi::detach(bar.shScale);
    if (bar.shSurface) { wl_surface_destroy(bar.shSurface); bar.shSurface = nullptr; }
    bar.shW = bar.shH = 0;
    bar.shSig.clear();
    bar.configured = false;
    bar.buffer = nullptr;
    bar.regionSegs.clear();
    for (auto& st : bar.strips) destroyStrip(st);
    for (auto& st : bar.rounds) destroyStrip(st);
    for (auto& st : bar.corners) destroyStrip(st);

    for (int i = 0; i < 4 && f > 0; i++) {
        Strip& st = bar.strips[i];
        st.bar = &bar;
        st.surface = wl_compositor_create_surface(app.compositor);
        app.layerGen++;
        st.layer = zwlr_layer_shell_v1_get_layer_surface(
            app.layerShell, st.surface, bar.output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "rei-frame");
        zwlr_layer_surface_v1_add_listener(st.layer, &kStripListener, &st);
        zwlr_layer_surface_v1_set_anchor(st.layer, edges[i].anchor);
        zwlr_layer_surface_v1_set_size(st.layer, edges[i].horizontal ? 0 : f, edges[i].horizontal ? f : 0);
        zwlr_layer_surface_v1_set_exclusive_zone(st.layer, f);
        wl_surface_commit(st.surface);
    }

    bar.screensApplied = app.cfg.barScreens;
    if (barSurfaceWanted(app, bar)) {
    const bool side = sideBar(app), atBottom = barAtEnd(app);
    if (app.cfg.barStyle == "hug" || app.cfg.barStyle == "split") {
        app.hugRadius = mangoOptionInt("border_radius", 22);
        app.hugGap = mangoOptionInt("gap_outer_horizontal", 5);
        bar.extra = app.hugRadius + app.hugGap;
    } else {
        bar.extra = 0;
    }
    if (app.cfg.barShadow && bar.extra < kBarShadowRoom) bar.extra = kBarShadowRoom;
    bar.contentY = atBottom ? static_cast<int>(bar.extra) : 0;
    if (app.cfg.barShadow && app.cfg.barBackground) createBarShadow(bar, side, atBottom);
    bar.surface = wl_compositor_create_surface(app.compositor);
    attachBarScale(app, bar.scale, bar.surface);
    app.layerGen++;
    bar.layerSurface = zwlr_layer_shell_v1_get_layer_surface(
        app.layerShell, bar.surface, bar.output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "rei-bar");
    zwlr_layer_surface_v1_set_anchor(bar.layerSurface, side ? (T | B | (atBottom ? R : L)) : ((atBottom ? B : T) | L | R));
    if (side) zwlr_layer_surface_v1_set_size(bar.layerSurface, kSideBarW + bar.extra, 0);
    else zwlr_layer_surface_v1_set_size(bar.layerSurface, 0, kBarHeight + bar.extra);
    const std::string& style = app.cfg.barStyle;
    if (style == "float" || style == "island") {
        if (side) zwlr_layer_surface_v1_set_margin(bar.layerSurface, kBarGap, atBottom ? kBarGap : 0, kBarGap, atBottom ? 0 : kBarGap);
        else zwlr_layer_surface_v1_set_margin(bar.layerSurface, atBottom ? 0 : kBarGap, kBarGap, atBottom ? kBarGap : 0, kBarGap);
    }
    zwlr_layer_surface_v1_set_exclusive_zone(bar.layerSurface, barThickness(app));
    if (bar.extra > 0) {
        wl_region* region = wl_compositor_create_region(app.compositor);
        if (side) wl_region_add(region, bar.contentY, 0, kSideBarW, 100000);
        else wl_region_add(region, 0, bar.contentY, 100000, kBarHeight);
        wl_surface_set_input_region(bar.surface, region);
        wl_region_destroy(region);
    }
    zwlr_layer_surface_v1_add_listener(bar.layerSurface, &kLayerSurfaceListener, &bar);
    wl_surface_commit(bar.surface);
    } else {
        bar.extra = 0;
        bar.contentY = 0;
    }
    bar.visible = barSurfaceWanted(app, bar);

    bar.roundApplied = std::to_string(app.cfg.fakeRounding) + ":" + std::to_string(app.cfg.fakeRoundingSize) + ":" + std::to_string(f);
    if (app.cfg.fakeRounding > 0) {
        const int radius = app.cfg.fakeRoundingSize > 0 ? app.cfg.fakeRoundingSize : mangoOptionInt("border_radius", 22);
        const uint32_t cornerAnchors[4] = {T | L, T | R, B | L, B | R};
        for (int i = 0; i < 4 && radius > 0; i++) {
            Strip& st = bar.rounds[i];
            st.bar = &bar;
            st.corner = i;
            st.surface = wl_compositor_create_surface(app.compositor);
            attachBarScale(app, st.scale, st.surface);
            st.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, st.surface, bar.output,
                app.cfg.fakeRounding == 1 ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_TOP, "rei-rounding");
            zwlr_layer_surface_v1_add_listener(st.layer, &kRoundListener, &st);
            zwlr_layer_surface_v1_set_anchor(st.layer, cornerAnchors[i]);
            zwlr_layer_surface_v1_set_size(st.layer, radius, radius);
            zwlr_layer_surface_v1_set_exclusive_zone(st.layer, -1);
            zwlr_layer_surface_v1_set_margin(st.layer, (i < 2) ? f : 0, (i % 2 == 1) ? f : 0, (i >= 2) ? f : 0, (i % 2 == 0) ? f : 0);
            wl_region* none = wl_compositor_create_region(app.compositor);
            wl_surface_set_input_region(st.surface, none);
            wl_region_destroy(none);
            wl_surface_commit(st.surface);
        }
    }

    const uint32_t cornerAnchor[4] = {T | L, T | R, B | L, B | R};
    for (int i = 0; i < 4; i++) {
        Strip& st = bar.corners[i];
        st.bar = &bar;
        st.corner = i;
        st.surface = wl_compositor_create_surface(app.compositor);
        st.layer = zwlr_layer_shell_v1_get_layer_surface(app.layerShell, st.surface, bar.output, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "rei-corner");
        zwlr_layer_surface_v1_add_listener(st.layer, &kCornerListener, &st);
        zwlr_layer_surface_v1_set_anchor(st.layer, cornerAnchor[i]);
        zwlr_layer_surface_v1_set_size(st.layer, app.cfg.hotCornerWidth, app.cfg.hotCornerHeight);
        zwlr_layer_surface_v1_set_exclusive_zone(st.layer, -1);
        wl_surface_commit(st.surface);
    }
}

void placeNotifSurface(App& app);
void applyConfig(App& app) {
    ++g_cfgRevision;  // every cached look or layout is dropped: the config changed as a whole
    if (app.renderingOptimized != static_cast<bool>(app.cfg.renderOptimizations)) {
        app.renderingOptimized = app.cfg.renderOptimizations;
        if (app.launcher.open()) app.launcher.contentDirty = app.launcher.redrawPending = true;
        if (app.cc.open()) app.cc.contentDirty = app.cc.redrawPending = true;
#ifdef REI_HAVE_WALLPAPER_EGL
        if (!app.renderingOptimized) {
            for (auto& bar : app.bars) bar->wpTransition.reset();
            app.wallpaperEgl.reset();
        }
#endif
    }
    applyCorners(app);
    {
        static std::string lastFont = "\x01";
        const std::string font = app.cfg.fontFamily + "|" + std::to_string(app.cfg.fontWeightText) + "|" + std::to_string(app.cfg.fontWeightTitle);
        applyShellFont(app.cfg.fontFamily, app.cfg.fontWeightText, app.cfg.fontWeightTitle);
        if (font != lastFont) {  // the bar clock keeps its width until its text changes: measure it again with the new font
            const bool first = lastFont == "\x01";
            lastFont = font;
            if (!first) { app.clockTime.clear(); updateClock(app); }
        }
    }
    measureMusic(app);
    {
        static int lastTemplates = -1;
        const int now = app.cfg.templateKitty | (app.cfg.templateGtk << 1) | (app.cfg.templateKde << 2) | (app.cfg.templateFoot << 3) | (app.cfg.templateTmux << 4);
        if (lastTemplates != now) {
            if (lastTemplates >= 0 && (now & ~lastTemplates)) {
                const std::string script = assetsDir() + "/../scripts/templates.py";
                runDetached({"python3", "-I", script.c_str()});
            }
            lastTemplates = now;
        }
    }
    refreshWsApps(app);
    if (wmKind() == Wm::Mango) app.wsCount = std::clamp(app.cfg.workspaces, 1, 20);
    syncWallpaperPalette(app);
    static bool perMonitorWallpapers = app.cfg.perMonitorWallpapers;
    if (perMonitorWallpapers != static_cast<bool>(app.cfg.perMonitorWallpapers)) {
        perMonitorWallpapers = app.cfg.perMonitorWallpapers;
        for (auto& bar : app.bars) {
            const auto& assigned = monitor_wallpapers::resolve(app.monitorWallpapers, bar->connector, app.wallpaper);
            const auto& from = perMonitorWallpapers ? app.wallpaper : assigned;
            if (from != wallpaperForOutput(app, bar->connector))
                transitionWallpaperOnBar(app, *bar, from, wallpaperForOutput(app, bar->connector), wallpaperTransitionKind(app));
        }
        if (app.sel.open()) drawSelector(app);
    }
    applyUiBackground(app);
    {
        static std::string lastUiBackground;
        if (app.cfg.uiBackground != lastUiBackground) {
            const bool first = lastUiBackground.empty();
            lastUiBackground = app.cfg.uiBackground;
            if (!first) deskRedrawAll(app);
        }
    }
    {
        static int lastWeatherTheme = -1;
        if (app.cfg.weatherTheme != lastWeatherTheme) {
            const bool first = lastWeatherTheme < 0;
            lastWeatherTheme = app.cfg.weatherTheme;
            if (!first) deskRedrawAll(app);
        }
    }
    {
        static std::string lastIcons = "?";
        const std::string now = app.cfg.iconStyle;
        if (now != lastIcons) {
            const bool first = lastIcons == "?";
            lastIcons = now;
            if (!first) { clearGlobalIconMasks(); deskRedrawAll(app); }
        }
    }
    weatherSvcConfigure(app);
    placeNotifSurface(app);
    static std::string lastQuick = "?";
    if (app.cfg.quickActions != lastQuick) {
        lastQuick = app.cfg.quickActions;
        if (quickIsShown(app, kQaMic)) app.micMuted = readMicMuted();
        if (quickIsShown(app, kQaPerf)) app.perfProfile = readPerfProfile();
    }
    {
        static std::string lastPattern;
        const std::string now = std::to_string(app.cfg.patternWallpaper) + app.cfg.patternStyle + app.cfg.patternBackground + app.cfg.patternColor +
                                std::to_string(app.cfg.patternOpacity) + std::to_string(app.cfg.patternSpacing) + std::to_string(app.cfg.patternSize);
        if (now != lastPattern) {
            if (!lastPattern.empty()) redrawWallpapers(app);
            lastPattern = now;
        }
    }
    {
        static int lastSafeVolume = -1;
        if (lastSafeVolume >= 0 && lastSafeVolume != app.cfg.safeEarphoneVolume) capSafeAudioVolume(app, true);
        lastSafeVolume = app.cfg.safeEarphoneVolume;
    }
    {
        static std::string lastFrameColor;
        if (app.cfg.frameColor != lastFrameColor) { lastFrameColor = app.cfg.frameColor; redrawFrames(app); }
        static std::string lastBarClock;
        static std::string lastClockCfg;
        const std::string clockCfg = std::to_string(app.cfg.clock24) + std::to_string(app.cfg.clockDate);
        if (widgetStyle(app, "clock") != lastBarClock || clockCfg != lastClockCfg) {
            lastBarClock = widgetStyle(app, "clock");
            lastClockCfg = clockCfg;
            app.clockTime.clear();
            updateClock(app);
        }
    }
    static std::string lastAvatar;
    if (app.cfg.avatarPicture != lastAvatar) {
        lastAvatar = app.cfg.avatarPicture;
        if (app.avatar) { cairo_surface_destroy(app.avatar); app.avatar = nullptr; }
        app.avatarTried = false;
    }
    if (app.cfg.preferredPlayer != app.watchedPlayer) {
        if (app.musicPid > 0) kill(app.musicPid, SIGTERM);
        if (app.musicFd >= 0) close(app.musicFd);
        app.musicFd = startMusicWatcher(app.cfg.preferredPlayer, &app.musicPid);
        app.watchedPlayer = app.cfg.preferredPlayer;
        parseMusicLine(app, "");
    }
    {
        static std::string lastOsdPos, lastVolumeOsdPos;
        if (app.cfg.osdPosition != lastOsdPos || app.cfg.volumeOsdPosition != lastVolumeOsdPos) {
            lastOsdPos = app.cfg.osdPosition;
            lastVolumeOsdPos = app.cfg.volumeOsdPosition;
            closeOsd(app);
        }
    }
    if (app.media.cavaPid > 0 && app.cavaFps != app.cfg.visualizerFps) syncCava(app);
    barModulesSync(app);
    app.sel.modeTarget = app.cfg.colorMode == "dark" ? 1 : 0;
    drawSelector(app);
    for (auto& bar : app.bars) {
        const std::string roundKey = std::to_string(app.cfg.fakeRounding) + ":" + std::to_string(app.cfg.fakeRoundingSize) + ":" + std::to_string(app.cfg.frame);
        if (bar->roundApplied != roundKey || bar->frameApplied != app.cfg.frame || bar->positionApplied != app.cfg.barPosition || bar->styleApplied != app.cfg.barStyle + (app.cfg.barShadow && app.cfg.barBackground ? "+shadow" : "") || bar->screensApplied != app.cfg.barScreens) {
            applyFrame(*bar);
            bar->frameApplied = app.cfg.frame;
            bar->positionApplied = app.cfg.barPosition;
            bar->styleApplied = app.cfg.barStyle + (app.cfg.barShadow && app.cfg.barBackground ? "+shadow" : "");
        }
    }
    refreshBarVisibility(app);  // the bar's surface setup follows the bar's visibility (manual or auto)
    drawAll(app);
}

void createBar(App& app, wl_output* output, uint32_t name) {
    auto bar = std::make_unique<Bar>();
    bar->app = &app;
    bar->output = output;
    bar->outputName = name;
    for (const auto& o : app.outputs) if (o->name == name) bar->connector = o->connector;
    bar->wpSurface = wl_compositor_create_surface(app.compositor);
    hidpi::attach(bar->wpScale, bar->wpSurface, app.viewporter, app.fscaleMgr, [&app] { app.wallpaperScaleChanged = true; });
    bar->wpLayer = zwlr_layer_shell_v1_get_layer_surface(
        app.layerShell, bar->wpSurface, output, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "rei-wallpaper");
    zwlr_layer_surface_v1_set_anchor(bar->wpLayer,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(bar->wpLayer, -1);
    zwlr_layer_surface_v1_add_listener(bar->wpLayer, &kWpListener, bar.get());
    wl_surface_commit(bar->wpSurface);
    app.bars.push_back(std::move(bar));
    applyFrame(*app.bars.back());
    app.bars.back()->frameApplied = app.cfg.frame;
    app.bars.back()->positionApplied = app.cfg.barPosition;
    app.bars.back()->styleApplied = app.cfg.barStyle + (app.cfg.barShadow && app.cfg.barBackground ? "+shadow" : "");
    if (app.ready) applyCorners(app);
    deskVizReopen(app);
}
