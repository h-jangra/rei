// Tools page: Phone Share. The phone and this computer send files to each other over the local network: the page runs
// a small HTTP server (src/phone_share.h), shows the QR code of its address and session token, lists what arrives in
// Downloads and what is offered to the phone. Nothing is installed on the phone: its camera scans the code and its
// browser opens the page. Included by src/tools.cpp (inside its anonymous namespace).

std::string phT(const char* s) { return std::string((s)); }

// The program as an absolute path: PATH first, then the folders a desktop session often leaves out of it.
std::string phFind(const char* bin) {
    std::vector<std::string> dirs;
    if (const char* path = std::getenv("PATH")) {
        std::istringstream in(path);
        for (std::string dir; std::getline(in, dir, ':');)
            if (!dir.empty()) dirs.push_back(dir);
    }
    for (const char* d : {"/usr/local/bin", "/usr/bin", "/usr/sbin", "/bin", "/sbin"}) dirs.emplace_back(d);
    for (const std::string& d : dirs)
        if (access((d + "/" + bin).c_str(), X_OK) == 0) return d + "/" + bin;
    return "";
}

std::string phSize(uint64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024 && u < 4) {
        v /= 1024;
        u++;
    }
    char out[32];
    std::snprintf(out, sizeof out, u == 0 ? "%.0f %s" : "%.1f %s", v, units[u]);
    return out;
}

// Copy without ever waiting: wl-copy forks a server that owns the clipboard, so the click must not wait for it
// (waiting killed it at the timeout, and the clipboard went with it).
bool phCopy(const std::string& s) {
    static const bool ignoreSigpipe = (signal(SIGPIPE, SIG_IGN), true);
    (void)ignoreSigpipe;
    const std::string exe = phFind("wl-copy");
    if (exe.empty()) return false;
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0) return false;
    const pid_t first = fork();
    if (first < 0) { close(p[0]); close(p[1]); return false; }
    if (first == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        dup2(p[0], 0);
        const int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
        execl(exe.c_str(), "wl-copy", nullptr);
        _exit(127);
    }
    close(p[0]);
    size_t off = 0;
    while (off < s.size()) {
        const ssize_t n = write(p[1], s.data() + off, s.size() - off);
        if (n <= 0) break;
        off += static_cast<size_t>(n);
    }
    close(p[1]);
    waitpid(first, nullptr, 0);
    return true;
}

std::string phHex(const Color& c) {
    char b[8];
    std::snprintf(b, sizeof b, "#%02x%02x%02x", static_cast<int>(c.r * 255 + 0.5), static_cast<int>(c.g * 255 + 0.5), static_cast<int>(c.b * 255 + 0.5));
    return b;
}

// The colors of the phone page: its slot in the HTML, the CSS variable and the shell theme name (loadColors in tools.cpp).
struct PhoneColor { const char* slot; const char* css; const char* theme; };
constexpr PhoneColor kPhoneColors[] = {
    {"{{BG}}", "bg", "background"}, {"{{SURFACE}}", "surface", "surface_container"},
    {"{{SURFACE2}}", "surface2", "surface_container_high"}, {"{{PRIMARY}}", "primary", "primary"},
    {"{{ON_PRIMARY}}", "on-primary", "on_primary"}, {"{{TEXT}}", "text", "on_surface"},
    {"{{DIM}}", "dim", "on_surface_variant"}, {"{{OK}}", "ok", "primary"}, {"{{ERR}}", "err", "error"},
};

