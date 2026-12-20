// Software: the software store of the shell. A window of its own (a separate program, like Player, Files, Text, Images and Videos): apps from Flathub,
// packages of the pacman repositories, of the Void Linux (xbps) repositories and (when you switch it on in its settings) the AUR, found in one place, with their updates. No toolkit.
//   rei-software     the window; the sources are chosen in its own Settings tab
#include "../wheel.h"
#include <cairo.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#ifdef SOFTWARE_HAVE_JXL
#include <jxl/decode.h>
#endif
#include <librsvg/rsvg.h>
#include <locale.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <pty.h>
#include <termios.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../elastic.h"
#include "../hidpi.h"
#include "../uimetric.h"
#include "../icontheme.h"
#include "../shellfont.h"
#include "cursor-shape-v1-client-protocol.h"
#include "model.h"
#include "txn.h"
#include "xdg-shell-client-protocol.h"

namespace {
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
using sw::Pkg;
using sw::Source;

#include "../gui/draw.h"
#include "../gui/proc.h"

constexpr int kDefaultW = 1100, kDefaultH = 760, kMinW = 720, kMinH = 520;
constexpr int kPopupW = 560, kPopupH = 230;  // --update: the System Update dialog alone
constexpr int kTxnPopupW = 860, kTxnPopupH = 640;  // ... and the transaction dialog over it
constexpr double kPad = 16, kHead = 44, kTabsY = 76, kTabH = 36, kContentY = 126;

enum Id { None, BtnSettings, BtnHelp, BtnClose, SearchBox, SearchClear, TabBtn, FilterBtn, SortBtn, CatBtn, Card, HeroCard, ToggleBtn, AurHelperBtn, DialogClose, DialogMain, DialogSecond, DialogThird, PackageWebsite, AurPageLink, AurConfirm, AurRetry,
          AurCopy, UpdateAll, UpdateWithAur, Refresh, SyncBtn, TransactionDetails, TransactionClose, TransactionYes, TransactionNo, TransactionSend, Scrim, Content };
struct Hit { Rect r; int id, arg; };
#include "../gui/pageslide.h"
enum class AurAction { Install, Update, Rebuild };
enum class PkgbuildCopy { Ready, Pending, Copied, Failed };
enum class Tab { Discover = 0, Installed = 1, Updates = 2, Settings = 3 };

struct Buffer {
    hidpi::Frame frame;
    wl_buffer* buffer = nullptr;
    bool busy = false;
    void clear() {
        if (buffer) wl_buffer_destroy(buffer);
        hidpi::abandon(frame);
        buffer = nullptr;
        busy = false;
    }
};

struct Job { std::string kind; Pkg pkg; };  // kind: install, remove, update

struct App {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wl_seat* seat = nullptr;
    wl_pointer* pointer = nullptr;
    wl_keyboard* keyboard = nullptr;
    xdg_wm_base* wm = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_fractional_scale_manager_v1* fscaleMgr = nullptr;
    wp_cursor_shape_manager_v1* cursorMgr = nullptr;
    wp_cursor_shape_device_v1* cursorDev = nullptr;
    uint32_t enterSerial = 0;
    int cursorShape = -1;
    wl_surface* surface = nullptr;
    xdg_surface* xsurface = nullptr;
    xdg_toplevel* toplevel = nullptr;
    wl_callback* frameCallback = nullptr;
    hidpi::SurfaceScale scale;
    Buffer buffers[3];
    int width = kDefaultW, height = kDefaultH;
    bool configured = false, running = true, dirty = true;

    xkb_context* xkbCtx = nullptr;
    xkb_keymap* xkbMap = nullptr;
    xkb_state* xkbState = nullptr;
    xkb_compose_table* composeTable = nullptr;
    xkb_compose_state* composeState = nullptr;
    int kbRate = 25, kbDelay = 500;
    uint32_t repeatKey = 0;
    Clock::time_point repeatAt;

    double px = 0, py = 0;
    bool inside = false;
    int hoverId = None, hoverArg = 0;
    std::vector<Hit> hits;
    PageSlide slide;  // the change of page (Discover, Installed, Updates, Settings)

    // What the user chose (Settings tab, kept in software.txt).
    bool useFlatpak = true, usePacman = true, useAur = false, showFeatured = true, useXbps = true;
    bool haveFlatpak = false, havePacman = false, haveXbps = false;
    bool haveYay = false, haveParu = false;
    std::string aurHelperPreference = "auto";
    std::string aurHelper;  // active helper, empty when neither is available
    uint64_t aurLoadSerial = 0;

