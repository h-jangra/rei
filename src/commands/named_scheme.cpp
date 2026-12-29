#include "commands/named_scheme.h"
#include "core/filesystem.h"
#include "core/json.h"
#include "fileutil.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <set>

namespace fs = std::filesystem;

namespace rei::commands::named_scheme {

namespace {

constexpr const char* kSurfaceKeys[] = {
    "surface_dim", "surface", "surface_bright",
    "surface_container_lowest", "surface_container_low", "surface_container",
    "surface_container_high", "surface_container_highest",
    "on_surface", "on_surface_variant", "outline", "outline_variant",
    "error", "on_accent"
};

constexpr const char* kColorJsonKeys[] = {
    "background", "error", "error_container", "inverse_on_surface", "inverse_primary",
    "inverse_surface", "on_background", "on_error", "on_error_container",
    "on_primary", "on_primary_container", "on_primary_fixed", "on_primary_fixed_variant",
    "on_secondary", "on_secondary_container", "on_secondary_fixed", "on_secondary_fixed_variant",
    "on_surface", "on_surface_variant", "on_tertiary", "on_tertiary_container",
    "on_tertiary_fixed", "on_tertiary_fixed_variant", "outline", "outline_variant",
    "primary", "primary_container", "primary_fixed", "primary_fixed_dim",
    "scrim", "secondary", "secondary_container", "secondary_fixed", "secondary_fixed_dim",
    "shadow", "surface", "surface_bright", "surface_container", "surface_container_high",
    "surface_container_highest", "surface_container_low", "surface_container_lowest",
    "surface_dim", "surface_tint", "surface_variant",
    "tertiary", "tertiary_container", "tertiary_fixed", "tertiary_fixed_dim"
};

std::string mixHex(const std::string& a, const std::string& b, double t) {
    auto parse = [](const std::string& h, int& r, int& g, int& bl) {
        const unsigned v = static_cast<unsigned>(std::strtoul(h.c_str() + 1, nullptr, 16));
        r = (v >> 16) & 0xff;
        g = (v >> 8) & 0xff;
        bl = v & 0xff;
    };
    int r1 = 0, g1 = 0, b1 = 0, r2 = 0, g2 = 0, b2 = 0;
    parse(a, r1, g1, b1);
    parse(b, r2, g2, b2);
    auto clamp255 = [](double v) { return std::clamp(static_cast<int>(std::llround(v)), 0, 255); };
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x",
                  clamp255(r1 + (r2 - r1) * t),
                  clamp255(g1 + (g2 - g1) * t),
                  clamp255(b1 + (b2 - b1) * t));
    return buf;
}

bool validateJson(const core::json::Value& root, ThemeData* outData, std::vector<std::string>& errors) {
    errors.clear();
    if (!root.isObject()) {
        errors.push_back("the file is not a JSON object");
        return false;
    }
    const core::json::Value* nameVal = root.get("name");
    if (!nameVal || !nameVal->isString() || core::trim(nameVal->asString()).empty()) {
        errors.push_back("\"name\" must be a non-empty string");
    }

    std::set<std::string> accentNames[2];
    const char* modeNames[2] = {"dark", "light"};
    for (int m = 0; m < 2; ++m) {
        const core::json::Value* block = root.get(modeNames[m]);
        if (!block || !block->isObject()) {
            errors.push_back(std::string("\"") + modeNames[m] + "\" block is missing");
            continue;
        }
        for (const char* key : kSurfaceKeys) {
            const core::json::Value* v = block->get(key);
            if (!v || !v->isString() || !core::isValidHexColor(v->asString())) {
                errors.push_back(std::string(modeNames[m]) + "." + key + " must be a hex color like \"#1e1e2e\"");
            } else if (outData) {
                outData->surface[m][key] = v->asString();
            }
        }
        const core::json::Value* acc = block->get("accents");
        if (!acc || !acc->isObject() || acc->asObject().empty()) {
            errors.push_back(std::string(modeNames[m]) + ".accents must list at least one accent color");
            continue;
        }
        for (const auto& [k, v] : acc->asObject()) {
            accentNames[m].insert(k);
            if (!v.isString() || !core::isValidHexColor(v.asString())) {
                errors.push_back(std::string(modeNames[m]) + ".accents." + k + " must be a hex color");
            } else if (outData) {
                outData->accents[m][k] = v.asString();
            }
        }
    }

    const core::json::Value* defs = root.get("defaults");
    if (!defs || !defs->isObject()) {
        errors.push_back("\"defaults\" must set primary, secondary and tertiary accent names");
    } else {
        const char* slots[3] = {"primary", "secondary", "tertiary"};
        for (int s = 0; s < 3; ++s) {
            const core::json::Value* dv = defs->get(slots[s]);
            const std::string dname = (dv && dv->isString()) ? dv->asString() : "";
            for (int m = 0; m < 2; ++m) {
                if (!accentNames[m].count(dname)) {
                    errors.push_back(std::string("defaults.") + slots[s] + " \"" + dname +
                                     "\" is not an accent in " + modeNames[m] + ".accents");
                }
            }
            if (outData) outData->defaults[s] = dname;
        }
    }

    if (outData && nameVal && nameVal->isString()) outData->name = nameVal->asString();
    return errors.empty();
}

std::string sanitizeStem(const std::string& raw) {
    std::string out;
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '_' || c == '-') out += static_cast<char>(c);
        else out += '_';
    }
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    return out.empty() ? "theme" : out;
}

} // namespace

