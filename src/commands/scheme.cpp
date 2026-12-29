#include "commands/scheme.h"
#include "commands/named_scheme.h"
#include "core/config.h"
#include "core/filesystem.h"
#include "core/json.h"
#include "core/process.h"

#include "cpp/cam/hct.h"
#include "cpp/dynamiccolor/dynamic_scheme.h"
#include "cpp/dynamiccolor/material_dynamic_colors.h"
#include "cpp/quantize/celebi.h"
#include "cpp/scheme/scheme_content.h"
#include "cpp/scheme/scheme_expressive.h"
#include "cpp/scheme/scheme_fidelity.h"
#include "cpp/scheme/scheme_fruit_salad.h"
#include "cpp/scheme/scheme_monochrome.h"
#include "cpp/scheme/scheme_neutral.h"
#include "cpp/scheme/scheme_rainbow.h"
#include "cpp/scheme/scheme_tonal_spot.h"
#include "cpp/scheme/scheme_vibrant.h"
#include "cpp/score/score.h"
#include "cpp/utils/utils.h"

#include <gdk-pixbuf/gdk-pixbuf.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <regex>
#include <sstream>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
namespace mcu = material_color_utilities;

namespace rei::commands::scheme {

namespace {

constexpr const char* kAllSchemes[] = {
    "scheme-tonal-spot", "scheme-neutral", "scheme-content", "scheme-expressive",
    "scheme-fidelity", "scheme-fruit-salad", "scheme-monochrome", "scheme-rainbow",
    "scheme-vibrant", "scheme-smart"
};

constexpr const char* kRequiredRoles[] = {
    "background", "surface", "on_surface", "surface_container", "surface_container_high",
    "primary", "on_primary", "secondary", "tertiary", "outline", "error"
};

std::string argbToHex(mcu::Argb argb) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x",
                  mcu::RedFromInt(argb), mcu::GreenFromInt(argb), mcu::BlueFromInt(argb));
    return buf;
}

mcu::Argb hexToArgb(const std::string& hex) {
    const unsigned v = static_cast<unsigned>(std::strtoul(hex.c_str() + 1, nullptr, 16));
    return 0xFF000000u | (v & 0x00FFFFFFu);
}

std::unique_ptr<mcu::DynamicScheme> makeScheme(const mcu::Hct& hct, const std::string& schemeType, bool isDark) {
    if (schemeType == "scheme-neutral") return std::make_unique<mcu::SchemeNeutral>(hct, isDark, 0.0);
    if (schemeType == "scheme-content") return std::make_unique<mcu::SchemeContent>(hct, isDark, 0.0);
    if (schemeType == "scheme-expressive") return std::make_unique<mcu::SchemeExpressive>(hct, isDark, 0.0);
    if (schemeType == "scheme-fidelity") return std::make_unique<mcu::SchemeFidelity>(hct, isDark, 0.0);
    if (schemeType == "scheme-fruit-salad") return std::make_unique<mcu::SchemeFruitSalad>(hct, isDark, 0.0);
    if (schemeType == "scheme-monochrome") return std::make_unique<mcu::SchemeMonochrome>(hct, isDark, 0.0);
    if (schemeType == "scheme-rainbow") return std::make_unique<mcu::SchemeRainbow>(hct, isDark, 0.0);
    if (schemeType == "scheme-vibrant") return std::make_unique<mcu::SchemeVibrant>(hct, isDark, 0.0);
    return std::make_unique<mcu::SchemeTonalSpot>(hct, isDark, 0.0);
}

bool validateRoles(const std::map<std::string, std::string>& roles, std::string& err) {
    for (const char* k : kRequiredRoles) {
        auto it = roles.find(k);
        if (it == roles.end() || !core::isValidHexColor(it->second)) {
            err = std::string("missing or invalid role: ") + k;
            return false;
        }
    }
    for (const auto& [k, v] : roles) {
        if (!core::isValidHexColor(v)) {
            err = "invalid color for " + k + ": " + v;
            return false;
        }
    }
    return true;
}

bool isValidThemeId(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
    }
    return true;
}