// The page the phone opens: a picker to send files here (a queue with a bar per file and one for all of them) and the
// offers of this computer. No external anything (the phone may have no internet): every style and script is in this
// string, and every address is relative to the token path the page was served under. Its colors are the shell's.
std::string phSharePage() {
    std::string page = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="{{BG}}">
<title>Rei Phone Share</title>
<style>
:root{color-scheme:dark;--bg:{{BG}};--surface:{{SURFACE}};--surface2:{{SURFACE2}};--primary:{{PRIMARY}};--on-primary:{{ON_PRIMARY}};--text:{{TEXT}};--dim:{{DIM}};--ok:{{OK}};--err:{{ERR}};--r-lg:28px;--r-md:20px}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
[hidden]{display:none!important}
body{margin:0 auto;max-width:560px;min-height:100vh;padding:max(20px,env(safe-area-inset-top)) max(16px,env(safe-area-inset-right)) max(28px,env(safe-area-inset-bottom)) max(16px,env(safe-area-inset-left));background:var(--bg);color:var(--text);font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;-webkit-text-size-adjust:100%}
.sr{position:absolute;width:1px;height:1px;overflow:hidden;clip:rect(0 0 0 0);white-space:nowrap}

/* sections */
section{margin-bottom:28px}
.ctitle{display:flex;justify-content:space-between;align-items:center;gap:10px;flex-wrap:wrap;margin:0 6px 10px;font-size:13px;font-weight:600;letter-spacing:.4px;text-transform:uppercase;color:var(--dim)}
.ctitle .t{display:flex;align-items:center;gap:8px;margin:0;font:inherit;letter-spacing:inherit;text-transform:inherit}
.cnt{min-width:22px;padding:0 8px;border-radius:11px;text-align:center;font-size:11px;line-height:20px;letter-spacing:0;background:var(--surface2);color:var(--dim)}
.tools{display:flex;gap:8px;flex-wrap:wrap}

/* buttons */
.btn{display:inline-flex;align-items:center;justify-content:center;min-height:44px;min-width:44px;padding:0 20px;border:0;border-radius:22px;background:var(--primary);color:var(--on-primary);font:inherit;font-size:14px;font-weight:600;line-height:1.2;letter-spacing:.1px;text-decoration:none;white-space:nowrap;cursor:pointer;touch-action:manipulation}
.btn:active{filter:brightness(.9)}
.btn.sec{background:var(--surface2);color:var(--text)}
.btn.ok{background:var(--ok);color:var(--on-primary)}
.btn:disabled{opacity:.38;cursor:not-allowed;filter:none}
.btn:focus-visible,.pick:focus-within{outline:2px solid var(--primary);outline-offset:2px}

/* file picker */
.pick{display:flex;flex-direction:column;align-items:center;justify-content:center;position:relative;min-height:132px;padding:20px;margin-bottom:14px;border-radius:var(--r-lg);background:var(--primary);color:var(--on-primary);font-size:19px;font-weight:600;text-align:center;cursor:pointer;user-select:none}
.pick small{display:block;margin-top:4px;font-size:13px;font-weight:400;opacity:.75}
.pick:active{filter:brightness(.92)}
.pick.over{outline:2px dashed var(--primary);outline-offset:4px}
.pick input{position:absolute;inset:0;width:100%;height:100%;opacity:0;cursor:pointer;font-size:16px}

/* progress */
.agg{margin-bottom:12px;padding:14px 16px;border-radius:var(--r-md);background:var(--surface)}
.aggtop{display:flex;justify-content:space-between;gap:10px;font-size:14px;font-weight:600}
.agg .meta{margin-top:6px}
.bar{height:6px;margin-top:10px;border-radius:3px;background:var(--surface2);overflow:hidden}
.fill{height:100%;width:0;background:var(--primary);border-radius:inherit;transition:width .12s linear}

/* rows */
.row{display:flex;justify-content:space-between;align-items:center;gap:12px;padding:14px 16px;margin-bottom:10px;border-radius:var(--r-md);background:var(--surface)}
.row:last-child{margin-bottom:0}
.info{min-width:0;flex:1}
.name{color:var(--text);font-weight:500;overflow-wrap:anywhere;display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}
.meta{margin-top:2px;color:var(--dim);font-size:13px}
.empty{padding:26px 16px;text-align:center;border:2px dashed var(--surface2);border-radius:var(--r-md);color:var(--dim);font-size:14px}
.empty b{display:block;margin-bottom:4px;color:var(--text);font-weight:600}

/* upload queue */
.q{padding:14px 16px;margin-bottom:10px;border-radius:var(--r-md);background:var(--surface)}
.q:last-child{margin-bottom:0}
.qtop{display:flex;align-items:center;gap:10px}
.acts{display:flex;gap:8px;flex-shrink:0}
.tag{display:inline-block;margin-right:8px;padding:1px 8px;border-radius:8px;background:var(--surface2);font-size:10px;line-height:16px;letter-spacing:.4px;text-transform:uppercase;font-weight:600;color:var(--dim)}
.q[data-s=uploading] .tag{color:var(--primary)}
.q[data-s=done] .tag{color:var(--ok)}
.q[data-s=error] .tag{color:var(--err)}
.q[data-s=done] .fill{background:var(--ok)}
.q[data-s=error] .fill{background:var(--err)}
.q[data-s=queued] .fill,.q[data-s=cancelled] .fill{background:var(--dim)}
.ctl{display:flex;gap:10px;flex-wrap:wrap;margin-top:12px}
.ctl .btn{flex:1 1 auto}
.ctl #go{flex-grow:2}
</style>
</head>
<body>

<section aria-labelledby="h-up">
  <div class="ctitle"><h2 class="t" id="h-up">Send to PC <span class="cnt" id="qcnt" hidden>0</span></h2></div>
  <label class="pick" id="pickbox">Tap to choose files<small>Multiple files supported</small><input id="pick" type="file" multiple></label>
  <div class="agg" id="agg" hidden>
    <div class="aggtop"><span id="aggt"></span><span id="aggp">0%</span></div>
    <div class="bar" id="aggbar" role="progressbar" aria-label="Overall upload progress" aria-valuemin="0" aria-valuemax="100" aria-valuenow="0"><div class="fill" id="aggf"></div></div>
    <div class="meta" id="aggs"></div>
  </div>
  <div id="queue"></div>
  <div class="ctl">
    <button type="button" class="btn" id="go" disabled>Upload</button>
    <button type="button" class="btn sec" id="cx" hidden>Cancel all</button>
    <button type="button" class="btn sec" id="clr" hidden>Clear finished</button>
  </div>
</section>

<section aria-labelledby="h-dl">
  <div class="ctitle">
    <h2 class="t" id="h-dl">Files from PC <span class="cnt" id="fcnt" hidden>0</span></h2>
    <div class="tools">
      <button type="button" class="btn sec" id="rf" aria-label="Refresh file list">Refresh</button>
      <button type="button" class="btn" id="dlall" hidden>Download all</button>
    </div>
  </div>
  <div id="files" class="meta">Loading&hellip;</div>
</section>
<div class="sr" id="live" role="status" aria-live="polite"></div>

<script>
const TOKEN = "{{TOKEN}}";
const $ = id => document.getElementById(id);
function fmt(n){if(n<1024)return n+" B";if(n<1048576)return (n/1024).toFixed(1)+" KB";if(n<1073741824)return (n/1048576).toFixed(1)+" MB";return (n/1073741824).toFixed(2)+" GB";}
function esc(s){return String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));}
function say(m){const l=$("live");l.textContent="";setTimeout(()=>{l.textContent=m;},50);}

addEventListener("offline",()=>dropActive("Network offline"));
addEventListener("online",()=>{load();pump();});