bool validateFile(const std::string& path, ThemeData* outData, std::vector<std::string>& errors) {
    errors.clear();
    const std::string content = readFile(path, 2 * 1024 * 1024);
    if (content.empty()) {
        errors.push_back("cannot read JSON: file missing or empty");
        return false;
    }
    core::json::Value root;
    std::string perr;
    if (!core::json::parse(content, root, &perr)) {
        errors.push_back("cannot read JSON: " + perr);
        return false;
    }
    if (outData) outData->filePath = path;
    return validateJson(root, outData, errors);
}

std::map<std::string, ThemeData> discover() {
    std::map<std::string, ThemeData> found;
    const std::pair<const char*, std::string> sources[] = {
        {"builtin", core::reiSchemesDir()},
        {"user", core::reiThemesDir()}
    };
    for (const auto& [src, dir] : sources) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            if (e.is_regular_file(ec) && e.path().extension() == ".json") files.push_back(e.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& fp : files) {
            const std::string stem = fp.stem().string();
            if (!stem.empty() && stem[0] == '_') continue;
            ThemeData data;
            std::vector<std::string> errs;
            if (!validateFile(fp.string(), &data, errs)) {
                std::fprintf(stderr, "[named_scheme] skipping %s:", fp.c_str());
                for (size_t i = 0; i < errs.size(); ++i)
                    std::fprintf(stderr, "%s %s", i ? ";" : "", errs[i].c_str());
                std::fputc('\n', stderr);
                continue;
            }
            data.id = stem;
            data.source = src;
            found[stem] = std::move(data);
        }
    }
    return found;
}

std::map<std::string, std::string> computeRoles(const ThemeData& theme,
                                                const std::string& mode,
                                                const std::vector<std::string>& picks) {
    const int m = (mode == "light") ? 1 : 0;
    std::map<std::string, std::string> r = theme.surface[m];
    const auto& acc = theme.accents[m];

    const char* slots[3] = {"primary", "secondary", "tertiary"};
    for (int i = 0; i < 3; ++i) {
        std::string chosen = theme.defaults[i];
        if (i < static_cast<int>(picks.size()) && !picks[i].empty() && acc.count(picks[i])) {
            chosen = picks[i];
        }
        auto it = acc.find(chosen);
        if (it != acc.end()) r[slots[i]] = it->second;
    }

    const std::string onAccent = r["on_accent"];
    r.erase("on_accent");
    const std::string surface = r["surface"];
    const std::string onSurface = r["on_surface"];
    const double amount = (m == 0) ? 0.30 : 0.22;

    for (const char* n : {"primary", "secondary", "tertiary", "error"}) {
        const std::string ns(n);
        const std::string a = r[ns];
        r["on_" + ns] = onAccent;
        r[ns + "_container"] = mixHex(surface, a, amount);
        r["on_" + ns + "_container"] = onSurface;
        if (ns != "error") {
            r[ns + "_fixed"] = a;
            r[ns + "_fixed_dim"] = mixHex(a, surface, 0.25);
            r["on_" + ns + "_fixed"] = onAccent;
            r["on_" + ns + "_fixed_variant"] = mixHex(onAccent, a, 0.30);
        }
    }

    r["background"] = surface;
    r["on_background"] = onSurface;
    r["surface_variant"] = r["surface_container_high"];
    r["surface_tint"] = r["primary"];
    r["inverse_surface"] = onSurface;
    r["inverse_on_surface"] = surface;
    r["inverse_primary"] = mixHex(r["primary"], surface, 0.45);
    r["shadow"] = "#000000";
    r["scrim"] = "#000000";
    r["source_color"] = r["primary"];
    return r;
}

std::string formatColorsJson(const std::map<std::string, std::string>& roles) {
    core::json::Object obj;
    for (const char* key : kColorJsonKeys) {
        auto it = roles.find(key);
        if (it != roles.end()) obj[key] = it->second;
    }
    return core::json::stringify(core::json::Value(std::move(obj)), true) + "\n";
}

