#!/usr/bin/env python3
"""LAN page that streams an OwpenGram Desktop build live over a WebSocket.

Started automatically by build-linux.sh, build-mac.sh and build-windows.bat (pass --no-monitor / -NoMonitor to
skip it). It only READS the build log and system stats; it never touches the
build. Stdlib only (WebSocket handshake and framing are implemented here).

  http://<host>:<port>/   the page
  ws://<host>:<port>/ws   one snapshot, then appended log lines + a status
                          update every second

What it understands in the log (all written by the build scripts):
  ">> text"               a build step (scripts' step() helper)
  "[i/n](lib/stage): ..." a library stage of Telegram/build/prepare (macOS)
  "#N [stage] ..."        a Docker image stage (Linux --docker)
  "[n/m] ..."             ninja progress (the app when m > 50)
  "EXIT <code> <date>"    the build finished with that exit code
The build is "running" while the pid in --pid-file is alive.
"""
import argparse
import base64
import hashlib
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
KEEP_LINES = 400

ANSI = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")
# Never show credentials: API hash assignments and any bare 32-hex token.
SECRET = re.compile(r"(API_HASH\S*?[=:\s]+)\S+|\b[0-9a-f]{32}\b", re.I)
NINJA = re.compile(r"\[(\d+)/(\d+)\]")
PREP_STAGE = re.compile(r"\[(\d+)/(\d+)\]\(([\w.-]+)/([\w.-]+?)(?:#\d+)?\):\s*(.*)")
DOCKER_STAGE = re.compile(r"^#\d+ \[([^\]]+)\]\s*(.*)")
# cl.exe (MSBuild /v:minimal) echoes each source file name on its own line.
MSVC_SOURCE = re.compile(r"^\s{0,4}[\w.+\-]+\.(?:cpp|cc|cxx|c|mm)\s*$")

ARGS = None
RATE_SAMPLES = []  # (time, files done) of the app compile, shared by viewers


def clean(line):
    line = ANSI.sub("", line).replace("\r", "")
    return SECRET.sub(lambda m: (m.group(1) or "") + "•••", line)


