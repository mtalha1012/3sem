"use strict";

// Everything the page knows, filled from the server
const state = {
  info: null,
  network: null,
  request: null,
  results: { a: null, b: null },
  pick: "a",
  tracePick: "a",
  view: "map",
  trace: { events: [], index: 0, timer: null },
  simTimer: null,
  flash: null,
  busy: false,
  reqMode: "random",
  manual: manualDefaults(),
};

const SVG_NS = "http://www.w3.org/2000/svg";
const LABELS = {};

// Find an element by its id
function $(id) {
  return document.getElementById(id);
}

// Make an SVG element with attributes and add it to a parent
function svg(tag, attrs, parent) {
  const el = document.createElementNS(SVG_NS, tag);
  for (const [key, value] of Object.entries(attrs || {})) {
    el.setAttribute(key, value);
  }
  if (parent) {
    parent.appendChild(el);
  }
  return el;
}

// Make text safe to put inside HTML
function esc(text) {
  return String(text).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
}

// Show a number with a fixed count of decimals, or a hyphen when there is none
function fmt(value, digits) {
  if (value === null || value === undefined || Number.isNaN(value)) {
    return "-";
  }
  return Number(value).toFixed(digits === undefined ? 1 : digits);
}

// Show a share as a percent
function pct(value) {
  return value === null || value === undefined ? "-" : `${Math.round(value * 100)}%`;
}

// The readable name of a solver
function solverLabel(name) {
  return LABELS[name] || name;
}

// Call the API and return its JSON, an error answer becomes an exception
async function api(method, path, body) {
  const options = { method, cache: "no-store" };
  if (body !== undefined) {
    options.headers = { "Content-Type": "application/json" };
    options.body = JSON.stringify(body);
  }
  const response = await fetch(path, options);
  const data = await response.json();
  if (!response.ok) {
    throw new Error(data.error || `Status ${response.status}`);
  }
  return data;
}

// Show a short message at the bottom of the page
function toast(text, kind) {
  const el = $("toast");
  el.textContent = text;
  el.className = `toast show ${kind || ""}`;
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => {
    el.className = "toast";
  }, 2600);
}

// Write a line in the status bar
function status(text) {
  $("status").textContent = text;
}

// Show or hide the busy bar and block the buttons that change state
function setBusy(on) {
  state.busy = on;
  $("busy-bar").className = on ? "on" : "";
  $("solve").disabled = on || !state.request;
  $("new-request").disabled = on;
  $("reset").disabled = on;
}

// Run one action with the busy bar and report any error
async function guarded(action) {
  if (state.busy) {
    return;
  }
  setBusy(true);
  try {
    await action();
  } catch (error) {
    toast(error.message, "err");
    status(error.message);
  } finally {
    setBusy(false);
  }
}

// Theme

// Read the saved theme, light unless dark was chosen before
function loadTheme() {
  let theme = "light";
  try {
    theme = localStorage.getItem("vne-studio-theme") || "light";
  } catch (error) {
    theme = "light";
  }
  setTheme(theme);
}

// Switch the theme and remember it
function setTheme(theme) {
  document.documentElement.dataset.theme = theme;
  try {
    localStorage.setItem("vne-studio-theme", theme);
  } catch (error) {
    return;
  }
}

// Map drawing with zoom and pan

// Make an empty zoomable map inside a host element
function createMap(host) {
  const el = svg("svg", { class: "net", role: "img", "aria-label": "Physical network map" }, host);
  const map = { host, el, box: null, key: "", layers: {} };
  for (const name of ["geo", "links", "paths", "nodes", "marks"]) {
    map.layers[name] = svg("g", { class: name }, el);
  }
  enablePanZoom(map);
  addMapButtons(map);
  new ResizeObserver(() => refitOnResize(map)).observe(host);
  return map;
}

// Turn a point on the screen into map units
function toMapPoint(matrix, x, y) {
  return new DOMPoint(x, y).matrixTransform(matrix);
}

// Zoom the view box by a factor around a point in map units
function zoomBox(map, factor, p) {
  const b = map.box;
  map.box = { x: p.x - (p.x - b.x) * factor, y: p.y - (p.y - b.y) * factor, w: b.w * factor, h: b.h * factor };
  applyBox(map);
}

// Wheel zooms around the pointer, dragging pans, a double click fits the map
function enablePanZoom(map) {
  map.el.addEventListener("wheel", (ev) => {
    if (!map.box) {
      return;
    }
    ev.preventDefault();
    const p = toMapPoint(map.el.getScreenCTM().inverse(), ev.clientX, ev.clientY);
    zoomBox(map, ev.deltaY > 0 ? 1.15 : 1 / 1.15, p);
  }, { passive: false });
  let drag = null;
  let pinch = null;
  const touches = new Map();
  map.el.addEventListener("pointerdown", (ev) => {
    if (!map.box || ev.button !== 0) {
      return;
    }
    touches.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
    if (touches.size === 2) {
      const [p, q] = [...touches.values()];
      pinch = Math.hypot(p.x - q.x, p.y - q.y);
      drag = null;
      return;
    }
    const matrix = map.el.getScreenCTM().inverse();
    drag = { matrix, start: toMapPoint(matrix, ev.clientX, ev.clientY), box: { ...map.box }, id: ev.pointerId, moved: false };
  });
  map.el.addEventListener("pointermove", (ev) => {
    if (touches.has(ev.pointerId)) {
      touches.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
    }
    if (pinch && touches.size === 2) {
      const [p, q] = [...touches.values()];
      const dist = Math.hypot(p.x - q.x, p.y - q.y);
      const mid = toMapPoint(map.el.getScreenCTM().inverse(), (p.x + q.x) / 2, (p.y + q.y) / 2);
      zoomBox(map, pinch / Math.max(dist, 1), mid);
      pinch = dist;
      hideTip();
      return;
    }
    if (!drag) {
      return;
    }
    const p = toMapPoint(drag.matrix, ev.clientX, ev.clientY);
    const dx = p.x - drag.start.x;
    const dy = p.y - drag.start.y;
    if (!drag.moved && Math.hypot(dx, dy) < 2) {
      return;
    }
    if (!drag.moved) {
      drag.moved = true;
      map.el.setPointerCapture(drag.id);
      map.host.classList.add("dragging");
      hideTip();
    }
    map.box = { ...drag.box, x: drag.box.x - dx, y: drag.box.y - dy };
    applyBox(map);
  });
  const end = (ev) => {
    touches.delete(ev.pointerId);
    if (touches.size < 2) {
      pinch = null;
    }
    if (drag && drag.moved) {
      map.dragged = true;
      setTimeout(() => {
        map.dragged = false;
      }, 0);
    }
    drag = null;
    map.host.classList.remove("dragging");
  };
  map.el.addEventListener("click", (ev) => {
    if (!ev.target.closest(".node, .lk") && !map.dragged && map.pin !== null && map.pin !== undefined) {
      map.pin = null;
      refreshFocus(map);
    }
  });
  map.el.addEventListener("pointerup", end);
  map.el.addEventListener("pointercancel", end);
  map.el.addEventListener("dblclick", () => fitMap(map));
}

// Zoom in, zoom out and fit buttons
function addMapButtons(map) {
  const box = document.createElement("div");
  box.className = "map-ctl";
  const defs = [["in", "+", "Zoom in, key +"], ["out", "−", "Zoom out, key -"], ["fit", "⤢", "Fit the map, key F"]];
  for (const [act, text, title] of defs) {
    const b = document.createElement("button");
    b.type = "button";
    b.title = title;
    b.setAttribute("aria-label", title);
    b.textContent = text;
    b.addEventListener("click", () => zoomKey(map, act));
    box.appendChild(b);
  }
  map.host.appendChild(box);
}

// Zoom around the centre of the view, or fit
function zoomKey(map, act) {
  if (act === "fit") {
    fitMap(map);
  } else if (map.box) {
    const b = map.box;
    zoomBox(map, act === "in" ? 1 / 1.3 : 1.3, { x: b.x + b.w / 2, y: b.y + b.h / 2 });
  }
}

const MAX_ZOOM = 10;

// The shape of the visible canvas, width over height
function canvasAspect(map) {
  const r = map.el.getBoundingClientRect();
  return r.width > 0 && r.height > 0 ? r.width / r.height : 0;
}

// Keep the view inside the map, not zoomed out past the fit, not beyond the zoom limit and not off the edges
function clampBox(map, b) {
  const c = map.content;
  const fit = map.fit;
  if (!c || !fit) {
    return b;
  }
  const w = Math.max(fit.w / MAX_ZOOM, Math.min(fit.w, b.w));
  const h = (w * fit.h) / fit.w;
  const x = w >= c.w ? c.x + c.w / 2 - w / 2 : Math.max(c.x, Math.min(c.x + c.w - w, b.x));
  const y = h >= c.h ? c.y + c.h / 2 - h / 2 : Math.max(c.y, Math.min(c.y + c.h - h, b.y));
  return { x, y, w, h };
}

// Write the current view box onto the map, after keeping it inside the canvas
function applyBox(map) {
  map.box = clampBox(map, map.box);
  const b = map.box;
  map.el.classList.toggle("zoomed", Boolean(map.fit) && b.w < map.fit.w * 0.5);
  map.el.setAttribute("viewBox", `${b.x} ${b.y} ${b.w} ${b.h}`);
}

// The part of the plane that holds the whole network, in map units
function contentRect() {
  const network = state.network;
  if (!network.geo) {
    const f = planeFrame(network);
    return { x: f.x0 - 90, y: f.y0 - 30, w: f.x1 - f.x0 + 120, h: f.y1 - f.y0 + 180 };
  }
  const pts = network.nodes.map((n) => nodeXY(n.id));
  const xs = pts.map((p) => p[0]);
  const ys = pts.map((p) => p[1]);
  const pad = 120;
  const x = Math.min(...xs) - pad;
  const y = Math.min(...ys) - pad;
  return { x, y, w: Math.max(...xs) + pad - x, h: Math.max(...ys) + pad - y };
}

// Work out the fit view for the current canvas shape
function computeFit(map) {
  const c = map.content;
  const aspect = canvasAspect(map);
  const a = aspect || c.w / c.h;
  const w = Math.max(c.w, c.h * a);
  map.fit = { w, h: w / a, aspect, hidden: aspect === 0 };
}

// Show the whole network
function fitMap(map) {
  if (!state.network) {
    return;
  }
  map.content = contentRect();
  computeFit(map);
  const c = map.content;
  const f = map.fit;
  map.box = { x: c.x + c.w / 2 - f.w / 2, y: c.y + c.h / 2 - f.h / 2, w: f.w, h: f.h };
  applyBox(map);
}