int cmdList(const std::string& mode) {
    const std::string m = (mode == "light") ? "light" : "dark";
    for (const auto& [id, theme] : discover()) {
        auto r = computeRoles(theme, m);
        std::string name = theme.name;
        std::replace(name.begin(), name.end(), '\t', ' ');
        std::printf("%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n",
                    id.c_str(), name.c_str(), theme.source.c_str(),
                    r["surface"].c_str(), r["surface_container"].c_str(),
                    r["surface_container_high"].c_str(), r["on_surface"].c_str(),
                    r["primary"].c_str(), r["secondary"].c_str(), r["tertiary"].c_str());
    }
    return 0;
}

int cmdValidate(const std::string& filePath) {
    std::vector<std::string> errs;
    if (!validateFile(filePath, nullptr, errs)) {
        for (const auto& e : errs) std::fprintf(stderr, "%s\n", e.c_str());
        return 1;
    }
    std::puts("OK");
    return 0;
}

int cmdImport(const std::string& filePath) {
    std::vector<std::string> errs;
    if (!validateFile(filePath, nullptr, errs)) {
        for (const auto& e : errs) std::printf("%s\n", e.c_str());
        return 1;
    }
    const std::string stem = sanitizeStem(fs::path(filePath).stem().string());
    const std::string content = readFile(filePath, 2 * 1024 * 1024);
    std::string werr;
    if (!core::atomicWrite(core::reiThemesDir() + "/" + stem + ".json", content, 0644, &werr)) {
        std::fprintf(stderr, "cannot import theme: %s\n", werr.c_str());
        return 1;
    }
    std::puts(stem.c_str());
    return 0;
}

int cmdAccents(const std::string& id, const std::string& mode) {
    const auto found = discover();
    auto it = found.find(id);
    if (it == found.end()) return 1;
    const int m = (mode == "light") ? 1 : 0;
    for (const auto& [name, hex] : it->second.accents[m]) {
        std::printf("%s\t%s\n", name.c_str(), hex.c_str());
    }
    std::printf("@defaults\t%s\t%s\t%s\n",
                it->second.defaults[0].c_str(),
                it->second.defaults[1].c_str(),
                it->second.defaults[2].c_str());
    return 0;
}

int cmdApply(const std::string& id,
             const std::string& mode,
             const std::vector<std::string>& picks,
             const std::string& outOverride) {
    const auto found = discover();
    auto it = found.find(id);
    if (it == found.end()) {
        std::fprintf(stderr, "unknown or invalid theme '%s'\n", id.c_str());
        return 1;
    }
    const auto roles = computeRoles(it->second, mode == "light" ? "light" : "dark", picks);
    for (const char* key : kColorJsonKeys) {
        auto rit = roles.find(key);
        if (rit == roles.end() || !core::isValidHexColor(rit->second)) {
            std::fprintf(stderr, "the theme produced invalid color for: %s\n", key);
            return 1;
        }
    }
    const std::string out = formatColorsJson(roles);
    std::string target = outOverride;
    if (target.empty()) {
        if (const char* env = std::getenv("REI_COLORS_OUT"); env && *env) target = env;
        else target = core::reiGeneratedDir() + "/colors.json";
    }
    std::string werr;
    if (!core::atomicWrite(target, out, 0644, &werr)) {
        std::fprintf(stderr, "cannot write %s: %s\n", target.c_str(), werr.c_str());
        return 1;
    }
    return 0;
}

int runCli(int argc, char** argv) {
    if (argc < 1) {
        std::fputs("usage: rei named-scheme --list [dark|light] | --validate FILE | --import FILE | --accents ID MODE | --apply ID MODE [PRIMARY [SECONDARY [TERTIARY]]]\n", stderr);
        return 1;
    }
    const std::string cmd = argv[0];
    if (cmd == "--list" || cmd == "list") {
        return cmdList(argc > 1 ? argv[1] : "dark");
    }
    if ((cmd == "--validate" || cmd == "validate") && argc > 1) {
        return cmdValidate(argv[1]);
    }
    if ((cmd == "--import" || cmd == "import") && argc > 1) {
        return cmdImport(argv[1]);
    }
    if ((cmd == "--accents" || cmd == "accents") && argc > 2) {
        return cmdAccents(argv[1], argv[2]);
    }
    if ((cmd == "--apply" || cmd == "apply") && argc > 2) {
        std::vector<std::string> picks;
        for (int i = 3; i < argc && i < 6; ++i) picks.emplace_back(argv[i]);
        return cmdApply(argv[1], argv[2], picks);
    }
    std::fputs("usage: rei named-scheme --list [dark|light] | --validate FILE | --import FILE | --accents ID MODE | --apply ID MODE [PRIMARY [SECONDARY [TERTIARY]]]\n", stderr);
    return 1;
}

} // namespace rei::commands::named_scheme
