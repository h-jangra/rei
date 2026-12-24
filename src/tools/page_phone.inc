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

// The page the phone opens (page.html in the repo root, embedded here): this computer's clipboard text and a box to
// send text back (GET/POST /<token>/clip), a picker to send files here (a queue with a bar per file and one for all
// of them), and the offers of this computer. No external anything (the phone may have no internet): every style and
// script is in this string, and every address is relative to the token path the page was served under. Its colors are the shell's.
std::string phSharePage() {
    std::string page = R"HTML(
<!doctype html>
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
section{margin-bottom:14px;padding:16px;border-radius:var(--r-lg);background:var(--surface)}
/* clipboard */
textarea{display:block;width:100%;min-height:76px;padding:12px 14px;margin-bottom:10px;border:1px solid var(--surface2);border-radius:var(--r-md);background:var(--bg);color:var(--text);font:inherit;font-size:16px;resize:vertical}
textarea:focus-visible{outline:2px solid var(--primary);outline-offset:2px}
.wide{width:100%}
.from{display:flex;align-items:center;gap:12px;margin-top:12px;padding:12px 14px;border-radius:var(--r-md);background:var(--bg)}
.cliptext{max-height:96px;overflow:auto;white-space:pre-wrap;overflow-wrap:anywhere;user-select:text}
.ctitle{display:flex;justify-content:space-between;align-items:center;gap:10px;flex-wrap:wrap;margin:0 2px 12px;font-size:13px;font-weight:600;letter-spacing:.4px;text-transform:uppercase;color:var(--dim)}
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
.pick{display:flex;flex-direction:column;align-items:center;justify-content:center;position:relative;min-height:80px;padding:14px;border-radius:var(--r-lg);background:var(--primary);color:var(--on-primary);font-size:17px;font-weight:600;text-align:center;cursor:pointer;user-select:none}
.pick small{display:block;margin-top:4px;font-size:13px;font-weight:400;opacity:.75}
.pick:active{filter:brightness(.92)}
.pick.over{outline:2px dashed var(--primary);outline-offset:4px}
.pick input{position:absolute;inset:0;width:100%;height:100%;opacity:0;cursor:pointer;font-size:16px}

/* progress */
.agg{margin-top:12px;padding:14px 16px;border-radius:var(--r-md);background:var(--bg)}
.aggtop{display:flex;justify-content:space-between;gap:10px;font-size:14px;font-weight:600}
.agg .meta{margin-top:6px}
.bar{height:6px;margin-top:10px;border-radius:3px;background:var(--surface2);overflow:hidden}
.fill{height:100%;width:0;background:var(--primary);border-radius:inherit;transition:width .12s linear}

/* rows */
.row{display:flex;justify-content:space-between;align-items:center;gap:12px;padding:14px 16px;margin-bottom:10px;border-radius:var(--r-md);background:var(--bg)}
.row:last-child{margin-bottom:0}
.info{min-width:0;flex:1}
.name{color:var(--text);font-weight:500;overflow-wrap:anywhere;display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}
.meta{margin-top:2px;color:var(--dim);font-size:13px}
.empty{padding:26px 16px;text-align:center;border:2px dashed var(--surface2);border-radius:var(--r-md);color:var(--dim);font-size:14px}
.empty b{display:block;margin-bottom:4px;color:var(--text);font-weight:600}

/* upload queue */
#queue:not(:empty){margin-top:12px}
.q{padding:14px 16px;margin-bottom:10px;border-radius:var(--r-md);background:var(--bg)}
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

<section aria-labelledby="h-clip">
  <div class="ctitle"><h2 class="t" id="h-clip">Clipboard</h2></div>
  <textarea id="cliptx" aria-label="Text to send to PC" placeholder="Long-press to paste text"></textarea>
  <button type="button" class="btn wide" id="clipsend">Send to PC</button>
  <div class="from">
    <div class="info"><div class="meta">From PC</div><div class="cliptext" id="cliprx">Nothing yet</div></div>
    <button type="button" class="btn sec" id="clipcopy" hidden>Copy</button>
  </div>
</section>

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
    <button type="button" class="btn" id="go" hidden>Upload</button>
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
addEventListener("online",()=>{load();loadClip();pump();});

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
document.addEventListener("visibilitychange",()=>{if(!document.hidden){load();loadClip();}});
setInterval(()=>{if(!document.hidden){load();loadClip();loadTheme();}},5000);

/* clipboard: plain http has no Clipboard API, so copying falls back to execCommand */
let pcClip="";
async function loadClip(){
  try{
    const r=await fetch("/"+TOKEN+"/clip",{cache:"no-store"});
    if(!r.ok)return;
    const d=await r.json();
    const t=typeof d.text==="string"?d.text:"";
    if(t===pcClip)return;
    pcClip=t;
    $("cliprx").textContent=t||"Nothing yet";
    $("clipcopy").hidden=!t;
  }catch(_){}
}
function note(btn,msg){
  clearTimeout(btn._t);
  if(!btn._label)btn._label=btn.textContent;
  btn.textContent=msg;say(msg);
  btn._t=setTimeout(()=>{btn.textContent=btn._label;},2500);
}
function oldCopy(t){
  const a=document.createElement("textarea");
  a.value=t;a.readOnly=true;a.style.position="fixed";a.style.opacity="0";
  document.body.appendChild(a);
  a.focus();a.select();a.setSelectionRange(0,t.length);
  let ok=false;
  try{ok=document.execCommand("copy");}catch(_){}
  a.remove();
  return ok;
}
$("clipcopy").addEventListener("click",async()=>{
  let ok=false;
  if(window.isSecureContext&&navigator.clipboard){
    try{await navigator.clipboard.writeText(pcClip);ok=true;}catch(_){}
  }
  if(!ok)ok=oldCopy(pcClip);
  note($("clipcopy"),ok?"Copied \u2713":"Long-press to copy");
});
$("clipsend").addEventListener("click",async()=>{
  const b=$("clipsend"),t=$("cliptx").value;
  if(!t){note(b,"Paste some text first");return;}
  b.disabled=true;
  try{
    const r=await fetch("/"+TOKEN+"/clip",{method:"POST",headers:{"Content-Type":"text/plain;charset=utf-8"},body:t});
    if(r.ok){$("cliptx").value="";note(b,"Sent \u2713");}
    else note(b,"Failed: error "+r.status);
  }catch(_){note(b,"Can't reach your PC");}
  b.disabled=false;
});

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
  go.hidden=!ready;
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
loadClip();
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
    enum Id { None, Toggle, Copy, AddFiles, RemoveFile };
    struct Hit { Rect r; int id, arg = 0; };

    phone_share::ShareServer server;
    phone_share::ShareServer::Snapshot shown;
    std::vector<Hit> hits;
    int hover = None, hoverArg = 0;
    QrCode qrCode;  // the QR code of the address, made in process (src/qr/)
    std::string qrUrl, qrError;
    std::string toast;
    Clock::time_point toastUntil{};
    std::vector<std::string> addrs;  // the 192.168.x.x addresses (the ones a phone on this LAN can reach)
    Clock::time_point addrsAt{};  // when the address list was last read (the network can change while the page is open)
    Clock::time_point clipAt{};   // when this computer's clipboard was last read for the phone page
    std::string clipSent;         // the clipboard text last handed to the phone (so an unchanged one is not sent again)
    unsigned long clipSeen = 0;   // the phone-sent clipboard sequence already applied here

    // The configured sharing port (phone.conf; empty until the first start picks one and keeps it), and the
    // firewall state for it: the input chain of /etc/nftables.conf and whether the phone has connected yet.
    std::string portText;
    phone_share::NftInput fw;
    bool fwNoConnect = false;  // sharing is on, the port is not accepted in the ruleset, and no phone has opened the page
    Clock::time_point shareSince{};

    conv::Proc picker;  // the Files app as a file dialog, as the other Tools pages start it
    bool dirty = true;
    time_t themeStamp = 0;  // the colors.json mtime the page's colors were last sent for

    const char* name() const override { return "Phone"; }
    const char* icon() const override { return "smartphone"; }
    ~PhonePage() override { server.stop(); }
    static std::vector<std::string> lanAddrs() {
        std::vector<std::string> out;
        for (const std::string& a : phone_share::ShareServer::localAddresses())
            if (a.rfind("192.168.", 0) == 0) out.push_back(a);
        return out;
    }
    void init() override {
        std::ifstream f(portConf());
        for (std::string line; std::getline(f, line);)
            if (line.rfind("port=", 0) == 0) portText = line.substr(5);
        addrs = lanAddrs();
    }
    // While files arrive (or the QR is being made) the window redraws at full rate, so the bars move with the bytes.
    bool animating() const override {
        return !shown.active.empty() || !toast.empty() || picker.active();
    }
    // The window may close while the phone page is served: sharing keeps running until Stop sharing is pressed.
    bool keepsRunning() const override { return server.running(); }
    void say(const std::string& s) {
        toast = s;
        toastUntil = Clock::now() + std::chrono::seconds(4);
    }

    static std::string portConf() { return stateDir() + "/phone.conf"; }
    void savePort() const {
        mkdir(stateDir().c_str(), 0755);
        std::ofstream f(portConf(), std::ios::trunc);
        f << "port=" << portText << "\n";
    }

    // The URL on the LAN address: the first 192.168.x.x one (the default route's, usually), else the server's own.
    std::string displayUrl() const {
        if (!shown.running) return "";
        if (addrs.empty() || shown.token.empty()) return shown.url;
        return "http://" + addrs[0] + ":" + std::to_string(shown.port) + "/" + shown.token + "/";
    }

    bool tick() override {
        bool changed = dirty;
        dirty = false;
        // Another WiFi, a VPN coming up: the address the phone must open changes too. Read the list again now and then
        // (getifaddrs is cheap but not free), and make the QR follow when it does.
        if (Clock::now() - addrsAt > std::chrono::seconds(3)) {
            addrsAt = Clock::now();
            std::vector<std::string> now = lanAddrs();
            if (now != addrs) {
                addrs = std::move(now);
                makeQr(displayUrl());
                changed = true;
            }
            if (server.running()) refreshFw();  // the ruleset file can change while sharing
        }
        if (server.running()) {
            auto now = server.snapshot();
            if (now.revision != shown.revision || now.running != shown.running) changed = true;
            shown = std::move(now);
        } else if (shown.running) {
            shown = {};
            changed = true;
        }
        if (server.running()) {
            // The phone page shows this computer's clipboard: read it now and then while sharing (wl-paste answers
            // at once; the 2s gap keeps the forking off the redraw path).
            if (Clock::now() - clipAt >= std::chrono::seconds(2)) {
                clipAt = Clock::now();
                std::string t;
                if (ffPasteText(t) && t != clipSent) { clipSent = t; server.setClip(t); }
            }
            // ...and the other way: text the phone sent becomes this computer's clipboard, once per send.
            if (shown.clipSeq != clipSeen) {
                clipSeen = shown.clipSeq;
                clipSent = shown.clipFromPhone;
                if (!shown.clipFromPhone.empty() && phCopy(shown.clipFromPhone)) say(phT("Copied from the phone"));
            }
            // The phone still has not opened the page a while after starting, and the ruleset does not accept
            // the port: the firewall is the likely reason, and the card shows the command to allow it.
            const bool noConnect = !fw.portAccepted && shareSince != Clock::time_point{} &&
                                   Clock::now() - shareSince >= std::chrono::seconds(20) && shown.pageViews == 0;
            if (noConnect != fwNoConnect) { fwNoConnect = noConnect; changed = true; }
        }
        // The page follows the shell theme: tickAll reloads colors.json, then the page's colors are pushed again.
        if (server.running() && g.colorsStamp != themeStamp) {
            themeStamp = g.colorsStamp;
            server.setTheme(phThemeJson());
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
            clipSent.clear();
            clipSeen = 0;
            clipAt = {};
            shareSince = {};
            fwNoConnect = false;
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
        if (portText.empty()) {  // keep the picked port as the configured one: a firewall rule for it stays valid
            portText = std::to_string(shown.port);
        }
        savePort();
        refreshFw();
        shareSince = Clock::now();
        fwNoConnect = false;
        clipSent.clear();
        clipSeen = 0;
        clipAt = {};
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

    // The firewall's view of the sharing port, from /etc/nftables.conf (the file the nftables service loads at
    // boot): which chain hooks input, and whether it accepts the port. This page only ever reads the file; the
    // allow command below is the user's to run, live and persisted in that same file. Nothing is flushed or
    // rewritten here.
    void refreshFw() { fw = phone_share::nftInput(readFile("/etc/nftables.conf"), portValue() ? portValue() : shown.port); }
    std::string fwRule(int p) const {
        return (fw.found ? fw.family : "inet") + " " + (fw.found ? fw.table : "filter") + " " +
               (fw.found ? fw.chain : "input") + " tcp dport " + std::to_string(p) + " accept";
    }
    std::string fwCmd(int p) const { return "sudo nft add rule " + fwRule(p); }
    std::string fwPersistCmd(int p) const { return "sudo sh -c \"echo 'add rule " + fwRule(p) + "' >> /etc/nftables.conf\""; }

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
        src(cr, g.color("surface_container_high"));
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_fill(cr);
        src(cr, g.color("outline_variant"), 0.55);
        cairo_set_line_width(cr, 1);
        rrect(cr, r.x, r.y, r.w, r.h, uimetric::kWindow);
        cairo_stroke(cr);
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

    // The top card: the QR code on the left and, centred on it, one row holding the Start/Stop sharing button
    // and (while sharing) the LAN URL with its Copy button. The row never moves: starting or stopping only shows
    // or hides the URL pill beside the button. Under it, only when needed, the firewall hint.
    void drawShare(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        const double qy = c.y + 16;
        const Rect qr{c.x + 16, qy, 150, 150};
        if (shown.running && qrCode.ok) {
            drawQr(cr, qr);
        } else {
            src(cr, g.color("surface_container"));
            rrect(cr, qr.x, qr.y, qr.w, qr.h, uimetric::kWindow);
            cairo_fill(cr);
            ::icon(cr, "qr-code", qr.x + (qr.w - 44) / 2, qr.y + (qr.h - 44) / 2 - 6, 44, dim);
            if (!qrError.empty()) {
                double tw = 0, th = 0;
                measure(qrError, 12, false, qr.w - 20, tw, th);
                text(cr, qrError, qr.x + 10, qr.y + qr.h - 10 - th, 12, false, dim, qr.w - 20);
            }
        }
        const double tx = qr.x + qr.w + 20, tw = c.x + c.w - 16 - tx;
        const double rowY = qy + (qr.h - 38) / 2;  // centred on the QR, in both states
        const std::string label = phT(shown.running ? "Stop sharing" : "Start sharing");
        const Color bc = shown.running ? g.color("error") : primary;
        double lw = 0, lh = 0;
        measure(label, 16, true, 0, lw, lh);
        const Rect b{tx, rowY, lw + 38, 38};
        if (hot(b, Toggle)) {
            src(cr, bc, 0.12);
            rrect(cr, b.x - 6, b.y - 2, b.w + 12, b.h + 4, uimetric::kControl);
            cairo_fill(cr);
        }
        ::icon(cr, shown.running ? "stop-circle" : "play-circle", b.x + 4, rowY + (38 - 22) / 2, 22, bc);
        text(cr, label, b.x + 32, rowY + (38 - lh) / 2, 16, true, bc);
        double y = rowY + 38;
        if (shown.running) {
            const Rect up{b.x + b.w + 12, rowY, tx + tw - (b.x + b.w + 12), 38};
            src(cr, g.color("surface_container"));
            rrect(cr, up.x, up.y, up.w, up.h, uimetric::kControl);
            cairo_fill(cr);
            const std::string copyLabel = phT("Copy");
            const Rect cb{up.x + up.w - 6 - pillW(copyLabel, true), up.y + 3, pillW(copyLabel, true), 32};
            std::string url = displayUrl();  // one line, cut with an ellipsis only when the window is too narrow for it
            double uw = 0, uh = 0;
            measure(url, 12, false, 0, uw, uh);
            bool cut = false;
            while (uw > up.w - cb.w - 34 && url.size() > 1) { url.pop_back(); cut = true; measure(url + "\xE2\x80\xA6", 12, false, 0, uw, uh); }
            text(cr, cut ? url + "\xE2\x80\xA6" : url, up.x + 12, up.y + (up.h - uh) / 2, 12, false, fg);
            pill(cr, cb, copyLabel, "copy", false, hot(cb, Copy));
        }
        if (!toast.empty()) {
            double tw2 = 0, th = 0;
            measure(toast, 15, true, tw, tw2, th);
            if (y + 10 + th <= c.y + c.h - 8) { text(cr, toast, tx, y + 10, 15, true, primary, tw); y += 10 + th + 2; }
        }
        if (fwNoConnect) {
            y += 8;
            const int p = portValue() ? portValue() : shown.port;
            auto hintLine = [&](const std::string& s, const Color& col) {
                double w = 0, h = 0;
                measure(s, 14, false, tw, w, h);
                if (p <= 0 || y + h > c.y + c.h - 6) return;
                text(cr, s, tx, y, 14, false, col, tw);
                y += h + 2;
            };
            hintLine(phT("Port ") + std::to_string(p) + phT(" may be blocked by the firewall. Allow it:"), g.color("error"));
            if (p > 0) {
                hintLine(fwCmd(p), fg);
                hintLine(fwPersistCmd(p), fg);
                hintLine(phT("The second command makes the rule persistent across reboots."), dim);
            }
        }
    }

    void drawRow(cairo_t* cr, Rect c, double& y, const std::string& name, const std::string& detail, double frac, bool done) {
        const Rect r{c.x + 16, y, c.w - 32, 52};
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

    // The two lower cards of layout.html, side by side: what the phone is offered, and what came from it.
    void drawToPhone(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        ::icon(cr, "file-send", c.x + 16, c.y + 16, 20, primary);
        line(cr, phT("To the phone"), c.x + 44, c.y + 16, 14, true, fg);
        const std::string addLabel = phT("Add files");
        const Rect ab{c.x + c.w - 16 - pillW(addLabel, true), c.y + 12, pillW(addLabel, true), 32};
        pill(cr, ab, addLabel, "add-circle", false, shown.running && hot(ab, AddFiles), shown.running ? 1 : 0.4);

        const double y0 = c.y + 56;
        if (shown.files.empty()) {  // the dashed drop box of layout.html, inside this card
            const Rect z{c.x + 16, y0, c.w - 32, std::max(0.0, c.y + c.h - 16 - y0)};
            const std::string msg = phT("Nothing yet: add files to send them to the phone.");
            double tw = 0, th = 0;
            measure(msg, 13, false, std::max(1.0, z.w - 32), tw, th);
            if (z.h >= th) {  // short windows: the box (and its icon) shrink away instead of overflowing the card
                if (z.h >= 52) {
                    src(cr, g.color("outline_variant"));
                    cairo_set_line_width(cr, 1.5);
                    const double dash[2] = {6, 4};
                    cairo_set_dash(cr, dash, 2, 0);
                    rrect(cr, z.x, z.y, z.w, z.h, uimetric::kControl);
                    cairo_stroke(cr);
                    cairo_set_dash(cr, nullptr, 0, 0);
                }
                const double cy = z.h >= 110 ? z.y + z.h / 2 + 6 : z.y + (z.h - th) / 2;
                if (z.h >= 110) ::icon(cr, "file-send", z.x + (z.w - 32) / 2, z.y + z.h / 2 - 36, 32, dim);
                text(cr, msg, z.x + (z.w - tw) / 2, cy, 13, false, dim, std::max(1.0, z.w - 32));
            }
            return;
        }
        double y = y0;
        for (const auto& [id, path] : shown.files) {
            if (y + 44 > c.y + c.h - 16) break;
            const Rect r{c.x + 16, y, c.w - 32, 44};
            src(cr, g.color("surface_container"));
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
    }

    void drawFromPhone(cairo_t* cr, Rect c) {
        card(cr, c);
        const Color fg = g.color("on_surface"), dim = g.color("on_surface_variant"), primary = g.color("primary");
        ::icon(cr, "download-minimalistic", c.x + 16, c.y + 16, 20, primary);
        line(cr, phT("From phone"), c.x + 44, c.y + 16, 14, true, fg);
        const std::string where = "~/Downloads";
        double ww = 0, wh = 0;
        measure(where, 12, false, 0, ww, wh);
        const Rect wb{c.x + c.w - 16 - (ww + 20), c.y + 14, ww + 20, 24};
        src(cr, g.color("surface_container"));
        rrect(cr, wb.x, wb.y, wb.w, wb.h, uimetric::kControl);
        cairo_fill(cr);
        text(cr, where, wb.x + 10, wb.y + (wb.h - wh) / 2, 12, false, dim);

        double y = c.y + 56;
        if (shown.active.empty() && shown.recent.empty()) {
            const std::string msg = shown.running ? phT("No uploads yet") : phT("Start sharing to receive files.");
            double tw = 0, th = 0;
            measure(msg, 13, false, std::max(1.0, c.w - 64), tw, th);
            const double avail = c.y + c.h - 16 - y;
            if (avail >= 70) {  // the bordered box of layout.html, shrunk to the space the card has
                const Rect z{c.x + 16, y, c.w - 32, std::min(140.0, avail)};
                src(cr, g.color("outline_variant"), 0.7);
                cairo_set_line_width(cr, 1);
                rrect(cr, z.x, z.y, z.w, z.h, uimetric::kControl);
                cairo_stroke(cr);
                if (z.h >= 110) ::icon(cr, "download-minimalistic", z.x + (z.w - 28) / 2, z.y + z.h / 2 - 36, 28, dim);
                text(cr, msg, z.x + (z.w - tw) / 2, z.h >= 110 ? z.y + z.h / 2 + 2 : z.y + (z.h - th) / 2, 13, false, dim, std::max(1.0, z.w - 32));
            } else if (avail >= th) {
                text(cr, msg, c.x + 16, y + (avail - th) / 2, 13, false, dim, c.w - 32);
            }
        }
        for (const auto& a : shown.active) {
            if (y + 52 > c.y + c.h - 16) break;
            const double frac = a.total > 0 ? static_cast<double>(a.received) / static_cast<double>(a.total) : 0;
            drawRow(cr, c, y, a.name, phSize(a.received), frac, false);
        }
        for (const auto& [name, bytes] : shown.recent) {
            if (y + 52 > c.y + c.h - 16) break;
            drawRow(cr, c, y, name, phSize(bytes), 1, true);
        }
        if (!shown.error.empty())
            line(cr, shown.error, c.x + 16, c.y + c.h - 36, 13, false, g.color("error"), c.w - 32);
    }

    void draw(cairo_t* cr, Rect r) override {
        hits.clear();  // no outer card: the three cards sit directly on the page background
        constexpr double pad = 12, gap = 12;
        double topH = 182;  // the 150px QR code and the column beside it; the firewall hint needs a little more
        if (fwNoConnect) topH = 222;
        topH = std::min(topH, std::max(140.0, r.h - 2 * pad - gap - 140));  // short windows: the lower cards keep their share
        const Rect top{r.x + pad, r.y + pad, r.w - 2 * pad, topH};
        drawShare(cr, top);
        const double by = top.y + top.h + gap, bh = std::max(0.0, r.y + r.h - pad - by), bw = (top.w - gap) / 2;
        drawToPhone(cr, {top.x, by, bw, bh});
        drawFromPhone(cr, {top.x + bw + gap, by, bw, bh});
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
        return id != None ? Cursor::Pointer : Cursor::Default;
    }
    bool click(double x, double y, bool press) override {
        if (!press) return false;
        const auto [id, arg] = hitAt(x, y);
        if (id == Toggle) toggle();
        else if (id == Copy) copy();
        else if (id == AddFiles) startPick();
        else if (id == RemoveFile) { server.removeFile(static_cast<uint64_t>(arg)); dirty = true; }
        return id != None;
    }

};