void syncNvimColorscheme(const std::string& theme) {
    static const char* kNvimThemes[] = {
        "tokyonight", "catppuccin", "everforest", "nord", "rosepine", "onedark", "dracula"
    };
    bool match = false;
    for (const char* t : kNvimThemes) if (theme == t) { match = true; break; }
    if (!match) return;
    const std::string initLua = core::xdgConfigHome() + "/nvim/init.lua";
    if (!core::isReadableFile(initLua)) return;
    std::ifstream in(initLua);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    if (text.find("vim.cmd.colorscheme(") == std::string::npos) return;
    const std::regex re(R"(vim\.cmd\.colorscheme\(["'][^"']*["']\))");
    const std::string updated = std::regex_replace(text, re, "vim.cmd.colorscheme(\"" + theme + "\")");
    if (updated != text) core::atomicWrite(initLua, updated);
}

void runPostHooks(const ApplyOptions& opts, const std::string& wall, const std::string& sourceImage, const std::string& effectiveType) {
    syncNvimColorscheme(opts.theme);

    if (opts.action == "external") {
        std::string bin = core::findInPath("rei");
        if (bin.empty()) {
            const std::string local = core::reiRuntimeDir() + "/build/rei";
            if (::access(local.c_str(), X_OK) == 0) bin = local;
        }
        if (!bin.empty()) core::runDetached({bin, "wallpaper", wall});
    }

    const std::string tplScript = core::reiRuntimeDir() + "/scripts/templates.py";
    if (core::isReadableFile(tplScript) && !core::findInPath("python3").empty()) {
        core::runDetached({"python3", "-I", tplScript});
    }

    if (!core::findInPath("rei-greet").empty()) {
        core::runDetached({"rei-greet", "--sync"});
    }

    // Preserve compatibility with user-defined ~/.config/matugen/config.toml templates when matugen is installed.
    const std::string userCfg = core::xdgConfigHome() + "/matugen/config.toml";
    if (core::isReadableFile(userCfg) && !core::findInPath("matugen").empty()) {
        std::string srcHex;
        if (core::isValidHexColor(opts.accent)) {
            srcHex = opts.accent;
        } else if (isValidThemeId(opts.theme)) {
            core::json::Value col;
            std::ifstream f(core::generatedColorsPath());
            if (f) {
                std::stringstream ss;
                ss << f.rdbuf();
                if (core::json::parse(ss.str(), col)) srcHex = col.getString("primary");
            }
        }
        if (core::isValidHexColor(srcHex)) {
            const std::string useType = (effectiveType == "scheme-neutral") ? "scheme-tonal-spot" : effectiveType;
            core::runDetached({"matugen", "color", "hex", srcHex, "--mode", opts.mode, "--type", useType, "-c", userCfg});
        } else {
            core::runDetached({"matugen", "--source-color-index", "0", "image", sourceImage, "--mode", opts.mode, "--type", effectiveType, "-c", userCfg});
        }
    }
}

std::string makeRequestToken() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::to_string(getpid()) + "-" + std::to_string(now);
}

} // namespace

