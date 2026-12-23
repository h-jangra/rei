// Implementation of the StatusNotifierWatcher declared in tray_dbus.h: tracks the registered tray items.
#include "tray_dbus.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WATCH_PATH "/StatusNotifierWatcher"
#define WATCH_IFACE "org.kde.StatusNotifierWatcher"
#define WATCH_IFACE_FDO "org.freedesktop.StatusNotifierWatcher"
#define MAX_ITEMS 64

static sd_bus* g_bus;
static TrayChanged g_changed;
static void* g_ud;
static char* g_items[MAX_ITEMS];
static char* g_ids[MAX_ITEMS];
static char* g_senders[MAX_ITEMS];
static int g_n;
static int g_foreign;

static void notify_changed(void) {
    if (g_changed) g_changed(g_ud);
}

static void remove_at(int i) {
    free(g_items[i]);
    free(g_ids[i]);
    free(g_senders[i]);
    for (int j = i; j + 1 < g_n; j++) {
        g_items[j] = g_items[j + 1];
        g_ids[j] = g_ids[j + 1];
        g_senders[j] = g_senders[j + 1];
    }
    g_n--;
}

static int format_item(const char* arg, const char* sender, char* entry, size_t entry_cap, char* item_id, size_t id_cap) {
    if (!arg || !*arg) return -1;
    if (arg[0] == '/') {
        if (!sender || !*sender) return -1;
        snprintf(entry, entry_cap, "%s|%s", sender, arg);
        snprintf(item_id, id_cap, "%s%s", sender, arg);
        return 0;
    }
    const char* slash = strchr(arg, '/');
    if (slash) {
        snprintf(entry, entry_cap, "%.*s|%s", (int)(slash - arg), arg, slash);
        snprintf(item_id, id_cap, "%s", arg);
    } else {
        snprintf(entry, entry_cap, "%s|/StatusNotifierItem", arg);
        snprintf(item_id, id_cap, "%s", arg);
    }
    return 0;
}

static int sender_owns_entry(const char* entry, const char* sender) {
    if (!entry || !sender || !*sender) return 0;
    const char* sep = strchr(entry, '|');
    size_t svc_len = sep ? (size_t)(sep - entry) : strlen(entry);
    if (svc_len == 0) return 0;
    if (entry[0] == ':') return strlen(sender) == svc_len && strncmp(entry, sender, svc_len) == 0;
    if (!g_bus || svc_len >= 256) return 0;
    char service[256];
    memcpy(service, entry, svc_len);
    service[svc_len] = '\0';
    sd_bus_creds* creds = NULL;
    if (sd_bus_get_name_creds(g_bus, service, SD_BUS_CREDS_UNIQUE_NAME, &creds) < 0 || !creds) return 0;
    const char* owner = NULL;
    int owns = sd_bus_creds_get_unique_name(creds, &owner) >= 0 && owner && strcmp(owner, sender) == 0;
    sd_bus_creds_unref(creds);
    return owns;
}

static void add_or_refresh_item(const char* entry, const char* item_id, const char* sender, int emit_signal) {
    int known = -1;
    for (int i = 0; i < g_n; i++) {
        if (!strcmp(g_items[i], entry)) { known = i; break; }
    }
    if (known >= 0) {
        if (sender && *sender && (!g_senders[known] || !*g_senders[known] || sender_owns_entry(entry, sender))) {
            if (!g_senders[known] || strcmp(g_senders[known], sender) != 0) {
                free(g_senders[known]);
                g_senders[known] = strdup(sender);
            }
        }
        notify_changed();
        return;
    }
    if (g_n >= MAX_ITEMS) return;
    g_items[g_n] = strdup(entry);
    g_ids[g_n] = strdup(item_id);
    g_senders[g_n] = strdup(sender ? sender : "");
    g_n++;
    if (emit_signal && g_bus) {
        sd_bus_emit_signal(g_bus, WATCH_PATH, WATCH_IFACE, "StatusNotifierItemRegistered", "s", item_id);
        sd_bus_emit_signal(g_bus, WATCH_PATH, WATCH_IFACE_FDO, "StatusNotifierItemRegistered", "s", item_id);
    }
    notify_changed();
}

static int on_register_item(sd_bus_message* m, void* ud, sd_bus_error* err) {
    (void)ud;
    (void)err;
    const char* arg = NULL;
    if (sd_bus_message_read(m, "s", &arg) < 0) return sd_bus_reply_method_return(m, "");
    const char* sender = sd_bus_message_get_sender(m);
    char entry[512], item_id[512];
    if (format_item(arg, sender, entry, sizeof entry, item_id, sizeof item_id) == 0) {
        add_or_refresh_item(entry, item_id, sender, 1);
    }
    return sd_bus_reply_method_return(m, "");
}

