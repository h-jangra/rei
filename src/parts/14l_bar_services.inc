bool barModulesRead(App& app) {
    bool changed = false;
    WeatherData w;
    uint64_t v = 0;
    const bool ok = weatherSvcGet(w, &v);
    App::BarWeather bw;
    if (ok) bw = {true, static_cast<int>(std::lround(w.temp)), w.code, w.day};
    if (bw.ok != app.barWeather.ok || bw.temp != app.barWeather.temp || bw.code != app.barWeather.code || bw.day != app.barWeather.day) { app.barWeather = bw; changed = true; }

    if (changed) measureBarModules(app);
    return changed;
}

bool awinRead(App& app);

void drawClockPanel(App& app);

void barModulesApply(App& app) {
    if (!barModulesRead(app)) return;
    if (inBarLayout(app, "weather")) drawAll(app);
}

void barModulesSync(App& app) {
    const bool daily = app.deskClock.open() && app.cfg.clockStyle == "daily";
    weatherSvcWant(app, inBarLayout(app, "weather") || app.weather.open() || daily);
    weatherSvcConfigure(app);
    if (inBarLayout(app, "activewindow")) awinRead(app);
    barModulesRead(app);
    syncCava(app);
    measureBarModules(app);
}

bool kbdRead(App& app, const std::string& layoutName = "") {  // layoutName: MangoWC's name from a watch line, so no `mmsg` round trip is needed
    const long long cfgSig = mangoConfigSig();
    if (!layoutName.empty() && layoutName == app.kbd.lastInput && cfgSig == app.kbd.lastCfgSig && app.kbd.barW > 0) return false;
    const std::string out = layoutName.empty() ? wmKeyboardsTsv() : wmKeyboardsTsvFromName(layoutName);
    std::vector<std::string> f;
    {
        std::string line = out.substr(0, out.find('\n'));
        std::stringstream ss(line);
        for (std::string part; std::getline(ss, part, '\t');) f.push_back(part);
        while (!line.empty() && f.size() < 5) f.push_back("");
    }
    decltype(app.kbd.list) list;
    int active = 0;
    std::string device;
    if (f.size() >= 5 && !f[1].empty()) {
        device = f[0];
        active = std::atoi(f[3].c_str());
        const auto split = [](const std::string& s) {
            std::vector<std::string> v;
            std::stringstream ss(s);
            for (std::string part; std::getline(ss, part, ',');) v.push_back(part);
            return v;
        };
        const auto codes = split(f[1]);
        std::vector<std::string> variants = split(f[2]);
        variants.resize(codes.size());
        app.kbd.variants = variants;
        const auto& names = kbdRuleNames();
        for (size_t i = 0; i < codes.size(); i++) {
            App::KbdLayout l;
            l.code = codes[i];
            const std::string variant = i < variants.size() ? variants[i] : "";
            const auto byVariant = names.find(codes[i] + "/" + variant), byCode = names.find(codes[i]);
            l.name = !variant.empty() && byVariant != names.end() ? byVariant->second : byCode != names.end() ? byCode->second : codes[i];
            list.push_back(l);
        }
        active = std::clamp(active, 0, std::max(0, static_cast<int>(list.size()) - 1));
        if (!list.empty() && !f[4].empty()) list[active].name = f[4];  // the compositor's own name for the one in use.
    }
    int width = 0, codeW = 0, m3W = 0;
    if (!list.empty()) {
        PangoLayout* layout = measureLayout();
        pango_layout_set_font_description(layout, cachedFontDesc("Sans Bold 10"));
        std::string code = list[active].code;
        for (char& ch : code) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        pango_layout_set_text(layout, code.c_str(), -1);
        int tw = 0, th = 0;
        pango_layout_get_pixel_size(layout, &tw, &th);
        width = 4 + 18 + 4 + tw + 6;
        codeW = tw;
        static PangoFontDescription* m3f = [] {
            PangoFontDescription* d = pango_font_description_from_string("Sans");
            pango_font_description_set_absolute_size(d, 15 * PANGO_SCALE);
            return d;
        }();
        pango_layout_set_font_description(layout, m3f);
        pango_layout_set_text(layout, list[active].code.c_str(), -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        m3W = tw;
    }
    bool changed = list.size() != app.kbd.list.size() || active != app.kbd.active || device != app.kbd.device || width != app.kbd.barW || m3W != app.kbd.m3W;
    for (size_t i = 0; !changed && i < list.size(); i++) changed = list[i].code != app.kbd.list[i].code || list[i].name != app.kbd.list[i].name;
    app.kbd.list = std::move(list);
    app.kbd.active = active;
    app.kbd.device = device;
    app.kbd.barW = width;
    app.kbd.codeW = codeW;
    app.kbd.m3W = m3W;
    app.kbd.lastInput = layoutName;
    app.kbd.lastCfgSig = cfgSig;
    return changed;
}

void kbdSwitch(App& app, int idx) {
    if (idx < 0 || idx >= static_cast<int>(app.kbd.list.size()) || app.kbd.device.empty()) return;
    wmSwitchKeyboard(app.kbd.device, idx);
    app.kbd.active = idx;
}

struct KbdAvail { std::string code, name; };
const std::vector<KbdAvail>& kbdAvailable() {
    static const std::vector<KbdAvail> all = [] {
        std::vector<KbdAvail> out;
        std::ifstream f("/usr/share/X11/xkb/rules/base.lst");
        std::string line, section;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            if (line[0] == '!') { section = line.substr(line.find_first_not_of("! ")); continue; }
            if (section != "layout") continue;
            std::istringstream in(line);
            KbdAvail a;
            in >> a.code;
            std::getline(in, a.name);
            const size_t b = a.name.find_first_not_of(' ');
            if (a.code.empty() || b == std::string::npos) continue;
            a.name = a.name.substr(b);
            out.push_back(std::move(a));
        }
        return out;
    }();
    return all;
}