/* the shell theme can change while this page is open: ask for its colors again and repaint */
function applyTheme(t){
  const r=document.documentElement.style;
  for(const k in t)if(typeof t[k]==="string"&&/^#[0-9a-f]{6}$/i.test(t[k]))r.setProperty("--"+k,t[k]);
}
async function loadTheme(){
  try{
    const r=await fetch("/"+TOKEN+"/theme",{cache:"no-store"});
    if(r.ok)applyTheme(await r.json());
  }catch(_){}
}

/* files from the PC */
const ID_RE=/^\d+$/;
function empty(t,h){return '<div class="empty"><b>'+esc(t)+'</b>'+esc(h)+'</div>';}
let seq=0,lastList="";
async function load(){
  const my=++seq,box=$("files"),all=$("dlall"),cnt=$("fcnt"),rf=$("rf");
  rf.disabled=true;
  try{
    const r=await fetch("/"+TOKEN+"/list",{cache:"no-store"});
    if(my!==seq)return;
    if(!r.ok){
      box.innerHTML=empty(r.status===401||r.status===403?"Unauthorized":"Couldn't load files","Error "+r.status+" \u00b7 reopen the link from your PC if this persists.");
      all.hidden=true;cnt.hidden=true;lastList="";
      return;
    }
    const raw=await r.json();
    if(my!==seq)return;
    const list=Array.isArray(raw)?raw.filter(f=>f&&ID_RE.test(String(f.id))):[];
    cnt.textContent=list.length;cnt.hidden=!list.length;
    all.hidden=list.length<2;
    if(!list.length){box.innerHTML=empty("No files shared yet","Files you add on your PC will show up here.");lastList="";return;}
    const key=JSON.stringify(list);
    if(key===lastList)return;  // unchanged: keep the rows (and the button under the finger) as they are
    lastList=key;
    box.innerHTML=list.map(f=>'<div class="row"><div class="info"><div class="name" title="'+esc(f.name)+'">'+esc(f.name)+'</div><div class="meta">'+fmt(f.size)+'</div></div><a class="btn sec dl" href="/'+TOKEN+'/file/'+f.id+'" download="'+esc(f.name)+'" aria-label="Download '+esc(f.name)+'">Download</a></div>').join("");
  }catch(_){
    if(my!==seq)return;
    if(box.querySelector(".row"))say("Refresh failed");
    else{box.innerHTML=empty("Can't reach your PC","Check you're on the same network, then tap Refresh.");all.hidden=true;cnt.hidden=true;lastList="";}
  }finally{
    if(my===seq)rf.disabled=false;
  }
}

/* a fresh query on every download, so the browser never reuses a cached copy */
function flash(el,msg){
  if(el._t)return;
  const old=el.textContent;
  el.textContent="Started \u2713";el.classList.add("ok");
  el._t=setTimeout(()=>{el.textContent=old;el.classList.remove("ok");el._t=0;},2500);
  say(msg);
}
let dlSeq=1;
document.addEventListener("click",e=>{
  const a=e.target.closest("a.dl");
  if(!a)return;
  const u=new URL(a.getAttribute("href"),location.href);
  u.searchParams.set("dl",String(dlSeq++));
  a.setAttribute("href",u.pathname+u.search);
  flash(a,"Download started");
});
$("dlall").addEventListener("click",()=>{
  for(const a of document.querySelectorAll("#files a.dl"))a.click();
  flash($("dlall"),"Downloading all files");
});
$("rf").addEventListener("click",load);
document.addEventListener("visibilitychange",()=>{if(!document.hidden)load();});
setInterval(()=>{if(!document.hidden){load();loadTheme();}},5000);

/* upload queue: two files at a time, a bar each and one for all of them */
const Q=[],MAX=2;let nid=1;
const LB={ready:"Ready",queued:"Queued",uploading:"Uploading",done:"Done",error:"Failed",cancelled:"Cancelled"};
const BL={cancel:"Cancel",retry:"Retry",remove:"Remove"};
const ACT={ready:["remove"],queued:["cancel"],uploading:["cancel"],done:["remove"],error:["retry","remove"],cancelled:["retry","remove"]};
const pct=it=>it.s==="done"?100:it.size?Math.min(100,Math.floor(it.loaded*100/it.size)):0;

function paint(it){
  const p=pct(it);
  it.el.dataset.s=it.s;
  it.tag.textContent=LB[it.s];
  it.mt.textContent=it.s==="uploading"?fmt(it.loaded)+" / "+fmt(it.size)+" \u00b7 "+p+"%":it.s==="error"?it.err+" \u00b7 "+fmt(it.size):fmt(it.size);
  it.bar.hidden=it.s==="ready";
  it.fl.style.width=p+"%";
  it.bar.setAttribute("aria-valuenow",p);
  if(it.as!==it.s){
    it.as=it.s;
    it.ac.innerHTML=ACT[it.s].map(a=>'<button type="button" class="btn sec" data-act="'+a+'" aria-label="'+BL[a]+' '+esc(it.name)+'">'+(a==="remove"?"\u2715":BL[a])+'</button>').join("");
  }
}
function mk(it){
  const el=document.createElement("div");
  el.className="q";el.dataset.id=it.id;
  el.innerHTML='<div class="qtop"><div class="info"><div class="name"></div><div class="meta"><span class="tag"></span><span class="mt"></span></div></div><div class="acts"></div></div><div class="bar" role="progressbar" aria-valuemin="0" aria-valuemax="100"><div class="fill"></div></div>';
  it.el=el;it.n=el.querySelector(".name");it.tag=el.querySelector(".tag");it.mt=el.querySelector(".mt");
  it.ac=el.querySelector(".acts");it.bar=el.querySelector(".bar");it.fl=el.querySelector(".fill");
  it.n.textContent=it.name;it.n.title=it.name;
  it.bar.setAttribute("aria-label","Upload progress for "+it.name);
  $("queue").appendChild(el);
  paint(it);
}
function set(it,s){it.s=s;paint(it);}
function sync(){
  let n=0,done=0,tot=0,ld=0,act=0,fail=0,canc=0,ready=0,fin=0;
  for(const it of Q){
    if(it.s==="ready"){ready++;continue;}
    if(it.s==="error"){fail++;fin++;continue;}
    if(it.s==="cancelled"){canc++;fin++;continue;}
    n++;tot+=it.size;ld+=it.loaded;
    if(it.s==="done"){done++;fin++;}else act++;
  }
  const p=tot?Math.floor(ld*100/tot):(done&&!act?100:0);
  $("agg").hidden=!act;  // nothing running: each row already says what became of its file
  $("aggt").textContent="Uploading \u00b7 "+done+" of "+n+" done"+(fail?", "+fail+" failed":"")+(canc?", "+canc+" cancelled":"");
  $("aggp").textContent=p+"%";
  $("aggf").style.width=p+"%";
  $("aggbar").setAttribute("aria-valuenow",p);
  $("aggs").textContent=fmt(ld)+" / "+fmt(tot)+(fail||canc?" ("+n+" of "+(n+fail+canc)+" files)":"");
  const go=$("go");
  go.disabled=!ready;
  go.textContent=ready?"Upload "+ready+(ready>1?" files":" file"):"Upload";
  $("cx").hidden=!act;
  $("clr").hidden=!fin;
  const c=$("qcnt");c.hidden=!Q.length;c.textContent=Q.length;
}
const IDLE_MS=45000,RESP_MS=120000;
function clearTimers(it){
  if(it._idle){clearTimeout(it._idle);it._idle=0;}
  if(it._resp){clearTimeout(it._resp);it._resp=0;}
  if(it._tot){clearTimeout(it._tot);it._tot=0;}
}
function dropActive(msg){
  for(const it of Q){
    if(it.s==="uploading"&&it.xhr){
      const x=it.xhr;
      clearTimers(it);
      it.xhr=null;it.err=msg;
      set(it,"error");
      x.abort();
    }
  }
  sync();
}
function pump(){
  if(navigator.onLine===false){sync();return;}
  let run=Q.filter(i=>i.s==="uploading").length;
  for(const it of Q){
    if(run>=MAX)break;
    if(it.s==="queued"){send(it);run++;}
  }
  sync();
}
function send(it){
  clearTimers(it);
  const x=new XMLHttpRequest();
  it.xhr=x;it.loaded=0;set(it,"uploading");
  const fail=(err)=>{
    if(it.xhr!==x)return;
    clearTimers(it);
    it.xhr=null;it.err=err;
    set(it,"error");
    say(it.name+" failed: "+err);
    x.abort();
    pump();
  };
  const armIdle=()=>{
    if(it._idle)clearTimeout(it._idle);
    it._idle=setTimeout(()=>fail("Upload stalled (inactivity timeout)"),IDLE_MS);
  };
  const totalMs=Math.min(21600000,Math.max(600000,Math.ceil(it.size/5120)*1000+300000));
  it._tot=setTimeout(()=>fail("Total request timeout"),totalMs);
  armIdle();
  x.open("POST","/"+TOKEN+"/upload?size="+encodeURIComponent(it.size));
  x.upload.onprogress=e=>{
    if(it.xhr!==x)return;
    armIdle();
    if(e.lengthComputable){it.loaded=Math.min(e.loaded,it.size);paint(it);sync();}
  };
  x.upload.onload=()=>{
    if(it.xhr!==x)return;
    if(it._idle){clearTimeout(it._idle);it._idle=0;}
    it._resp=setTimeout(()=>fail("Server response timeout"),RESP_MS);
  };
  const end=(s,err)=>{
    if(it.xhr!==x)return;
    clearTimers(it);
    it.xhr=null;it.err=err||"";
    if(s==="done")it.loaded=it.size;
    set(it,s);
    say(it.name+" "+(s==="done"?"uploaded":s==="error"?"failed":"cancelled"));
    pump();
  };
  x.onload=()=>{
    if(x.status===200)end("done");
    else end("error",x.status===401||x.status===403?"Unauthorized":"Error "+x.status);
  };
  x.onerror=()=>end("error",navigator.onLine===false?"Network offline":"Connection lost");
  x.onabort=()=>end("cancelled");
  const body=new FormData();
  body.append("file",it.f,it.name);
  x.send(body);
}
function add(files){
  for(const f of files){
    const it={id:nid++,f:f,name:f.name,size:f.size,s:"ready",loaded:0,xhr:null,err:"",_idle:0,_resp:0,_tot:0};
    Q.push(it);mk(it);
  }
  sync();
}
$("pick").addEventListener("change",e=>{add(e.target.files);e.target.value="";});
const pickBox=$("pickbox");
for(const t of ["dragover","dragenter"])document.addEventListener(t,e=>{e.preventDefault();pickBox.classList.add("over");});
document.addEventListener("dragleave",e=>{if(!e.relatedTarget)pickBox.classList.remove("over");});
document.addEventListener("drop",e=>{e.preventDefault();pickBox.classList.remove("over");if(e.dataTransfer)add(e.dataTransfer.files);});
$("go").addEventListener("click",()=>{
  for(const it of Q)if(it.s==="ready")set(it,"queued");
  pump();
});
$("cx").addEventListener("click",()=>{
  for(const it of Q)if(it.s==="queued")set(it,"cancelled");
  for(const it of Q)if(it.s==="uploading"&&it.xhr)it.xhr.abort();
  sync();
});
$("clr").addEventListener("click",()=>{
  for(let i=Q.length-1;i>=0;i--){
    const it=Q[i];
    if(it.s==="done"||it.s==="error"||it.s==="cancelled"){it.el.remove();Q.splice(i,1);}
  }
  sync();
});
$("queue").addEventListener("click",e=>{
  const b=e.target.closest("button[data-act]");
  if(!b)return;
  const it=Q.find(i=>String(i.id)===b.closest(".q").dataset.id);
  if(!it)return;
  const a=b.dataset.act;
  if(a==="cancel"){
    if(it.xhr)it.xhr.abort();
    else{set(it,"cancelled");sync();}
  }else if(a==="retry"){
    clearTimers(it);
    if(it.xhr){const x=it.xhr;it.xhr=null;x.abort();}
    it.loaded=0;it.err="";set(it,"queued");pump();
  }else if(a==="remove"){
    clearTimers(it);
    Q.splice(Q.indexOf(it),1);it.el.remove();sync();
  }
});
addEventListener("beforeunload",e=>{
  if(Q.some(i=>i.s==="uploading"||i.s==="queued")){e.preventDefault();e.returnValue="";}
});

sync();
load();
loadTheme();
</script>
</body>
</html>
)HTML";
    for (const PhoneColor& c : kPhoneColors) {
        const std::string hex = phHex(g.color(c.theme));
        for (size_t at; (at = page.find(c.slot)) != std::string::npos;) page.replace(at, std::strlen(c.slot), hex);
    }
    return page;
}