    // What the tools told us.
    std::vector<Pkg> catalog, flatpakInstalled, pacmanInstalled, aurInstalled, updFlatpak, updPacman, updAur;
    std::vector<Pkg> xbpsInstalled, updXbps;
    std::vector<Pkg> pacmanCatalog, aurCatalog, xbpsCatalog;
    bool loadingPacmanCatalog = false, loadingAurCatalog = false, loadingXbpsCatalog = false;
    std::map<std::string, std::string> remoteInst;  // flatpak remote -> installation
    bool loadingFlatpak = false, loadingPacman = false, loadingAur = false, loadingXbps = false;
    bool loadedFlatpak = false, loadedPacman = false, loadedAur = false, loadedXbps = false;
    std::string updatesNote;
    // Searching.
    std::string query;
    size_t cursor = 0;
    Clock::time_point queryAt{};
    bool queryPending = false;
    uint64_t searchSerial = 0;
    std::string searchedQuery;
    std::vector<Pkg> searchPacman, searchAur, searchXbps;
    bool searchingPacman = false, searchingAur = false, searchingXbps = false;

    // What is shown.
    Tab tab = Tab::Discover;
    int filter = 0;     // 0 all, 1 flatpak, 2 pacman, 3 aur, 4 xbps
    int sortMode = 0;   // 0 name, 1 size
    int category = 0;
    std::vector<Pkg> shown;  // the packages of the cards drawn in this frame (a click on a card says which by its number)
    Elastic band;
    double contentMax = 0;
    std::map<std::string, cairo_surface_t*> icons;
    int iconBudget = 0;

    // The dialog of one package, and the other dialogs.
    bool detailOpen = false;
    Pkg detail;
    std::vector<std::pair<std::string, std::string>> detailInfo;
    bool detailLoading = false;
    std::string pkgbuild;   // the PKGBUILD shown for review
    bool pkgbuildOpen = false, pkgbuildLoading = false, pkgbuildConfirmed = false;
    PkgbuildCopy pkgbuildCopy = PkgbuildCopy::Ready;
    std::string detailInstalledVersion;
    uint64_t detailSerial = 0;
    uint64_t pkgbuildSerial = 0;
    double pkgbuildScroll = 0, pkgbuildScrollMax = 0, pkgbuildViewport = 0;
    bool helpOpen = false;

    // Jobs.
    bool transactionOpen = false, transactionOk = false;
    int transactionLogMode = 0;        // the log: 0 follows the output, 1 shown, -1 hidden
    bool transactionLogShown = false;  // what the last frame drew (a click toggles it)
    std::deque<std::string> transactionLog;
    sw::TxnState txn;                // what the transaction says it is doing (steps, packages, counters)
    Clock::time_point txnStart = Clock::now();
    int txnLogRows = 11;
    std::string transactionPartial, transactionInput;
    int transactionScroll = 0;
    int transactionFd = -1;   // accessed under jobMutex
    pid_t transactionPid = -1;  // the package manager's process group, accessed under jobMutex
    bool popup = false;         // --update: only the update, in a window of its own
    bool closeWhenIdle = false;  // closing during a job: stop it, then go
    Clock::time_point closeKillAt;
    std::string jobText;            // what the running job says
    std::string jobName;
    bool jobRunning = false;
    std::set<std::string> busyKeys;  // "src:id" of what is queued or running
    std::string toast;
    Clock::time_point toastAt{};
    Clock::time_point start = Clock::now();
    bool autoUpdatePending = false;

    std::mutex postMutex;
    std::vector<std::function<void()>> posted;
    std::mutex jobMutex;
} g;

int g_wakeFd = -1;

#include "ui.h"
#include "window.h"
}  // namespace

int main(int argc, char** argv) {
    setlocale(LC_ALL, "");
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i] ? argv[i] : "";
        if (a == "--updates" || a == "updates") setenv("REI_SOFTWARE_UPDATES", "1", 1);
        if (a == "--update" || a == "update" || a == "--update-all" || a == "--auto-update") {
            setenv("REI_SOFTWARE_UPDATES", "1", 1);
            setenv("REI_SOFTWARE_AUTOUPDATE", "1", 1);
            setenv("REI_SOFTWARE_POPUP", "1", 1);  // only the System Update popup, not the whole store
        }
        if (a == "--tab" && i + 1 < argc && std::string(argv[i + 1]) == "updates") setenv("REI_SOFTWARE_UPDATES", "1", 1);
    }
    return run();
}