// When the canvas changes shape keep the same part of the map in view
function refitOnResize(map) {
  if (!map.box || !map.fit || !state.network) {
    return;
  }
  const aspect = canvasAspect(map);
  if (aspect === 0 || aspect === map.fit.aspect) {
    return;
  }
  if (map.fit.hidden) {
    fitMap(map);
    return;
  }
  const zoom = map.box.w / map.fit.w;
  const cx = map.box.x + map.box.w / 2;
  const cy = map.box.y + map.box.h / 2;
  computeFit(map);
  const w = zoom * map.fit.w;
  const h = (w * map.fit.h) / map.fit.w;
  map.box = { x: cx - w / 2, y: cy - h / 2, w, h };
  applyBox(map);
}

// Node size, smaller when there are many nodes
function nodeRadius(network) {
  if (network.geo) {
    return 15;
  }
  return network.nodes.length > 60 ? 8 : 12;
}

// Line width from free bandwidth, a full link of 100 is the widest
function linkWidth(bw) {
  return 0.8 + 4.2 * Math.max(0, Math.min(1, bw / 100));
}

// The position of a physical node in map units
function nodeXY(id) {
  const n = state.network.byId[id];
  return state.network.layout[id];
}

// Which virtual nodes each physical node holds, from the deployed requests
function holdings() {
  const held = {};
  for (const d of state.network.deployed) {
    for (const [v, p] of d.slots) {
      (held[p] = held[p] || []).push(`v${v} of request ${d.id}`);
    }
  }
  return held;
}

// GEANT node codes with the ISO flag code and the full country name
const COUNTRY = {
  AT: ["at", "Austria"], BE: ["be", "Belgium"], BG: ["bg", "Bulgaria"], BY: ["by", "Belarus"],
  CH: ["ch", "Switzerland"], CY: ["cy", "Cyprus"], CZ: ["cz", "Czechia"], DE: ["de", "Germany"],
  DK: ["dk", "Denmark"], EE: ["ee", "Estonia"], ES: ["es", "Spain"], FI: ["fi", "Finland"],
  FR: ["fr", "France"], GR: ["gr", "Greece"], EL: ["gr", "Greece"], HR: ["hr", "Croatia"],
  HU: ["hu", "Hungary"], IE: ["ie", "Ireland"], IL: ["il", "Israel"], IS: ["is", "Iceland"],
  IT: ["it", "Italy"], LT: ["lt", "Lithuania"], LU: ["lu", "Luxembourg"], LV: ["lv", "Latvia"],
  MD: ["md", "Moldova"], ME: ["me", "Montenegro"], MK: ["mk", "North Macedonia"], MT: ["mt", "Malta"],
  NL: ["nl", "Netherlands"], NO: ["no", "Norway"], PL: ["pl", "Poland"], PT: ["pt", "Portugal"],
  RO: ["ro", "Romania"], RS: ["rs", "Serbia"], RU: ["ru", "Russia"], SE: ["se", "Sweden"],
  SI: ["si", "Slovenia"], SL: ["si", "Slovenia"], SK: ["sk", "Slovakia"], TR: ["tr", "Turkey"],
  UA: ["ua", "Ukraine"], UK: ["gb", "United Kingdom"], GB: ["gb", "United Kingdom"],
};

// The country of a node from its label, or null when it has none
function countryOf(n) {
  return n && COUNTRY[String(n.label || "").toUpperCase()] ? COUNTRY[String(n.label).toUpperCase()] : null;
}

// A small flag picture for an ISO code, served from our own flags folder
function flagImg(iso) {
  return iso ? `<img class="flag" src="flags/${iso}.svg" alt="" width="18" height="12">` : "";
}

// Text about one physical node for the tooltip and the inspector
function nodeText(n, held) {
  const name = n.label && n.label !== String(n.id) ? `p${n.id} ${n.label}` : `p${n.id}`;
  const degree = state.network.links.filter((l) => l.a === n.id || l.b === n.id).length;
  const lines = [`CPU ${fmt(n.cpu, 0)} of ${fmt(n.cpuMax, 0)} free`, `${degree} links`];
  if (held[n.id]) {
    lines.push(`Holds ${held[n.id].join(", ")}`);
  }
  const country = countryOf(n);
  if (country) {
    return { title: `${country[1]}, ${name}`, flag: country[0], lines };
  }
  return { title: name, lines };
}

// Text about one physical link for the tooltip and the inspector
function linkText(link) {
  return { title: `p${link.a} to p${link.b}`, lines: [`Bandwidth ${fmt(link.bw, 0)} of ${fmt(link.bwMax, 0)} free`] };
}

// Show the tooltip near the pointer and the same facts in the inspector
function showTip(ev, info) {
  const tip = $("tip");
  const flag = flagImg(info.flag);
  tip.innerHTML = `<b>${flag}${esc(info.title)}</b>${info.lines.map((l) => `<br>${esc(l)}`).join("")}`;
  tip.classList.remove("hidden");
  placeTip(tip, ev);
  $("hover").classList.remove("muted");
  $("hover").innerHTML = `<dl class="kv"><dt>Item</dt><dd>${flag}${esc(info.title)}</dd>${info.lines.map((l) => `<dt></dt><dd>${esc(l)}</dd>`).join("")}</dl>`;
}

// Put the tooltip beside the pointer, flipping it to the other side near the window edges
function placeTip(tip, ev) {
  const w = tip.offsetWidth;
  const h = tip.offsetHeight;
  let x = ev.clientX + 14;
  let y = ev.clientY + 14;
  if (x + w > window.innerWidth - 8) {
    x = ev.clientX - w - 14;
  }
  if (y + h > window.innerHeight - 8) {
    y = ev.clientY - h - 14;
  }
  tip.style.left = `${Math.max(8, x)}px`;
  tip.style.top = `${Math.max(8, y)}px`;
}

// Hide the tooltip
function hideTip() {
  $("tip").classList.add("hidden");
}

// The colour of a node from the share of its CPU in use, green when free, amber, red when busy
function loadColor(used) {
  const stops = [[0x10, 0xb9, 0x81], [0xf5, 0x9e, 0x0b], [0xef, 0x44, 0x44]];
  const x = Math.max(0, Math.min(1, used)) * 2;
  const i = Math.min(1, Math.floor(x));
  const f = x - i;
  const c = stops[i].map((v, k) => Math.round(v + (stops[i + 1][k] - v) * f));
  return `rgb(${c[0]}, ${c[1]}, ${c[2]})`;
}

// The share of CPU in use on a node
function cpuUsed(n) {
  return n.cpuMax ? 1 - n.cpu / n.cpuMax : 0;
}

// Light up what the pointer, a pinned node or the search points at, and dim the rest
function refreshFocus(map) {
  let nodes = null;
  let links = null;
  let primary = null;
  const id = map.hover !== null && map.hover !== undefined ? map.hover : map.pin;
  if (id !== null && id !== undefined && map.adj && map.adj.has(id)) {
    primary = id;
    nodes = new Set([id, ...map.adj.get(id)]);
    links = new Set(map.linkEls.filter((l) => l.a === id || l.b === id).map((l) => l.i));
  } else if (map.hoverLink !== null && map.hoverLink !== undefined) {
    const l = map.linkEls[map.hoverLink];
    nodes = new Set([l.a, l.b]);
    links = new Set([l.i]);
  } else if (map.filterIds) {
    nodes = map.filterIds;
    links = new Set(map.linkEls.filter((l) => nodes.has(l.a) && nodes.has(l.b)).map((l) => l.i));
  }
  map.el.classList.toggle("focus", nodes !== null);
  for (const [nid, g] of map.nodeEls) {
    g.classList.toggle("hl", nodes !== null && nodes.has(nid));
    g.classList.toggle("pri", primary === nid);
  }
  for (const l of map.linkEls) {
    const on = links !== null && links.has(l.i);
    if (on && !l.g.classList.contains("hl")) {
      l.g.parentNode.appendChild(l.g);
    }
    l.g.classList.toggle("hl", on);
  }
}

// The nodes that match the search box and the load filter, null when neither is used
function filterIds() {
  const q = $("node-search") ? $("node-search").value.trim().toLowerCase() : "";
  const mode = $("node-mode") ? $("node-mode").value : "all";
  if (!q && mode === "all") {
    return null;
  }
  const ids = new Set();
  for (const n of state.network.nodes) {
    const country = countryOf(n);
    const names = [String(n.id), `p${n.id}`, String(n.label || ""), country ? country[1] : ""].map((s) => s.toLowerCase());
    const hit = !q || names.some((s) => (q.length <= 2 ? s === q : s.includes(q)));
    const used = cpuUsed(n);
    const fits = mode === "all" || (mode === "busy" && used >= 0.6) || (mode === "free" && used < 0.3);
    if (hit && fits) {
      ids.add(n.id);
    }
  }
  return ids;
}

// Apply the search and filter to the main map, and say how many nodes match
function applyFilter(center) {
  const map = maps.main;
  if (!state.network || !map.nodeEls) {
    return;
  }
  map.filterIds = filterIds();
  map.pin = null;
  refreshFocus(map);
  const note = $("node-found");
  if (note) {
    note.textContent = map.filterIds ? String(map.filterIds.size) : "";
  }
  if (center && map.filterIds && map.filterIds.size > 0 && map.box) {
    const [x, y] = nodeXY([...map.filterIds][0]);
    map.box = { ...map.box, x: x - map.box.w / 2, y: y - map.box.h / 2 };
    applyBox(map);
  }
}

// A link between two points as a path, bent a little on the plane and straight on the GEANT map
function linkPath(p, q, a, b) {
  let [x1, y1] = p;
  let [x2, y2] = q;
  if (a > b) {
    [x1, y1, x2, y2] = [x2, y2, x1, y1];
  }
  const bend = state.network.geo ? 0 : 0.1;
  const len = Math.hypot(x2 - x1, y2 - y1) || 1;
  if (!bend) {
    return `M${x1} ${y1}L${x2} ${y2}`;
  }
  const off = Math.min(60, bend * len);
  const cx = (x1 + x2) / 2 - ((y2 - y1) / len) * off;
  const cy = (y1 + y2) / 2 + ((x2 - x1) / len) * off;
  return `M${x1.toFixed(1)} ${y1.toFixed(1)}Q${cx.toFixed(1)} ${cy.toFixed(1)} ${x2.toFixed(1)} ${y2.toFixed(1)}`;
}

// The frame of the coordinate plane around the nodes, in map units
function planeFrame(network) {
  const pts = network.nodes.map((n) => network.layout[n.id]);
  const pad = 60;
  return {
    x0: Math.min(...pts.map((p) => p[0])) - pad, x1: Math.max(...pts.map((p) => p[0])) + pad,
    y0: Math.min(...pts.map((p) => p[1])) - pad, y1: Math.max(...pts.map((p) => p[1])) + pad,
  };
}