bool generateFromArgb(uint32_t sourceArgb,
                      const std::string& schemeType,
                      bool isDark,
                      std::map<std::string, std::string>& outRoles) {
    const mcu::Hct hct(static_cast<mcu::Argb>(sourceArgb));
    const auto s = makeScheme(hct, schemeType, isDark);
    const mcu::DynamicScheme& ds = *s;

    auto setRole = [&](const char* key, mcu::DynamicColor dc) {
        outRoles[key] = argbToHex(dc.GetArgb(ds));
    };

    outRoles.clear();
    setRole("background", mcu::MaterialDynamicColors::Background());
    setRole("error", mcu::MaterialDynamicColors::Error());
    setRole("error_container", mcu::MaterialDynamicColors::ErrorContainer());
    setRole("inverse_on_surface", mcu::MaterialDynamicColors::InverseOnSurface());
    setRole("inverse_primary", mcu::MaterialDynamicColors::InversePrimary());
    setRole("inverse_surface", mcu::MaterialDynamicColors::InverseSurface());
    setRole("on_background", mcu::MaterialDynamicColors::OnBackground());
    setRole("on_error", mcu::MaterialDynamicColors::OnError());
    setRole("on_error_container", mcu::MaterialDynamicColors::OnErrorContainer());
    setRole("on_primary", mcu::MaterialDynamicColors::OnPrimary());
    setRole("on_primary_container", mcu::MaterialDynamicColors::OnPrimaryContainer());
    setRole("on_primary_fixed", mcu::MaterialDynamicColors::OnPrimaryFixed());
    setRole("on_primary_fixed_variant", mcu::MaterialDynamicColors::OnPrimaryFixedVariant());
    setRole("on_secondary", mcu::MaterialDynamicColors::OnSecondary());
    setRole("on_secondary_container", mcu::MaterialDynamicColors::OnSecondaryContainer());
    setRole("on_secondary_fixed", mcu::MaterialDynamicColors::OnSecondaryFixed());
    setRole("on_secondary_fixed_variant", mcu::MaterialDynamicColors::OnSecondaryFixedVariant());
    setRole("on_surface", mcu::MaterialDynamicColors::OnSurface());
    setRole("on_surface_variant", mcu::MaterialDynamicColors::OnSurfaceVariant());
    setRole("on_tertiary", mcu::MaterialDynamicColors::OnTertiary());
    setRole("on_tertiary_container", mcu::MaterialDynamicColors::OnTertiaryContainer());
    setRole("on_tertiary_fixed", mcu::MaterialDynamicColors::OnTertiaryFixed());
    setRole("on_tertiary_fixed_variant", mcu::MaterialDynamicColors::OnTertiaryFixedVariant());
    setRole("outline", mcu::MaterialDynamicColors::Outline());
    setRole("outline_variant", mcu::MaterialDynamicColors::OutlineVariant());
    setRole("primary", mcu::MaterialDynamicColors::Primary());
    setRole("primary_container", mcu::MaterialDynamicColors::PrimaryContainer());
    setRole("primary_fixed", mcu::MaterialDynamicColors::PrimaryFixed());
    setRole("primary_fixed_dim", mcu::MaterialDynamicColors::PrimaryFixedDim());
    setRole("scrim", mcu::MaterialDynamicColors::Scrim());
    setRole("secondary", mcu::MaterialDynamicColors::Secondary());
    setRole("secondary_container", mcu::MaterialDynamicColors::SecondaryContainer());
    setRole("secondary_fixed", mcu::MaterialDynamicColors::SecondaryFixed());
    setRole("secondary_fixed_dim", mcu::MaterialDynamicColors::SecondaryFixedDim());
    setRole("shadow", mcu::MaterialDynamicColors::Shadow());
    setRole("surface", mcu::MaterialDynamicColors::Surface());
    setRole("surface_bright", mcu::MaterialDynamicColors::SurfaceBright());
    setRole("surface_container", mcu::MaterialDynamicColors::SurfaceContainer());
    setRole("surface_container_high", mcu::MaterialDynamicColors::SurfaceContainerHigh());
    setRole("surface_container_highest", mcu::MaterialDynamicColors::SurfaceContainerHighest());
    setRole("surface_container_low", mcu::MaterialDynamicColors::SurfaceContainerLow());
    setRole("surface_container_lowest", mcu::MaterialDynamicColors::SurfaceContainerLowest());
    setRole("surface_dim", mcu::MaterialDynamicColors::SurfaceDim());
    setRole("surface_tint", mcu::MaterialDynamicColors::SurfaceTint());
    setRole("surface_variant", mcu::MaterialDynamicColors::SurfaceVariant());
    setRole("tertiary", mcu::MaterialDynamicColors::Tertiary());
    setRole("tertiary_container", mcu::MaterialDynamicColors::TertiaryContainer());
    setRole("tertiary_fixed", mcu::MaterialDynamicColors::TertiaryFixed());
    setRole("tertiary_fixed_dim", mcu::MaterialDynamicColors::TertiaryFixedDim());
    return true;
}

