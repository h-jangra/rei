#include "../anim.h"
#include "../icontheme.h"
#include "../wheel.h"
// Files: the file manager of the shell. A window of its own (a separate program, like Player) that is light on purpose: one process, folders read in
// a thread, thumbnails decoded in workers, no toolkit. It looks like the rest of the shell and does the everyday things: browse, search, copy, move,
// rename, trash, convert images / video / audio with one click, make and extract archives.
//   rei-files [folder]     without arguments it reopens the last closed folder, falling back to home
//   rei-files --pick [--dir] [--save NAME] [--multiple] [--title T] [--filter "*.md;*.txt"] [folder]     the file chooser of other programs: writes the choice to stdout
//   rei-files --pick-markdown [folder]     the same, for Markdown files
#include <cairo.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <librsvg/rsvg.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../clipboard.h"
#include "../elastic.h"
#include "../gui/trash.h"
#include "../textsel_pango.h"
#include "../hidpi.h"
#include "../uimetric.h"
#include "../shellfont.h"
#include "cursor-shape-v1-client-protocol.h"
#include "drivesmodel.h"
#include "gitmodel.h"
#include "xdg-shell-client-protocol.h"

namespace {
using Clock = std::chrono::steady_clock;

#include "../gui/draw.h"
#include "../gui/proc.h"
#include "model.h"
#include "convert.h"
#include "openwith.h"
#include "appdefault.h"

struct Field {
    std::string s;
    size_t cur = 0;
    size_t anchor = std::string::npos;  // the other end of the selection (npos or equal to cur: nothing selected)
    double textX = 0;                   // where the text starts on screen (set when drawn; a click uses it)
    textsel::History history;           // what Ctrl+Z takes back (one per field)
};

constexpr int kDefaultW = 1180, kDefaultH = 720, kMinW = 760, kMinH = 480;
constexpr double kPad = 16, kHeaderH = 56, kSideW = 248;

enum Id { None, PreviewClose, PreviewOpen, PreviewPrev, PreviewNext, BtnBack, BtnForward, BtnUp, BtnClose, BtnSettings, BtnSort, BtnSplit, BtnSidebar, BtnNew, AddressBar, AddressField, AddressHint, BtnGo, BtnCopyPath, Crumb, SideEmpty, ScrollThumb, ScrollTrack, PlaceRow, Item, SearchOpen, SearchField, SearchClear, MenuRow, DialogOk, DialogCancel, DialogField, Scrim, StatusCancel, PickOpen, DiskSpace, EmptyNewFile, EmptyNewFolder, BtnGit, GitBtn, GitCommit, Empty };
struct Hit { Rect r; int id, arg, pane; };

struct AddressHintQuery {
    std::string text, cwd;
    bool showHidden = false;
    bool operator==(const AddressHintQuery&) const = default;
};
struct AddressHintJob {
    AddressHintQuery query;
    std::vector<fs::path> folders;
    std::atomic<bool> cancelled = false, done = false;
};
struct AddressHints {
    std::optional<AddressHintQuery> query;
    std::shared_ptr<AddressHintJob> job;
    std::shared_ptr<AddressHintJob> retiring;
    std::vector<fs::path> folders;
    Clock::time_point refreshAt{};
    Rect anchor;
    uint64_t version = 0, drawnVersion = 0;
    int selected = -1;
};
enum class IconStyle { Classic, Manila, Tonal, Stack, Squircle, Expressive };  // how folders and files are drawn

// One entry of the right-click menu; an entry with `children` opens a second panel beside it.
enum class Act { AddPlace, RemovePlace, ResetPlaces, TogglePlacesView, OpenPlace, EjectDrive, Open, OpenWith, OpenWithSetDefault, OpenWithCustom, OtherApplications, RunExecutable, SetView, SetDefaultSort, DefaultSortOrder, FoldersFirst, HiddenLast, CopyToPane, MoveToPane, Cut, Copy, CopyPath, CopyFolderPath, EditLocation, Undo, CopyPlacePath, CopyNames, Duplicate, NewWindow, Terminal, Paste, Rename, Trash, Delete, Restore, EmptyTrash, NewFolder, NewFile, Convert, Compress, Extract, ExtractHere, SelectAll, Refresh, Hidden, ToggleFavorite, FavoritesFirst, SetIconStyle, SetFolderColor, MenuBack, SaveFolderView, None };
struct MenuItem {
    std::string label;
    const char* icon = "";
    Act act = Act::None;
    int arg = 0;
    bool enabled = true, separator = false;
    std::vector<MenuItem> children;
    std::shared_ptr<GAppInfo> application;
    mutable std::shared_ptr<cairo_surface_t> appIcon;
    mutable int appIconSize = 0;
    std::string target;
    bool checked = false;
    bool toggle = false;  // a checkbox row: it shows a circle when off and a check when on
    std::optional<Color> swatch;
};
enum class Dlg { None, NewFolder, NewFile, Rename, ConfirmDelete, SaveAs, NewBranch, CustomCommand };
constexpr const char* kNewFolderName = "New Folder";  // the placeholder of the name field, and the name used when it is left empty
constexpr const char* kNewFileName = "New File";

// Files as the file chooser of other programs (--pick): the choice is printed, one path per line, and the exit code is 1 when nothing was chosen.
struct Pick {
    bool on = false, dir = false, save = false, multiple = false;
    std::string title, name;         // the window title; the name suggested when saving
    std::vector<std::string> globs;  // the files that can be chosen (empty: any)
    std::vector<std::string> paths;  // what was chosen
    std::string replace;             // a file that exists and was asked to be replaced: asking again confirms it
};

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

struct Pane : FolderView {
    std::string cwd;
    std::vector<std::string> back, forward, crumbPaths;
    std::vector<Entry> entries;
    std::vector<int> view;
    bool loading = false, viewDirty = true, keepScroll = false;
    std::string loadError;
    uint64_t generation = 0;
    DirectoryView directoryView;
    Field search, address;
    size_t addressAnchor = 0;
    double addressScroll = 0, addressTextX = 0;
    std::shared_ptr<StatusProbe> statusProbe = std::make_shared<StatusProbe>();
    uint64_t statusSerial = 0;
    bool selectionDirty = true, statusPending = false, sizePending = false, sizePartial = false;
    uint64_t selectionBytes = 0, visibleBytes = 0;  // visibleBytes: the plain files of the view (folders have no cheap size)
    size_t visibleFolders = 0, selectionFolders = 0, selectionFiles = 0;
    std::string selectionName, selectionType;
    fs::space_info space{};
    Clock::time_point spaceAt{};
    std::set<std::string> selected, selectAfter;
    int cursor = -1, anchor = -1;
    Elastic band;
    double scroll = 0, scrollMax = 0;
    Rect card, content, scrollTrack;
    double thumbTop = 0, thumbH = 0;
    bool dragScroll = false;
    double dragScrollOffset = 0;
    int columns = 1, rows = 1;
    double cellW = 0, cellH = 0;
    bool lasso = false;
    double lassoX0 = 0, lassoY0 = 0, lassoX1 = 0, lassoY1 = 0;
    std::set<std::string> lassoBase;
    int lastClickIndex = -1;
    Clock::time_point lastClick{}, reloadAt{};
    int inotifyFd = -1, watch = -1;
    std::shared_ptr<Lister> lister = std::make_shared<Lister>();
    std::set<std::string> waitingThumbs;
    std::map<std::string, Clock::time_point> fadingThumbs;
};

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
    wp_cursor_shape_manager_v1* cursorMgr = nullptr;  // the shape of the pointer is asked of the compositor (an arrow, a hand over buttons, a text cursor over fields)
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
    int refreshHz = 0;
    struct OutputInfo { wl_output* output = nullptr; uint32_t name = 0; int hz = 0; };
    std::vector<std::unique_ptr<OutputInfo>> outputs;
    bool configured = false, running = true, dirty = true;
    Pick pick;