// Draw what lies under the network, the Europe map for GEANT and a coordinate plane for the others
function drawGeo(map) {
  const network = state.network;
  const mode = network.geo ? "geo" : "plane";
  map.el.classList.toggle("geo", mode === "geo");
  map.el.classList.toggle("plane", mode === "plane");
  const stamp = `${mode}-${network.topology}-${network.seed}`;
  if (map.geoOn === stamp) {
    return;
  }
  map.geoOn = stamp;
  const layer = map.layers.geo;
  layer.replaceChildren();
  if (mode === "plane") {
    drawPlane(map, layer, network);
    return;
  }
  const data = window.GEANT_MAP;
  svg("rect", { x: -20000, y: -20000, width: 40000, height: 40000, class: "sea" }, layer);
  for (const d of data.graticule) {
    svg("path", { d, class: "grat" }, layer);
  }
  // Small countries get a round land patch under them so their node sits on land
  for (const code of ISLETS) {
    const at = data.coords[code];
    if (at) {
      svg("circle", { cx: at[0], cy: at[1], r: nodeRadius(network) + 11, class: "islet" }, layer);
    }
  }
  // The real country shapes go on top, so the true outline of a small island still shows
  for (const c of data.countries) {
    const path = svg("path", { d: c.d, class: c.member ? "land member" : "land", "fill-rule": "evenodd" }, layer);
    const code = Object.keys(COUNTRY).find((k) => COUNTRY[k][1] === countryName(c.name));
    if (c.member && code) {
      path.addEventListener("mousemove", (ev) => showTip(ev, { title: `${COUNTRY[code][1]}, ${code}`, flag: COUNTRY[code][0], lines: ["GEANT member"] }));
      path.addEventListener("mouseleave", hideTip);
    } else {
      const title = svg("title", {}, path);
      title.textContent = c.name;
    }
  }
}

// The Natural Earth name of a country written the way our table writes it
function countryName(name) {
  return name === "Macedonia" ? "North Macedonia" : name;
}

// The GEANT countries too small on the map to hold a whole node
const ISLETS = ["MT", "LU", "CY"];

// The coordinate plane, a framed canvas with a grid, axis ticks and a soft density glow under the nodes
function drawPlane(map, layer, network) {
  const f = planeFrame(network);
  const uid = (drawPlane.count = (drawPlane.count || 0) + 1);
  const defs = svg("defs", {}, layer);
  const paper = svg("linearGradient", { id: `paper${uid}`, x1: 0, y1: 0, x2: 0, y2: 1 }, defs);
  svg("stop", { offset: "0", class: "stop-a" }, paper);
  svg("stop", { offset: "1", class: "stop-b" }, paper);
  const dens = svg("radialGradient", { id: `dens${uid}` }, defs);
  svg("stop", { offset: "0", class: "dens-a" }, dens);
  svg("stop", { offset: "1", class: "dens-b" }, dens);
  const clip = svg("clipPath", { id: `clip${uid}` }, defs);
  svg("rect", { x: f.x0, y: f.y0, width: f.x1 - f.x0, height: f.y1 - f.y0, rx: 10 }, clip);
  svg("rect", { x: f.x0, y: f.y0, width: f.x1 - f.x0, height: f.y1 - f.y0, rx: 10, fill: `url(#paper${uid})`, class: "paper" }, layer);
  const inner = svg("g", { "clip-path": `url(#clip${uid})` }, layer);
  for (const n of network.nodes) {
    const [x, y] = network.layout[n.id];
    svg("circle", { cx: x, cy: y, r: 130, fill: `url(#dens${uid})` }, inner);
  }
  for (let v = Math.ceil(f.x0 / 100) * 100; v <= f.x1; v += 100) {
    svg("line", { x1: v, y1: f.y0, x2: v, y2: f.y1, class: v % 500 === 0 ? "grid major" : "grid" }, inner);
    const t = svg("text", { x: v, y: f.y1 + 22, class: "tick", "text-anchor": "middle" }, layer);
    t.textContent = (v / 1000).toFixed(1);
    svg("line", { x1: v, y1: f.y1, x2: v, y2: f.y1 + 6, class: "tick-line" }, layer);
  }
  for (let v = Math.ceil(f.y0 / 100) * 100; v <= f.y1; v += 100) {
    svg("line", { x1: f.x0, y1: v, x2: f.x1, y2: v, class: v % 500 === 0 ? "grid major" : "grid" }, inner);
    const t = svg("text", { x: f.x0 - 12, y: v + 4, class: "tick", "text-anchor": "end" }, layer);
    t.textContent = (v / 1000).toFixed(1);
    svg("line", { x1: f.x0 - 6, y1: v, x2: f.x0, y2: v, class: "tick-line" }, layer);
  }
  svg("rect", { x: f.x0, y: f.y0, width: f.x1 - f.x0, height: f.y1 - f.y0, rx: 10, class: "frame" }, layer);
  const xs = svg("text", { x: (f.x0 + f.x1) / 2, y: f.y1 + 46, class: "axis", "text-anchor": "middle" }, layer);
  xs.textContent = "x position";
  const ys = svg("text", { x: f.x0 - 46, y: (f.y0 + f.y1) / 2, class: "axis", "text-anchor": "middle", transform: `rotate(-90 ${f.x0 - 46} ${(f.y0 + f.y1) / 2})` }, layer);
  ys.textContent = "y position";
}

// Draw links and nodes coloured by their free resources
function drawNetwork(map) {
  const network = state.network;
  const key = `${network.topology}-${network.seed}`;
  for (const [name, layer] of Object.entries(map.layers)) {
    if (name !== "geo") {
      layer.replaceChildren();
    }
  }
  if (map.key !== key || !map.box) {
    map.key = key;
    map.pin = null;
    fitMap(map);
  }
  drawGeo(map);
  const r = nodeRadius(network);
  const held = holdings();
  map.nodeEls = new Map();
  map.linkEls = [];
  map.adj = new Map(network.nodes.map((n) => [n.id, new Set()]));
  map.hover = null;
  map.hoverLink = null;
  const bwTop = Math.max(1, ...network.links.map((l) => l.bwMax || l.bw));
  network.links.forEach((link, i) => {
    const [x1, y1] = nodeXY(link.a);
    const [x2, y2] = nodeXY(link.b);
    const t = Math.max(0, Math.min(1, link.bw / bwTop));
    const g = svg("g", { class: "lk" }, map.layers.links);
    const d = linkPath([x1, y1], [x2, y2], link.a, link.b);
    const hit = svg("path", { d, class: "link-hit" }, g);
    const width = network.geo ? 1.2 + 3 * t : 0.9 + 3.1 * t;
    const line = svg("path", { d, class: "link", "stroke-width": width.toFixed(2) }, g);
    line.style.setProperty("--t", t.toFixed(3));
    map.linkEls.push({ i, a: link.a, b: link.b, g });
    map.adj.get(link.a).add(link.b);
    map.adj.get(link.b).add(link.a);
    hit.addEventListener("mousemove", (ev) => {
      showTip(ev, linkText(link));
      if (map.hoverLink !== i) {
        map.hoverLink = i;
        refreshFocus(map);
      }
    });
    hit.addEventListener("mouseleave", () => {
      hideTip();
      map.hoverLink = null;
      refreshFocus(map);
    });
  });
  const named = network.nodes.some((n) => n.label && n.label !== String(n.id));
  map.el.classList.toggle("named", named && network.nodes.length <= 40);
  for (const n of network.nodes) {
    const [x, y] = nodeXY(n.id);
    const g = svg("g", { class: "node" }, map.layers.nodes);
    const color = loadColor(cpuUsed(n));
    if (!network.geo) {
      for (const [k, o] of [[2.6, 0.1], [1.7, 0.2]]) {
        const halo = svg("circle", { cx: x, cy: y, r: r * k, class: "halo", "fill-opacity": o }, g);
        halo.style.fill = color;
      }
    }
    const base = svg("circle", { cx: x, cy: y, r, class: "node-base" }, g);
    base.style.fill = color;
    const hit = svg("circle", { cx: x, cy: y, r: r + 3, class: "node-hit", tabindex: "-1" }, g);
    const text = n.label && n.label !== String(n.id) ? n.label : String(n.id);
    const label = svg("text", { x: x + r + 3, y: y + 4, class: "label" }, g);
    label.textContent = text;
    map.nodeEls.set(n.id, g);
    hit.addEventListener("mousemove", (ev) => {
      showTip(ev, nodeText(n, held));
      if (map.hover !== n.id) {
        map.hover = n.id;
        refreshFocus(map);
      }
    });
    hit.addEventListener("mouseleave", () => {
      hideTip();
      map.hover = null;
      refreshFocus(map);
    });
    hit.addEventListener("click", () => {
      if (!map.dragged) {
        map.pin = map.pin === n.id ? null : n.id;
        refreshFocus(map);
      }
    });
  }
  if (map === maps.main) {
    map.filterIds = filterIds();
    const note = $("node-found");
    if (note) {
      note.textContent = map.filterIds ? String(map.filterIds.size) : "";
    }
  }
  refreshFocus(map);
}

// Draw the paths and hosts of one answer in amber
function drawAnswer(map, result) {
  if (!result || !result.result) {
    return;
  }
  const r = nodeRadius(state.network);
  for (const path of result.paths) {
    let d = "";
    for (let i = 1; i < path.nodes.length; i++) {
      d += linkPath(nodeXY(path.nodes[i - 1]), nodeXY(path.nodes[i]), path.nodes[i - 1], path.nodes[i]);
    }
    svg("path", { d, class: "path", "stroke-width": 2 + 3 * Math.min(1, path.bw / 50), opacity: 0.85 }, map.layers.paths);
  }
  for (const [v, p] of result.slots) {
    const [x, y] = nodeXY(p);
    svg("circle", { cx: x, cy: y, r: r + 4, class: "host", "stroke-width": 3 }, map.layers.marks);
    const label = svg("text", { x, y: y - r - 10, class: "vlabel", "font-size": r + 2 }, map.layers.marks);
    label.textContent = `v${v}`;
  }
}

// A short green or red ring on the nodes of a request that was just deployed or rejected
function drawFlash(map) {
  if (!state.flash || Date.now() - state.flash.at > 1700) {
    return;
  }
  const r = nodeRadius(state.network);
  for (const p of state.flash.nodes) {
    const [x, y] = nodeXY(p);
    svg("circle", { cx: x, cy: y, r: r + 9, class: state.flash.good ? "flash-good" : "flash-bad", "stroke-width": 2 }, map.layers.marks);
  }
}

// The request graph