constexpr int kKbdMaxLayouts = 4;

std::vector<const KbdAvail*> kbdMatches(const App& app, const std::string& query) {
    const auto lower = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    const std::string q = lower(query);
    std::vector<const KbdAvail*> first, rest;
    for (const KbdAvail& a : kbdAvailable()) {
        if (std::any_of(app.kbd.list.begin(), app.kbd.list.end(), [&](const App::KbdLayout& l) { return l.code == a.code; })) continue;
        const std::string name = lower(a.name);
        if (q.empty() || a.code == q || name.rfind(q, 0) == 0) first.push_back(&a);
        else if (a.code.find(q) != std::string::npos || name.find(q) != std::string::npos) rest.push_back(&a);
    }
    first.insert(first.end(), rest.begin(), rest.end());
    if (first.size() > 20) first.resize(20);
    return first;
}

void kbdSetLayouts(App& app, const std::vector<std::string>& codes, const std::vector<std::string>& variants) {
    if (codes.empty()) return;
    const auto join = [](const std::vector<std::string>& v) { std::string s; for (size_t i = 0; i < v.size(); i++) s += (i ? "," : "") + v[i]; return s; };
    std::string variantText = join(variants);
    if (variantText.find_first_not_of(',') == std::string::npos) variantText.clear();
    const std::string script = assetsDir() + "/../scripts/mangoconf.py";
    captureArgv({"python3", script, "--set", "kbLayout", join(codes), "--set", "kbVariant", variantText});
    kbdRead(app);
}

void kbdAdd(App& app, const std::string& code) {
    if (static_cast<int>(app.kbd.list.size()) >= kKbdMaxLayouts) return;
    std::vector<std::string> codes, variants = app.kbd.variants;
    for (const auto& l : app.kbd.list) codes.push_back(l.code);
    codes.push_back(code);
    variants.resize(codes.size());
    kbdSetLayouts(app, codes, variants);
}

void kbdRemove(App& app, int idx) {
    if (app.kbd.list.size() < 2 || idx < 0 || idx >= static_cast<int>(app.kbd.list.size())) return;
    std::vector<std::string> codes, variants = app.kbd.variants;
    for (const auto& l : app.kbd.list) codes.push_back(l.code);
    variants.resize(codes.size());
    codes.erase(codes.begin() + idx);
    variants.erase(variants.begin() + idx);
    kbdSetLayouts(app, codes, variants);
}