class LogState:
    """Parsed picture of the build log, fed incrementally."""

    def __init__(self):
        self.offset = 0
        self.partial = ""
        self.lines = []
        self.steps = []
        self.lib = None        # (index, total, name) of a prepare/docker stage
        self.lib_note = ""
        self.lib_sub = None    # ninja [n/m] inside that library
        self.app = None        # ninja [n/m] of the app itself
        self.app_compiled = 0  # xcodebuild CompileC count (no [n/m] there)
        self.exit_code = None
        self.failed_line = None

    def feed(self, text):
        text = self.partial + text
        parts = text.split("\n")
        self.partial = parts.pop()
        new = [clean(p) for p in parts]
        for line in new:
            self.parse(line)
        self.lines.extend(new)
        if len(self.lines) > KEEP_LINES:
            self.lines = self.lines[-KEEP_LINES:]
        return new

    def parse(self, line):
        if line.startswith(">> "):
            self.steps.append(line[3:].strip())
            return
        if line.startswith("EXIT "):
            self.exit_code = line.split()[1]
            return
        if line.startswith("START "):
            # A new build appended to the same log: forget the old result.
            self.exit_code = None
            self.failed_line = None
            return
        m = PREP_STAGE.search(line)
        if m:
            idx, total, name, rest = int(m.group(1)), int(m.group(2)), m.group(4), m.group(5)
            if rest.endswith("FAILED"):
                self.failed_line = line
                return
            if not self.lib or self.lib[2] != name:
                self.lib = (idx, total, name)
                self.lib_sub = None
                self.steps.append(f"{name} (cached)" if "SKIPPING" in rest
                                  else f"Library {idx}/{total}: {name}")
            self.lib_note = rest[:160]
            return
        m = DOCKER_STAGE.match(line)
        if m:
            name = re.sub(r"\s+\d+/\d+$", "", m.group(1)).strip()
            if name and name != "internal" and (not self.lib or self.lib[2] != name):
                self.lib = (0, 0, name)
                self.lib_sub = None
            self.lib_note = m.group(2)[:160]
            n = NINJA.search(m.group(2))
            if n:
                self.lib_sub = [int(n.group(1)), int(n.group(2))]
            return
        m = NINJA.match(line)
        if m:
            pair = [int(m.group(1)), int(m.group(2))]
            if self.lib and self.lib[1] and not self.in_app_phase():
                # Inside a Telegram/build/prepare library (macOS). Docker
                # library builds carry their [n/m] on "#N [...]" lines.
                self.lib_sub = pair
            elif pair[1] > 50:
                self.app = pair
            return
        stripped = line.lstrip()
        if (stripped.startswith("CompileC ") or stripped.startswith("CompileSwift ")
                or MSVC_SOURCE.match(line)):
            # xcodebuild and MSBuild print no [n/m]: count compiled sources.
            self.app_compiled += 1
        if line.startswith("[ERROR]") or line.startswith("[X] ") or "** BUILD FAILED **" in line:
            self.failed_line = line

    def in_app_phase(self):
        if self.app or self.app_compiled:
            return True
        last = (self.steps[-1] if self.steps else "").lower()
        return any(k in last for k in ("configuring owpengram", "compiling owpengram", "packaging",
                                       "cmake configure", "msbuild"))

    def read_new(self):
        try:
            size = os.path.getsize(ARGS.log)
        except OSError:
            return []
        if size < self.offset:  # log replaced by a new build
            self.__init__()
        if size == self.offset:
            return []
        with open(ARGS.log, "rb") as f:
            f.seek(self.offset)
            data = f.read(size - self.offset).decode("utf-8", "replace")
        first = self.offset == 0
        self.offset = size
        new = self.feed(data)
        return new[-KEEP_LINES:] if first else new


def pid_alive(pid):
    if sys.platform != "win32":
        try:
            os.kill(pid, 0)
            return True
        except OSError:
            return False
    # Never os.kill() on Windows: any signal there terminates the process.
    import ctypes
    k32 = ctypes.windll.kernel32
    handle = k32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        return False
    try:
        code = ctypes.c_ulong()
        return bool(k32.GetExitCodeProcess(handle, ctypes.byref(code))) and code.value == 259  # STILL_ACTIVE
    finally:
        k32.CloseHandle(handle)


def build_pid():
    try:
        with open(ARGS.pid_file) as f:
            pid = int(f.read().split()[0])
    except (OSError, ValueError, IndexError):
        return None
    return pid if pid_alive(pid) else None


def build_elapsed(running):
    try:
        started = os.path.getmtime(ARGS.pid_file)
    except OSError:
        return None
    if running:
        return time.time() - started
    try:
        return os.path.getmtime(ARGS.log) - started
    except OSError:
        return None


def estimate(state, running):
    if not running or not state.app:
        return None
    now = time.time()
    done, total = state.app
    RATE_SAMPLES.append((now, done))
    while len(RATE_SAMPLES) > 2 and RATE_SAMPLES[0][0] < now - 900:
        RATE_SAMPLES.pop(0)
    t0, d0 = RATE_SAMPLES[0]
    if now - t0 < 45 or done <= d0:
        return {"low": None, "high": None, "detail": "measuring speed…"}
    rate = (done - d0) / (now - t0)
    left = (total - done) / rate
    return {"low": left * 0.85, "high": left * 1.25, "detail": f"{rate * 60:.0f} files/min"}


_WIN_CPU = []  # last (idle, kernel, user) from GetSystemTimes