// Positions of virtual nodes on a circle
function circleLayout(request, w, h) {
  const n = request.nodes.length;
  const pos = {};
  request.nodes.forEach((node, i) => {
    const angle = -Math.PI / 2 + (2 * Math.PI * i) / n;
    const rx = w / 2 - 22;
    const ry = h / 2 - 20;
    pos[node.id] = [w / 2 + (n > 1 ? rx * Math.cos(angle) : 0), h / 2 + (n > 1 ? ry * Math.sin(angle) : 0)];
  });
  return pos;
}

// Draw the request with optional marks for the trace
function drawRequest(host, request, marks) {
  host.replaceChildren();
  if (!request) {
    return;
  }
  const w = 300;
  const h = 150;
  const el = svg("svg", { viewBox: `0 0 ${w} ${h}`, class: "vnet", role: "img", "aria-label": "Virtual network request" }, host);
  const pos = circleLayout(request, w, h);
  for (const link of request.links) {
    const [x1, y1] = pos[link.a];
    const [x2, y2] = pos[link.b];
    svg("line", { x1, y1, x2, y2 }, el);
    if (request.links.length <= 14) {
      const t = svg("text", { x: (x1 + x2) / 2, y: (y1 + y2) / 2, class: "bw" }, el);
      t.textContent = fmt(link.bw, 0);
    }
  }
  const m = marks || {};
  for (const node of request.nodes) {
    const [x, y] = pos[node.id];
    let cls = "";
    if (m.placed && m.placed.has(node.id)) {
      cls = "placed";
    }
    if (m.focus === node.id) {
      cls = "focus";
    }
    if (m.dead && m.dead.has(node.id)) {
      cls += " dead";
    }
    const c = svg("circle", { cx: x, cy: y, r: 12, class: cls }, el);
    const title = svg("title", {}, c);
    title.textContent = `v${node.id}, CPU ${fmt(node.cpu, 0)}`;
    const t = svg("text", { x, y }, el);
    t.textContent = `v${node.id}`;
  }
}

// Side panel

// Fill a select with solver names
function fillSolvers(select, chosen, withNone) {
  select.replaceChildren();
  if (withNone) {
    select.add(new Option("None", ""));
  }
  for (const s of state.info.solvers) {
    select.add(new Option(`${s.label}${s.ours ? ", ours" : ""}`, s.name));
  }
  select.value = chosen;
}

// The network numbers in the side panel
function renderNetStats() {
  const t = state.network.totals;
  $("net-stats").innerHTML = `
    <div><b>${pct(t.cpuUsed)}</b><span>CPU in use</span><div class="meterbar"><i style="width:${pct(t.cpuUsed)}"></i></div></div>
    <div><b>${pct(t.bwUsed)}</b><span>Bandwidth in use</span><div class="meterbar"><i style="width:${pct(t.bwUsed)}"></i></div></div>
    <div><b>${t.accepted}</b><span>Accepted</span></div>
    <div><b>${t.rejected}</b><span>Rejected</span></div>
    <div><b>${fmt(t.r2c, 2)}</b><span>Revenue to cost</span></div>
    <div><b>${state.network.nodes.length}</b><span>Physical nodes</span></div>`;
}

// The list of requests that were deployed or rejected
function renderHistory() {
  const list = $("history");
  list.replaceChildren();
  const items = state.network.history.slice().reverse();
  if (!items.length) {
    list.innerHTML = `<li class="empty-line">Nothing deployed yet.</li>`;
    return;
  }
  for (const e of items) {
    const li = document.createElement("li");
    li.className = e.status;
    const words = { accepted: "deployed", rejected: "rejected", released: "released" };
    li.innerHTML = `<i class="dot"></i><span class="who"><b>Request ${e.id}</b> ${words[e.status]}, ${esc(solverLabel(e.solver))}</span>`;
    if (e.status === "accepted") {
      const btn = document.createElement("button");
      btn.className = "btn small ghost";
      btn.textContent = "Release";
      btn.title = "Give back its CPU and bandwidth";
      btn.addEventListener("click", () => release(e.id));
      li.appendChild(btn);
    } else {
      li.appendChild(document.createElement("span"));
    }
    list.appendChild(li);
  }
}

// The request card in the side panel
function renderRequest() {
  const card = $("request-card");
  const manual = state.reqMode === "manual";
  const m = state.manual;
  const draft = {
    id: "draft",
    nodes: m.cpus.map((cpu, i) => ({ id: i, cpu })),
    links: m.links.filter(([a, b]) => a !== b && a < m.cpus.length && b < m.cpus.length).map(([a, b, bw]) => ({ a, b, bw })),
    revenue: manualRevenue(m),
  };
  const request = manual ? draft : state.request;
  if (!request) {
    card.innerHTML = `<p class="hint">Make a request to see its virtual nodes and links.</p>`;
    return;
  }
  const name = manual ? "<b>Draft</b> not used yet" : `Request <b>${request.id}</b>`;
  card.innerHTML = `<div class="vnet-host"></div><div class="facts"><span>${name}</span><span><b>${request.nodes.length}</b> nodes</span><span><b>${request.links.length}</b> links</span><span>Revenue <b>${fmt(request.revenue, 0)}</b></span></div>`;
  drawRequest(card.querySelector(".vnet-host"), request, null);
}

// Inspector

// The answer shown on the map, the first or the second
function pickedResult() {
  return state.results[state.pick] || state.results.a;
}

// The summary of the answer shown, with the deploy button
function renderSummary() {
  const box = $("summary");
  const r = pickedResult();
  if (!r) {
    box.innerHTML = `<div class="muted">${state.request ? "Solve the request to see an answer." : "No request yet."}</div>`;
    return;
  }
  const key = state.pick === "b" && state.results.b ? "key-b" : "key-a";
  const badges = r.result
    ? `<span class="badge good">Fits, can be deployed</span>`
    : `<span class="badge bad">${esc(r.failure)}</span>`;
  const search = r.stats ? `<span class="badge">${r.stats.nodes} search nodes, ${r.stats.backtracks} backtracks</span>` : "";
  const button = r.result
    ? `<button class="btn good wide" id="deploy">Deploy with ${esc(solverLabel(r.solver))} <kbd>D</kbd></button>`
    : `<button class="btn danger wide" id="deploy">Record as rejected <kbd>D</kbd></button>`;
  box.innerHTML = `
    <div class="who"><i class="${key}"></i>${esc(solverLabel(r.solver))}</div>
    <div class="price">${r.result ? fmt(r.r2c, 3) : "Rejected"}${r.result ? "<small>revenue to cost</small>" : ""}</div>
    <div class="facts"><span>Cost ${fmt(r.cost, 0)}</span><span>Revenue ${fmt(r.revenue, 0)}</span><span>${fmt(r.seconds * 1000, 0)} ms</span></div>
    <div class="badges">${badges}${search}</div>
    ${button}`;
  $("deploy").addEventListener("click", deploy);
}

// Compare the two answers row by row and mark the better value
function renderCompare() {
  const a = state.results.a;
  const b = state.results.b;
  const box = $("compare");
  if (!a) {
    box.innerHTML = `<span class="muted">Solve to compare two solvers on the same request.</span>`;
    return;
  }
  const both = [a, b].filter(Boolean);
  const rows = [
    ["Fits", (r) => (r.result ? "Yes" : "No"), (r) => (r.result ? 1 : 0), 1],
    ["Revenue to cost", (r) => fmt(r.r2c, 3), (r) => (r.result ? r.r2c : null), 1],
    ["Cost", (r) => fmt(r.cost, 0), (r) => (r.result ? r.cost : null), -1],
    ["Revenue", (r) => fmt(r.revenue, 0), () => null, 0],
    ["Time, ms", (r) => fmt(r.seconds * 1000, 0), (r) => r.seconds, -1],
    ["Search nodes", (r) => (r.stats ? r.stats.nodes : "-"), () => null, 0],
    ["Backtracks", (r) => (r.stats ? r.stats.backtracks : "-"), () => null, 0],
    ["Route failures", (r) => (r.stats ? r.stats.route_failures : "-"), () => null, 0],
  ];
  let html = `<table class="data"><thead><tr><th></th><th class="num"><i class="key-a"></i>${esc(solverLabel(a.solver))}</th>`;
  if (b) {
    html += `<th class="num"><i class="key-b"></i>${esc(solverLabel(b.solver))}</th>`;
  }
  html += `</tr></thead><tbody>`;
  for (const [name, show, value, better] of rows) {
    html += `<tr><td>${name}</td>`;
    const values = both.map(value);
    for (let i = 0; i < both.length; i++) {
      const other = values[1 - i];
      const mine = values[i];
      const win = both.length === 2 && better !== 0 && mine !== null && (other === null || (mine - other) * better > 1e-9);
      html += `<td class="num${win ? " win" : ""}">${show(both[i])}</td>`;
    }
    html += `</tr>`;
  }
  box.innerHTML = `${html}</tbody></table>`;
}

// The node mapping and link paths of the answer shown
function renderMapping() {
  const box = $("mapping");
  const r = pickedResult();
  if (!r) {
    box.innerHTML = `<span class="muted">Solve a request to see the node mapping and link paths.</span>`;
    return;
  }
  if (!r.result) {
    box.innerHTML = `<span class="muted">${esc(solverLabel(r.solver))} found no embedding, so nothing is placed.</span>`;
    return;
  }
  let html = "";
  for (const [v, p] of r.slots) {
    const n = state.network.byId[p];
    const country = countryOf(n);
    const extra = n.label && n.label !== String(n.id) ? ` ${country ? flagImg(country[0]) : ""}${esc(n.label)}` : "";
    html += `<div class="row"><b>v${v}</b><span>&rarr;</span><span>p${p}${extra}</span></div>`;
  }
  html += `<div class="sub">Link paths</div>`;
  for (const path of r.paths) {
    html += `<div class="row"><b>v${path.a}v${path.b}</b><span></span><span>${path.nodes.map((p) => `p${p}`).join(" ")}, ${fmt(path.bw, 0)} bw</span></div>`;
  }
  box.innerHTML = html;
}

// Map view

const maps = {};

// Draw the map view with the chosen answer
function renderMap() {
  if (!state.network) {
    return;
  }
  drawNetwork(maps.main);
  drawAnswer(maps.main, pickedResult());
  drawFlash(maps.main);
  for (const btn of document.querySelectorAll("#show-pick button")) {
    btn.setAttribute("aria-selected", String(btn.dataset.pick === state.pick));
    btn.disabled = !state.results[btn.dataset.pick];
  }
}

// Trace view

// The answer whose trace is shown, it must come from one of our solvers
function traceResult() {
  const r = state.results[state.tracePick];
  return r && r.trace ? r : null;
}