// The same colors as JSON, for the page to apply again when the shell theme changes (GET /<token>/theme).
std::string phThemeJson() {
    std::string out = "{";
    for (const PhoneColor& c : kPhoneColors) {
        if (out.size() > 1) out += ',';
        out += '"'; out += c.css; out += "\":\""; out += phHex(g.color(c.theme)); out += '"';
    }
    return out + "}";
}

struct PhonePage final : ToolPage {
    enum Id { None, Toggle, Copy, Apply, PortField, AddrChip, AddFiles, RemoveFile };
    struct Hit { Rect r; int id, arg = 0; };

    phone_share::ShareServer server;
    phone_share::ShareServer::Snapshot shown;
    std::vector<Hit> hits;
    int hover = None, hoverArg = 0;
    QrCode qrCode;  // the QR code of the address, made in process (src/qr/)
    std::string qrUrl, qrError;
    std::string toast;
    Clock::time_point toastUntil{};
    std::vector<std::string> addrs;
    size_t addrIndex = 0;
    Clock::time_point addrsAt{};  // when the address list was last read (the network can change while the page is open)

    // The port field: the port to share on (empty: any), and the firewall button for it.
    std::string portText;
    size_t portCur = 0;
    bool portFocus = false;
    Rect portBox{};
    Clock::time_point lastKey = Clock::now();
    std::string fwTool, fwStatus;
    bool fwFailed = false;
    int appliedPort = 0, fwPort = 0;  // appliedPort: the port the firewall was last opened for (it is removed before the next one)
    TrJob fwJob;