def load_now():
    """1-minute load average; on Windows, busy cores now (same scale: 0..cpus)."""
    if hasattr(os, "getloadavg"):
        return os.getloadavg()[0]
    import ctypes
    idle, kernel, user = ctypes.c_ulonglong(), ctypes.c_ulonglong(), ctypes.c_ulonglong()
    ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user))
    now = (idle.value, kernel.value, user.value)
    busy = 0.0
    if _WIN_CPU:
        d_idle = now[0] - _WIN_CPU[0][0]
        d_total = (now[1] - _WIN_CPU[0][1]) + (now[2] - _WIN_CPU[0][2])  # kernel includes idle
        if d_total > 0:
            busy = max(0.0, 1.0 - d_idle / d_total) * (os.cpu_count() or 1)
    _WIN_CPU[:] = [now]
    return busy


def memory():
    if sys.platform == "win32":
        import ctypes

        class MemStatus(ctypes.Structure):
            _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                        ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                        ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                        ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                        ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]
        st = MemStatus()
        st.dwLength = ctypes.sizeof(MemStatus)
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(st))
        return st.ullTotalPhys - st.ullAvailPhys, st.ullTotalPhys
    if sys.platform == "darwin":
        total = int(subprocess.run(["sysctl", "-n", "hw.memsize"], capture_output=True, text=True).stdout or 0)
        vm = subprocess.run(["vm_stat"], capture_output=True, text=True).stdout
        m = re.search(r"page size of (\d+)", vm)
        page = int(m.group(1)) if m else 16384
        pages = {}
        for row in vm.splitlines()[1:]:
            if ":" in row:
                k, v = row.split(":", 1)
                try:
                    pages[k.strip()] = int(v.strip().rstrip("."))
                except ValueError:
                    pass
        used = (pages.get("Pages active", 0) + pages.get("Pages wired down", 0)
                + pages.get("Pages occupied by compressor", 0)) * page
        return used, total
    info = {}
    try:
        with open("/proc/meminfo") as f:
            for row in f:
                k, v = row.split(":", 1)
                info[k] = int(v.split()[0]) * 1024
    except OSError:
        return 0, 0
    total = info.get("MemTotal", 0)
    return total - info.get("MemAvailable", 0), total


def status(state):
    running = build_pid() is not None
    code = state.exit_code
    failed = (not running) and (code not in (None, "0") or (code is None and state.failed_line is not None))
    done = (not running) and code == "0"
    used, total = memory()
    du = shutil.disk_usage(os.path.dirname(os.path.abspath(ARGS.log)))
    try:
        mtime = os.path.getmtime(ARGS.log)
    except OSError:
        mtime = None
    return {
        "type": "status",
        "title": ARGS.title,
        "subtitle": ARGS.subtitle,
        "running": running,
        "failed": failed,
        "done": done,
        "app_phase": state.in_app_phase(),
        "step": state.steps[-1] if state.steps else None,
        "steps": state.steps[-12:],
        "lib": list(state.lib) if state.lib else None,
        "lib_note": state.lib_note,
        "lib_sub": state.lib_sub,
        "app": state.app,
        "app_compiled": state.app_compiled,
        "failed_line": state.failed_line if failed else None,
        "eta": estimate(state, running),
        "elapsed": build_elapsed(running),
        "log_mtime": mtime,
        "server_time": time.time(),
        "load": [round(load_now(), 2)],
        "cpus": os.cpu_count(),
        "mem_used_gb": round(used / 2**30, 1),
        "mem_total_gb": round(total / 2**30, 1),
        "disk_free_gb": round(du.free / 1e9),
    }


def ws_frame(payload: bytes, opcode=0x1) -> bytes:
    n = len(payload)
    if n < 126:
        head = struct.pack("!BB", 0x80 | opcode, n)
    elif n < 65536:
        head = struct.pack("!BBH", 0x80 | opcode, 126, n)
    else:
        head = struct.pack("!BBQ", 0x80 | opcode, 127, n)
    return head + payload