// Pick the trace of the first answer that has one
function chooseTrace() {
  state.tracePick = state.results.a && state.results.a.trace ? "a" : "b";
  loadTrace();
}

// Load the events of the chosen trace and build the step list
function loadTrace() {
  stopPlay();
  const r = traceResult();
  state.trace.events = r ? r.trace : [];
  state.trace.index = 0;
  const list = $("trace-list");
  list.replaceChildren();
  state.trace.events.forEach((e, i) => {
    const li = document.createElement("li");
    li.className = `k-${e.type}`;
    li.innerHTML = `<span class="n">${i + 1}</span><span class="t">${esc(describe(e))}</span>`;
    li.addEventListener("click", () => goTo(i));
    list.appendChild(li);
  });
  if (r && r.truncated) {
    const li = document.createElement("li");
    li.innerHTML = `<span class="n"></span><span class="t muted">The search was long, so the middle steps are cut</span>`;
    list.insertBefore(li, list.lastChild);
  }
  drawTabuChart();
}

// A move of the tabu search in words
function moveText(move) {
  if (move.length === 1) {
    return `move v${move[0][0]} to p${move[0][1]}`;
  }
  return `swap v${move[0][0]} and v${move[1][0]}`;
}

// One trace event in a few words
function describe(e) {
  switch (e.type) {
    case "start":
      return "Start, each virtual node gets its candidate physical nodes";
    case "pick":
      return `Pick v${e.variable}, fewest options left, ${e.sizes[e.variable]}`;
    case "try":
      return `Try v${e.variable} on p${e.value}`;
    case "prune": {
      const count = Object.values(e.pruned).reduce((sum, values) => sum + values.length, 0);
      return e.dead_end ? "Dead end, a node has no options left" : `Forward checking removes ${count} options`;
    }
    case "backtrack":
      return `Backtrack, take v${e.variable} off p${e.value}`;
    case "route_fail":
      return "All placed, but the links cannot all be routed";
    case "solution":
      return `Found a placement, cost ${fmt(e.cost, 0)}`;
    case "tabu_start":
      return `Tabu search starts at cost ${fmt(e.cost, 0)}`;
    case "tabu":
      if (!e.move) {
        return `Tabu step ${e.step + 1}, no allowed move`;
      }
      return `Tabu step ${e.step + 1}, ${moveText(e.move)}, cost ${fmt(e.cost, 0)}${e.aspiration ? ", aspiration" : ""}`;
    case "give_up":
      return "Search budget used up, the request is rejected";
    case "exhausted":
      return "Every option tried, no embedding exists";
    case "no_candidates":
      return `v${e.variable} fits on no physical node, rejected at once`;
    default:
      return e.type;
  }
}

// Replay the trace up to one step and return what is placed and pruned at that moment
function replay(events, upto) {
  const s = { initial: {}, assigned: {}, stack: [], slots: null };
  for (let i = 0; i <= upto; i++) {
    const e = events[i];
    if (e.type === "start") {
      s.initial = e.domains;
    } else if (e.type === "try") {
      s.assigned[e.variable] = e.value;
    } else if (e.type === "prune" && !e.dead_end) {
      s.stack.push(e);
    } else if (e.type === "backtrack") {
      const top = s.stack[s.stack.length - 1];
      if (top && top.variable === e.variable && top.value === e.value) {
        s.stack.pop();
      }
      delete s.assigned[e.variable];
    } else if (e.type === "solution" || e.type === "tabu_start" || (e.type === "tabu" && e.slots)) {
      s.slots = e.slots;
    }
  }
  return s;
}

// The values still in the domain of one virtual node after the prunes on the stack
function currentDomain(s, v, extra) {
  const gone = new Set();
  for (const e of s.stack.concat(extra ? [extra] : [])) {
    for (const p of e.pruned[v] || []) {
      gone.add(p);
    }
  }
  return (s.initial[v] || []).filter((p) => !gone.has(p));
}

// Rings on physical nodes for one trace step
function ring(map, p, cls, grow, width) {
  const r = nodeRadius(state.network);
  const [x, y] = nodeXY(p);
  return svg("circle", { cx: x, cy: y, r: r + grow, class: cls, "stroke-width": width }, map.layers.marks);
}

// Mark a physical node as pruned, grey with a cross
function crossOut(map, p) {
  const r = nodeRadius(state.network);
  const [x, y] = nodeXY(p);
  svg("circle", { cx: x, cy: y, r, class: "pruned" }, map.layers.marks);
  const d = r * 0.6;
  svg("path", { d: `M${x - d} ${y - d}L${x + d} ${y + d}M${x + d} ${y - d}L${x - d} ${y + d}`, class: "pruned-x", "stroke-width": 1.4 }, map.layers.marks);
}

// Label a physical node with the virtual node it holds
function placeLabel(map, v, p, cls) {
  const r = nodeRadius(state.network);
  const [x, y] = nodeXY(p);
  svg("circle", { cx: x, cy: y, r: r * 0.55, class: `placed ${cls || ""}` }, map.layers.marks);
  const t = svg("text", { x, y: y - r - 10, class: "vlabel", "font-size": r + 2 }, map.layers.marks);
  t.textContent = `v${v}`;
}

// Draw the map, the request and the words for the current trace step
function renderTraceStep() {
  const events = state.trace.events;
  const has = events.length > 0;
  $("trace-empty").classList.toggle("hidden", has);
  for (const btn of document.querySelectorAll("#trace-pick button")) {
    const r = state.results[btn.dataset.pick];
    btn.setAttribute("aria-selected", String(btn.dataset.pick === state.tracePick));
    btn.disabled = !(r && r.trace);
    btn.lastChild.textContent = r ? solverLabel(r.solver) : btn.dataset.pick === "a" ? "First" : "Second";
  }
  if (!has || !state.network) {
    return;
  }
  const i = state.trace.index;
  const e = events[i];
  const s = replay(events, i);
  const map = maps.trace;
  drawNetwork(map);
  map.el.classList.add("dim");
  const marks = { focus: null, placed: new Set(Object.keys(s.assigned).map(Number)), dead: new Set() };
  let words = describe(e);
  const fail = ["route_fail", "give_up", "exhausted", "no_candidates"].includes(e.type);
  const tabuStep = e.type === "tabu" || e.type === "tabu_start" || e.type === "solution";
  if (tabuStep && s.slots) {
    const moved = new Set((e.move || []).map((m) => m[0]));
    for (const [v, p] of Object.entries(s.slots)) {
      placeLabel(map, v, p, e.type === "solution" ? "good" : "");
      if (moved.has(Number(v))) {
        ring(map, p, "tried", 7, 3);
      }
    }
    marks.placed = new Set(Object.keys(s.slots).map(Number));
  } else {
    for (const [v, p] of Object.entries(s.assigned)) {
      placeLabel(map, v, p, e.type === "route_fail" ? "bad" : "");
    }
  }
  if (e.type === "pick") {
    marks.focus = e.variable;
    const inDomain = new Set(e.domain);
    for (const p of s.initial[e.variable] || []) {
      if (!inDomain.has(p)) {
        crossOut(map, p);
      }
    }
    for (const p of e.order) {
      ring(map, p, "cand", 5, 2);
    }
    const others = Object.entries(e.sizes).filter(([v]) => Number(v) !== e.variable).map(([v, n]) => `v${v} has ${n}`);
    words = `<b>Pick v${e.variable}.</b> It has the fewest options left, ${e.sizes[e.variable]}, so it goes next.${others.length ? ` Others, ${others.join(", ")}.` : ""} Its ${e.order.length} free candidates are ringed, nodes it lost earlier are crossed out.`;
  } else if (e.type === "try") {
    marks.focus = e.variable;
    ring(map, e.value, "tried", 6, 3);
    words = `<b>Try v${e.variable} on p${e.value}.</b> Candidates closest to the neighbours already placed come first.`;
  } else if (e.type === "prune") {
    marks.focus = e.variable;
    ring(map, e.value, e.dead_end ? "tried bad" : "tried", 6, 3);
    for (const values of Object.values(e.pruned)) {
      for (const p of values) {
        crossOut(map, p);
      }
    }
    for (const u of Object.keys(e.pruned).map(Number)) {
      if (currentDomain(s, u, e).length === 0) {
        marks.dead.add(u);
      }
    }
    const parts = Object.entries(e.pruned).map(([u, values]) => `v${u} loses ${values.length}`);
    words = e.dead_end
      ? `<b>Dead end.</b> ${parts.join(", ")}, and a node is left with no options, so p${e.value} is undone at once.`
      : `<b>Forward checking.</b> ${parts.length ? parts.join(", ") : "Nothing is removed"}. Removed nodes are taken or cannot be reached over links with enough free bandwidth.`;
  } else if (e.type === "backtrack") {
    marks.focus = e.variable;
    ring(map, e.value, "tried bad", 6, 3);
    words = `<b>Backtrack.</b> Nothing below v${e.variable} on p${e.value} worked, so the next candidate is tried.`;
  } else if (e.type === "route_fail") {
    for (const p of Object.values(e.slots)) {
      ring(map, p, "host bad", 5, 2.5);
    }
    words = `<b>Routing failed.</b> Every node fits, but two links need the same physical link and it is too thin for both. Forward checking looks at one link at a time, so this shows up only now.`;
  } else if (e.type === "solution") {
    for (const p of Object.values(e.slots)) {
      ring(map, p, "host good", 5, 2.5);
    }
    words = `<b>Found a placement</b> with cost ${fmt(e.cost, 0)}.${events.some((x) => x.type === "tabu_start") ? " Tabu search now tries to make it cheaper." : ""}`;
  } else if (e.type === "tabu") {
    words = e.move
      ? `<b>Tabu step ${e.step + 1}.</b> Out of ${e.looked_at} moves that could be routed, the cheapest allowed one is to ${moveText(e.move)}, cost ${fmt(e.cost, 0)}, best so far ${fmt(e.best, 0)}.${e.aspiration ? " The move was tabu but beats the best, so aspiration allows it." : ""}`
      : `<b>Tabu step ${e.step + 1}.</b> No allowed move this step, best so far ${fmt(e.best, 0)}.`;
  } else if (fail) {
    words = `<b>${esc(describe(e))}.</b>`;
  } else if (e.type === "start") {
    words = `<b>Start.</b> Each virtual node gets the physical nodes with enough CPU, degree and bandwidth. The smallest domain has ${Math.min(...Object.values(e.domains).map((d) => d.length))} nodes.`;
  }
  $("trace-now").innerHTML = words;
  drawRequest($("trace-vnet"), state.request || traceRequest(), marks);
  $("t-count").textContent = `Step ${i + 1} of ${events.length}`;
  for (const li of $("trace-list").querySelectorAll("li.cur")) {
    li.classList.remove("cur");
  }
  const items = $("trace-list").querySelectorAll("li[class^='k-']");
  if (items[i]) {
    items[i].classList.add("cur");
    items[i].scrollIntoView({ block: "nearest" });
  }
  $("t-prev").disabled = i === 0;
  $("t-first").disabled = i === 0;
  $("t-next").disabled = i === events.length - 1;
  $("t-last").disabled = i === events.length - 1;
  drawTabuChart();
}