static int on_register_host(sd_bus_message* m, void* ud, sd_bus_error* err) {
    (void)ud;
    (void)err;
    return sd_bus_reply_method_return(m, "");
}

static int get_items(sd_bus* bus, const char* path, const char* iface, const char* prop, sd_bus_message* reply, void* ud, sd_bus_error* err) {
    (void)bus; (void)path; (void)iface; (void)prop; (void)ud; (void)err;
    int r = sd_bus_message_open_container(reply, 'a', "s");
    if (r < 0) return r;
    for (int i = 0; i < g_n; i++) {
        r = sd_bus_message_append(reply, "s", g_ids[i]);
        if (r < 0) return r;
    }
    return sd_bus_message_close_container(reply);
}

static int get_host_registered(sd_bus* bus, const char* path, const char* iface, const char* prop, sd_bus_message* reply, void* ud, sd_bus_error* err) {
    (void)bus; (void)path; (void)iface; (void)prop; (void)ud; (void)err;
    return sd_bus_message_append(reply, "b", 1);
}

static int get_version(sd_bus* bus, const char* path, const char* iface, const char* prop, sd_bus_message* reply, void* ud, sd_bus_error* err) {
    (void)bus; (void)path; (void)iface; (void)prop; (void)ud; (void)err;
    return sd_bus_message_append(reply, "i", 0);
}

static const sd_bus_vtable kVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("RegisterStatusNotifierItem", "s", "", on_register_item, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RegisterStatusNotifierHost", "s", "", on_register_host, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("RegisteredStatusNotifierItems", "as", get_items, 0, 0),
    SD_BUS_PROPERTY("IsStatusNotifierHostRegistered", "b", get_host_registered, 0, 0),
    SD_BUS_PROPERTY("ProtocolVersion", "i", get_version, 0, 0),
    SD_BUS_SIGNAL("StatusNotifierItemRegistered", "s", 0),
    SD_BUS_SIGNAL("StatusNotifierItemUnregistered", "s", 0),
    SD_BUS_SIGNAL("StatusNotifierHostRegistered", "", 0),
    SD_BUS_VTABLE_END};

static void scan_names(void) {
    char** names = NULL;
    if (sd_bus_list_names(g_bus, &names, NULL) >= 0 && names) {
        for (char** n = names; *n; n++) {
            if ((!strncmp(*n, "org.kde.StatusNotifierItem-", 27) || !strncmp(*n, "org.freedesktop.StatusNotifierItem-", 35)) && g_n < MAX_ITEMS) {
                char entry[512], item_id[512];
                if (format_item(*n, NULL, entry, sizeof entry, item_id, sizeof item_id) == 0) {
                    int known = 0;
                    for (int i = 0; i < g_n; i++) if (!strcmp(g_items[i], entry)) known = 1;
                    if (!known) {
                        g_items[g_n] = strdup(entry);
                        g_ids[g_n] = strdup(item_id);
                        g_senders[g_n] = strdup("");
                        g_n++;
                    }
                }
            }
            free(*n);
        }
        free(names);
    }
}

static void foreign_sync(void) {
    char** list = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    if (sd_bus_get_property_strv(g_bus, WATCH_IFACE, WATCH_PATH, WATCH_IFACE, "RegisteredStatusNotifierItems", &err, &list) < 0) {
        sd_bus_error_free(&err);
        return;
    }
    while (g_n > 0) remove_at(g_n - 1);
    for (char** it = list; it && *it; it++) {
        if (g_n < MAX_ITEMS && (*it)[0] != '/') {
            char entry[512], item_id[512];
            if (format_item(*it, NULL, entry, sizeof entry, item_id, sizeof item_id) == 0) {
                g_items[g_n] = strdup(entry);
                g_ids[g_n] = strdup(item_id);
                g_senders[g_n] = strdup("");
                g_n++;
            }
        }
        free(*it);
    }
    free(list);
    scan_names();
}

static int on_foreign_signal(sd_bus_message* m, void* ud, sd_bus_error* err) {
    (void)m; (void)ud; (void)err;
    foreign_sync();
    notify_changed();
    return 0;
}