PAGE = r"""<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>OwpenGram build</title>
<style>
:root{--bg:#070c17;--panel:#0f1729;--panel2:#141e33;--line:#1f2a44;--ink:#e8eef9;--muted:#8695b0;--accent:#38bdf8;--accent2:#818cf8;--ok:#34d399;--warn:#fbbf24;--bad:#f87171}
*{box-sizing:border-box}
body{margin:0;background:radial-gradient(1200px 600px at 10% -10%,#12203d 0,transparent 60%),var(--bg);color:var(--ink);font:14px/1.5 Inter,system-ui,-apple-system,Segoe UI,sans-serif;min-height:100vh}
main{max-width:1100px;margin:0 auto;padding:22px 16px 30px}
header{display:flex;align-items:center;gap:14px;margin-bottom:18px;flex-wrap:wrap}
.logo{width:42px;height:42px;border-radius:12px;background:linear-gradient(135deg,var(--accent),var(--accent2));display:grid;place-items:center;font-weight:800;font-size:22px;color:#06101f}
h1{font-size:20px;margin:0;letter-spacing:-.01em}
.sub{color:var(--muted);font-size:13px}
.live{margin-left:auto;display:flex;align-items:center;gap:8px;font-size:13px;color:var(--muted);background:var(--panel);border:1px solid var(--line);padding:6px 12px;border-radius:999px}
.dot{width:9px;height:9px;border-radius:50%;background:var(--bad)}
.dot.on{background:var(--ok);animation:pulse 1.6s infinite}
@keyframes pulse{0%{box-shadow:0 0 0 0 rgba(52,211,153,.55)}70%{box-shadow:0 0 0 9px rgba(52,211,153,0)}100%{box-shadow:0 0 0 0 rgba(52,211,153,0)}}
.top{display:grid;grid-template-columns:230px 1fr;gap:12px;margin-bottom:12px}
@media(max-width:720px){.top{grid-template-columns:1fr}}
.panel{background:var(--panel);border:1px solid var(--line);border-radius:14px;padding:16px}
.ringwrap{display:flex;flex-direction:column;align-items:center;justify-content:center;gap:8px}
.ring{width:150px;height:150px}
.ring circle{fill:none;stroke-width:12}
.ring .bg{stroke:#1b2640}.ring .fg{stroke:url(#g);stroke-linecap:round;transition:stroke-dashoffset .6s ease}
.pct{font-size:30px;font-weight:700;fill:var(--ink)}.pctsub{font-size:11px;fill:var(--muted)}
.state{font-weight:700;font-size:15px}
.phase{color:var(--muted);font-size:12px;text-align:center;line-height:1.35}
.phase b{color:var(--ink);font-weight:600}
.state.run{color:var(--accent)}.state.ok{color:var(--ok)}.state.bad{color:var(--bad)}
.stats{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:10px;margin-bottom:12px}
.stat.wide{grid-column:span 2}@media(max-width:520px){.stat.wide{grid-column:span 1}}
.etasub{color:var(--muted);font-size:12px;margin-top:2px}
.stat{background:var(--panel2);border:1px solid var(--line);border-radius:12px;padding:10px 12px}
.label{color:var(--muted);font-size:11px;text-transform:uppercase;letter-spacing:.06em}
.value{font-size:18px;font-weight:650;margin-top:2px}
.meter{height:6px;background:#1b2640;border-radius:4px;margin-top:6px;overflow:hidden}.meter>div{height:100%;background:var(--accent);width:0;transition:width .6s}
.libbar{height:8px;background:#1b2640;border-radius:5px;margin-top:10px;overflow:hidden}.libbar>div{height:100%;background:linear-gradient(90deg,var(--accent),var(--accent2));width:0;transition:width .6s}
.step{font-size:16px;font-weight:600;margin-top:4px}
.stage{color:var(--muted);font:12px/1.5 ui-monospace,Menlo,Consolas,monospace;margin-top:6px;word-break:break-all}
.timeline{list-style:none;margin:10px 0 0;padding:0}
.timeline li{position:relative;padding:3px 0 3px 18px;color:var(--muted);font-size:13px}
.timeline li:before{content:"";position:absolute;left:4px;top:10px;width:7px;height:7px;border-radius:50%;background:var(--ok)}
.timeline li.cur{color:var(--ink)}.timeline li.cur:before{background:var(--accent)}
.logbar{display:flex;align-items:center;gap:10px;margin:14px 0 8px}
.logbar .label{flex:1}
.btn{background:var(--panel2);border:1px solid var(--line);color:var(--ink);border-radius:8px;padding:5px 10px;font-size:12px;cursor:pointer}
.btn.on{border-color:var(--accent);color:var(--accent)}
#log{background:#03070f;border:1px solid var(--line);border-radius:12px;padding:12px;height:52vh;overflow:auto;font:12px/1.5 ui-monospace,Menlo,Consolas,monospace;white-space:pre-wrap;word-break:break-all}
#log .e{color:var(--bad)}#log .w{color:var(--warn)}#log .s{color:var(--accent);font-weight:700}#log .n{color:#a5b4fc}
</style></head><body><main>
<header>
 <div class="logo">›</div>
 <div><h1 id="title">OwpenGram build</h1><div class="sub" id="subtitle"></div></div>
 <div class="live"><span class="dot" id="dot"></span><span id="live">connecting…</span></div>
</header>
<div class="top">
 <div class="panel ringwrap">
  <svg class="ring" viewBox="0 0 160 160"><defs><linearGradient id="g" x1="0" x2="1"><stop offset="0" stop-color="#38bdf8"/><stop offset="1" stop-color="#818cf8"/></linearGradient></defs>
   <circle class="bg" cx="80" cy="80" r="66"/><circle class="fg" id="arc" cx="80" cy="80" r="66" transform="rotate(-90 80 80)" stroke-dasharray="414.7" stroke-dashoffset="414.7"/>
   <text class="pct" id="pct" x="80" y="84" text-anchor="middle">—</text><text class="pctsub" id="pctsub" x="80" y="104" text-anchor="middle"></text></svg>
  <div class="phase" id="phase">…</div>
  <div class="state" id="state">…</div>
 </div>
 <div class="panel">
  <div class="label">Current step</div><div class="step" id="step">…</div>
  <div class="stage" id="stage"></div>
  <div class="libbar" id="libbarw"><div id="libbar"></div></div>
  <ul class="timeline" id="timeline"></ul>
 </div>
</div>
<div class="stats">
 <div class="stat"><div class="label">Elapsed</div><div class="value" id="elapsed">—</div></div>
 <div class="stat wide"><div class="label">Time left (rough)</div><div class="value" id="eta">—</div><div class="etasub" id="etasub"></div></div>
 <div class="stat"><div class="label">CPU load</div><div class="value" id="load">—</div><div class="meter"><div id="loadm"></div></div></div>
 <div class="stat"><div class="label">Memory</div><div class="value" id="mem">—</div><div class="meter"><div id="memm"></div></div></div>
 <div class="stat"><div class="label">Disk free</div><div class="value" id="disk">—</div></div>
 <div class="stat"><div class="label">Last log line</div><div class="value" id="age">—</div></div>
</div>
<div class="logbar"><div class="label">Live log</div><button class="btn on" id="follow">Follow</button><button class="btn" id="errs">Errors only</button></div>
<div id="log"></div>
</main><script>
const $=id=>document.getElementById(id);
let follow=true,onlyErr=false,last=null,lines=[];
$('follow').onclick=()=>{follow=!follow;$('follow').classList.toggle('on',follow);if(follow)$('log').scrollTop=1e9};
$('errs').onclick=()=>{onlyErr=!onlyErr;$('errs').classList.toggle('on',onlyErr);redraw()};
function cls(l){if(/(^|\s|:)(fatal )?error:|\*\* BUILD FAILED|\]: FAILED|^\[ERROR\]|^\[X\] |^EXIT [1-9]/.test(l))return'e';if(/(^|\s|:)warning:|^\[WARN\]/.test(l))return'w';if(/^\[\d+\/\d+\]\(/.test(l)||l.startsWith('>> '))return's';if(/^\[\d+\/\d+\] /.test(l))return'n';return''}
function esc(s){return s.replace(/&/g,'&amp;').replace(/</g,'&lt;')}
function render(l){const c=cls(l);return(c?'<span class="'+c+'">':'<span>')+esc(l)+'</span>\n'}
function redraw(){const v=onlyErr?lines.filter(l=>cls(l)==='e'):lines;$('log').innerHTML=v.map(render).join('');if(follow)$('log').scrollTop=1e9}
function append(ns){lines.push(...ns);if(lines.length>3000)lines=lines.slice(-3000);
 if(onlyErr){redraw();return}const log=$('log');log.insertAdjacentHTML('beforeend',ns.map(render).join(''));
 while(log.childNodes.length>3000)log.removeChild(log.firstChild);if(follow)log.scrollTop=1e9}
function fmt(s){s=Math.max(0,Math.floor(s));const h=Math.floor(s/3600),m=Math.floor(s%3600/60),x=s%60;return(h?h+'h ':'')+(h||m?m+'m ':'')+x+'s'}
let skew=0;
function status(s){last=s;skew=Date.now()/1000-s.server_time;
 if(s.title){$('title').textContent=s.title;document.title=s.title}$('subtitle').textContent=s.subtitle||'';
 const st=$('state');if(s.running){st.textContent='Building';st.className='state run'}else if(s.failed){st.textContent='Stopped with an error';st.className='state bad'}else if(s.done){st.textContent='Finished';st.className='state ok'}else{st.textContent='Idle';st.className='state'}
 const arc=$('arc');
 if(s.app_phase){
  if(s.app){const p=s.app[0]/s.app[1];$('pct').textContent=Math.floor(p*100)+'%';$('pctsub').textContent=s.app[0]+' / '+s.app[1]+' files';arc.style.strokeDashoffset=414.7*(1-p)}
  else if(s.app_compiled){$('pct').textContent=s.app_compiled;$('pctsub').textContent='files compiled';arc.style.strokeDashoffset=414.7*.5}
  else{$('pct').textContent=s.done?'✓':'…';$('pctsub').textContent='';arc.style.strokeDashoffset=s.done?0:414.7}
  $('phase').innerHTML='<b>OwpenGram app</b>';$('libbarw').style.display='none'}
 else{const lib=s.lib;
  const p=lib&&lib[1]?(lib[0]-1+(s.lib_sub?s.lib_sub[0]/s.lib_sub[1]:0))/lib[1]:0;
  $('pct').textContent=lib&&lib[1]?lib[0]+'/'+lib[1]:(s.done?'✓':'…');
  $('pctsub').textContent=lib?(lib[2].length>18?lib[2].slice(0,17)+'…':lib[2]):'';
  arc.style.strokeDashoffset=s.done?0:414.7*(1-p);
  $('phase').innerHTML='<b>Libraries</b> (Qt, WebRTC, ffmpeg…)';
  $('libbarw').style.display=s.lib_sub?'block':'none';$('libbar').style.width=s.lib_sub?(100*s.lib_sub[0]/s.lib_sub[1])+'%':'0'}
 $('step').textContent=s.step||'—';
 $('stage').textContent=s.failed_line?s.failed_line:(!s.app_phase&&s.lib?((s.lib_sub?'['+s.lib_sub[0]+'/'+s.lib_sub[1]+'] inside '+s.lib[2]+' · ':'')+(s.lib_note||'')):'');
 $('timeline').innerHTML=s.steps.map((x,i)=>'<li class="'+(i===s.steps.length-1?'cur':'')+'">'+esc(x)+'</li>').reverse().join('');
 $('load').textContent=s.load[0]+' / '+s.cpus;$('loadm').style.width=Math.min(100,100*s.load[0]/s.cpus)+'%';
 $('mem').textContent=s.mem_used_gb+' / '+s.mem_total_gb+' GB';$('memm').style.width=(s.mem_total_gb?100*s.mem_used_gb/s.mem_total_gb:0)+'%';
 $('disk').textContent=s.disk_free_gb+' GB';
 const e=s.eta;
 if(!e){$('eta').textContent=s.done?'done':'—';$('etasub').textContent=s.running&&!s.app?'shown once the app compile starts':''}
 else if(e.low==null){$('eta').textContent='…';$('etasub').textContent=e.detail}
 else{const hm=x=>{x=Math.round(x/60)*60;const h=Math.floor(x/3600),m=Math.round(x%3600/60);return(h?h+'h ':'')+(h&&!m?'':m+'m')};
  const at=x=>new Date(Date.now()+x*1000).toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'});
  $('eta').textContent='~'+hm(e.low)+' – '+hm(e.high);$('etasub').textContent=e.detail+' · done ≈ '+at(e.low)+'–'+at(e.high)}}
setInterval(()=>{if(!last)return;const now=Date.now()/1000-skew;
 if(last.elapsed!=null)$('elapsed').textContent=fmt(last.elapsed+(last.running?now-last.server_time:0));
 if(last.log_mtime)$('age').textContent=fmt(now-last.log_mtime)+' ago'},1000);
function connect(){const ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
 ws.onopen=()=>{$('dot').className='dot on';$('live').textContent='live'};
 ws.onmessage=e=>{const m=JSON.parse(e.data);if(m.type==='snapshot'){lines=m.lines;redraw()}else if(m.type==='append')append(m.lines);else if(m.type==='status')status(m)};
 ws.onclose=()=>{$('dot').className='dot';$('live').textContent='reconnecting…';setTimeout(connect,2000)}}
connect();
</script></body></html>"""


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        if self.path == "/ws" and self.headers.get("Upgrade", "").lower() == "websocket":
            return self.websocket()
        if self.path in ("/", "/index.html"):
            body = PAGE.encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_error(404)

    def websocket(self):
        key = self.headers.get("Sec-WebSocket-Key", "")
        accept = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        self.send_response(101, "Switching Protocols")
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", accept)
        self.end_headers()
        sock = self.connection
        state = LogState()
        state.read_new()

        def send(obj):
            sock.setblocking(True)
            sock.sendall(ws_frame(json.dumps(obj).encode()))
            sock.setblocking(False)

        try:
            send({"type": "snapshot", "lines": state.lines})
            send(status(state))
            last_status = time.time()
            while True:
                try:
                    data = sock.recv(4096)
                    if not data or (data[0] & 0x0F) == 0x8:
                        break
                except (BlockingIOError, socket.timeout):
                    pass
                new = state.read_new()
                if new:
                    send({"type": "append", "lines": new})
                if time.time() - last_status >= 1.0:
                    send(status(state))
                    last_status = time.time()
                time.sleep(0.25)
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass
        self.close_connection = True

    def log_message(self, *args):
        pass


def main():
    global ARGS
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--log", required=True, help="build log to stream")
    p.add_argument("--pid-file", required=True, help="file holding the build's pid")
    p.add_argument("--port", type=int, default=8090)
    p.add_argument("--bind", default="0.0.0.0")
    p.add_argument("--title", default="OwpenGram build")
    p.add_argument("--subtitle", default="")
    ARGS = p.parse_args()
    ThreadingHTTPServer.daemon_threads = True
    ThreadingHTTPServer((ARGS.bind, ARGS.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
