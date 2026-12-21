// The bar layout cache (src/parts/02_layout_data.inc): a layout is reused while its inputs are
// equal, and rebuilt when the bar width, a module width or a widget look changes.
#define main rei_application_main
#include "../../src/main.cpp"
#undef main

namespace {
int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); ++failures; } } while (0)
}

int main() {
    App app;
    app.cfg.layoutLeft = {"clock", "notifications"};
    app.cfg.layoutCenter.clear();
    app.cfg.layoutRight.clear();
    app.clockW = 100;
    Bar bar;
    bar.app = &app;
    bar.width = 800;

    layoutBar(bar);
    CHECK(hasSlot(bar, "clock"));
    CHECK(hasSlot(bar, "notifications"));
    const double notifAt = slotX(bar, "notifications");

    // Nothing changed: the layout is reused as it is.
    bar.slot["sentinel"] = 1;
    layoutBar(bar);
    CHECK(bar.slot.count("sentinel") == 1);

    // A module got narrower: the widget after it moves left.
    app.clockW = 40;
    layoutBar(bar);
    CHECK(bar.slot.count("sentinel") == 0);
    CHECK(slotX(bar, "notifications") < notifAt);

    // The bar got wider: the layout is redone for the new width.
    bar.width = 1200;
    bar.slot["sentinel"] = 1;
    layoutBar(bar);
    CHECK(bar.slot.count("sentinel") == 0);

    // The config changed (applyConfig bumps the revision): the same widths, a new order.
    app.cfg.layoutLeft = {"notifications", "clock"};
    ++g_cfgRevision;
    layoutBar(bar);
    CHECK(slotX(bar, "notifications") < slotX(bar, "clock"));

    // The look cache follows the same revision.
    const std::string look = widgetStyle(app.cfg, "clock");
    app.cfg.barClock = look == "pill" ? "dot" : "pill";
    CHECK(widgetStyle(app.cfg, "clock") == look);  // still cached
    ++g_cfgRevision;
    CHECK(widgetStyle(app.cfg, "clock") != look);

    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::puts("layout: all checks passed");
    return 0;
}
