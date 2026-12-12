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
    CHECK(std::string(tabs[Notes].id) == "notes" && std::string(tabs[Phone].id) == "phone");
}

static void parsing() {
    const Order d = defaults();
    CHECK(permutation(d));
    for (int i = 0; i < Count; i++) CHECK(d[i] == i);
    CHECK(permutation(parseOrder("garbage,,,x")) && parseOrder("garbage,,,x") == d);
    const Order partial = parseOrder("phone,notes");
    CHECK(permutation(partial) && partial[0] == Phone && partial[1] == Notes);
    CHECK(partial[2] == Freeform && partial[3] == Converter);
    const Order dup = parseOrder("notes,notes,freeform,notes");
    CHECK(permutation(dup) && dup[0] == Notes && dup[1] == Freeform);
    const Order empties = parseOrder(",,notes,");
    CHECK(permutation(empties) && empties[0] == Notes);
    CHECK(parseOrder("Notes,PHONE") == d);
    CHECK(parseOrder("notes2,notesx") == d);
    CHECK(permutation(parseOrder(std::string(5000, ',') + "units")));
    const Order old = parseOrder("notes,converter,video,units,timers,stopwatch,reminders");
    CHECK(permutation(old) && old[0] == Notes);
}

static void formatting() {
    CHECK(formatOrder(defaults()).rfind("notes,freeform,converter,", 0) == 0);
    for (const char* list : {"", "phone,notes", "autostart,phone,keybinds,notes", "x,y"}) {
        const std::string once = formatOrder(parseOrder(list));
        CHECK(formatOrder(parseOrder(once)) == once);
        CHECK(parseOrder(once) == parseOrder(list));
    }
    CHECK(formatOrder(parseOrder("phone")).rfind("phone,notes,freeform,", 0) == 0);
}

static void moving() {
    Order o = defaults();
    moveTab(o, 0, 3);
    CHECK(permutation(o) && o[3] == Notes && o[0] == Freeform && o[1] == Converter && o[2] == Video);
    moveTab(o, 3, 0);
    CHECK(o == defaults());
    moveTab(o, 4, 4);
    CHECK(o == defaults());
    moveTab(o, Count - 1, 0);
    CHECK(permutation(o) && o[0] == Phone && o[1] == Notes && o[Count - 1] == Autostart);
    moveTab(o, 0, Count - 1);
    CHECK(o == defaults());
    moveTab(o, 4, 5);
    CHECK(permutation(o) && o[4] == Timers && o[5] == Units);
    for (int from = 0; from < Count; from++)
        for (int to = 0; to < Count; to++) { Order p = defaults(); moveTab(p, from, to); CHECK(permutation(p) && p[to] == from); }
}

static void hidden() {
    CHECK(!isHidden("", "notes"));
    CHECK(isHidden("notes", "notes") && isHidden("converter,notes", "notes") && isHidden("notes,converter", "notes"));
    CHECK(!isHidden("notes2", "notes") && !isHidden("mynotes", "notes") && !isHidden("converter,video", "notes"));
    CHECK(!isHidden("Notes", "notes"));
    CHECK(isHidden("a,,notes", "notes") && !isHidden(",,", "notes"));
    CHECK(!isHidden("notes", ""));
    {
        std::string l;
        appendHidden(l, "notes", true);
        appendHidden(l, "units", false);
        CHECK(l == "notes");
        appendHidden(l, "notes", false);
        CHECK(l == "notes" || l == "");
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