    conv::Proc picker;  // the Files app as a file dialog, as the other Tools pages start it
    bool dirty = true;
    time_t themeStamp = 0;  // the colors.json mtime the page's colors were last sent for

    const char* name() const override { return "Phone"; }
    const char* icon() const override { return "smartphone"; }
    ~PhonePage() override { server.stop(); }
    void init() override {
        std::ifstream f(portConf());
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("port=", 0) == 0) portText = line.substr(5);
            else if (line.rfind("applied=", 0) == 0) appliedPort = std::atoi(line.substr(8).c_str());
        }
        portCur = portText.size();
        addrs = phone_share::ShareServer::localAddresses();
        for (const char* t : {"ufw", "firewall-cmd", "nft", "iptables"})
            if (!phFind(t).empty()) { fwTool = t; break; }
    }
    // While files arrive (or the QR is being made) the window redraws at full rate, so the bars move with the bytes.
    bool animating() const override {
        return !shown.active.empty() || !toast.empty() || fwJob.running() || portFocus || picker.active();
    }
    bool grabsKeys() const override { return portFocus; }
    // The window may close while the phone page is served: sharing keeps running until Stop sharing is pressed.
    bool keepsRunning() const override { return server.running(); }
    void blur() override { portFocus = false; }
    void say(const std::string& s) {
        toast = s;
        toastUntil = Clock::now() + std::chrono::seconds(4);
    }

    static std::string portConf() { return stateDir() + "/phone.conf"; }
    void savePort() const {
        mkdir(stateDir().c_str(), 0755);
        std::ofstream f(portConf(), std::ios::trunc);
        f << "port=" << portText << "\napplied=" << appliedPort << "\n";
    }

    // The URL for the address chosen among the local ones (a phone may reach one interface and not another).
    std::string displayUrl() const {
        if (!shown.running) return "";
        if (addrs.empty() || shown.token.empty()) return shown.url;
        return "http://" + addrs[addrIndex % addrs.size()] + ":" + std::to_string(shown.port) + "/" + shown.token + "/";
    }

    bool tick() override {
        bool changed = dirty;
        dirty = false;
        // Another WiFi, a VPN coming up: the address the phone must open changes too. Read the list again now and then
        // (getifaddrs is cheap but not free), and make the QR follow when it does.
        if (Clock::now() - addrsAt > std::chrono::seconds(3)) {
            addrsAt = Clock::now();
            std::vector<std::string> now = phone_share::ShareServer::localAddresses();
            if (now != addrs) {
                addrs = std::move(now);
                if (addrIndex >= addrs.size()) addrIndex = 0;
                makeQr(displayUrl());
                changed = true;
            }
        }
        if (server.running()) {
            auto now = server.snapshot();
            if (now.revision != shown.revision || now.running != shown.running) changed = true;
            shown = std::move(now);
        } else if (shown.running) {
            shown = {};
            changed = true;
        }
        // The page follows the shell theme: tickAll reloads colors.json, then the page's colors are pushed again.
        if (server.running() && g.colorsStamp != themeStamp) {
            themeStamp = g.colorsStamp;
            server.setTheme(phThemeJson());
        }
        if (fwJob.running() && fwJob.poll()) {
            std::string first = trClean(fwJob.out), line;
            std::istringstream in(first);
            while (std::getline(in, line) && (line = trTrim(line)).empty()) {}
            // lost: the exit status went to another reaper; the command's own output is all that is left to judge by.
            const bool ok = fwJob.ok || (fwJob.lost && fwJob.out.empty());
            fwFailed = !ok;
            fwStatus = ok ? phT("Port opened") : (line.empty() ? phT("The command failed") : line);
            if (ok && fwPort > 0) { appliedPort = fwPort; savePort(); }
            changed = true;
        }
        if (picker.active() && picker.finished()) {
            // The output is the truth, not the exit code: the code can be lost to another reaper of the child.
            for (const std::string& p : conv::parsePaths(picker.output()))
                if (conv::fileSize(p) >= 0) server.addFile(p);
            changed = true;
        }
        if (!toast.empty() && Clock::now() >= toastUntil) { toast.clear(); changed = true; }
        return changed;
    }

    // The QR code of the address, made in process: a rectangle per run of modules, drawn with no smoothing.
    void makeQr(const std::string& url) {
        if (url == qrUrl) return;
        qrUrl = url;
        qrCode = {};
        qrError.clear();
        if (url.empty()) return;
        qrCode = qrEncode(url);
        if (!qrCode.ok) qrError = phT("The address is too long for a QR code");
    }

    int portValue() const { return portText.empty() ? 0 : std::atoi(portText.c_str()); }

    void toggle() {
        if (server.running()) {
            server.stop();
            shown = {};
            dirty = true;
            return;
        }
        const int port = portValue();
        if (!portText.empty() && (port < 1 || port > 65535)) {
            say(phT("The port must be between 1 and 65535"));
            return;
        }
        // The destination is the Downloads folder the shell's Files window knows (no picker: one place, found again).
        if (!server.start(homeDir() + "/Downloads", phSharePage(), "", static_cast<uint16_t>(port))) {
            const auto s = server.snapshot();
            say(s.error.empty() ? phT("Could not start sharing") : std::string((s.error.c_str())));
            return;
        }
        shown = server.snapshot();
        if (portText.empty()) {  // the port the server picked is shown (and kept), so the firewall can be opened for it
            portText = std::to_string(shown.port);
            portCur = portText.size();
        }
        savePort();
        themeStamp = g.colorsStamp;
        server.setTheme(phThemeJson());
        makeQr(displayUrl());
        dirty = true;
    }

    void copy() {
        const std::string url = displayUrl();
        if (url.empty()) return;
        if (!phCopy(url)) { say(phT("Could not copy")); return; }
        say(phT("Copied to the clipboard"));
    }

    // The port the firewall should open: the one typed, or the one the running server got.
    int firewallPort() const {
        if (!portText.empty()) return portValue();
        return shown.running ? shown.port : 0;
    }

    void applyFirewall() {
        if (fwJob.running()) return;
        const int port = firewallPort();
        if (port <= 0) { say(phT("Set a port first")); return; }
        if (fwTool.empty() || phFind(fwTool.c_str()).empty()) { say(phT("No firewall program found")); return; }
        const std::string pkexec = phFind("pkexec");
        if (pkexec.empty()) { say(phT("pkexec is not installed")); return; }
        const std::string p = std::to_string(port), old = std::to_string(appliedPort);
        // One prompt for both steps: the rule of the port applied before goes, the new one comes in the same privileged command.
        std::string script;
        if (fwTool == "ufw") {
            if (appliedPort > 0) script += "ufw delete allow " + old + "/tcp >/dev/null 2>&1; ";
            script += "ufw allow " + p + "/tcp";
        } else if (fwTool == "firewall-cmd") {
            if (appliedPort > 0) script += "firewall-cmd --remove-port=" + old + "/tcp >/dev/null 2>&1; ";
            script += "firewall-cmd --add-port=" + p + "/tcp";
        } else if (fwTool == "nft") {
            // The rule says rei-share, so it is found by handle and deleted before the new one: applying again changes nothing twice.
            // -a prints the handle ("# handle 12") at the end of each rule line: without it the last word is the comment, not a number.
            script += "for h in $(nft -a list chain inet filter input 2>/dev/null | awk '/rei-share/ {print $NF}'); do nft delete rule inet filter input handle $h; done; ";
            script += "nft insert rule inet filter input tcp dport " + p + " accept comment \"rei-share\"";
        } else if (fwTool == "iptables") {
            if (appliedPort > 0) script += "while iptables -D INPUT -p tcp --dport " + old + " -j ACCEPT 2>/dev/null; do :; done; ";
            script += "iptables -I INPUT -p tcp --dport " + p + " -j ACCEPT";
        } else {
            say(phT("No firewall program found"));
            return;
        }
        // pkexec gives root a secure PATH: the sbin folders (where nft, iptables and ufw live) are put back.
        script = "PATH=\"$PATH:/usr/sbin:/sbin\"; " + script;
        fwStatus.clear();
        fwPort = port;
        // `sh -s` reads the script from stdin, so the command line is the same every time: polkit keeps the
        // authorization for a few minutes and the next Apply does not ask for the password again.
        if (!fwJob.start({pkexec, "/bin/sh", "-s"}, script, 120000, true, true)) say(phT("Could not start"));
    }

    void startPick() {
        if (picker.active() || !shown.running) return;
        const std::string files = filesProgram();
        if (files.empty()) { say(phT("The Files app is not installed")); return; }
        if (!picker.start({files, "--pick", "--multiple", "--title", ("Send files to the phone"), "--", homeDir()}, false))
            say(phT("No file dialog found"));
    }

    // ---- drawing --------------------------------------------------------------------------------------------------------------
    bool hot(Rect r, int id, int arg = 0) {
        hits.push_back({r, id, arg});
        return hover == id && (arg == 0 || hoverArg == arg);
    }
    void card(cairo_t* cr, Rect r) {
        src(cr, g.color("surface_container"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_fill(cr);
    }
    double pillW(const std::string& s, bool ic) const {
        double tw = 0, th = 0;
        measure(s, 15, true, 0, tw, th);
        return 30 + (ic ? 26 : 0) + tw;
    }
    void pill(cairo_t* cr, Rect r, const std::string& label, const char* ic, bool filled, bool hov, double alpha = 1) {
        const Color bg = filled ? g.color("primary") : g.color("secondary_container"), fg = filled ? g.color("on_primary") : g.color("on_secondary_container");
        src(cr, hov ? mix(fg, bg, 0.14) : bg, alpha);
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
        cairo_fill(cr);
        double tw = 0, th = 0;
        measure(label, 15, true, 0, tw, th);
        double x = r.x + (r.w - (ic ? 26 : 0) - tw) / 2;
        if (ic) { ::icon(cr, ic, x, r.y + (r.h - 18) / 2, 18, fg); x += 26; }
        text(cr, label, x, r.y + (r.h - th) / 2, 15, true, fg, 0, alpha);
    }
    void line(cairo_t* cr, const std::string& s, double x, double y, double px, bool bold, const Color& c, double wrap = 0) {
        text(cr, s, x, y, px, bold, c, wrap);
    }
    void bar(cairo_t* cr, Rect r, double frac) {
        src(cr, g.color("surface_container_highest"));
        rrect(cr, r.x, r.y, r.w, r.h, r.h / 2);
        cairo_fill(cr);
        if (frac <= 0) return;
        src(cr, g.color("primary"));
        rrect(cr, r.x, r.y, std::max(r.h, r.w * std::min(1.0, frac)), r.h, r.h / 2);
        cairo_fill(cr);
    }
    void drawQr(cairo_t* cr, Rect box) {
        src(cr, {1, 1, 1});
        rrect(cr, box.x, box.y, box.w, box.h, uimetric::kWindow);
        cairo_fill(cr);
        if (!qrCode.ok) return;
        src(cr, {0, 0, 0});
        qrPaint(cr, qrCode, box.x + 10, box.y + 10, box.w - 20);
    }

    void drawPort(cairo_t* cr, Rect r) {
        portBox = r;
        const bool hv = hot(r, PortField);
        src(cr, g.color(hv || portFocus ? "surface_container_highest" : "surface_container_high"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
        cairo_fill(cr);
        if (portFocus) {
            src(cr, g.color("primary"));
            rrect(cr, r.x + 1, r.y + 1, r.w - 2, r.h - 2, uimetric::kControl - 1);
            cairo_set_line_width(cr, 2);
            cairo_stroke(cr);
        }
        const std::string s = portText.empty() ? phT("Auto") : portText;
        double tw = 0, th = 0;
        measure(s, 15, false, 0, tw, th);
        const double x = r.x + 14, y = r.y + (r.h - th) / 2;
        text(cr, s, x, y, 15, false, g.color(portText.empty() ? "on_surface_variant" : "on_surface"));
        if (!portFocus) return;
        const auto idle = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - lastKey).count();
        if (idle >= 1000 && idle % 1000 >= 600) return;
        double cw = 0, ch = 0;
        measure(portText.substr(0, portCur), 15, false, 0, cw, ch);
        src(cr, g.color("primary"));
        cairo_rectangle(cr, x + cw, r.y + (r.h - 20) / 2, 2, 20);
        cairo_fill(cr);
    }

    void drawShare(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        ::icon(cr, "smartphone", c.x + 24, c.y + 22, 28, primary);
        line(cr, phT("Phone Share"), c.x + 62, c.y + 22, 20, true, fg);
        line(cr, phT("Send files from your phone to this computer over the local network."), c.x + 62, c.y + 50, 14, false, dim, c.w - 90);

        const double qy = c.y + 108, qrSide = 190;
        const Rect qr{c.x + 24, qy, qrSide, qrSide};
        if (shown.running && qrCode.ok) {
            drawQr(cr, qr);
        } else {
            src(cr, g.color("surface_container_high"));
            rrect(cr, qr.x, qr.y, qr.w, qr.h, uimetric::kWindow);
            cairo_fill(cr);
            ::icon(cr, "qr-code", qr.x + (qr.w - 56) / 2, qr.y + (qr.h - 56) / 2 - 8, 56, dim);
            const std::string hint = !shown.running ? "" : qrError;
            if (!hint.empty()) {
                double tw = 0, th = 0;
                measure(hint, 12, false, qr.w - 24, tw, th);
                text(cr, hint, qr.x + 12, qr.y + qr.h - 12 - th, 12, false, dim, qr.w - 24);
            }
        }
        const double tx = qr.x + qr.w + 20, tw = c.x + c.w - 24 - tx;
        src(cr, shown.running ? primary : dim);
        cairo_arc(cr, tx + 5, qy + 9, 5, 0, 2 * M_PI);
        cairo_fill(cr);
        line(cr, phT(shown.running ? "Sharing" : "Not sharing"), tx + 18, qy, 16, true, shown.running ? primary : dim);
        if (shown.running) {
            line(cr, displayUrl(), tx, qy + 28, 12, false, fg, tw);
            double chipX = tx, chipY = qy + 92;
            for (size_t i = 0; i < addrs.size() && i < 4 && addrs.size() > 1; i++) {  // one address needs no choice
                const std::string& a = addrs[i];
                double aw = 0, ah = 0;
                measure(a, 12, false, 0, aw, ah);
                const Rect chip{chipX, chipY, aw + 20, 24};
                if (chip.x + chip.w > tx + tw) break;
                const bool sel = i == addrIndex;
                src(cr, sel ? primary : g.color("surface_container_high"));
                rrect(cr, chip.x, chip.y, chip.w, chip.h, uimetric::kControl);
                cairo_fill(cr);
                text(cr, a, chip.x + 10, chip.y + (chip.h - ah) / 2, 12, sel, sel ? g.color("on_primary") : dim);
                hot(chip, AddrChip, static_cast<int>(i));
                chipX += chip.w + 6;
            }
            const std::string copyLabel = phT("Copy");
            const Rect cb{tx, qy + 128, pillW(copyLabel, true), 36};
            pill(cr, cb, copyLabel, "copy", false, hot(cb, Copy));
            line(cr, phT("Scan the code with the phone's camera."), tx, qy + 170, 12, false, dim, tw);
        } else {
            line(cr, phT("Start sharing to show the QR code."), tx, qy + 30, 13, false, dim, tw);
            line(cr, phT("Files are saved in Downloads."), tx, qy + 80, 13, false, dim, tw);
        }

        const double py = qr.y + qr.h + 26;
        line(cr, phT("Port"), c.x + 24, py + 11, 14, false, dim);
        drawPort(cr, {c.x + 72, py, 104, 40});
        const std::string applyLabel = phT(fwJob.running() ? "Applying" : "Apply");
        const Rect ab{c.x + 184, py, pillW(applyLabel, false) + 6, 40};
        pill(cr, ab, applyLabel, nullptr, false, !fwJob.running() && hot(ab, Apply), fwJob.running() ? 0.5 : 1);
        const std::string fw = !fwStatus.empty() ? fwStatus : fwTool.empty() ? phT("No firewall program found") : fwTool;
        line(cr, fw, ab.x + ab.w + 14, py + 10, 13, false, !fwStatus.empty() && fwFailed ? g.color("error") : dim, c.x + c.w - 24 - (ab.x + ab.w + 14));

        const std::string label = phT(shown.running ? "Stop sharing" : "Start sharing");
        const Rect b{c.x + 24, c.y + c.h - 64, pillW(label, true), 44};
        pill(cr, b, label, shown.running ? "stop-circle" : "play-circle", true, hot(b, Toggle));
        if (!toast.empty())
            line(cr, toast, b.x + b.w + 16, b.y + 14, 14, true, primary, c.x + c.w - 24 - (b.x + b.w + 16));
    }

    void drawRow(cairo_t* cr, Rect c, double& y, const std::string& name, const std::string& detail, double frac, bool done) {
        const Rect r{c.x + 12, y, c.w - 24, 52};
        src(cr, g.color("surface_container_high"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
        cairo_fill(cr);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant");
        ::icon(cr, done ? "check-circle" : "file-send", r.x + 16, r.y + 14, 24, done ? g.color("primary") : dim);
        line(cr, name, r.x + 52, r.y + 8, 15, true, fg, r.w - 52 - 110);
        double tw = 0, th = 0;
        measure(detail, 13, false, 0, tw, th);
        text(cr, detail, r.x + r.w - 16 - tw, r.y + 9, 13, false, dim);
        if (!done) bar(cr, {r.x + 52, r.y + 38, r.w - 68, 4}, frac);
        y += 60;
    }

    void drawLog(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        ::icon(cr, "download-minimalistic", c.x + 24, c.y + 22, 28, primary);
        line(cr, phT("Transfers"), c.x + 62, c.y + 22, 20, true, fg);

        double y = c.y + 92;
        line(cr, phT("To the phone"), c.x + 24, y, 14, true, dim);
        const std::string addLabel = phT("Add files");
        const Rect ab{c.x + c.w - 24 - pillW(addLabel, true), y - 9, pillW(addLabel, true), 32};
        pill(cr, ab, addLabel, "add-circle", false, shown.running && hot(ab, AddFiles), shown.running ? 1 : 0.4);
        y += 38;
        int rows = 0;
        for (const auto& [id, path] : shown.files) {
            if (rows++ >= 4 || y + 44 > c.y + c.h - 180) break;
            const Rect r{c.x + 12, y, c.w - 24, 44};
            src(cr, g.color("surface_container_high"));
            rrect(cr, r.x, r.y, r.w, r.h, uimetric::kControl);
            cairo_fill(cr);
            ::icon(cr, "file", r.x + 14, r.y + 10, 24, dim);
            line(cr, conv::baseName(path), r.x + 48, r.y + 12, 14, false, fg, r.w - 48 - 110);
            const std::string size = conv::humanSize(conv::fileSize(path));
            double tw = 0, th = 0;
            measure(size, 13, false, 0, tw, th);
            text(cr, size, r.x + r.w - 50 - tw, r.y + 13, 13, false, dim);
            const Rect xb{r.x + r.w - 38, r.y + 8, 28, 28};
            if (hot(xb, RemoveFile, static_cast<int>(id))) {
                src(cr, fg, 0.10);
                rrect(cr, xb.x, xb.y, xb.w, xb.h, 14);
                cairo_fill(cr);
            }
            ::icon(cr, "close-circle", xb.x + 6, xb.y + 6, 16, dim);
            y += 50;
        }
        if (shown.files.empty()) {
            line(cr, phT("Nothing yet: add files to send them to the phone."), c.x + 24, y, 13, false, dim, c.w - 48);
            y += 34;
        }
        y += 10;
        line(cr, phT("From the phone") + "  \xC2\xB7  ~/Downloads", c.x + 24, y, 14, true, dim);
        y += 30;
        for (const auto& a : shown.active) {
            if (y + 52 > c.y + c.h) return;
            const double frac = a.total > 0 ? static_cast<double>(a.received) / static_cast<double>(a.total) : 0;
            drawRow(cr, c, y, a.name, phSize(a.received), frac, false);
        }
        for (const auto& [name, bytes] : shown.recent) {
            if (y + 52 > c.y + c.h) return;
            drawRow(cr, c, y, name, phSize(bytes), 1, true);
        }
        if (shown.active.empty() && shown.recent.empty())
            line(cr, shown.running ? phT("No uploads yet") : phT("Start sharing to receive files."), c.x + 24, y, 15, false, dim, c.w - 48);
        if (!shown.error.empty())
            line(cr, shown.error, c.x + 24, c.y + c.h - 40, 13, false, g.color("error"), c.w - 48);
    }

    void draw(cairo_t* cr, Rect r) override {
        hits.clear();
        constexpr double gap = 12;
        const double w = std::clamp(r.w * 0.48, 380.0, 560.0);
        drawShare(cr, {0, 0, w, r.h});
        drawLog(cr, {w + gap, 0, r.w - w - gap, r.h});
    }

    // ---- input ----------------------------------------------------------------------------------------------------------------
    std::pair<int, int> hitAt(double x, double y) const {
        for (auto it = hits.rbegin(); it != hits.rend(); ++it)
            if (it->r.contains(x, y)) return {it->id, it->arg};
        return {None, 0};
    }
    bool motion(double x, double y) override {
        const auto [id, arg] = hitAt(x, y);
        const bool changed = id != hover || arg != hoverArg;
        hover = id;
        hoverArg = arg;
        return changed;
    }
    bool leave() override {
        const bool was = hover != None;
        hover = None;
        return was;
    }
    Cursor cursor(double x, double y) const override {
        const auto [id, arg] = hitAt(x, y);
        if (id == PortField) return Cursor::Text;
        return id != None ? Cursor::Pointer : Cursor::Default;
    }
    bool click(double x, double y, bool press) override {
        if (!press) return false;
        const auto [id, arg] = hitAt(x, y);
        if (id == PortField) {
            portFocus = true;
            portCur = tbCaretAt(portText, 15, x - (portBox.x + 14));
            lastKey = Clock::now();
            return true;
        }
        const bool had = portFocus;
        portFocus = false;
        if (had) savePort();
        if (id == Toggle) toggle();
        else if (id == Copy) copy();
        else if (id == Apply) applyFirewall();
        else if (id == AddrChip && arg >= 0 && arg < static_cast<int>(addrs.size())) {
            addrIndex = static_cast<size_t>(arg);
            makeQr(displayUrl());
            dirty = true;
        } else if (id == AddFiles) startPick();
        else if (id == RemoveFile) { server.removeFile(static_cast<uint64_t>(arg)); dirty = true; }
        return id != None || had;
    }

    bool key(const KeyEvent& k) override {
        if (!portFocus) return false;
        lastKey = Clock::now();
        if (k.ctrl) return false;
        switch (k.sym) {
            case XKB_KEY_Escape:
            case XKB_KEY_Return:
            case XKB_KEY_KP_Enter:
            case XKB_KEY_Tab:
                portFocus = false;
                savePort();
                return true;
            case XKB_KEY_BackSpace:
                if (portCur > 0) { portText.erase(portCur - 1, 1); portCur--; }
                return true;
            case XKB_KEY_Delete:
                if (portCur < portText.size()) portText.erase(portCur, 1);
                return true;
            case XKB_KEY_Left: if (portCur > 0) portCur--; return true;
            case XKB_KEY_Right: if (portCur < portText.size()) portCur++; return true;
            case XKB_KEY_Home: portCur = 0; return true;
            case XKB_KEY_End: portCur = portText.size(); return true;
            default: break;
        }
        for (const char ch : k.text)
            if (ch >= '0' && ch <= '9' && portText.size() < 5) portText.insert(portCur++, 1, ch);
        return true;
    }
};