    xkb_context* xkbCtx = nullptr;
    xkb_keymap* xkbMap = nullptr;
    xkb_state* xkbState = nullptr;
    int kbRate = 25, kbDelay = 500;
    uint32_t repeatKey = 0;
    Clock::time_point repeatAt;

    double px = 0, py = 0;
    bool inside = false;
    int hoverId = None, hoverArg = 0;
    std::vector<Hit> hits;

    Pane panes[2];
    int activePane = 0, hitPane = -1, hoverPane = -1;
    bool split = false;
    FolderView defaultView;
    bool placesOpen = true, compactPlaces = false, spaceAsPercent = true, favoritesFirst = true;
    IconStyle iconStyle = IconStyle::Expressive;
    AddressHints addressHints;
    std::set<std::string> favorites;  // folders marked as favorites
    std::string terminal = "kitty";
    int focus = 0;
    bool searchOpen = false;  // the search field is shown (the header has its icon when it is not)
    double searchT = 0, searchV = 0;  // how far the search button has grown into its field (a spring, like the search in Settings)
    bool openWithSetDefault = false;  // the next application picked from Open With becomes the default for the file's type
    bool openWithCustom = false;      // the custom command row is on (its field is in a dialog)
    std::string customCommand;        // the last custom command typed
    bool caretOn = true;
    Clock::time_point caretReset = Clock::now();
    std::vector<std::string> clip;
    bool clipCut = false;
    std::vector<UndoEntry> undoStack;  // finished file operations, newest last (Ctrl+Z); in memory only, like the clipboard

