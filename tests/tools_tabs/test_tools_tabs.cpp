// The order and visibility of the Tools tabs (src/tools_tabs.h): reading and writing the saved order, moving a tab, hidden ids.
#include "../../src/tools_tabs.h"

#include <cstdio>
#include <set>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace tools_tabs;

static bool permutation(const Order& o) {
    std::set<int> seen(o.begin(), o.end());
    return seen.size() == static_cast<size_t>(Count) && *seen.begin() == 0 && *seen.rbegin() == Count - 1;
}
static Order defaults() { return parseOrder(""); }

static void table() {
    static_assert(tabs.size() == Count, "one entry for every tab");
    std::set<std::string> ids;
    for (const TabInfo& t : tabs) {
        const std::string id = t.id;
        CHECK(!id.empty() && id.find(',') == std::string::npos && id.find(' ') == std::string::npos);
        CHECK(ids.insert(id).second);
        CHECK(t.label && *t.label);
    }
    CHECK(std::string(tabs[Freeform].id) == "freeform" && std::string(tabs[Phone].id) == "phone");
}

static void parsing() {
    const Order d = defaults();
    CHECK(permutation(d));
    for (int i = 0; i < Count; i++) CHECK(d[i] == i);
    CHECK(permutation(parseOrder("garbage,,,x")) && parseOrder("garbage,,,x") == d);
    const Order partial = parseOrder("phone,freeform");
    CHECK(permutation(partial) && partial[0] == Phone && partial[1] == Freeform);
    CHECK(partial[2] == Timers && partial[3] == Stopwatch);
    const Order dup = parseOrder("freeform,freeform,timers,freeform");
    CHECK(permutation(dup) && dup[0] == Freeform && dup[1] == Timers);
    const Order empties = parseOrder(",,freeform,");
    CHECK(permutation(empties) && empties[0] == Freeform);
    CHECK(parseOrder("Freeform,PHONE") == d);
    CHECK(parseOrder("freeform2,freeformx") == d);
    CHECK(permutation(parseOrder(std::string(5000, ',') + "timers")));
    const Order old = parseOrder("notes,converter,video,timers,stopwatch,reminders");
    CHECK(permutation(old) && old[0] == Timers);
}

static void formatting() {
    CHECK(formatOrder(defaults()).rfind("freeform,timers,stopwatch,", 0) == 0);
    for (const char* list : {"", "phone,freeform", "autostart,phone,keybinds,freeform", "x,y"}) {
        const std::string once = formatOrder(parseOrder(list));
        CHECK(formatOrder(parseOrder(once)) == once);
        CHECK(parseOrder(once) == parseOrder(list));
    }
    CHECK(formatOrder(parseOrder("phone")).rfind("phone,freeform,timers,", 0) == 0);
}

static void moving() {
    Order o = defaults();
    moveTab(o, 0, 3);
    CHECK(permutation(o) && o[3] == Freeform && o[0] == Timers && o[1] == Stopwatch && o[2] == Reminders);
    moveTab(o, 3, 0);
    CHECK(o == defaults());
    moveTab(o, 4, 4);
    CHECK(o == defaults());
    moveTab(o, Count - 1, 0);
    CHECK(permutation(o) && o[0] == Phone && o[1] == Freeform && o[Count - 1] == Autostart);
    moveTab(o, 0, Count - 1);
    CHECK(o == defaults());
    moveTab(o, 2, 3);
    CHECK(permutation(o) && o[2] == Reminders && o[3] == Stopwatch);
    for (int from = 0; from < Count; from++)
        for (int to = 0; to < Count; to++) { Order p = defaults(); moveTab(p, from, to); CHECK(permutation(p) && p[to] == from); }
}

static void hidden() {
    CHECK(!isHidden("", "freeform"));
    CHECK(isHidden("freeform", "freeform") && isHidden("converter,freeform", "freeform") && isHidden("freeform,converter", "freeform"));
    CHECK(!isHidden("freeform2", "freeform") && !isHidden("myfreeform", "freeform") && !isHidden("converter,video", "freeform"));
    CHECK(!isHidden("Freeform", "freeform"));
    CHECK(isHidden("a,,freeform", "freeform") && !isHidden(",,", "freeform"));
    CHECK(!isHidden("freeform", ""));
    {
        std::string l;
        appendHidden(l, "freeform", true);
        appendHidden(l, "units", false);
        CHECK(l == "freeform");
        appendHidden(l, "freeform", false);
        CHECK(l == "freeform" || l == "");
    }
}

int main() {
    table();
    parsing();
    formatting();
    moving();
    hidden();
    std::printf("%d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