// The request the trace belongs to, kept after the request is deployed
function traceRequest() {
  const r = traceResult();
  return r ? r.requestData : null;
}

// Go to one trace step
function goTo(i) {
  const n = state.trace.events.length;
  if (!n) {
    return;
  }
  state.trace.index = Math.max(0, Math.min(n - 1, i));
  renderTraceStep();
}

// Stop playing the trace
function stopPlay() {
  clearInterval(state.trace.timer);
  state.trace.timer = null;
  $("t-play").textContent = "Play";
}

// Play the trace step by step, or pause it
function togglePlay() {
  if (state.trace.timer) {
    stopPlay();
    return;
  }
  if (state.trace.index >= state.trace.events.length - 1) {
    goTo(0);
  }
  $("t-play").textContent = "Pause";
  state.trace.timer = setInterval(() => {
    if (state.trace.index >= state.trace.events.length - 1) {
      stopPlay();
      return;
    }
    goTo(state.trace.index + 1);
  }, Number($("t-speed").value));
}

// The tabu cost curve with a marker on the current step
function drawTabuChart() {
  const events = state.trace.events;
  const start = events.find((e) => e.type === "tabu_start");
  $("tabu-box").classList.toggle("hidden", !start);
  if (!start) {
    return;
  }
  const steps = events.filter((e) => e.type === "tabu");
  const current = [[0, start.cost]];
  const best = [[0, start.cost]];
  let cost = start.cost;
  for (const e of steps) {
    if (e.move) {
      cost = e.cost;
    }
    current.push([e.step + 1, cost]);
    best.push([e.step + 1, e.best]);
  }
  const e = events[state.trace.index];
  let marker = null;
  if (e && e.type === "tabu") {
    marker = current.find((pt) => pt[0] === e.step + 1);
  } else if (e && e.type === "tabu_start") {
    marker = current[0];
  }
  const aspiration = steps.filter((x) => x.aspiration).map((x) => [x.step + 1, x.cost]);
  lineChart($("tabu-chart"), [
    { points: current, cls: "s1", label: "Current" },
    { points: best, cls: "best", label: "Best" },
  ], { height: 150, xLabel: "Step", marker, hollow: aspiration, digits: 0 });
}

// Charts

// A line chart in SVG, each series is a list of x and y pairs
function lineChart(host, series, opts) {
  host.replaceChildren();
  const w = 560;
  const h = opts.height || 200;
  const m = { l: 44, r: 96, t: 10, b: 24 };
  const all = series.flatMap((s) => s.points);
  const el = svg("svg", { viewBox: `0 0 ${w} ${h}`, class: "chart", role: "img" }, host);
  if (!all.length) {
    const t = svg("text", { x: w / 2, y: h / 2, "text-anchor": "middle" }, el);
    t.textContent = "No data yet";
    return;
  }
  const xMax = Math.max(opts.xMax || 0, ...all.map((p) => p[0]), 1);
  let yMin = opts.yMin !== undefined ? opts.yMin : Math.min(...all.map((p) => p[1]));
  let yMax = opts.yMax !== undefined ? opts.yMax : Math.max(...all.map((p) => p[1]));
  if (yMax - yMin < 1e-9) {
    yMin -= 1;
    yMax += 1;
  }
  const pad = opts.yMax !== undefined ? 0 : (yMax - yMin) * 0.08;
  yMin -= opts.yMin !== undefined ? 0 : pad;
  yMax += pad;
  const sx = (x) => m.l + (x / xMax) * (w - m.l - m.r);
  const sy = (y) => m.t + (1 - (y - yMin) / (yMax - yMin)) * (h - m.t - m.b);
  const digits = opts.digits === undefined ? 2 : opts.digits;
  for (let k = 0; k <= 4; k++) {
    const y = yMin + ((yMax - yMin) * k) / 4;
    svg("line", { x1: m.l, x2: w - m.r, y1: sy(y), y2: sy(y), class: "grid" }, el);
    const t = svg("text", { x: m.l - 6, y: sy(y) + 3, "text-anchor": "end" }, el);
    t.textContent = opts.percent ? `${Math.round(y * 100)}%` : fmt(y, digits);
  }
  svg("line", { x1: m.l, x2: w - m.r, y1: h - m.b, y2: h - m.b, class: "axis" }, el);
  for (let k = 0; k <= 4; k++) {
    const x = Math.round((xMax * k) / 4);
    const t = svg("text", { x: sx(x), y: h - 8, "text-anchor": "middle" }, el);
    t.textContent = x;
  }
  const xl = svg("text", { x: w - m.r + 6, y: h - 8 }, el);
  xl.textContent = opts.xLabel || "";
  const ends = [];
  for (const s of series) {
    if (!s.points.length) {
      continue;
    }
    const d = s.points.map((p, i) => `${i ? "L" : "M"}${sx(p[0]).toFixed(1)} ${sy(p[1]).toFixed(1)}`).join("");
    svg("path", { d, class: `line ${s.cls}` }, el);
    const last = s.points[s.points.length - 1];
    ends.push({ y: sy(last[1]), x: sx(last[0]), text: `${s.label} ${opts.percent ? pct(last[1]) : fmt(last[1], digits)}`, cls: s.cls });
  }
  ends.sort((p, q) => p.y - q.y);
  for (let k = 1; k < ends.length; k++) {
    ends[k].y = Math.max(ends[k].y, ends[k - 1].y + 13);
  }
  for (const end of ends) {
    const cls = end.cls === "best" ? "tbest" : end.cls.replace("s", "t");
    const t = svg("text", { x: end.x + 6, y: end.y + 4, class: `end ${cls}` }, el);
    t.textContent = end.text;
  }
  for (const p of opts.hollow || []) {
    svg("circle", { cx: sx(p[0]), cy: sy(p[1]), r: 3.5, class: "asp" }, el);
  }
  if (opts.marker) {
    svg("line", { x1: sx(opts.marker[0]), x2: sx(opts.marker[0]), y1: m.t, y2: h - m.b, class: "now" }, el);
    svg("circle", { cx: sx(opts.marker[0]), cy: sy(opts.marker[1]), r: 4, class: "dot" }, el);
  }
}

// Simulation view

// Start a simulation with the chosen solvers
async function startSimulation() {
  const solvers = [$("sim-a").value, $("sim-b").value].filter(Boolean).join(",");
  const n = $("sim-n").value;
  const seed = Number($("sim-seed").value) || 0;
  const topology = state.network ? state.network.topology : "waxman100";
  try {
    const progress = await api("POST", `/api/simulate?solvers=${solvers}&requests=${n}&seed=${seed}&topology=${topology}`);
    renderSimulation(progress);
    pollSimulation();
  } catch (error) {
    toast(error.message, "err");
  }
}

// Ask for progress until the simulation ends
function pollSimulation() {
  clearTimeout(state.simTimer);
  state.simTimer = setTimeout(async () => {
    try {
      const progress = await api("GET", "/api/simulate");
      renderSimulation(progress);
      if (progress.running) {
        pollSimulation();
      }
    } catch (error) {
      status(error.message);
    }
  }, 600);
}

// Draw the charts and the numbers of a simulation
function renderSimulation(progress) {
  const running = progress.running;
  $("sim-start").disabled = running;
  $("sim-stop").disabled = !running;
  const names = progress.solvers || [];
  const done = names.map((name) => `${solverLabel(name)} ${(progress.series[name] || []).length} of ${progress.requests}`);
  let words = "";
  if (running) {
    words = `Running, ${done.join(", ")}, ${fmt(progress.seconds, 0)} s`;
  } else if (progress.error) {
    words = `Stopped with an error, ${progress.error}`;
  } else if (names.length) {
    words = `${progress.stopped ? "Stopped" : "Finished"}, ${done.join(", ")}, ${fmt(progress.seconds, 0)} s on ${progress.topology}`;
  }
  $("sim-status").textContent = words;
  const classes = ["s1", "s2"];
  const acc = names.map((name, k) => ({ points: (progress.series[name] || []).map((p) => [p.n, p.acceptance]), cls: classes[k], label: solverLabel(name) }));
  const r2c = names.map((name, k) => ({ points: (progress.series[name] || []).map((p) => [p.n, p.r2c]), cls: classes[k], label: solverLabel(name) }));
  lineChart($("chart-acc"), acc, { yMin: 0, yMax: 1, percent: true, xMax: progress.requests, xLabel: "Requests" });
  lineChart($("chart-r2c"), r2c, { xMax: progress.requests, xLabel: "Requests", digits: 2 });
  if (!names.length) {
    $("sim-table").innerHTML = "";
    return;
  }
  let html = `<table class="data"><thead><tr><th>Solver</th><th class="num">Requests</th><th class="num">Accepted</th><th class="num">Revenue to cost</th><th class="num">Mean ms per request</th></tr></thead><tbody>`;
  names.forEach((name, k) => {
    const points = progress.series[name] || [];
    const last = points[points.length - 1];
    const mean = points.length ? points.reduce((sum, p) => sum + p.seconds, 0) / points.length : null;
    html += `<tr><td><i class="key-${k ? "b" : "a"}"></i> ${esc(solverLabel(name))}</td><td class="num">${points.length}</td><td class="num">${last ? pct(last.acceptance) : "-"}</td><td class="num">${last ? fmt(last.r2c, 3) : "-"}</td><td class="num">${mean === null ? "-" : fmt(mean * 1000, 1)}</td></tr>`;
  });
  $("sim-table").innerHTML = `${html}</tbody></table>`;
}

// Results view

// Turn a Markdown table into an HTML table, any other text is shown as it is
function markdownTable(text) {
  const rows = text.split("\n").filter((line) => line.trim().startsWith("|"));
  const body = rows.filter((line) => !/^\|[\s:|-]+\|$/.test(line.trim()));
  if (!body.length) {
    return `<pre>${esc(text)}</pre>`;
  }
  const cells = (line) => line.trim().replace(/^\||\|$/g, "").split("|").map((c) => c.trim().replace(/\*\*/g, ""));
  let html = `<table class="data"><thead><tr>${cells(body[0]).map((c) => `<th>${esc(c)}</th>`).join("")}</tr></thead><tbody>`;
  for (const line of body.slice(1)) {
    html += `<tr>${cells(line).map((c, i) => `<td class="${i ? "num" : ""}">${esc(c)}</td>`).join("")}</tr>`;
  }
  return `${html}</tbody></table>`;
}