static int on_name_owner(sd_bus_message* m, void* ud, sd_bus_error* err) {
    (void)ud;
    (void)err;
    const char *name = NULL, *oldo = NULL, *newo = NULL;
    if (sd_bus_message_read(m, "sss", &name, &oldo, &newo) < 0) return 0;
    if (!newo || newo[0]) return 0;
    if (g_foreign && !strcmp(name, WATCH_IFACE)) {
        if (sd_bus_request_name(g_bus, WATCH_IFACE, 0) >= 0) {
            g_foreign = 0;
            sd_bus_request_name(g_bus, WATCH_IFACE_FDO, 0);
            sd_bus_emit_signal(g_bus, WATCH_PATH, WATCH_IFACE, "StatusNotifierHostRegistered", "");
            sd_bus_emit_signal(g_bus, WATCH_PATH, WATCH_IFACE_FDO, "StatusNotifierHostRegistered", "");
            notify_changed();
        }
        return 0;
    }
    int changed = 0;
    size_t nlen = strlen(name);
    for (int i = g_n - 1; i >= 0; i--) {
        const char* bar = strchr(g_items[i], '|');
        size_t len = bar ? (size_t)(bar - g_items[i]) : strlen(g_items[i]);
        int bus_match = nlen == len && !strncmp(name, g_items[i], len);
        int sender_match = g_senders[i] && g_senders[i][0] && !strcmp(name, g_senders[i]);
        if (bus_match || sender_match) {
            sd_bus_emit_signal(g_bus, WATCH_PATH, WATCH_IFACE, "StatusNotifierItemUnregistered", "s", g_ids[i]);
            sd_bus_emit_signal(g_bus, WATCH_PATH, WATCH_IFACE_FDO, "StatusNotifierItemUnregistered", "s", g_ids[i]);
            remove_at(i);
            changed = 1;
        }
    }
    if (changed) notify_changed();
    return 0;
}

// Item signals (NewIcon, NewStatus, NewTitle, PropertiesChanged, ...) make the shell read the items again.
static int on_item_signal(sd_bus_message* m, void* ud, sd_bus_error* err) {
    (void)m; (void)ud; (void)err;
    notify_changed();
    return 0;
}

int traywatch_start(sd_bus* bus, TrayChanged changed, void* userdata) {
    g_bus = bus;
    g_changed = changed;
    g_ud = userdata;
    int r = sd_bus_add_object_vtable(bus, NULL, WATCH_PATH, WATCH_IFACE, kVtable, NULL);
    if (r < 0) return r;
    sd_bus_add_object_vtable(bus, NULL, WATCH_PATH, WATCH_IFACE_FDO, kVtable, NULL);
    r = sd_bus_request_name(bus, WATCH_IFACE, 0);
    g_foreign = r < 0;
    sd_bus_request_name(bus, WATCH_IFACE_FDO, 0);
    char host[128];
    snprintf(host, sizeof host, "org.kde.StatusNotifierHost-%d", (int)getpid());
    sd_bus_request_name(bus, host, 0);
    sd_bus_match_signal(bus, NULL, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged", on_name_owner, NULL);
    sd_bus_add_match(bus, NULL, "type='signal',interface='org.kde.StatusNotifierItem'", on_item_signal, NULL);
    sd_bus_add_match(bus, NULL, "type='signal',interface='org.freedesktop.StatusNotifierItem'", on_item_signal, NULL);
    sd_bus_add_match(bus, NULL, "type='signal',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged',arg0='org.kde.StatusNotifierItem'", on_item_signal, NULL);
    sd_bus_add_match(bus, NULL, "type='signal',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged',arg0='org.freedesktop.StatusNotifierItem'", on_item_signal, NULL);
    if (g_foreign) {
        sd_bus_call_method(bus, WATCH_IFACE, WATCH_PATH, WATCH_IFACE, "RegisterStatusNotifierHost", NULL, NULL, "s", host);
        foreign_sync();
        sd_bus_match_signal(bus, NULL, WATCH_IFACE, WATCH_PATH, WATCH_IFACE, "StatusNotifierItemRegistered", on_foreign_signal, NULL);
        sd_bus_match_signal(bus, NULL, WATCH_IFACE, WATCH_PATH, WATCH_IFACE, "StatusNotifierItemUnregistered", on_foreign_signal, NULL);
    } else {
        scan_names();
    }
    sd_bus_emit_signal(bus, WATCH_PATH, WATCH_IFACE, "StatusNotifierHostRegistered", "");
    sd_bus_emit_signal(bus, WATCH_PATH, WATCH_IFACE_FDO, "StatusNotifierHostRegistered", "");
    return 0;
}

int traywatch_count(void) { return g_n; }
const char* traywatch_item(int i) { return i >= 0 && i < g_n ? g_items[i] : NULL; }