    // The preview that Space opens (src/files/preview.h).
    textsel::Clicks fieldClicks;   // the clicks on a one-line field (double: a word, triple: all)
    textsel::Drag fieldDrag;
    int fieldDragging = 0;         // which field the pointer is selecting in: 0 none, 1 search, 2 dialog, 3 address
    bool previewOpen = false, previewLoading = false, previewFailed = false;
    int previewKind = 0;  // 1 picture, 2 video, 3 text, 4 PDF
    int previewIndex = -1;
    std::string previewPath, previewName, previewMeta;
    cairo_surface_t* previewImage = nullptr;
    std::vector<std::string> previewLines;
    double previewScroll = 0;
    uint64_t previewSerial = 0;
    struct PreviewResult { uint64_t serial = 0; cairo_surface_t* surface = nullptr; std::vector<std::string> lines; std::string meta; bool ok = false; };
    std::mutex previewMutex;
    std::vector<PreviewResult> previewDone;

    // Drag and drop (src/files/dnd.h).
    wl_data_device_manager* ddm = nullptr;
    wl_data_device* dd = nullptr;
    uint32_t buttonSerial = 0;
    bool dragPending = false;  // a button is down on an item: moving a little starts a drag
    double dragX0 = 0, dragY0 = 0;
    int collapseOn = -1;       // an item of a selection of several was pressed: if it is not dragged, the selection shrinks to it on release
    wl_data_source* dragSource = nullptr;
    wl_surface* dragIcon = nullptr;
    std::vector<std::string> dragPaths;
    struct DragTransfer {
        std::string data;
        Clock::time_point retiredAt{};
    };
    std::map<wl_data_source*, DragTransfer> dragTransfers;
    uint32_t dragAction = 0;
    struct OfferInfo { std::set<std::string> mimes; uint32_t actions = 0; };
    std::map<wl_data_offer*, OfferInfo> offers;
    wl_data_offer* dndOffer = nullptr;
    uint32_t dndSerial = 0, dndAction = 0;
    bool dndActive = false, dndOk = false;
    int dndPane = -1, dndItem = -1, dndPlace = -1;
    std::string dndDest;
    int dndReadFd = -1;
    std::string dndBuf, dndReadDest;
    uint32_t dndReadAction = 0, dndReadFinishAction = 0;
    wl_data_offer* dndReadOffer = nullptr;
    Clock::time_point dndReadAt{};
    Rect sidebar;

    // Menu and dialog.
    bool menuOpen = false;
    double menuX = 0, menuY = 0;
    std::vector<MenuItem> menu;
    int menuOffset = 0;
    int menuNested = -1;                 // the entry opened inside the second panel
    int menuSub = -1;                    // the entry whose panel is open
    int subPending = -2;                 // the entry the pointer rests on while another one's panel is open (-2: none): it takes over after a moment
    Clock::time_point subPendingAt{};
    Rect menuRect, subRect;
    Dlg dialog = Dlg::None;
    Field dialogField;
    std::string dialogTarget;
    std::string toast;
    Clock::time_point toastAt{};

    std::vector<Place> places, drives;   // places: the ones the user can edit (add, remove, reorder by dragging)
    // Dragging a place (or holding it) picks it up: it follows the pointer and the others make room; letting go drops it there.
    int pressedPlace = -1;               // the row of the sidebar under the button (-1 none, -2 the press was cancelled)
    Clock::time_point pressAt{};
    double pressX = 0, pressY = 0;
    bool placeDrag = false;
    int dropIndex = 0;
    double placeRowsY0 = 0, placeStep = 46;
    int placeCount = 0;
    Clock::time_point drivesAt{};
    bool animating = false;
    Thumbnailer thumbs;
    Worker worker;
    std::string status;
    Clock::time_point start = Clock::now(), lastTick = Clock::now();
} g;

int g_wakeFd = -1;
void say(const std::string& msg);
void drawRepoDashboard(cairo_t* cr, const Rect& area);
#include "git.h"

Pane& pane() { return g.panes[g.hitPane >= 0 ? g.hitPane : g.activePane]; }
bool dashboardOpen() {
    return !g.pick.on && pane().search.s.empty() && isRepoRoot(pane().cwd) && gitDashboardPreferred(pane().cwd);
}
bool horizontal() { return pane().mode == ViewMode::Compact && !dashboardOpen(); }

#include "ui.h"
#include "gitui.h"
#include "window.h"
}  // namespace

int main(int argc, char** argv) { return run(argc, argv); }