// Load and show the saved charts and table
async function loadResults() {
  const box = $("results");
  try {
    const data = await api("GET", "/api/results");
    if (!data.available) {
      box.innerHTML = `<div class="results-empty"><b>No saved results yet</b><p>The charts and the table appear here once the full experiment has finished and its files are in <code>${esc(data.dir)}</code>.</p><p>From the cn folder run <code>python experiments/run.py</code>, then <code>python experiments/plots.py</code>. You can also start the studio with <code>--results</code> and another folder.</p></div>`;
      return;
    }
    let html = `<div class="results-grid">`;
    for (const chart of data.charts) {
      html += `<figure><figcaption>${esc(chart.title)}</figcaption><img src="${esc(chart.url)}" alt="${esc(chart.title)}" loading="lazy"></figure>`;
    }
    html += `</div>`;
    if (data.table) {
      html += `<h2>Means and spread over the seeds</h2><div class="table-wrap">${markdownTable(data.table)}</div>`;
    }
    html += `<p class="hint">Read from ${esc(data.dir)}</p>`;
    box.innerHTML = html;
  } catch (error) {
    box.innerHTML = `<div class="results-empty"><b>Could not read the results</b><p>${esc(error.message)}</p></div>`;
  }
}

// Actions

// Keep the network and index its nodes by id
function setNetwork(network) {
  network.byId = {};
  for (const n of network.nodes) {
    network.byId[n.id] = n;
  }
  const geo = window.GEANT_MAP && network.topology === "geant" ? window.GEANT_MAP.coords : null;
  network.geo = Boolean(geo) && network.nodes.every((n) => geo[n.label]);
  network.layout = network.geo ? Object.fromEntries(network.nodes.map((n) => [n.id, geo[n.label]])) : Object.fromEntries(network.nodes.map((n) => [n.id, [n.x * 1000, n.y * 1000]]));
  state.network = network;
}

// Forget the answers, for example after the network changed
function clearResults() {
  state.results = { a: null, b: null };
  state.pick = "a";
  state.trace.events = [];
  loadTrace();
}

// What the seed does for each network, shown beside the seed field
const SEED_HELP = {
  waxman100: "Waxman is a random network. The seed drives the generator, so it decides where the nodes sit, which links join them and the CPU and bandwidth of each. Every seed gives a different network, and the same seed always gives the same one.",
  geant: "GEANT is a real network, so its map is fixed. The 40 nodes sit at their real cities and the links are the real ones. The seed does not change the map, it only randomizes the CPU of each node and the bandwidth of each link. The same seed always gives the same values.",
};

// Show the seed explanation for the network chosen in the top bar
function renderSeedHelp() {
  const name = $("topology").value;
  const text = SEED_HELP[name] || "The seed makes the network repeatable.";
  $("seed-info").textContent = text;
  $("net-seed").title = text;
}

// Open or close the seed explanation
function toggleSeedHelp(open) {
  const show = open === undefined ? $("seed-info").classList.contains("hidden") : open;
  $("seed-info").classList.toggle("hidden", !show);
  $("seed-help").setAttribute("aria-expanded", String(show));
}

// Request by hand
const MANUAL_MAX_NODES = 20;
const MANUAL_MAX_VALUE = 100;

// The first request on offer in the manual form, a path of three nodes
function manualDefaults() {
  return { cpus: [10, 10, 10], links: [[0, 1, 10], [1, 2, 10]] };
}

// The first problem with the hand made request, an empty text when it is fine
function manualProblem(m) {
  const count = m.cpus.length;
  const bad = (v) => !(Number.isFinite(v) && v > 0 && v <= MANUAL_MAX_VALUE);
  const limit = `above 0 and at most ${MANUAL_MAX_VALUE}`;
  const badCpu = m.cpus.findIndex(bad);
  if (badCpu >= 0) {
    return `CPU of v${badCpu} must be ${limit}`;
  }
  const seen = new Set();
  for (const [a, b, bw] of m.links) {
    if (a === b) {
      return `Link v${a} to v${a} joins a node to itself`;
    }
    const key = `${Math.min(a, b)}-${Math.max(a, b)}`;
    if (seen.has(key)) {
      return `Link v${Math.min(a, b)} to v${Math.max(a, b)} is listed twice`;
    }
    seen.add(key);
    if (bad(bw)) {
      return `Bandwidth of v${Math.min(a, b)} to v${Math.max(a, b)} must be ${limit}`;
    }
  }
  const reach = new Set([0]);
  let grew = true;
  while (grew) {
    grew = false;
    for (const [a, b] of m.links) {
      if (reach.has(a) !== reach.has(b)) {
        reach.add(a);
        reach.add(b);
        grew = true;
      }
    }
  }
  return reach.size === count ? "" : "Every virtual node must be linked to the others, directly or through other nodes";
}

// The revenue of the hand made request, the CPU plus the bandwidth it asks for, as Virne counts it
function manualRevenue(m) {
  const sum = (list) => list.reduce((total, v) => total + (Number.isFinite(v) ? v : 0), 0);
  return sum(m.cpus) + sum(m.links.map((l) => l[2]));
}

// Show the reason a request cannot be used in the right bar, an empty text hides it
function showProblem(text, title) {
  const box = $("req-problem");
  box.classList.toggle("hidden", !text);
  box.innerHTML = text ? `<b>${esc(title)}</b><span>${esc(text)}</span>` : "";
}

// Put a reason from the server in plain words
function serverProblem(message) {
  if (message.startsWith("No route")) {
    return "The studio server is older than this page and does not know manual requests, stop it with Ctrl and C and start it again";
  }
  return message;
}

// Draw the form for a request typed by hand
function renderManual() {
  const m = state.manual;
  const options = (selected) => m.cpus.map((_, i) => `<option value="${i}"${i === selected ? " selected" : ""}>v${i}</option>`).join("");
  const nodes = m.cpus.map((cpu, i) => `
    <div class="m-row">
      <span class="m-name">v${i}</span>
      <input type="number" min="1" max="${MANUAL_MAX_VALUE}" step="any" value="${cpu}" data-kind="cpu" data-i="${i}" aria-label="CPU of v${i}">
      <button class="icon-btn small" data-remove-node="${i}" title="Remove v${i}" aria-label="Remove v${i}"${m.cpus.length <= 2 ? " disabled" : ""}>&times;</button>
    </div>`).join("");
  const links = m.links.map(([a, b, bw], i) => `
    <div class="m-row">
      <select data-kind="la" data-i="${i}" aria-label="First end of link ${i + 1}">${options(a)}</select>
      <span class="m-dash">to</span>
      <select data-kind="lb" data-i="${i}" aria-label="Second end of link ${i + 1}">${options(b)}</select>
      <input type="number" min="1" max="${MANUAL_MAX_VALUE}" step="any" value="${bw}" data-kind="bw" data-i="${i}" aria-label="Bandwidth of link ${i + 1}">
      <button class="icon-btn small" data-remove-link="${i}" title="Remove this link" aria-label="Remove link ${i + 1}">&times;</button>
    </div>`).join("");
  $("req-manual").innerHTML = `
    <h3>Virtual nodes, CPU demand</h3>
    ${nodes}
    <button class="btn small ghost" id="m-add-node"${m.cpus.length >= MANUAL_MAX_NODES ? " disabled" : ""}>Add node</button>
    <h3>Virtual links, bandwidth demand</h3>
    ${links || '<p class="hint">No links yet.</p>'}
    <button class="btn small ghost" id="m-add-link"${m.cpus.length < 2 ? " disabled" : ""}>Add link</button>
    <div class="m-total">Revenue <b id="m-revenue"></b><span class="muted"> CPU plus bandwidth, as Virne counts it</span></div>
    <button class="btn primary wide" id="m-use">Use this request</button>`;
  refreshManual();
}

// Update the revenue, the message and the button while the numbers change
function refreshManual() {
  const m = state.manual;
  const problem = manualProblem(m);
  $("m-revenue").textContent = fmt(manualRevenue(m), 0);
  $("m-use").title = problem;
  showProblem(problem, "The request cannot be used yet");
  renderRequest();
  $("m-use").disabled = Boolean(problem) || state.busy;
}

// Read one edited field of the manual form back into the numbers
function onManualInput(ev) {
  const el = ev.target;
  const i = Number(el.dataset.i);
  const m = state.manual;
  if (el.dataset.kind === "cpu") {
    m.cpus[i] = el.valueAsNumber;
  } else if (el.dataset.kind === "bw") {
    m.links[i][2] = el.valueAsNumber;
  } else if (el.dataset.kind === "la") {
    m.links[i][0] = Number(el.value);
  } else if (el.dataset.kind === "lb") {
    m.links[i][1] = Number(el.value);
  } else {
    return;
  }
  refreshManual();
}

// Add or remove a node or a link, then draw the form again
function onManualClick(ev) {
  const m = state.manual;
  const button = ev.target.closest("button");
  if (!button) {
    return;
  }
  if (button.id === "m-add-node" && m.cpus.length < MANUAL_MAX_NODES) {
    m.cpus.push(10);
    m.links.push([m.cpus.length - 2, m.cpus.length - 1, 10]);
  } else if (button.id === "m-add-link") {
    const used = new Set(m.links.map(([a, b]) => `${Math.min(a, b)}-${Math.max(a, b)}`));
    for (let a = 0; a < m.cpus.length; a++) {
      const b = (a + 1) % m.cpus.length;
      if (a !== b && !used.has(`${Math.min(a, b)}-${Math.max(a, b)}`)) {
        m.links.push([a, b, 10]);
        break;
      }
    }
    if (m.links.length === used.size) {
      toast("Every pair of nodes is already linked", "err");
    }
  } else if (button.dataset.removeLink !== undefined) {
    m.links.splice(Number(button.dataset.removeLink), 1);
  } else if (button.dataset.removeNode !== undefined && m.cpus.length > 2) {
    const gone = Number(button.dataset.removeNode);
    m.cpus.splice(gone, 1);
    m.links = m.links.filter(([a, b]) => a !== gone && b !== gone).map(([a, b, bw]) => [a > gone ? a - 1 : a, b > gone ? b - 1 : b, bw]);
  } else if (button.id === "m-use") {
    useManual();
    return;
  } else {
    return;
  }
  renderManual();
}

// Switch between the random and the manual request form
function setRequestMode(mode) {
  state.reqMode = mode;
  for (const btn of document.querySelectorAll("#req-mode button")) {
    btn.setAttribute("aria-selected", String(btn.dataset.mode === mode));
  }
  $("req-random").classList.toggle("hidden", mode !== "random");
  $("req-manual").classList.toggle("hidden", mode !== "manual");
  if (mode === "manual") {
    renderManual();
  } else {
    showProblem("");
    renderRequest();
  }
}

