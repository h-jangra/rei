// Text: the text editor of the shell. A window of its own (a separate program, like Player and Files): tabs, a sidebar with the open files and the
// folder, syntax highlighting for the usual languages in the colours of the shell, find and replace. No terminal, no plugins, no toolkit.
//   rei-text [files...]     without arguments it opens an empty document
#include "../anim.h"
#include "../wheel.h"
#include <cairo.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <librsvg/rsvg.h>
#include <locale.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <pango/pangocairo.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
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
#include "../gui/trash.h"
#include "../hidpi.h"
#include "../mdedit.h"
#include "../uimetric.h"
#include "../vaults.h"
#include "../shellfont.h"
#include "cursor-shape-v1-client-protocol.h"
#include "document.h"
#include "markdown.h"
#include "vim.h"
#include "xdg-shell-client-protocol.h"

namespace {
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
using t3::Pos;

#include "../gui/draw.h"

namespace notes_ui {
inline void box(cairo_t* cr, const std::string& s, double x, double y, double w, double /*maxH*/, double px, bool bold, const Color& c, double alpha, bool /*user*/) {
    text(cr, s, x, y, px, bold, c, alpha, w, 0, false);
}
}
#include "../tools/notes_md.inc"

struct Field {
    std::string s;
    size_t cur = 0;
};

constexpr int kDefaultW = 1180, kDefaultH = 740, kMinW = 700, kMinH = 460;
constexpr double kPad = 0, kSideW = 248, kStatusH = 30, kTabH = 34;

enum Id { None, TabItem, TabClose, SideRoot, SideNewFile, SideNewDir, SideSearchBtn, SideDirPick, SideInputField, SideFolder, SideTreeFile,
          TextArea, Gutter, Scrollbar, FindField, ReplaceField, FindClear, FindPrev, FindNext, FindCase, ReplaceOne, ReplaceAllBtn, FindClose,
          SideToggle, WrapToggle, VimToggle, MdModeBtn, PresPlay, HelpBtn, HelpSearch, HelpTab, CreateSlidesBtn, MdTask, TblCell, CtxItem,
          DlgSave, DlgDiscard, DlgCancel, Scrim };
struct Hit { Rect r; int id, arg; };
enum class Dlg { None, CloseTab, Quit, DeleteEntry };
enum class After { Nothing, CloseDoc, Quit };
enum class SideInput { None, NewFile, NewDir, Search, Rename };
enum CtxAct { CtxOpen, CtxNewFile, CtxNewDir, CtxRename, CtxDuplicate, CtxDelete, CtxRemoveRoot,
              CtxTblRowAbove, CtxTblRowBelow, CtxTblColBefore, CtxTblColAfter, CtxTblDelRow, CtxTblDelCol };

struct FileDialog {
    std::mutex mutex;
    std::string paths;
    int status = -1;
    bool saving = false;
    bool pickingDir = false;
    std::string movingSrc;  // non-empty when picking a destination folder for Move...
    std::weak_ptr<t3::Doc> document;
    After after = After::Nothing;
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

struct SideEntry { std::string name, path, rel; bool dir = false, isRoot = false; int depth = 0, rootIdx = -1; };
struct MdImg {
    cairo_surface_t* surf = nullptr;
    int w = 0, h = 0;           // decoded surface pixels
    int origW = 0, origH = 0;   // natural dimensions for layout sizing
    size_t bytes = 0;           // ARGB32 byte footprint (stride * h)
    time_t mtime = 0;
    uint64_t lastUse = 0;
    std::vector<size_t> owners; // open Doc* ids referencing this image
    bool tried = false;
};
struct MdTaskHit { Rect r; int line = 0, col = 0; };
struct TblCellHit { Rect r; int tblIdx = 0, row = 0, col = 0; };
struct TableEdit {
    bool active = false;
    size_t docPtr = 0;
    int tblIdx = -1, startLine = -1, endLine = -1;
    int row = 0, col = 0;  // row 0 = header, 1..N = body rows
    Field cell;
    size_t cellAnc = 0;
    Rect cellRect{};
};
struct CtxItemDef { const char* label; const char* ic; int act; bool danger = false; };
struct ContextMenu {
    bool open = false;
    double x = 0, y = 0;
    std::string path, parentDir;
    bool isDir = false, isRoot = false, isTable = false;
    int tblStartLine = -1, tblRow = 0, tblCol = 0;
    std::vector<CtxItemDef> items;
};
struct SideDrag {
    bool pending = false, active = false;
    double startX = 0, startY = 0;
    std::string srcPath;
    bool srcDir = false;
    std::string dropDir;
};
struct ClosedTab {
    std::string path;
    int line = 0, col = 0;
    double scrollY = 0;
    std::shared_ptr<t3::Doc> doc;  // kept for untitled tabs, which have no file to reopen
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
    xkb_compose_table* composeTable = nullptr;  // dead keys and the compose key (á é ñ ü...)
    xkb_compose_state* composeState = nullptr;
    int kbRate = 25, kbDelay = 500;
    uint32_t repeatKey = 0;
    Clock::time_point repeatAt;