bool extractSourceColor(const std::string& imagePath,
                        uint32_t& outArgb,
                        std::string& smartSchemeOut,
                        bool& smartIsDarkOut,
                        std::string& err) {
    GError* gerr = nullptr;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(imagePath.c_str(), 128, 128, TRUE, &gerr);
    if (!pb) {
        err = gerr ? gerr->message : "cannot decode image";
        if (gerr) g_error_free(gerr);
        return false;
    }

    const int width = gdk_pixbuf_get_width(pb);
    const int height = gdk_pixbuf_get_height(pb);
    const int nChannels = gdk_pixbuf_get_n_channels(pb);
    const int rowstride = gdk_pixbuf_get_rowstride(pb);
    const guchar* data = gdk_pixbuf_get_pixels(pb);

    std::vector<mcu::Argb> pixels;
    pixels.reserve(static_cast<size_t>(width) * static_cast<size_t>(height));
    double lumaSum = 0.0;
    double chromaSum = 0.0;
    size_t count = 0;

    for (int y = 0; y < height; ++y) {
        const guchar* row = data + static_cast<size_t>(y) * static_cast<size_t>(rowstride);
        for (int x = 0; x < width; ++x) {
            const guchar* p = row + x * nChannels;
            const int r = p[0], g = p[1], b = p[2];
            const int a = (nChannels >= 4) ? p[3] : 255;
            if (a < 255) continue;
            pixels.push_back(mcu::ArgbFromRgb(r, g, b));
            lumaSum += (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
            const int mx = std::max({r, g, b});
            const int mn = std::min({r, g, b});
            chromaSum += static_cast<double>(mx - mn) / 255.0;
            ++count;
        }
    }
    g_object_unref(pb);

    if (pixels.empty()) {
        err = "image contains no opaque pixels";
        return false;
    }

    const double avgLuma = lumaSum / static_cast<double>(count);
    const double avgChroma = chromaSum / static_cast<double>(count);
    smartIsDarkOut = avgLuma < 0.55;
    // shortcut: heuristic approximating matugen's scheme-smart; exact Rust classifier is not in MCU.
    if (avgChroma < 0.04) smartSchemeOut = "scheme-monochrome";
    else if (avgChroma < 0.12) smartSchemeOut = "scheme-neutral";
    else smartSchemeOut = "scheme-tonal-spot";

    const mcu::QuantizerResult q = mcu::QuantizeCelebi(pixels, 128);
    if (q.color_to_count.empty()) {
        outArgb = pixels.front();
        return true;
    }
    const std::vector<mcu::Argb> ranked = mcu::RankedSuggestions(q.color_to_count);
    outArgb = ranked.empty() ? q.color_to_count.begin()->first : ranked.front();
    return true;
}

int applyPalette(const ApplyOptions& opts) {
    auto fail = [](const std::string& msg) {
        core::appendLog("matugen.log", "error: " + msg);
        core::notify("Colors not changed", msg);
        std::fprintf(stderr, "rei scheme: %s\n", msg.c_str());
        return 1;
    };

    if (opts.wallpaper.empty()) return fail("no wallpaper given");
    const std::string wall = core::realpathExists(opts.wallpaper);
    if (wall.empty() || !core::isReadableFile(wall)) return fail("wallpaper not found: " + opts.wallpaper);

    const std::string srcInput = opts.sourceImage.empty() ? wall : opts.sourceImage;
    const std::string sourceImage = core::realpathExists(srcInput);
    if (sourceImage.empty() || !core::isReadableFile(sourceImage)) return fail("palette image not found: " + srcInput);

    if (opts.mode != "dark" && opts.mode != "light" && opts.mode != "smart") {
        return fail("unknown color mode: " + opts.mode);
    }

    const std::string genDir = core::reiGeneratedDir();
    core::mkdirp(genDir);
    core::appendLog("matugen.log",
                    "run wall=" + wall + " source=" + sourceImage + " mode=" + opts.mode +
                    " scheme=" + opts.schemeType +
                    " accent=" + (opts.accent.empty() ? "none" : opts.accent) +
                    " theme=" + (opts.theme.empty() ? "none" : opts.theme) +
                    " action=" + opts.action + " engine=mcu");

    const std::string token = makeRequestToken();
    const std::string reqFile = genDir + "/palette.request";
    core::atomicWrite(reqFile, token + "\n");

    core::FileLock lock(core::reiStateDir() + "/palette.lock");

    std::map<std::string, std::string> roles;
    std::string effectiveType = opts.schemeType;
    bool isDark = (opts.mode != "light");

    if (isValidThemeId(opts.theme)) {
        const auto themes = named_scheme::discover();
        auto it = themes.find(opts.theme);
        if (it == themes.end()) {
            return fail("theme '" + opts.theme + "' could not be applied: unknown or invalid theme");
        }
        std::vector<std::string> picks = {opts.picks[0], opts.picks[1], opts.picks[2]};
        roles = named_scheme::computeRoles(it->second, opts.mode == "light" ? "light" : "dark", picks);
    } else if (core::isValidHexColor(opts.accent)) {
        if (effectiveType == "scheme-neutral" || effectiveType == "scheme-smart") {
            effectiveType = "scheme-tonal-spot";
        }
        generateFromArgb(hexToArgb(opts.accent), effectiveType, isDark, roles);
    } else {
        uint32_t seed = 0;
        std::string smartScheme;
        bool smartDark = true;
        std::string eerr;
        if (!extractSourceColor(sourceImage, seed, smartScheme, smartDark, eerr)) {
            return fail("palette generation failed for " + sourceImage + ": " + eerr);
        }
        if (opts.mode == "smart") isDark = smartDark;
        if (effectiveType == "scheme-smart") effectiveType = smartScheme;
        generateFromArgb(seed, effectiveType, isDark, roles);
    }

    std::string verr;
    if (!validateRoles(roles, verr)) return fail("the generated palette is not valid: " + verr);

    // Drop superseded request before publishing.
    std::ifstream rf(reqFile);
    std::string currentToken;
    if (rf && std::getline(rf, currentToken) && core::trim(currentToken) != token) {
        core::appendLog("matugen.log", "superseded by a newer palette request");
        return 0;
    }

    const std::string colorsJson = named_scheme::formatColorsJson(roles);
    core::json::Object meta;
    meta["source"] = sourceImage;
    meta["wallpaper"] = wall;
    meta["theme"] = opts.theme;
    meta["accent"] = opts.accent;
    meta["mode"] = opts.mode;
    meta["scheme"] = opts.schemeType;
    meta["time"] = static_cast<int64_t>(std::time(nullptr));
    const std::string metaJson = core::json::stringify(core::json::Value(std::move(meta)), false) + "\n";

    std::string werr;
    if (!core::atomicWrite(core::generatedPalettePath(), metaJson, 0644, &werr)) return fail(werr);
    if (!core::atomicWrite(core::generatedColorsPath(), colorsJson, 0644, &werr)) return fail(werr);
    if (opts.action != "palette-only") core::writeWallpaper(wall);
    lock.unlock();

    core::appendLog("matugen.log",
                    "ok source=" + sourceImage +
                    " theme=" + (opts.theme.empty() ? "none" : opts.theme) +
                    " accent=" + (opts.accent.empty() ? "none" : opts.accent) +
                    " mode=" + opts.mode + " scheme=" + opts.schemeType);

    runPostHooks(opts, wall, sourceImage, effectiveType);
    return 0;
}

int generatePreviews(const std::string& mode, const std::string& accent) {
    const std::string wall = core::currentWallpaper();
    if (wall.empty()) return 0;

    const std::string key = core::fileStatKey(wall) + "|" + mode + "|" + accent;
    const std::string cacheDir = core::reiCacheDir();
    const std::string outPath = cacheDir + "/schemes.txt";
    {
        std::ifstream f(outPath);
        std::string firstLine;
        if (f && std::getline(f, firstLine) && core::trim(firstLine) == key) return 0;
    }

    uint32_t seed = 0;
    std::string smartScheme = "scheme-tonal-spot";
    bool smartDark = true;
    const bool useAccent = core::isValidHexColor(accent);
    if (useAccent) {
        seed = hexToArgb(accent);
    } else {
        std::string err;
        if (!extractSourceColor(wall, seed, smartScheme, smartDark, err)) {
            std::fprintf(stderr, "schemes: %s\n", err.c_str());
            return 1;
        }
    }

    const bool isDark = (mode == "smart") ? smartDark : (mode != "light");
    std::ostringstream out;
    out << key << '\n';
    for (const char* kind : kAllSchemes) {
        std::string use = kind;
        if (useAccent && use == "scheme-neutral") use = "scheme-tonal-spot";
        if (use == "scheme-smart") use = useAccent ? "scheme-tonal-spot" : smartScheme;
        std::map<std::string, std::string> roles;
        generateFromArgb(seed, use, isDark, roles);
        out << kind << '|' << roles["primary"] << '|' << roles["secondary"] << '|' << roles["tertiary"] << '\n';
    }

    std::string werr;
    if (!core::atomicWrite(outPath, out.str(), 0644, &werr)) {
        std::fprintf(stderr, "schemes: cannot write %s: %s\n", outPath.c_str(), werr.c_str());
        return 1;
    }
    return 0;
}

int pickAccent(bool asPatternBackground) {
    if (core::findInPath("hyprpicker").empty()) return 1;
    const auto res = core::runCapture({"hyprpicker", "-b", "-f", "hex"}, 60000);
    std::string hex = core::toLower(core::trim(res.stdoutData.substr(0, res.stdoutData.find('\n'))));
    if (!core::isValidHexColor(hex)) return 0;
    core::sendIpc("set accent " + hex);
    if (asPatternBackground) core::sendIpc("set patternBackground " + hex);
    return 0;
}

int runCli(int argc, char** argv) {
    if (argc < 1) {
        std::fputs(
            "usage: rei scheme list [dark|light]\n"
            "       rei scheme validate <file.json>\n"
            "       rei scheme import <file.json>\n"
            "       rei scheme accents <id> [dark|light]\n"
            "       rei scheme apply <wallpaper> [mode] [scheme] [accent] [theme] [primary] [secondary] [tertiary] [sourceImage] [action]\n"
            "       rei scheme previews [dark|light] [#accent]\n"
            "       rei scheme pickaccent [--pattern]\n", stderr);
        return 1;
    }
    const std::string sub = argv[0];
    if (sub == "list") return named_scheme::cmdList(argc > 1 ? argv[1] : "dark");
    if (sub == "validate" && argc > 1) return named_scheme::cmdValidate(argv[1]);
    if (sub == "import" && argc > 1) return named_scheme::cmdImport(argv[1]);
    if (sub == "accents" && argc > 2) return named_scheme::cmdAccents(argv[1], argv[2]);
    if (sub == "previews") return generatePreviews(argc > 1 ? argv[1] : "dark", argc > 2 ? argv[2] : "");
    if (sub == "pickaccent") return pickAccent(argc > 1 && std::string(argv[1]) == "--pattern");
    if (sub == "apply") {
        // Support `rei scheme apply <wallpaper> [mode scheme accent theme p s t src action]`
        // and `rei scheme apply` (uses current wallpaper if omitted).
        ApplyOptions opts;
        opts.wallpaper = (argc > 1) ? argv[1] : core::currentWallpaper();
        if (argc > 2) opts.mode = argv[2];
        if (argc > 3) opts.schemeType = argv[3];
        if (argc > 4) opts.accent = argv[4];
        if (argc > 5) opts.theme = argv[5];
        if (argc > 6) opts.picks[0] = argv[6];
        if (argc > 7) opts.picks[1] = argv[7];
        if (argc > 8) opts.picks[2] = argv[8];
        if (argc > 9) opts.sourceImage = argv[9];
        if (argc > 10) opts.action = argv[10];
        return applyPalette(opts);
    }
    std::fprintf(stderr, "unknown scheme subcommand: %s\n", sub.c_str());
    return 1;
}

} // namespace rei::commands::scheme