// Send the hand made request to the server and show it
async function useManual() {
  const m = state.manual;
  await guarded(async () => {
    try {
      const data = await api("POST", "/api/request/manual", { nodes: m.cpus, links: m.links });
      state.request = data.request;
      clearResults();
      status(`Request ${state.request.id} entered by hand, ${state.request.nodes.length} virtual nodes`);
      renderAll();
    } catch (error) {
      showProblem(serverProblem(error.message), "The server refused this request");
      throw error;
    }
  });
  if (state.reqMode === "manual") {
    renderRequest();
  }
}

// Make a new request with the seed in the side panel
async function newRequest() {
  await guarded(async () => {
    const seed = Number($("req-seed").value) || 0;
    const data = await api("POST", `/api/request?seed=${seed}`);
    state.request = data.request;
    clearResults();
    status(`Request ${state.request.id} made with seed ${seed}, ${state.request.nodes.length} virtual nodes`);
    renderAll();
  });
}

// Solve the open request with both chosen solvers
async function solveBoth() {
  if (!state.request) {
    toast("Make a request first", "err");
    return;
  }
  await guarded(async () => {
    const a = $("solver-a").value;
    const b = $("solver-b").value;
    status(`Solving with ${solverLabel(a)}${b ? ` and ${solverLabel(b)}` : ""}`);
    const first = await api("POST", `/api/solve?solver=${a}`);
    const second = b ? await api("POST", `/api/solve?solver=${b}`) : null;
    for (const r of [first, second]) {
      if (r) {
        r.requestData = state.request;
      }
    }
    state.results = { a: first, b: second };
    state.pick = "a";
    chooseTrace();
    const parts = [first, second].filter(Boolean).map((r) => `${solverLabel(r.solver)} ${r.result ? `fits, revenue to cost ${fmt(r.r2c, 3)}` : "rejects it"}`);
    status(parts.join(", "));
    renderAll();
  });
}

// Deploy the answer shown on the map, or record the request as rejected
async function deploy() {
  const r = pickedResult();
  if (!r) {
    toast("Solve the request first", "err");
    return;
  }
  await guarded(async () => {
    const data = await api("POST", `/api/deploy?solver=${r.solver}`);
    setNetwork(data.network);
    const good = data.entry.status === "accepted";
    state.flash = { at: Date.now(), good, nodes: good ? r.slots.map((s) => s[1]) : [] };
    state.request = null;
    clearResults();
    $("req-seed").value = Number($("req-seed").value) + 1;
    const words = good ? `Request ${data.entry.id} deployed with ${solverLabel(r.solver)}` : `Request ${data.entry.id} recorded as rejected`;
    toast(words, good ? "good" : "err");
    status(`${words}, press N for the next request`);
    renderAll();
    setTimeout(renderMap, 1800);
  });
}

// Give back the resources of one deployed request
async function release(id) {
  await guarded(async () => {
    const data = await api("POST", `/api/release?id=${id}`);
    setNetwork(data.network);
    clearResults();
    status(`Request ${id} released, solve again to see answers on the new network`);
    renderAll();
  });
}

// Start again with a fresh network of the chosen type and seed
async function resetNetwork() {
  await guarded(async () => {
    const topology = $("topology").value;
    const seed = Number($("net-seed").value) || 0;
    setNetwork(await api("POST", `/api/network?topology=${topology}&seed=${seed}`));
    state.request = null;
    clearResults();
    status(`Fresh ${topology === "geant" ? "GEANT" : "Waxman"} network with seed ${seed}`);
    renderAll();
  });
}

// Show one of the four views
function showView(name) {
  state.view = name;
  for (const btn of document.querySelectorAll(".views > button")) {
    btn.setAttribute("aria-selected", String(btn.dataset.view === name));
  }
  for (const view of ["map", "trace", "sim", "results"]) {
    $(`view-${view}`).classList.toggle("hidden", view !== name);
  }
  $("map-tools").classList.toggle("hidden", name !== "map");
  hideTip();
  if (name === "trace") {
    renderTraceStep();
  } else {
    stopPlay();
  }
  if (name === "map") {
    renderMap();
  }
  if (name === "results") {
    loadResults();
  }
}

// Draw every part that depends on the network, the request or the answers
function renderAll() {
  if (!state.network) {
    return;
  }
  renderNetStats();
  renderHistory();
  renderRequest();
  renderSummary();
  renderCompare();
  renderMapping();
  renderMap();
  if (state.view === "trace") {
    renderTraceStep();
  }
  $("solve").disabled = state.busy || !state.request;
}

// Wire up buttons and keys
function bindEvents() {
  $("theme").addEventListener("click", () => setTheme(document.documentElement.dataset.theme === "dark" ? "light" : "dark"));
  $("new-request").addEventListener("click", newRequest);
  for (const btn of document.querySelectorAll("#req-mode button")) {
    btn.addEventListener("click", () => setRequestMode(btn.dataset.mode));
  }
  $("req-manual").addEventListener("input", onManualInput);
  $("req-manual").addEventListener("change", onManualInput);
  $("req-manual").addEventListener("click", onManualClick);
  $("topology").addEventListener("change", renderSeedHelp);
  $("seed-help").addEventListener("click", () => toggleSeedHelp());
  document.addEventListener("click", (ev) => {
    if (!ev.target.closest("#seed-info, #seed-help")) {
      toggleSeedHelp(false);
    }
  });
  $("solve").addEventListener("click", solveBoth);
  $("reset").addEventListener("click", resetNetwork);
  $("fit").addEventListener("click", () => fitMap(state.view === "trace" ? maps.trace : maps.main));
  for (const btn of document.querySelectorAll(".views > button")) {
    btn.addEventListener("click", () => showView(btn.dataset.view));
  }
  for (const btn of document.querySelectorAll("#show-pick button")) {
    btn.addEventListener("click", () => {
      state.pick = btn.dataset.pick;
      renderSummary();
      renderMapping();
      renderMap();
    });
  }
  for (const btn of document.querySelectorAll("#trace-pick button")) {
    btn.addEventListener("click", () => {
      state.tracePick = btn.dataset.pick;
      loadTrace();
      renderTraceStep();
    });
  }
  $("t-first").addEventListener("click", () => goTo(0));
  $("t-prev").addEventListener("click", () => goTo(state.trace.index - 1));
  $("t-next").addEventListener("click", () => goTo(state.trace.index + 1));
  $("t-last").addEventListener("click", () => goTo(state.trace.events.length - 1));
  $("t-play").addEventListener("click", togglePlay);
  $("t-speed").addEventListener("change", () => {
    if (state.trace.timer) {
      stopPlay();
      togglePlay();
    }
  });
  $("sim-start").addEventListener("click", startSimulation);
  $("sim-stop").addEventListener("click", async () => {
    try {
      renderSimulation(await api("POST", "/api/simulate/stop"));
    } catch (error) {
      toast(error.message, "err");
    }
  });
  $("node-search").addEventListener("input", () => applyFilter(false));
  $("node-search").addEventListener("keydown", (ev) => {
    if (ev.key === "Enter") {
      applyFilter(true);
    } else if (ev.key === "Escape") {
      ev.target.value = "";
      applyFilter(false);
    }
  });
  $("node-mode").addEventListener("change", () => applyFilter(false));
  document.addEventListener("keydown", onKey);
}

// Keyboard shortcuts, ignored while typing in a field
function onKey(ev) {
  if ((ev.ctrlKey || ev.metaKey) && ev.key === "Enter") {
    ev.preventDefault();
    solveBoth();
    return;
  }
  const typing = ["INPUT", "SELECT", "TEXTAREA"].includes(ev.target.tagName);
  if (typing || ev.ctrlKey || ev.metaKey || ev.altKey) {
    return;
  }
  if (state.view === "map" || state.view === "trace") {
    const map = state.view === "trace" ? maps.trace : maps.main;
    const keys = { "+": "in", "=": "in", "-": "out", "_": "out" };
    if (keys[ev.key]) {
      ev.preventDefault();
      zoomKey(map, keys[ev.key]);
      return;
    }
  }
  if (ev.key === "/" && state.view === "map") {
    ev.preventDefault();
    $("node-search").focus();
    return;
  }
  const views = { 1: "map", 2: "trace", 3: "sim", 4: "results" };
  if (views[ev.key]) {
    showView(views[ev.key]);
  } else if (ev.key === "n" || ev.key === "N") {
    newRequest();
  } else if (ev.key === "d" || ev.key === "D") {
    deploy();
  } else if (ev.key === "f" || ev.key === "F" || ev.key === "0") {
    fitMap(state.view === "trace" ? maps.trace : maps.main);
  } else if (state.view === "trace") {
    const keys = {
      ArrowRight: () => goTo(state.trace.index + 1),
      ArrowLeft: () => goTo(state.trace.index - 1),
      Home: () => goTo(0),
      End: () => goTo(state.trace.events.length - 1),
      " ": togglePlay,
    };
    // Space on a focused button already clicks it, so only arrows and the other keys are taken there
    const onButton = ev.target.tagName === "BUTTON" && ev.key === " ";
    if (keys[ev.key] && !onButton) {
      ev.preventDefault();
      keys[ev.key]();
    }
  }
}

// Load everything from the server and draw the page
async function init() {
  loadTheme();
  maps.main = createMap($("map-host"));
  maps.trace = createMap($("trace-host"));
  bindEvents();
  try {
    state.info = await api("GET", "/api/info");
    for (const s of state.info.solvers) {
      LABELS[s.name] = s.label;
    }
    const engine = $("engine");
    engine.classList.add("online");
    engine.title = `Virne from ${state.info.virne}`;
    for (const t of state.info.topologies) {
      $("topology").add(new Option(t.label, t.name));
    }
    fillSolvers($("solver-a"), "csp_tabu", false);
    fillSolvers($("solver-b"), "nrm_rank", true);
    fillSolvers($("sim-a"), "csp_tabu", false);
    fillSolvers($("sim-b"), "nrm_rank", true);
    setNetwork(await api("GET", "/api/network"));
    $("topology").value = state.network.topology;
    renderSeedHelp();
    $("net-seed").value = state.network.seed;
    state.request = (await api("GET", "/api/request")).request;
    renderAll();
    loadTrace();
    const progress = await api("GET", "/api/simulate");
    renderSimulation(progress);
    if (progress.running) {
      pollSimulation();
    }
    loadResults();
    status(state.request ? "Ready, solve the open request" : "Ready, press N to make a request");
  } catch (error) {
    $("engine").classList.add("offline");
    status(`Cannot reach the studio server, ${error.message}`);
  }
}

window.addEventListener("resize", hideTip);
init();