    double px = 0, py = 0;
    bool inside = false;
    int hoverId = None, hoverArg = 0;
    std::vector<Hit> hits;

    // The documents.
    std::vector<std::shared_ptr<t3::Doc>> docs;
    int active = 0;
    int prevActive = -1;  // last tab before this one (Ctrl+Shift+Tab)
    std::vector<ClosedTab> closedTabs;  // reopened with Ctrl+Shift+T
    bool sidebar = true, restoreSession = true, wordWrap = true;
    t3::VimState vim;
    int fontPx = 14;
    double tabScroll = 0;

    // Layout, set while drawing.
    Rect textRect, sideRect;
    double gutterW = 0, lineH = 20, charW = 8;
    int viewLines = 1;
    Elastic band;
    double scrollMaxY = 0, scrollMaxX = 0;
    uint64_t widthRevision = ~0ull;
    size_t widthDoc = 0;
    double longestBytes = 0;
    Rect scrollTrack;
    double thumbTop = 0, thumbH = 0;
    bool dragScroll = false;
    double dragScrollOffset = 0;

    // Mouse selection.
    bool selecting = false;
    bool blockSelect = false;
    t3::Pos blockAnchor{};
    int clickCount = 0;
    Clock::time_point lastClick{};
    int lastClickLine = -1, lastClickCol = -1;

    // Find, replace, and shortcuts popup.
    bool helpOpen = false;
    int helpTab = 0;  // 0 Editing, 1 Vim, 2 Slides
    Field helpSearch;
    bool findOpen = false, replaceOpen = false, matchCase = false;
    Field find, replace;
    int focus = 0;  // 0 text, 1 find, 2 replace, 3 sidebar input, 5 help search, 6 table cell
    bool caretOn = true;
    Clock::time_point caretReset = Clock::now();
    int matchCount = 0;
    uint64_t matchKeyRev = ~0ull;
    size_t matchKeyDoc = 0;
    std::string matchKeyNeedle;
    bool matchKeyCase = false;

    // Sidebar: multi-root collapsible directory tree with context menu and DnD.
    std::vector<reivaults::Vault> sideVaults;
    std::string activeVaultPath;
    std::vector<std::string> sideRoots;
    std::set<std::string> sideCollapsedRoots;
    std::set<std::string> sideExpanded;
    std::string sideSelDir, sideInputTarget;
    SideInput sideInput = SideInput::None;
    Field sideField, sideSearch;
    std::vector<SideEntry> sideEntries;
    std::set<std::string> sideSelected;  // files picked with Ctrl/Shift+Click
    std::string sideAnchor;             // range anchor for Shift+Click
    bool sideFocus = false;             // the next Enter opens the selection
    Elastic sideBand;
    double sidePos = 0, sideMax = 0;
    ContextMenu ctxMenu;
    SideDrag sideDrag;
    std::vector<std::string> deleteTargets;

    // Markdown live preview, editable tables & presentation state.
    bool mdRaw = false;
    uint64_t presRev = ~0ull;
    size_t presDoc = 0;
    t3::PresMeta presMeta;
    std::map<std::string, MdImg> mdImages;
    size_t mdImageBytes = 0;
    uint64_t mdImageClock = 0;
    std::vector<MdTaskHit> mdTasks;
    std::vector<TblCellHit> mdTableCells;
    std::vector<Rect> mdTableRects;
    TableEdit tableEdit;
    double tableScrollX = 0, tableMaxScrollX = 0;
    int hoverTableStart = -1;
    std::vector<double> mdLineY, mdLineH;
    std::vector<int> mdFenceStart, mdFenceEnd, mdTableOfLine;
    std::vector<t3::MdTable> mdTables;
    uint64_t mdStructRev = ~0ull, mdLayRev = ~0ull;
    size_t mdStructDoc = 0, mdLayDoc = 0;
    int mdLayCurLine = -1, mdLayCurCol = -1, mdLayFont = -1, mdLayWidth = -1;
    int mdLayLineCount = -1;
    bool mdLayRaw = false, mdLaySel = false, mdLayWrap = false;
    int mdLayFmEnd = -1;
    int mdLaySelA = -1, mdLaySelB = -1;

    bool presenting = false;
    t3::PresMeta presActiveMeta;
    std::vector<std::string> presSlides;
    int presIdx = 0, presPrevIdx = 0;
    double presTrans = 1.0;
    Clock::time_point presTransStart{};

    // The dialog that asks about unsaved changes.
    Dlg dialog = Dlg::None;
    std::weak_ptr<t3::Doc> dialogDoc;
    std::string toast;
    Clock::time_point toastAt{};
    std::string clipboard;  // what was copied here (also what is pasted when wl-clipboard is missing)

    std::shared_ptr<FileDialog> fileDialog;
    Clock::time_point start = Clock::now(), lastTick = Clock::now();
} g;

int g_wakeFd = -1;

t3::Doc& doc() { return *g.docs[static_cast<size_t>(g.active)]; }

#include "ui.h"
#include "window.h"
}  // namespace

int main(int argc, char** argv) {
    setlocale(LC_ALL, "");
    return run(argc, argv);
}
