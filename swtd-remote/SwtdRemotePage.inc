// made from RemotePage.html by make_page_inc.py - do not edit by hand
R"SWTDPAGE(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no, viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black">
<meta name="theme-color" content="#000000">
<title>Remote</title>
<style>
  :root { --a:#36d6e7; --bg:#07080a; --card:#0f1114; --line:#22262b; --dim:#7f8891; --txt:#e8ecef; --well:#15181c; }
  * { box-sizing:border-box; -webkit-tap-highlight-color:transparent; user-select:none; -webkit-user-select:none; -webkit-touch-callout:none; }
  html, body { margin:0; background:var(--bg); color:var(--txt); font-family:-apple-system, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; overscroll-behavior:none; }
  body { padding:max(12px, env(safe-area-inset-top)) 12px max(18px, env(safe-area-inset-bottom)); min-height:100vh; }
  .top { display:flex; align-items:center; justify-content:space-between; gap:10px; margin-bottom:10px; }
  .brand { font-size:11px; letter-spacing:.2em; color:var(--dim); }
  .brand b { display:block; color:var(--txt); font-size:22px; letter-spacing:.08em; margin-top:2px; }
  .status { font-size:13px; color:var(--a); margin-top:3px; font-family:ui-monospace, Menlo, Consolas, monospace; min-height:1em; }
  .dot { width:11px; height:11px; border-radius:50%; background:#333; flex:none; }
  .dot.on { background:var(--a); box-shadow:0 0 10px var(--a); }
  .banner { display:none; background:var(--a); color:#000; font-weight:700; padding:11px 14px; border-radius:12px; font-size:15px; margin-bottom:10px; }
  .banner.on { display:block; }
  .presets { display:grid; grid-template-columns:64px 1fr 64px; gap:8px; margin-bottom:10px; }
  .presets .name { background:var(--card); border:1px solid var(--line); border-radius:14px; display:flex; align-items:center; justify-content:center;
                   font-weight:700; font-size:17px; padding:0 10px; text-align:center; overflow:hidden; white-space:nowrap; text-overflow:ellipsis; min-height:56px; }
  .tabs { display:flex; gap:7px; overflow-x:auto; margin:0 -12px 10px; padding:0 12px; scrollbar-width:none; }
  .tabs::-webkit-scrollbar { display:none; }
  .tab { flex:none; padding:10px 15px; border-radius:22px; border:1px solid var(--line); color:var(--dim); font-size:13px; font-weight:700; letter-spacing:.12em; }
  .tab.on { background:var(--a); border-color:var(--a); color:#000; }
  .grid { display:grid; grid-template-columns:repeat(auto-fill, minmax(104px, 1fr)); gap:10px; }
  .cell { background:var(--card); border:1px solid var(--line); border-radius:16px; padding:10px 8px 9px; display:flex; flex-direction:column; align-items:center; gap:6px; touch-action:none; }
  .lab { font-size:11px; letter-spacing:.14em; color:var(--dim); font-weight:700; text-align:center; text-transform:uppercase; }
  .val { font-size:13px; font-family:ui-monospace, Menlo, Consolas, monospace; color:var(--txt); min-height:1.2em; text-align:center; white-space:nowrap; overflow:hidden; max-width:100%; text-overflow:ellipsis; }
  .knob { width:84px; height:84px; }
  .knob .bg { fill:none; stroke:#252a30; stroke-width:7; stroke-linecap:round; }
  .knob .fg { fill:none; stroke:var(--a); stroke-width:7; stroke-linecap:round; }
  .knob .cap { fill:#1b1f24; stroke:#2f353c; stroke-width:1; }
  .knob .ptr { stroke:var(--txt); stroke-width:3; stroke-linecap:round; }
  .cell.active { border-color:var(--a); }
  .fader { width:56px; height:210px; border-radius:12px; background:var(--well); border:1px solid var(--line); position:relative; overflow:hidden; }
  .fader i, .hf i { position:absolute; left:0; right:0; bottom:0; background:linear-gradient(to top, var(--a), color-mix(in srgb, var(--a) 55%, #000)); opacity:.9; }
  .fader b { position:absolute; left:4px; right:4px; height:6px; border-radius:3px; background:#fff; box-shadow:0 0 8px rgba(255,255,255,.4); }
  .wide { grid-column:1 / -1; }
  .hf { width:100%; height:110px; border-radius:16px; background:var(--well); border:1px solid var(--line); position:relative; overflow:hidden; }
  .hf i { top:0; bottom:0; right:auto; background:linear-gradient(to right, color-mix(in srgb, var(--a) 35%, #000), var(--a)); }
  .hf b { position:absolute; top:6px; bottom:6px; width:10px; margin-left:-5px; border-radius:5px; background:#fff; box-shadow:0 0 12px rgba(255,255,255,.5); }
  .hfl { display:flex; justify-content:space-between; width:100%; font-size:11px; letter-spacing:.14em; color:var(--dim); font-weight:700; }
  button { font:inherit; color:var(--txt); background:var(--well); border:1.5px solid var(--line); border-radius:14px; font-weight:800;
           letter-spacing:.08em; font-size:15px; padding:0 6px; min-height:64px; width:100%; touch-action:manipulation; text-transform:uppercase; }
  button.lit { background:var(--a); color:#000; border-color:var(--a); }
  button:active, button.hit { background:var(--txt); color:#000; border-color:var(--txt); }
  .padcell { padding:0; border:none; background:none; }
  .padcell button { min-height:92px; font-size:14px; border-radius:16px; }
  .seg { display:flex; flex-wrap:wrap; gap:6px; width:100%; }
  .seg button { flex:1 1 30%; min-height:44px; font-size:12px; border-radius:10px; }
  .step { display:grid; grid-template-columns:44px 1fr 44px; gap:6px; width:100%; align-items:center; }
  .step button { min-height:44px; font-size:18px; }
  .gate { position:fixed; inset:0; background:#000; display:none; align-items:center; justify-content:center; text-align:center; padding:30px; font-size:18px; line-height:1.5; color:var(--dim); }
  .gate.on { display:flex; }
  .hint { font-size:11px; color:var(--dim); text-align:center; margin-top:14px; letter-spacing:.06em; }
</style>
</head>
<body>
  <div class="top">
    <div><div class="brand">SWTDR34MZ · PHONE REMOTE<b id="name"></b></div><div class="status" id="status"></div></div>
    <div class="dot" id="link"></div>
  </div>
  <div class="banner" id="lost">Connection lost - is the plugin still open and the remote on?</div>
  <div class="presets" id="presets" style="display:none">
    <button data-p="-1">&#9664;</button><div class="name" id="preset"></div><button data-p="1">&#9654;</button>
  </div>
  <div class="tabs" id="tabs"></div>
  <div class="grid" id="grid"></div>
  <div class="hint">Drag knobs up and down · double tap: default</div>
  <div class="gate" id="gate">This page needs the link from the QR code in the plugin.<br>Open the plugin, click PHONE and scan the code.</div>
<script>
(function () {
  "use strict";
  var key = new URLSearchParams(location.search).get("k") || "";
  if (!key) { document.getElementById("gate").classList.add("on"); return; }
  var $ = function (id) { return document.getElementById(id); };
  var layout = null, cur = 0, ctl = {}, values = {}, holdUntil = {}, pending = {}, timer = null;
  var fails = 0, lastOk = 0;

  function api(path, params) {
    var q = "?k=" + encodeURIComponent(key);
    for (var n in params) q += "&" + n + "=" + encodeURIComponent(params[n]);
    return fetch("/api/" + path + q, { cache: "no-store" });
  }
  function send(id, v) {
    pending[id] = v; holdUntil[id] = Date.now() + 700;
    if (timer) return;
    timer = setTimeout(function () {
      timer = null;
      var p = pending; pending = {};
      for (var i in p) api("set", { id: i, v: p[i].toFixed(4) });
    }, 35);
  }
  function cmd(a, id, v) { return api("cmd", { a: a, id: id || "", v: v || 0 }); }
  function clamp(v) { return Math.max(0, Math.min(1, v)); }
  function el(tag, cls, html) { var e = document.createElement(tag); if (cls) e.className = cls; if (html != null) e.textContent = html; return e; }

  function arc(v) {
    var a0 = -135 * Math.PI / 180, a1 = a0 + v * 270 * Math.PI / 180, r = 36, cx = 42, cy = 42;
    var x0 = cx + r * Math.sin(a0), y0 = cy - r * Math.cos(a0), x1 = cx + r * Math.sin(a1), y1 = cy - r * Math.cos(a1);
    return "M" + x0 + " " + y0 + " A" + r + " " + r + " 0 " + (v > 0.6667 ? 1 : 0) + " 1 " + x1 + " " + y1;
  }
  var NS = "http://www.w3.org/2000/svg";
  function svg(tag, attrs) { var e = document.createElementNS(NS, tag); for (var n in attrs) e.setAttribute(n, attrs[n]); return e; }

  function doubleTap(node, c) {
    var last = 0;
    node.addEventListener("pointerup", function () {
      var t = Date.now();
      if (t - last < 300) { holdUntil[c.id] = Date.now() + 700; cmd("default", c.id); values[c.id] = [c.def, ""]; paint(c.id); last = 0; }
      else last = t;
    });
  }

  function makeKnob(c) {
    var cell = el("div", "cell"); cell.appendChild(el("div", "lab", c.label));
    var s = svg("svg", { "class": "knob", viewBox: "0 0 84 84" });
    s.appendChild(svg("path", { "class": "bg", d: arc(1) }));
    var fg = svg("path", { "class": "fg", d: arc(0) }); s.appendChild(fg);
    s.appendChild(svg("circle", { "class": "cap", cx: 42, cy: 42, r: 24 }));
    var ptr = svg("line", { "class": "ptr", x1: 42, y1: 42, x2: 42, y2: 22 }); s.appendChild(ptr);
    cell.appendChild(s);
    var val = el("div", "val"); cell.appendChild(val);
    var startY = 0, startV = 0;
    cell.addEventListener("pointerdown", function (e) { cell.setPointerCapture(e.pointerId); startY = e.clientY; startV = get(c.id); cell.classList.add("active"); });
    cell.addEventListener("pointermove", function (e) {
      if (!cell.hasPointerCapture(e.pointerId)) return;
      var v = clamp(startV + (startY - e.clientY) / 240);
      values[c.id] = [v, values[c.id] ? values[c.id][1] : ""]; send(c.id, v); paint(c.id);
    });
    var end = function () { cell.classList.remove("active"); };
    cell.addEventListener("pointerup", end); cell.addEventListener("pointercancel", end);
    doubleTap(cell, c);
    ctl[c.id] = { c: c, paint: function (v, t) {
      fg.setAttribute("d", arc(Math.max(0.0001, v)));
      var a = (-135 + v * 270) * Math.PI / 180;
      ptr.setAttribute("x2", 42 + 19 * Math.sin(a)); ptr.setAttribute("y2", 42 - 19 * Math.cos(a));
      val.textContent = t;
    } };
    return cell;
  }

  function makeFader(c, horizontal) {
    var cell = el("div", horizontal ? "cell wide" : "cell");
    var track = el("div", horizontal ? "hf" : "fader"), fill = el("i"), knob = el("b");
    track.appendChild(fill); track.appendChild(knob);
    var val = el("div", "val");
    if (horizontal) {
      var top = el("div", "hfl"); top.appendChild(el("span", "", c.options && c.options[0] || "A"));
      top.appendChild(el("span", "", c.label)); top.appendChild(el("span", "", c.options && c.options[1] || "B"));
      cell.appendChild(top); cell.appendChild(track); cell.appendChild(val);
    } else { cell.appendChild(el("div", "lab", c.label)); cell.appendChild(track); cell.appendChild(val); }
    function at(e) {
      var r = track.getBoundingClientRect();
      return horizontal ? clamp((e.clientX - r.left) / r.width) : clamp(1 - (e.clientY - r.top) / r.height);
    }
    track.addEventListener("pointerdown", function (e) { track.setPointerCapture(e.pointerId); var v = at(e); values[c.id] = [v, ""]; send(c.id, v); paint(c.id); cell.classList.add("active"); });
    track.addEventListener("pointermove", function (e) { if (!track.hasPointerCapture(e.pointerId)) return; var v = at(e); values[c.id] = [v, values[c.id] ? values[c.id][1] : ""]; send(c.id, v); paint(c.id); });
    var end = function () { cell.classList.remove("active"); };
    track.addEventListener("pointerup", end); track.addEventListener("pointercancel", end);
    doubleTap(track, c);
    ctl[c.id] = { c: c, paint: function (v, t) {
      if (horizontal) { fill.style.width = (v * 100) + "%"; knob.style.left = (v * 100) + "%"; }
      else { fill.style.height = (v * 100) + "%"; knob.style.bottom = "calc(" + (v * 100) + "% - 3px)"; }
      val.textContent = t;
    } };
    return cell;
  }

  function makeButton(c) {
    var pad = c.kind === "pad" || c.kind === "hold";
)SWTDPAGE",
R"SWTDPAGE(    var cell = el("div", pad ? "cell padcell" : "cell");
    if (!pad) cell.appendChild(el("div", "lab", c.kind === "toggle" ? c.label : " "));
    var b = el("button", "", c.kind === "toggle" ? "" : c.label); cell.appendChild(b);
    b.addEventListener("pointerdown", function (e) {
      e.preventDefault();
      b.classList.add("hit"); setTimeout(function () { b.classList.remove("hit"); }, 140);
      if (navigator.vibrate) navigator.vibrate(8);
      if (c.kind === "toggle") { var v = get(c.id) >= 0.5 ? 0 : 1; values[c.id] = [v, ""]; send(c.id, v); paint(c.id); }
      else if (c.kind === "hold") { b.setPointerCapture(e.pointerId); b.classList.add("lit"); api("set", { id: c.id, v: 1 }); holdUntil[c.id] = Date.now() + 100000; }
      else cmd("act", c.id);
    });
    if (c.kind === "hold") {
      var up = function () { if (holdUntil[c.id] > Date.now() + 1000) { api("set", { id: c.id, v: 0 }); holdUntil[c.id] = Date.now() + 500; b.classList.remove("lit"); } };
      b.addEventListener("pointerup", up); b.addEventListener("pointercancel", up); b.addEventListener("lostpointercapture", up);
    }
    ctl[c.id] = { c: c, paint: function (v, t, lit) {
      if (c.kind === "toggle") { b.textContent = t || (v >= 0.5 ? "ON" : "OFF"); b.classList.toggle("lit", v >= 0.5); }
      else if (c.kind === "hold") b.classList.toggle("lit", v >= 0.5 || !!lit);
      else b.classList.toggle("lit", !!lit);
    } };
    return cell;
  }

  function makeChoice(c) {
    var n = (c.options || []).length;
    var cell = el("div", n > 4 ? "cell wide" : "cell"); cell.appendChild(el("div", "lab", c.label));
    var idx = function () { return Math.round(get(c.id) * (n - 1)); };
    var setIdx = function (i) { i = Math.max(0, Math.min(n - 1, i)); var v = n > 1 ? i / (n - 1) : 0; values[c.id] = [v, c.options[i]]; send(c.id, v); paint(c.id); };
    if (n <= 8) {
      var seg = el("div", "seg"), btns = [];
      c.options.forEach(function (o, i) { var b = el("button", "", o); b.addEventListener("pointerdown", function (e) { e.preventDefault(); setIdx(i); }); seg.appendChild(b); btns.push(b); });
      cell.appendChild(seg);
      ctl[c.id] = { c: c, paint: function () { var k = idx(); btns.forEach(function (b, i) { b.classList.toggle("lit", i === k); }); } };
    } else {
      var st = el("div", "step"), m = el("button", "", "−"), t = el("div", "val"), p = el("button", "", "+");
      m.addEventListener("pointerdown", function (e) { e.preventDefault(); setIdx(idx() - 1); });
      p.addEventListener("pointerdown", function (e) { e.preventDefault(); setIdx(idx() + 1); });
      st.appendChild(m); st.appendChild(t); st.appendChild(p); cell.appendChild(st);
      ctl[c.id] = { c: c, paint: function (v, tx) { t.textContent = tx || c.options[idx()] || ""; } };
    }
    return cell;
  }

  function get(id) { return values[id] ? values[id][0] : 0; }
  function paint(id) { var k = ctl[id]; if (k) { var s = values[id] || [0, ""]; k.paint(s[0], s[1], s[2]); } }

  function build() {
    $("name").textContent = layout.name; document.title = layout.name + " Remote";
    document.documentElement.style.setProperty("--a", layout.accent || "#36d6e7");
    $("presets").style.display = layout.presets ? "grid" : "none";
    var tabs = $("tabs"); tabs.innerHTML = "";
    tabs.style.display = layout.groups.length > 1 ? "flex" : "none";
    layout.groups.forEach(function (g, i) {
      var t = el("div", "tab" + (i === cur ? " on" : ""), g.title);
      t.addEventListener("click", function () { cur = i; build(); try { localStorage.setItem("tab-" + layout.name, i); } catch (e) {} });
      tabs.appendChild(t);
    });
    var grid = $("grid"); grid.innerHTML = ""; ctl = {};
    var g = layout.groups[cur] || { controls: [] };
    g.controls.forEach(function (c) {
      var node = c.kind === "knob" ? makeKnob(c) : c.kind === "fader" ? makeFader(c, false) : c.kind === "hfader" ? makeFader(c, true)
               : c.kind === "choice" ? makeChoice(c) : makeButton(c);
      grid.appendChild(node); paint(c.id);
    });
  }

  document.querySelectorAll("[data-p]").forEach(function (b) {
    b.addEventListener("pointerdown", function (e) { e.preventDefault(); cmd("preset", "", b.getAttribute("data-p")); b.classList.add("hit"); setTimeout(function () { b.classList.remove("hit"); }, 140); });
  });

  function poll() {
    api("state", {}).then(function (r) { if (!r.ok) throw r; return r.json(); }).then(function (s) {
      fails = 0; lastOk = Date.now();
      $("link").classList.add("on"); $("lost").classList.remove("on");
      var now = Date.now();
      for (var id in s.v) {
        if (holdUntil[id] && holdUntil[id] > now) { if (values[id]) values[id][1] = s.v[id][1]; continue; }
        values[id] = s.v[id];
        paint(id);
      }
      if (layout && s.lv && s.lv !== layout.lv) reloadLayout();
      $("preset").textContent = s.preset || "";
      $("status").textContent = s.status || "";
    }).catch(function () {
      if (++fails > 3) { $("link").classList.remove("on"); $("lost").classList.add("on"); }
    }).then(function () { setTimeout(poll, fails > 3 ? 1000 : 120); });
  }

  var reloading = false;
  function reloadLayout() {
    if (reloading) return; reloading = true;
    api("layout", {}).then(function (r) { return r.json(); }).then(function (l) { layout = l; if (cur >= l.groups.length) cur = 0; build(); })
      .catch(function () {}).then(function () { reloading = false; });
  }
  function load() {
    api("layout", {}).then(function (r) { if (!r.ok) throw r; return r.json(); }).then(function (l) {
      layout = l;
      try { var t = parseInt(localStorage.getItem("tab-" + l.name), 10); if (t >= 0 && t < l.groups.length) cur = t; } catch (e) {}
      build(); poll();
    }).catch(function () { $("lost").classList.add("on"); setTimeout(load, 1500); });
  }
  load();
})();
</script>
</body>
</html>
)SWTDPAGE"
