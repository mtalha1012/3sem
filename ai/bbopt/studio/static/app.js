// Breadboard Studio page, talks to the engine over the JSON API
(function () {
  "use strict";

  const L = window.Logic;
  const $ = (id) => document.getElementById(id);
  const PALETTE = ["#2f6fdb", "#8e44ad", "#00897b", "#c2185b", "#6d4c41", "#3949ab", "#ef6c00", "#0097a7", "#7cb342", "#5e35b1"];
  const LOOP_COLOURS = ["#2f6fdb", "#e0457b", "#00a37a", "#ef8a00", "#8e44ad", "#0097a7", "#c0392b", "#6d8a00"];
  const VIEWS = ["board", "schematic", "kmap", "search", "guide", "compare"];
  const METHOD_NAMES = { best: "Best", sop: "Minimised SOP", canonical: "Canonical", formula: "Formula as written", astar: "A* search", ucs: "Uniform cost", greedy: "Greedy", cgp: "Genetic programming" };

  // Everything the page knows, changed only through the functions below
  const S = {
    info: null,
    library: [],
    cache: {},
    spec: { name: "my_circuit", inputs: ["A", "B", "C"], outputs: ["F"], on: { F: [] }, dc: { F: [] }, exprs: {} },
    minimize: null,
    result: null,
    fromCache: false,
    libraryId: null,
    row: 0,
    view: "board",
    pane: "table",
    cursor: { row: 0, col: 0 },
    pinned: null,
    guideStep: 0,
    guideDone: new Set(),
    combine: [],
    compare: [],
    prices: null,
    wire: null,
    opts: { improve: "", mode: "price", seed: 0, morph: true, strip: true },
    solving: null,
    playing: null,
    wireColour: "net",
    boxes: {},
  };

  // Escape text for HTML
  function esc(text) {
    return String(text).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
  }

  // Move colour and font attributes that use theme variables into a style attribute, where every browser reads them
  function fixVars(html) {
    return html.replace(/<(\w+)([^>]*?)(\/?)>/g, (tag, name, attrs, close) => {
      if (!attrs.includes("var(")) {
        return tag;
      }
      const styles = [];
      let rest = attrs.replace(/\s(fill|stroke|font-family)="(var\([^"]*\))"/g, (m, prop, val) => {
        styles.push(`${prop}:${val}`);
        return "";
      });
      rest = rest.replace(/\sstyle="([^"]*)"/, (m, s) => {
        styles.unshift(s.replace(/;\s*$/, ""));
        return "";
      });
      return styles.length ? `<${name}${rest} style="${styles.join(";")}"${close}>` : tag;
    });
  }

  // A number with the right word after it, like 1 LED or 3 LEDs
  function count(n, one, many) {
    return `${n} ${n === 1 ? one : many}`;
  }

  // Money with two decimals
  function pkr(x) {
    return `${x.toFixed(2)}`;
  }

  // Seconds in a short readable form
  function secs(x) {
    return x < 1 ? `${Math.round(x * 1000)} ms` : `${x.toFixed(1)} s`;
  }

  // Show a short message at the bottom of the page
  function toast(text, isError) {
    const t = $("toast");
    t.textContent = text;
    t.className = "toast show" + (isError ? " err" : "");
    clearTimeout(toast.timer);
    toast.timer = setTimeout(() => { t.className = "toast"; }, isError ? 5200 : 2600);
  }

  // Set the status bar text
  function status(text) {
    $("statusText").textContent = text;
  }

  // Read from local storage without failing in private windows
  function load(key, fallback) {
    try {
      const v = localStorage.getItem(key);
      return v ? JSON.parse(v) : fallback;
    } catch (e) {
      return fallback;
    }
  }

  // Write to local storage, ignoring failures
  function save(key, value) {
    try {
      localStorage.setItem(key, JSON.stringify(value));
    } catch (e) {
      return;
    }
  }

  // Call the engine and return the status and JSON body
  async function call(method, path, body, signal) {
    const res = await fetch(path, { method, body, signal, headers: body ? { "Content-Type": "text/plain; charset=utf-8" } : {} });
    let data = null;
    try {
      data = await res.json();
    } catch (e) {
      data = { error: `the engine answered ${res.status} without JSON` };
    }
    return { status: res.status, data };
  }

  // Offer a text file to the browser as a download
  function download(name, text, type) {
    const blob = new Blob([text], { type: type || "text/plain" });
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = name;
    document.body.appendChild(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 500);
  }

  // A key that is equal for two specs with the same function
  function specKey(spec) {
    return JSON.stringify([spec.inputs, spec.outputs, spec.outputs.map((o) => [spec.on[o] || [], spec.dc[o] || []])]);
  }

  // True when the shown result was made for a different function
  function isStale() {
    return Boolean(S.result) && specKey(S.result.spec) !== specKey(S.spec);
  }

  // Number of rows of the current spec
  function rowCount() {
    return 1 << S.spec.inputs.length;
  }

  // Replace the spec and refresh everything that shows it
  function setSpec(spec, source) {
    S.spec = spec;
    if (S.row >= rowCount()) {
      S.row = 0;
    }
    $("circuitName").value = spec.name;
    if (source !== "table") {
      $("ttInputs").value = spec.inputs.join(" ");
      $("ttOutputs").value = spec.outputs.join(" ");
      renderTable();
    } else {
      renderNotation();
    }
    if (source !== "expr") {
      $("exprEditor").value = L.definitionsText(spec);
      $("exprMsgs").innerHTML = "";
    }
    renderMeters();
    scheduleParse();
    renderInspector();
    renderProbe();
    if (S.view === "kmap") {
      renderView();
    }
  }

  // Ask the engine for prime implicants of the current spec, a moment after the last edit
  function scheduleParse() {
    clearTimeout(scheduleParse.timer);
    scheduleParse.timer = setTimeout(async () => {
      if (L.specProblems(S.spec).length) {
        S.minimize = null;
        return;
      }
      const key = specKey(S.spec);
      try {
        const { status: code, data } = await call("POST", "/api/parse", L.circuitText(S.spec));
        if (code === 200 && key === specKey(S.spec)) {
          S.minimize = data.minimize;
          if (S.view === "kmap") {
            renderView();
          }
        }
      } catch (e) {
        S.minimize = null;
      }
    }, 250);
  }

  // Counts of inputs and outputs against what one board holds
  function renderMeters() {
    const n = S.spec.inputs.length;
    const m = S.spec.outputs.length;
    $("meterIn").className = "meter" + (n > L.MAX_INPUTS ? " over" : "");
    $("meterIn").innerHTML = `<b>${n}</b>/${L.MAX_INPUTS} inputs`;
    $("meterOut").className = "meter" + (m > L.MAX_OUTPUTS ? " over" : "");
    $("meterOut").innerHTML = `<b>${m}</b>/${L.MAX_OUTPUTS} outputs`;
    const problems = L.specProblems(S.spec);
    const st = $("specState");
    if (problems.length) {
      st.innerHTML = `<span class="dot err"></span><span>${esc(problems[0])}</span>`;
    } else {
      const ones = S.spec.outputs.reduce((s, o) => s + (S.spec.on[o] || []).length, 0);
      st.innerHTML = `<span class="dot ok"></span><span>Ready, ${ones} ones</span>`;
    }
  }

  // Draw the truth table editor
  function renderTable() {
    const spec = S.spec;
    const n = spec.inputs.length;
    const t = $("truthTable");
    if (n < 1 || n > L.MAX_INPUTS) {
      t.innerHTML = `<tbody><tr><td class="muted" style="padding:12px">Use 1 to ${L.MAX_INPUTS} inputs</td></tr></tbody>`;
      renderNotation();
      return;
    }
    let html = "<thead><tr><th class=\"rowno\">#</th>";
    spec.inputs.forEach((x) => { html += `<th class="in">${esc(x)}</th>`; });
    spec.outputs.forEach((o, k) => { html += `<th class="${k === 0 ? "sep" : ""}"><span class="out-name" title="Click to cycle the whole column">${esc(o)}</span></th>`; });
    html += "</tr></thead><tbody>";
    for (let r = 0; r < 1 << n; r++) {
      html += `<tr data-row="${r}"${r === S.row ? " class=\"probe-row\"" : ""}><td class="rowno">${r}</td>`;
      for (let i = 0; i < n; i++) {
        html += `<td class="in">${L.bit(r, i, n)}</td>`;
      }
      spec.outputs.forEach((o, k) => {
        const v = L.cellValue(spec, o, r);
        const cur = S.cursor.row === r && S.cursor.col === k ? " cursor" : "";
        html += `<td class="cell v${v}${k === 0 ? " sep" : ""}${cur}" data-r="${r}" data-k="${k}">${v}</td>`;
      });
      html += "</tr>";
    }
    t.innerHTML = html + "</tbody>";
    t.tabIndex = 0;
    renderNotation();
  }

  // Minterm notation under the table
  function renderNotation() {
    const spec = S.spec;
    $("ttNotation").innerHTML = spec.outputs.map((o) => `<div><b>${esc(o)}</b> = ${esc(L.termNotation(spec, o))}${spec.exprs[o] ? `<br><span class="muted">${esc(o)} = ${esc(spec.exprs[o])}</span>` : ""}</div>`).join("");
  }

  // Set one cell and drop the formula of that output, since the table now defines it
  function setCell(r, k, v) {
    const spec = S.spec;
    const o = spec.outputs[k];
    const on = (spec.on[o] || []).filter((x) => x !== r);
    const dc = (spec.dc[o] || []).filter((x) => x !== r);
    if (v === 1) {
      on.push(r);
    } else if (v === "x") {
      dc.push(r);
    }
    const exprs = Object.assign({}, spec.exprs);
    delete exprs[o];
    setSpec(Object.assign({}, spec, { on: Object.assign({}, spec.on, { [o]: on.sort((a, b) => a - b) }), dc: Object.assign({}, spec.dc, { [o]: dc.sort((a, b) => a - b) }), exprs }), "table");
    paintCells();
  }

  // Repaint only the cells, keeping focus in the table
  function paintCells() {
    const spec = S.spec;
    document.querySelectorAll("#truthTable td.cell").forEach((td) => {
      const r = Number(td.dataset.r);
      const k = Number(td.dataset.k);
      const v = L.cellValue(spec, spec.outputs[k], r);
      td.textContent = v;
      td.className = `cell v${v}${k === 0 ? " sep" : ""}${S.cursor.row === r && S.cursor.col === k ? " cursor" : ""}`;
    });
    document.querySelectorAll("#truthTable tr[data-row]").forEach((tr) => {
      tr.className = Number(tr.dataset.row) === S.row ? "probe-row" : "";
    });
  }

  // Next value when a cell is clicked
  function cycle(v) {
    return v === 0 ? 1 : v === 1 ? "x" : 0;
  }

  // Apply the input and output name fields to the spec
  function applySignalFields() {
    const inputs = $("ttInputs").value.split(/[\s,]+/).filter(Boolean);
    const outputs = $("ttOutputs").value.split(/[\s,]+/).filter(Boolean);
    const old = S.spec;
    const sameSize = inputs.length === old.inputs.length;
    const spec = { name: old.name, inputs, outputs, on: {}, dc: {}, exprs: {} };
    outputs.forEach((o, k) => {
      const prev = old.outputs[k];
      spec.on[o] = sameSize && prev ? (old.on[prev] || []).slice() : [];
      spec.dc[o] = sameSize && prev ? (old.dc[prev] || []).slice() : [];
      if (sameSize && prev && old.exprs[prev] && inputs.join() === old.inputs.join()) {
        spec.exprs[o] = old.exprs[prev];
      }
    });
    S.cursor = { row: 0, col: 0 };
    setSpec(spec, "fields");
  }

  // Put pasted rows of 0, 1 and x into the table from the selected cell down
  function pasteCells(text) {
    const lines = text.trim().split(/\r?\n/);
    const spec = S.spec;
    let count = 0;
    let next = spec;
    lines.forEach((line, dr) => {
      const vals = line.trim().split(/[\s,;]+/).filter(Boolean);
      const outs = vals.slice(Math.max(0, vals.length - (spec.outputs.length - S.cursor.col)));
      outs.forEach((v, dk) => {
        const r = S.cursor.row + dr;
        const k = S.cursor.col + dk;
        if (r >= rowCount() || k >= spec.outputs.length) {
          return;
        }
        const val = /^[1hHtT]/.test(v) ? 1 : /^[xX\-*dD]/.test(v) ? "x" : 0;
        const o = spec.outputs[k];
        const on = (next.on[o] || []).filter((x) => x !== r);
        const dc = (next.dc[o] || []).filter((x) => x !== r);
        if (val === 1) {
          on.push(r);
        } else if (val === "x") {
          dc.push(r);
        }
        const exprs = Object.assign({}, next.exprs);
        delete exprs[o];
        next = Object.assign({}, next, { on: Object.assign({}, next.on, { [o]: on.sort((a, b) => a - b) }), dc: Object.assign({}, next.dc, { [o]: dc.sort((a, b) => a - b) }), exprs });
        count++;
      });
    });
    setSpec(next, "table");
    paintCells();
    toast(`Pasted ${count} cells`);
  }

  // Wire up the truth table editor
  function bindTable() {
    const t = $("truthTable");
    t.addEventListener("click", (e) => {
      const td = e.target.closest("td.cell");
      if (td) {
        S.cursor = { row: Number(td.dataset.r), col: Number(td.dataset.k) };
        setCell(S.cursor.row, S.cursor.col, cycle(L.cellValue(S.spec, S.spec.outputs[S.cursor.col], S.cursor.row)));
        t.focus();
        return;
      }
      const head = e.target.closest(".out-name");
      if (head) {
        const k = [...t.querySelectorAll(".out-name")].indexOf(head);
        const o = S.spec.outputs[k];
        const all = [];
        for (let r = 0; r < rowCount(); r++) {
          all.push(r);
        }
        const allOnes = (S.spec.on[o] || []).length === all.length;
        const exprs = Object.assign({}, S.spec.exprs);
        delete exprs[o];
        setSpec(Object.assign({}, S.spec, { on: Object.assign({}, S.spec.on, { [o]: allOnes ? [] : all }), dc: Object.assign({}, S.spec.dc, { [o]: [] }), exprs }), "table");
        paintCells();
        return;
      }
      const tr = e.target.closest("tr[data-row]");
      if (tr) {
        setRow(Number(tr.dataset.row));
      }
    });
    t.addEventListener("keydown", (e) => {
      const c = S.cursor;
      const rows = rowCount();
      const cols = S.spec.outputs.length;
      const moves = { ArrowUp: [-1, 0], ArrowDown: [1, 0], ArrowLeft: [0, -1], ArrowRight: [0, 1] };
      if (moves[e.key]) {
        c.row = Math.max(0, Math.min(rows - 1, c.row + moves[e.key][0]));
        c.col = Math.max(0, Math.min(cols - 1, c.col + moves[e.key][1]));
        paintCells();
        const td = t.querySelector(`td[data-r="${c.row}"][data-k="${c.col}"]`);
        if (td) {
          td.scrollIntoView({ block: "nearest" });
        }
        e.preventDefault();
        return;
      }
      const set = { 0: 0, 1: 1, x: "x", X: "x", "-": "x" }[e.key];
      if (set !== undefined) {
        setCell(c.row, c.col, set);
        c.row = Math.min(rows - 1, c.row + 1);
        paintCells();
        e.preventDefault();
      } else if (e.key === " ") {
        setCell(c.row, c.col, cycle(L.cellValue(S.spec, S.spec.outputs[c.col], c.row)));
        e.preventDefault();
      }
    });
    t.addEventListener("paste", (e) => {
      pasteCells(e.clipboardData.getData("text"));
      e.preventDefault();
    });
    for (const id of ["ttInputs", "ttOutputs"]) {
      $(id).addEventListener("change", applySignalFields);
      $(id).addEventListener("keydown", (e) => {
        if (e.key === "Enter") {
          applySignalFields();
        }
      });
    }
  }

  // Read the expression editor and show what it found
  function onExprInput() {
    const { spec, errors } = L.parseDefinitions($("exprEditor").value);
    spec.name = S.spec.name;
    const box = $("exprMsgs");
    if (errors.length) {
      box.innerHTML = errors.map((e) => `<div class="msg err"><span>${e.line ? `Line ${e.line}` : "Check"}</span><span>${esc(e.message)}</span></div>`).join("");
      return;
    }
    box.innerHTML = `<div class="msg ok"><span class="dot ok"></span><span>${spec.inputs.length} inputs <code>${esc(spec.inputs.join(" "))}</code>, ${spec.outputs.length} outputs, the table is up to date</span></div>`;
    setSpec(spec, "expr");
  }

  // The list of test circuits with their saved best builds
  function renderLibrary() {
    $("libList").innerHTML = S.library.map((x) => {
      const c = S.cache[x.id];
      const best = c ? `<b>${pkr(c.cost.total)}</b>${count(c.chips.length, "chip", "chips")}` : `<span class="muted">${x.cached ? "loading" : "not saved"}</span>`;
      return `<button class="lib-item${S.libraryId === x.id ? " active" : ""}" data-id="${esc(x.id)}">
        <span class="t">${esc(x.id)}</span><span class="best">${best}</span>
        <span class="d">${esc(x.title)}</span>
        <span class="io">${esc(x.spec.inputs.join(" "))} to ${esc(x.spec.outputs.join(" "))}</span></button>`;
    }).join("");
  }

  // Open one library circuit and its saved build
  function openLibrary(id) {
    const item = S.library.find((x) => x.id === id);
    S.libraryId = id;
    const spec = Object.assign({}, item.spec, { name: item.id });
    setSpec(spec, "library");
    const cached = S.cache[id];
    if (cached) {
      showResult(cached, true);
      status(`Opened ${id} with its saved build, solved by the ${cached.engine === "cpp" ? "C++" : "Python"} engine in ${secs(cached.seconds)}`);
    } else {
      S.result = null;
      renderAll();
      status(`Opened ${id}, press Solve to build it`);
    }
    renderLibrary();
  }

  // The block editor for combining test circuits
  function renderCombine() {
    $("combineAdd").innerHTML = S.library.map((x) => `<option value="${esc(x.id)}">${esc(x.id)}, ${esc(x.title)}</option>`).join("");
    $("combineBlocks").innerHTML = S.combine.map((b, bi) => {
      const item = S.library.find((x) => x.id === b.id);
      const ins = item.spec.inputs.map((i) => `<span class="from">${esc(i)}</span><input data-b="${bi}" data-in="${esc(i)}" value="${esc(b.inputs[i] || i)}" spellcheck="false" aria-label="Shared name for ${esc(i)}">`).join("");
      const outs = item.spec.outputs.map((o) => `<label class="from check"><input type="checkbox" data-b="${bi}" data-keep="${esc(o)}" ${b.skip[o] ? "" : "checked"}> ${esc(o)}</label><input data-b="${bi}" data-out="${esc(o)}" value="${esc(b.outputs[o] || o)}" spellcheck="false" aria-label="New name for ${esc(o)}">`).join("");
      return `<div class="block"><div class="block-head"><b>${esc(item.id)}</b><button class="btn ghost small" data-remove="${bi}">Remove</button></div>
        <div class="map-grid"><span class="k">Inputs, same name means the same switch</span>${ins}<span class="k">Outputs</span>${outs}</div></div>`;
    }).join("");
    renderCombineMsgs();
  }

  // Check the combination and say what it would give
  function renderCombineMsgs() {
    const { spec, errors } = L.compose(S.combine, S.library);
    $("combineMsgs").innerHTML = errors.length
      ? errors.map((e) => `<div class="msg err"><span>${esc(e)}</span></div>`).join("")
      : `<div class="msg ok"><span class="dot ok"></span><span>${spec.inputs.length} inputs <code>${esc(spec.inputs.join(" "))}</code>, ${spec.outputs.length} outputs <code>${esc(spec.outputs.join(" "))}</code></span></div>`;
    $("combineUse").disabled = errors.length > 0;
  }

  // Wire up the combine pane
  function bindCombine() {
    $("combineAddBtn").addEventListener("click", () => {
      const id = $("combineAdd").value;
      const used = new Set(S.combine.flatMap((b) => {
        const item = S.library.find((x) => x.id === b.id);
        return item.spec.outputs.map((o) => b.outputs[o] || o);
      }));
      const item = S.library.find((x) => x.id === id);
      const outputs = {};
      for (const o of item.spec.outputs) {
        let name = o;
        let k = 2;
        while (used.has(name)) {
          name = `${o}${k++}`;
        }
        outputs[o] = name;
      }
      S.combine.push({ id, inputs: {}, outputs, skip: {} });
      renderCombine();
    });
    $("combineBlocks").addEventListener("input", (e) => {
      const el = e.target;
      const b = S.combine[Number(el.dataset.b)];
      if (!b) {
        return;
      }
      if (el.dataset.in) {
        b.inputs[el.dataset.in] = el.value;
      } else if (el.dataset.out) {
        b.outputs[el.dataset.out] = el.value;
      } else if (el.dataset.keep) {
        b.skip[el.dataset.keep] = !el.checked;
      }
      renderCombineMsgs();
    });
    $("combineBlocks").addEventListener("click", (e) => {
      const rm = e.target.closest("[data-remove]");
      if (rm) {
        S.combine.splice(Number(rm.dataset.remove), 1);
        renderCombine();
      }
    });
    $("combineUse").addEventListener("click", () => {
      const { spec, errors } = L.compose(S.combine, S.library);
      if (errors.length) {
        return;
      }
      spec.name = S.combine.map((b) => b.id.split("_")[0]).join("_").slice(0, 40) || "combined";
      S.libraryId = null;
      setSpec(spec, "combine");
      S.result = null;
      renderAll();
      setView("kmap");
      toast(`Combination ready, ${spec.inputs.length} inputs and ${spec.outputs.length} outputs. Press Solve to build it`);
    });
  }

  // Pick a different editor in the left panel
  function setPane(pane) {
    S.pane = pane;
    document.querySelectorAll("#specTabs button").forEach((b) => b.setAttribute("aria-selected", String(b.dataset.pane === pane)));
    for (const p of ["table", "expr", "library", "combine"]) {
      $(`pane-${p}`).classList.toggle("hidden", p !== pane);
    }
    if (pane === "expr") {
      $("exprEditor").value = L.definitionsText(S.spec);
      $("exprMsgs").innerHTML = "";
    }
    if (pane === "combine") {
      renderCombine();
    }
  }

  // Pick a different view in the centre
  function setView(view) {
    S.view = view;
    document.querySelectorAll("#viewTabs button").forEach((b) => b.setAttribute("aria-selected", String(b.dataset.view === view)));
    for (const v of VIEWS) {
      $(`view-${v}`).classList.toggle("hidden", v !== view);
    }
    $("zoomTools").classList.toggle("hidden", !["board", "schematic"].includes(view));
    renderView();
  }

  // Draw the view that is showing
  function renderView() {
    const draw = { board: renderBoardView, schematic: renderSchematic, kmap: renderKmaps, search: renderSearch, guide: renderGuide, compare: renderCompare };
    draw[S.view]();
  }

  // Redraw everything that depends on the result
  function renderAll() {
    renderView();
    renderInspector();
    renderProbe();
  }

  // An empty state with a short direction
  function emptyState(title, text) {
    return `<div class="empty"><b>${esc(title)}</b><span>${esc(text)}</span></div>`;
  }

  // Board geometry, close to the engine SVG so hole positions read the same
  const P = 16;
  const MX = 46;
  const MY = 40;
  const ROW_Y = { "T+": 0, "T-": 1, a: 2, b: 3, c: 4, d: 5, e: 6, f: 8, g: 9, h: 10, i: 11, j: 12, "B-": 13, "B+": 14 };
  const ROWS = ["T+", "T-", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "B-", "B+"];

  // Pixel position of a hole
  function hx(col) {
    return MX + (col - 1) * P;
  }

  // Pixel height of a row, the rails sit a little away from the strips
  function hy(row) {
    if (row.endsWith(".5")) {
      const base = row.slice(0, -2);
      return (hy(base) + hy(ROWS[ROWS.indexOf(base) + 1])) / 2;
    }
    const shift = row[0] === "T" ? -0.7 : row[0] === "B" ? 0.7 : 0;
    return MY + (ROW_Y[row] + shift) * P;
  }

  // Colour of each net, by net or by the logic level on this row
  function netColours(r) {
    const colours = { VCC: "var(--vcc)", GND: "var(--gnd)" };
    let k = 0;
    for (const w of r.wires) {
      if (!colours[w.net]) {
        colours[w.net] = PALETTE[k++ % PALETTE.length];
      }
    }
    return colours;
  }

  // What drives each signal, as text like n5 equals A NAND B
  function driverText(r, name) {
    const s = r.signals.find((x) => x.name === name);
    if (!s) {
      return name === "VCC" ? "5 V supply" : name === "GND" ? "0 V ground" : "";
    }
    if (s.id < r.circuit.n_inputs) {
      return `switch ${name}`;
    }
    const g = r.circuit.gates[s.id - r.circuit.n_inputs];
    const nm = (id) => r.signals[id].name;
    return g.kind === "NOT" ? `${name} = NOT ${nm(g.a)}` : `${name} = ${nm(g.a)} ${g.kind} ${nm(g.b)}`;
  }

  // Pin by pin description of one chip
  function chipPins(r, ci) {
    const pins = {};
    r.slots.filter((s) => s.chip === ci).forEach((s) => {
      const g = r.circuit.gates[s.gate];
      const name = (id) => r.signals[id].name;
      pins[s.output] = `${name(r.circuit.n_inputs + s.gate)}, output`;
      if (g.kind !== "NOT") {
        pins[s.inputs[0]] = `${name(g.a)}, input`;
        pins[s.inputs[1]] = `${name(g.b)}, input`;
      } else if (s.inputs.length === 1) {
        pins[s.inputs[0]] = `${name(g.a)}, input`;
      } else if (r.chips[ci].kind === "XOR") {
        pins[s.inputs[0]] = `${name(g.a)}, input`;
        pins[s.inputs[1]] = "VCC, makes the XOR a NOT";
      } else {
        pins[s.inputs[0]] = `${name(g.a)}, input`;
        pins[s.inputs[1]] = `${name(g.a)}, joined to make a NOT`;
      }
    });
    pins[14] = "VCC";
    pins[7] = "GND";
    return pins;
  }

  // The whole breadboard as SVG text, with live values for one row
  function boardSvg(r, opt) {
    const W = MX * 2 + 62 * P;
    const H = MY * 2 + 14 * P;
    const n = r.spec.inputs.length;
    const colours = netColours(r);
    const out = [];
    // Start zoomed on the columns the build uses, with a little board around them
    const cols = r.chips.flatMap((c) => [c.col, c.col + 6]).concat(r.wires.flatMap((w) => w.path.map((h) => h[1])), r.io.map((x) => x.hole[1]));
    const lo = Math.max(1, Math.min(...cols) - 3);
    const hi = Math.min(63, Math.max(...cols) + 3);
    const fitX = lo === 1 ? 0 : hx(lo) - 20;
    const fitW = (hi === 63 ? W : hx(hi) + 20) - fitX;
    out.push(`<svg class="board-svg" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" data-w="${W}" data-h="${H}" data-fit="${fitX} 0 ${fitW} ${H}">`);
    out.push(`<rect x="${MX - 30}" y="${MY - 30}" width="${W - 2 * MX + 60}" height="${H - 2 * MY + 60}" rx="10" fill="var(--board)" stroke="var(--board-edge)"/>`);
    out.push(`<rect x="${MX - 22}" y="${hy("e") + P * 0.45}" width="${W - 2 * MX + 44}" height="${P * 1.1}" rx="3" fill="var(--board-edge)" opacity="0.55"/>`);
    for (const [row, colour] of [["T+", "var(--vcc)"], ["T-", "#2f63c8"], ["B-", "#2f63c8"], ["B+", "var(--vcc)"]]) {
      const y = hy(row) + (row === "T+" || row === "B-" ? -7 : 7);
      out.push(`<line x1="${MX - 12}" y1="${y}" x2="${W - MX + 12}" y2="${y}" stroke="${colour}" stroke-width="1.2" opacity="0.55"/>`);
      out.push(`<text x="${MX - 22}" y="${hy(row) + 3.5}" font-size="10" fill="${colour}" text-anchor="middle" font-family="var(--mono)">${row[1]}</text>`);
    }
    for (const row of "abcdefghij") {
      out.push(`<text x="${MX - 20}" y="${hy(row) + 3.5}" font-size="9" fill="var(--ink-3)" text-anchor="middle" font-family="var(--mono)">${row}</text>`);
      out.push(`<text x="${W - MX + 20}" y="${hy(row) + 3.5}" font-size="9" fill="var(--ink-3)" text-anchor="middle" font-family="var(--mono)">${row}</text>`);
    }
    for (let col = 1; col <= 63; col++) {
      if (col === 1 || col % 5 === 0) {
        out.push(`<text x="${hx(col)}" y="${hy("a") - 9}" font-size="8.5" fill="var(--ink-3)" text-anchor="middle" font-family="var(--mono)">${col}</text>`);
        out.push(`<text x="${hx(col)}" y="${hy("j") + 15}" font-size="8.5" fill="var(--ink-3)" text-anchor="middle" font-family="var(--mono)">${col}</text>`);
      }
      for (const row of ROWS) {
        out.push(`<rect class="hole" x="${hx(col) - 2.3}" y="${hy(row) - 2.3}" width="4.6" height="4.6" rx="1"/>`);
      }
    }
    r.chips.forEach((c, ci) => {
      const x0 = hx(c.col) - P * 0.42;
      const x1 = hx(c.col + 6) + P * 0.42;
      const y0 = hy("e") - P * 0.38;
      const y1 = hy("f") + P * 0.38;
      const focus = opt.focusChip === ci ? " focus" : "";
      out.push(`<g class="chip-g${focus}" data-chip="${ci}">`);
      out.push(`<rect class="chip-body" x="${x0}" y="${y0}" width="${x1 - x0}" height="${y1 - y0}" rx="2.5"/>`);
      out.push(`<path d="M ${x0} ${(y0 + y1) / 2 - 5} a 5 5 0 0 1 0 10" fill="var(--board)" opacity="0.9"/>`);
      out.push(`<circle cx="${hx(c.col)}" cy="${y1 - 6}" r="1.8" fill="#8a919b"/>`);
      out.push(`<text x="${(x0 + x1) / 2}" y="${(y0 + y1) / 2 + 3.5}" font-size="10.5" fill="#e9edf2" text-anchor="middle" font-family="var(--mono)" font-weight="600" pointer-events="none">${esc(c.part)} #${ci + 1}</text>`);
      if (opt.labels) {
        for (let pin = 1; pin <= 14; pin++) {
          const h = L.pinHole(c.col, pin);
          const y = pin <= 7 ? y1 - 3 : y0 + 9;
          if (pin !== 1) {
            out.push(`<text x="${hx(h[1])}" y="${y}" font-size="6.5" fill="#9aa3ae" text-anchor="middle" font-family="var(--mono)" pointer-events="none">${pin}</text>`);
          }
        }
      }
      out.push("</g>");
    });
    const focusWires = opt.focusWire !== undefined && opt.focusWire !== null;
    r.wires.forEach((w, wi) => {
      const pts = w.path.map((h) => `${hx(h[1])},${hy(h[0])}`).join(" ");
      const v = L.netValue(r, w.net, S.row);
      let colour = colours[w.net];
      if (S.wireColour === "logic" && w.net !== "VCC" && w.net !== "GND") {
        colour = v ? "var(--high)" : "var(--low)";
      }
      const live = v && w.net !== "VCC" && w.net !== "GND" ? " live" : "";
      const focus = (opt.focusNet && opt.focusNet === w.net) || (focusWires && opt.focusWire === wi) ? " focus" : "";
      out.push(`<polyline class="wire${live}${focus}" data-net="${esc(w.net)}" points="${pts}" stroke="${colour}" stroke-width="3"/>`);
      for (const h of [w.a, w.b]) {
        out.push(`<circle cx="${hx(h[1])}" cy="${hy(h[0])}" r="2.6" fill="${colour}" pointer-events="none"/>`);
      }
      out.push(`<polyline class="wire-hit" data-wire="${wi}" data-net="${esc(w.net)}" points="${pts}"/>`);
    });
    for (const x of r.io) {
      const cx = hx(x.hole[1]);
      const cy = hy(x.hole[0]);
      if (x.kind === "switch") {
        const i = r.spec.inputs.indexOf(x.name);
        const on = L.bit(S.row, i, n);
        out.push(`<g class="switch" data-input="${i}" tabindex="0" role="switch" aria-checked="${on ? "true" : "false"}" aria-label="Switch ${esc(x.name)}">`);
        out.push(`<rect x="${cx - 11}" y="${cy - 26}" width="22" height="13" rx="6.5" fill="${on ? "var(--high)" : "var(--panel)"}" stroke="var(--ink-2)" stroke-width="1.2"/>`);
        out.push(`<circle cx="${on ? cx + 4.5 : cx - 4.5}" cy="${cy - 19.5}" r="4.3" fill="${on ? "#fff" : "var(--ink-2)"}"/>`);
        out.push(`<line x1="${cx}" y1="${cy - 13}" x2="${cx}" y2="${cy}" stroke="var(--ink-2)" stroke-width="1.4"/>`);
        out.push(`<text x="${cx}" y="${cy - 30}" font-size="10.5" fill="var(--ink)" text-anchor="middle" font-family="var(--mono)" font-weight="600">${esc(x.name)}</text>`);
        out.push(`<circle cx="${cx}" cy="${cy}" r="3" fill="var(--ink-2)"/></g>`);
      } else {
        const v = L.outputValue(r, x.name, S.row);
        const lit = v ? `fill="var(--led)" filter="url(#glow)"` : `fill="var(--panel)"`;
        out.push(`<g class="led-g" data-led="${esc(x.name)}"><line x1="${cx}" y1="${cy}" x2="${cx}" y2="${cy + 16}" stroke="var(--ink-2)" stroke-width="1.4"/>`);
        out.push(`<circle cx="${cx}" cy="${cy + 22}" r="7" ${lit} stroke="var(--led)" stroke-width="1.6"/>`);
        out.push(`<text x="${cx}" y="${cy + 44}" font-size="10.5" fill="var(--ink)" text-anchor="middle" font-family="var(--mono)" font-weight="600">${esc(x.name)}</text>`);
        out.push(`<circle cx="${cx}" cy="${cy}" r="3" fill="var(--ink-2)"/></g>`);
      }
    }
    for (const h of opt.highlight || []) {
      out.push(`<circle class="step-hi" cx="${hx(h[1])}" cy="${hy(h[0])}" r="7.5"/>`);
    }
    out.push(`<defs><filter id="glow" x="-80%" y="-80%" width="260%" height="260%"><feGaussianBlur stdDeviation="3.5" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>`);
    out.push("</svg>");
    return fixVars(out.join(""));
  }

  // Zoom with the wheel and pan by dragging, remembering the view box per view
  function panZoom(host, key) {
    const svg = host.querySelector("svg");
    if (!svg) {
      return;
    }
    const W = Number(svg.dataset.w);
    const H = Number(svg.dataset.h);
    const start = svg.dataset.fit ? svg.dataset.fit.split(" ").map(Number) : [0, 0, W, H];
    const box = S.boxes[key] || { x: start[0], y: start[1], w: start[2], h: start[3] };
    S.boxes[key] = box;
    const apply = () => svg.setAttribute("viewBox", `${box.x} ${box.y} ${box.w} ${box.h}`);
    apply();
    host.onwheel = (e) => {
      e.preventDefault();
      const rect = svg.getBoundingClientRect();
      const scale = Math.min(rect.width / box.w, rect.height / box.h);
      const px = box.x + (e.clientX - rect.left - (rect.width - box.w * scale) / 2) / scale;
      const py = box.y + (e.clientY - rect.top - (rect.height - box.h * scale) / 2) / scale;
      const f = Math.exp(e.deltaY * 0.0015);
      const nw = Math.max(W * 0.12, Math.min(W * 1.6, box.w * f));
      const k = nw / box.w;
      box.x = px - (px - box.x) * k;
      box.y = py - (py - box.y) * k;
      box.w = nw;
      box.h = box.h * k;
      apply();
    };
    let drag = null;
    host.onpointerdown = (e) => {
      if (e.target.closest(".switch, .chip-g, .wire-hit")) {
        return;
      }
      drag = { x: e.clientX, y: e.clientY, bx: box.x, by: box.y };
      host.classList.add("dragging");
      host.setPointerCapture(e.pointerId);
    };
    host.onpointermove = (e) => {
      if (!drag) {
        return;
      }
      const rect = svg.getBoundingClientRect();
      const scale = Math.min(rect.width / box.w, rect.height / box.h);
      box.x = drag.bx - (e.clientX - drag.x) / scale;
      box.y = drag.by - (e.clientY - drag.y) / scale;
      apply();
    };
    host.onpointerup = () => {
      drag = null;
      host.classList.remove("dragging");
    };
  }

  // Forget the zoom of a view so it fits again
  function fit() {
    delete S.boxes[S.view];
    renderView();
  }

  // Show a tooltip near the pointer
  function showTip(e, html) {
    const tip = $("tip");
    tip.innerHTML = html;
    tip.classList.remove("hidden");
    const x = Math.min(window.innerWidth - tip.offsetWidth - 10, e.clientX + 14);
    const y = Math.min(window.innerHeight - tip.offsetHeight - 10, e.clientY + 14);
    tip.style.left = `${x}px`;
    tip.style.top = `${y}px`;
  }

  // Hide the tooltip
  function hideTip() {
    $("tip").classList.add("hidden");
  }

  // Hover and click behaviour of a drawn board
  function bindBoard(host, r) {
    const svg = host.querySelector("svg");
    host.onmousemove = (e) => {
      const hit = e.target.closest(".wire-hit");
      const chip = e.target.closest(".chip-g");
      const sw = e.target.closest(".switch");
      const led = e.target.closest(".led-g");
      svg.querySelectorAll(".wire.focus").forEach((x) => x.classList.remove("focus"));
      svg.classList.remove("has-focus");
      if (hit) {
        const w = r.wires[Number(hit.dataset.wire)];
        svg.classList.add("has-focus");
        svg.querySelectorAll(`.wire[data-net="${CSS.escape(w.net)}"]`).forEach((x) => x.classList.add("focus"));
        const v = L.netValue(r, w.net, S.row);
        showTip(e, `<b class="mono">${esc(w.net)}</b> is ${v} on row ${S.row}<br>${esc(driverText(r, w.net))}<br><span class="mono">${esc(L.holeName(w.a))} to ${esc(L.holeName(w.b))}</span>, ${w.length} holes`);
      } else if (chip) {
        const ci = Number(chip.dataset.chip);
        showTip(e, `<b>${esc(r.chips[ci].part)} #${ci + 1}</b>, ${esc(r.chips[ci].kind)} gates<br>Click for its pin-out`);
      } else if (sw) {
        const name = r.spec.inputs[Number(sw.dataset.input)];
        showTip(e, `Switch <b class="mono">${esc(name)}</b>, click to flip`);
      } else if (led) {
        const o = led.dataset.led;
        showTip(e, `LED <b class="mono">${esc(o)}</b> is ${L.outputValue(r, o, S.row) ? "on" : "off"}, the spec wants ${L.cellValue(r.spec, o, S.row)}`);
      } else {
        hideTip();
      }
    };
    host.onmouseleave = () => {
      hideTip();
      svg.classList.remove("has-focus");
    };
    host.onclick = (e) => {
      const sw = e.target.closest(".switch");
      if (sw) {
        flipInput(Number(sw.dataset.input));
        return;
      }
      const chip = e.target.closest(".chip-g");
      if (chip) {
        S.pinned = { kind: "chip", index: Number(chip.dataset.chip) };
        renderInspector();
        renderBoardView();
        return;
      }
      const hit = e.target.closest(".wire-hit");
      if (hit) {
        S.pinned = { kind: "wire", index: Number(hit.dataset.wire) };
        renderInspector();
      }
    };
    host.onkeydown = (e) => {
      const sw = e.target.closest(".switch");
      if (sw && (e.key === " " || e.key === "Enter")) {
        flipInput(Number(sw.dataset.input));
        e.preventDefault();
      }
    };
  }

  // The board view
  function renderBoardView() {
    const view = $("view-board");
    const r = S.result;
    if (!r) {
      view.innerHTML = emptyState("No board yet", "Describe a function on the left, or open a test circuit from the library, then press Solve.");
      return;
    }
    const focusChip = S.pinned && S.pinned.kind === "chip" ? S.pinned.index : null;
    view.innerHTML = `<div class="svg-host" id="boardHost">${boardSvg(r, { labels: $("labelsToggle").checked, focusChip })}</div>`;
    panZoom($("boardHost"), "board");
    bindBoard($("boardHost"), r);
  }

  // Flip one input switch, which moves to another truth table row
  function flipInput(i) {
    const n = S.spec.inputs.length;
    setRow(S.row ^ (1 << (n - 1 - i)));
  }

  // Show another truth table row everywhere
  function setRow(r) {
    S.row = ((r % rowCount()) + rowCount()) % rowCount();
    renderProbe();
    paintCells();
    if (S.view === "board") {
      renderBoardView();
    } else if (S.view === "schematic") {
      renderSchematic();
    } else if (S.view === "guide") {
      renderGuide();
    }
  }

  // The bar under the canvas with switches, LEDs and the row stepper
  function renderProbe() {
    const box = $("probe");
    const r = S.result && !isStale() ? S.result : null;
    const spec = S.spec;
    const n = spec.inputs.length;
    if (n < 1 || n > L.MAX_INPUTS) {
      box.innerHTML = `<span class="lbl">Use 1 to ${L.MAX_INPUTS} inputs</span>`;
      return;
    }
    let html = `<span class="group"><span class="lbl">Inputs</span>`;
    spec.inputs.forEach((x, i) => {
      const on = L.bit(S.row, i, n);
      html += `<button class="toggle${on ? " on" : ""}" data-flip="${i}" aria-pressed="${on ? "true" : "false"}"><i></i>${esc(x)}</button>`;
    });
    html += `</span><span class="group"><span class="lbl">${r ? "LEDs" : "Spec"}</span>`;
    spec.outputs.forEach((o) => {
      const want = L.cellValue(spec, o, S.row);
      const got = r ? L.outputValue(r, o, S.row) : want;
      const bad = r && want !== "x" && got !== want;
      const title = r ? `Board gives ${got}, spec wants ${want}` : `Spec wants ${want}`;
      html += `<span class="led${got === 1 ? " on" : ""}${bad ? " bad" : ""}" title="${title}"><i></i>${esc(o)}${want === "x" ? "<span class=\"muted\">, x</span>" : ""}</span>`;
    });
    html += `</span><span class="stepper"><button class="btn ghost small" data-step="-1" title="Previous row, [">&lsaquo;</button><span>row ${S.row} of ${rowCount()}</span><button class="btn ghost small" data-step="1" title="Next row, ]">&rsaquo;</button><button class="btn small" id="playBtn">${S.playing ? "Stop" : "Run every row"}</button></span>`;
    box.innerHTML = html;
  }

  // Step through every row on a timer, the demo way to show the whole truth table
  function togglePlay() {
    if (S.playing) {
      clearInterval(S.playing);
      S.playing = null;
      renderProbe();
      return;
    }
    S.playing = setInterval(() => {
      if (S.row + 1 >= rowCount()) {
        clearInterval(S.playing);
        S.playing = null;
        setRow(0);
        return;
      }
      setRow(S.row + 1);
    }, 650);
    renderProbe();
  }

  // Gate symbol path for each gate kind, drawn in a 40 by 30 box
  function gatePath(kind) {
    const and = "M0 0 H20 A15 15 0 0 1 20 30 H0 Z";
    const or = "M0 0 Q12 15 0 30 Q26 30 40 15 Q26 0 0 0 Z";
    if (kind === "AND" || kind === "NAND") {
      return and;
    }
    if (kind === "NOT") {
      return "M0 1 L32 15 L0 29 Z";
    }
    return or;
  }

  // Right edge of each gate symbol, where its output wire starts
  const GATE_OUT = { AND: 35, NAND: 42, OR: 40, XOR: 40, NOR: 47, NOT: 39 };
  // Centre of the inverting bubble of each gate symbol that has one
  const BUBBLE = { NAND: 38.6, NOR: 43.6, NOT: 35.6 };

  // Place the gates in columns by depth, inputs on the left and outputs on the right
  function schematicLayout(r) {
    const c = r.circuit;
    const n = c.n_inputs;
    const depth = [];
    for (let i = 0; i < n; i++) {
      depth.push(0);
    }
    c.gates.forEach((g) => {
      const d = Math.max(depth[g.a], g.b === null || g.b === undefined ? 0 : depth[g.b]) + 1;
      depth.push(d);
    });
    const maxDepth = Math.max(1, ...depth);
    const columns = [];
    for (let d = 0; d <= maxDepth; d++) {
      columns.push([]);
    }
    depth.forEach((d, sid) => columns[d].push(sid));
    const y = {};
    columns[0].forEach((sid, k) => { y[sid] = k; });
    for (let d = 1; d <= maxDepth; d++) {
      const col = columns[d];
      const want = (sid) => {
        const g = c.gates[sid - n];
        const ys = [y[g.a]];
        if (g.b !== null && g.b !== undefined) {
          ys.push(y[g.b]);
        }
        return ys.reduce((a, b) => a + b, 0) / ys.length;
      };
      col.sort((a, b) => want(a) - want(b));
      col.forEach((sid, k) => { y[sid] = k; });
    }
    const tallest = Math.max(...columns.map((col) => col.length));
    const GAP_Y = 78;
    const GAP_X = 112;
    const pos = {};
    columns.forEach((col, d) => {
      const offset = ((tallest - col.length) * GAP_Y) / 2;
      col.forEach((sid, k) => {
        pos[sid] = { x: 70 + d * GAP_X, y: 50 + offset + k * GAP_Y };
      });
    });
    return { pos, maxDepth, tallest, GAP_X, GAP_Y };
  }

  // The schematic view, standard gate symbols with chip and slot labels
  function renderSchematic() {
    const view = $("view-schematic");
    const r = S.result;
    if (!r) {
      view.innerHTML = emptyState("No schematic yet", "Solve a circuit to see its gates and how they sit on the chips.");
      return;
    }
    const c = r.circuit;
    const n = c.n_inputs;
    const lay = schematicLayout(r);
    const W = 70 + (lay.maxDepth + 1) * lay.GAP_X + 90;
    const H = 50 + lay.tallest * lay.GAP_Y + 30;
    const val = (sid) => L.maskBit(r.signals[sid].mask, S.row);
    const outPoint = (sid) => sid < n ? { x: lay.pos[sid].x + 12, y: lay.pos[sid].y } : { x: lay.pos[sid].x + GATE_OUT[c.gates[sid - n].kind], y: lay.pos[sid].y };
    const parts = [`<svg class="schem" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" data-w="${W}" data-h="${H}">`];
    const wires = [];
    const shapes = [];
    c.gates.forEach((g, gi) => {
      const sid = n + gi;
      const p = lay.pos[sid];
      const ins = g.kind === "NOT" ? [g.a] : [g.a, g.b];
      ins.forEach((src, k) => {
        const from = outPoint(src);
        const toY = ins.length === 1 ? p.y : p.y - 8 + 16 * k;
        const toX = p.x + (g.kind === "OR" || g.kind === "NOR" || g.kind === "XOR" ? 4 : 0);
        const mid = (from.x + toX) / 2;
        wires.push(`<path class="net${val(src) ? " hi" : ""}" d="M${from.x} ${from.y} C${mid} ${from.y} ${mid} ${toY} ${toX} ${toY}"/>`);
      });
      const slot = r.slots[gi];
      const chip = r.chips[slot.chip];
      const tf = `translate(${p.x} ${p.y - 15})`;
      shapes.push(`<g data-gate="${gi}"><path class="gate-shape" transform="${tf}" d="${gatePath(g.kind)}"/>`);
      if (g.kind === "XOR") {
        shapes.push(`<path class="gate-shape" transform="translate(${p.x - 6} ${p.y - 15})" d="M0 0 Q12 15 0 30" fill="none"/>`);
      }
      if (BUBBLE[g.kind]) {
        shapes.push(`<circle class="gate-shape" cx="${p.x + BUBBLE[g.kind]}" cy="${p.y}" r="3.6"/>`);
      }
      const label = `${chip.part} #${slot.chip + 1}.${slot.slot + 1}${slot.morphed ? " as NOT" : ""}`;
      shapes.push(`<text class="lab" x="${p.x + 20}" y="${p.y + 28}" text-anchor="middle">${esc(label)}</text>`);
      shapes.push(`<text x="${p.x + 18}" y="${p.y + 4}" text-anchor="middle" font-size="9" style="fill:var(--ink-3)">${g.kind === "NOT" ? "" : esc(g.kind)}</text>`);
      const name = r.signals[sid].name;
      const lastColumn = p.x === 70 + lay.maxDepth * lay.GAP_X;
      if (!/^n\d+$/.test(name) && !lastColumn) {
        shapes.push(`<text x="${p.x + 50}" y="${p.y - 7}">${esc(name)}</text>`);
      }
      shapes.push("</g>");
    });
    for (let i = 0; i < n; i++) {
      const p = lay.pos[i];
      shapes.push(`<circle cx="${p.x + 12}" cy="${p.y}" r="3.5" class="pin-dot"/><text x="${p.x}" y="${p.y + 4}" text-anchor="end">${esc(r.spec.inputs[i])} ${val(i)}</text>`);
    }
    const outX = 70 + (lay.maxDepth + 1) * lay.GAP_X - 20;
    r.spec.outputs.forEach((o, k) => {
      const sid = c.outputs[o];
      const y = sid >= 0 ? lay.pos[sid].y + (k > 0 && r.spec.outputs.slice(0, k).some((q) => c.outputs[q] === sid) ? 18 : 0) : 50 + k * lay.GAP_Y;
      const v = L.outputValue(r, o, S.row);
      if (sid >= 0) {
        const from = outPoint(sid);
        wires.push(`<path class="net${v ? " hi" : ""}" d="M${from.x} ${from.y} C${(from.x + outX) / 2} ${from.y} ${(from.x + outX) / 2} ${y} ${outX} ${y}"/>`);
      }
      shapes.push(`<circle cx="${outX + 7}" cy="${y}" r="6.5" fill="${v ? "var(--led)" : "var(--panel)"}" stroke="var(--led)" stroke-width="1.6"/><text x="${outX + 20}" y="${y + 4}">${esc(o)}${sid < 0 ? (sid === L.CONST1 ? " = 1" : " = 0") : ""}</text>`);
    });
    parts.push(wires.join(""), shapes.join(""), "</svg>");
    view.innerHTML = `<div class="svg-host" id="schemHost">${fixVars(parts.join(""))}</div>`;
    panZoom($("schemHost"), "schematic");
  }

  // One K map as SVG, with loops for the chosen terms
  function kmapSvg(spec, out, mini, showAll) {
    const n = spec.inputs.length;
    const lay = L.kmapLayout(n);
    const CELL = 46;
    const left = 64;
    const terms = mini ? (showAll ? mini.primes : mini.cover) : [];
    const pieces = [];
    const rowLabel = spec.inputs.slice(lay.lead, lay.lead + lay.rowVars).join("");
    const colLabel = spec.inputs.slice(lay.lead + lay.rowVars).join("");
    const mapW = lay.maps[0].cols.length * CELL;
    const mapH = lay.maps[0].rows.length * CELL;
    // Six inputs give four maps in a 2 by 2 grid, the first fixed input picks the grid row and the second the column
    const gridCols = lay.lead === 2 ? 2 : lay.maps.length;
    const gridRows = Math.ceil(lay.maps.length / gridCols);
    lay.maps.forEach((m, mi) => {
      const ox = left + (mi % gridCols) * (mapW + 56);
      const top = 50 + Math.floor(mi / gridCols) * (mapH + 62);
      if (m.fixed !== null) {
        const fixedText = spec.inputs.slice(0, lay.lead).map((name, k) => `${name} = ${(m.fixed >> (lay.lead - 1 - k)) & 1}`).join(", ");
        pieces.push(`<text x="${ox + mapW / 2}" y="${top - 34}" text-anchor="middle" font-size="12" fill="var(--ink-2)" font-family="var(--mono)">${esc(fixedText)}</text>`);
      }
      pieces.push(`<text x="${ox - 8}" y="${top - 10}" text-anchor="end" font-size="11" fill="var(--ink-3)" font-family="var(--mono)">${esc(rowLabel || "")}\\${esc(colLabel)}</text>`);
      m.cols.forEach((code, ci) => {
        const t = lay.colVars ? code.toString(2).padStart(lay.colVars, "0") : "";
        pieces.push(`<text x="${ox + ci * CELL + CELL / 2}" y="${top - 10}" text-anchor="middle" font-size="11" fill="var(--ink-2)" font-family="var(--mono)">${t}</text>`);
      });
      m.rows.forEach((code, ri) => {
        const t = lay.rowVars ? code.toString(2).padStart(lay.rowVars, "0") : "";
        pieces.push(`<text x="${ox - 10}" y="${top + ri * CELL + CELL / 2 + 4}" text-anchor="end" font-size="11" fill="var(--ink-2)" font-family="var(--mono)">${t}</text>`);
        m.cols.forEach((_, ci) => {
          const row = m.cell(ri, ci);
          const v = L.cellValue(spec, out, row);
          const fill = v === 1 ? "var(--high-soft)" : "var(--panel)";
          const colour = v === 1 ? "var(--high)" : v === "x" ? "var(--select)" : "var(--ink-3)";
          pieces.push(`<rect x="${ox + ci * CELL}" y="${top + ri * CELL}" width="${CELL}" height="${CELL}" fill="${fill}" stroke="var(--rule)"/>`);
          pieces.push(`<text x="${ox + ci * CELL + CELL / 2}" y="${top + ri * CELL + CELL / 2 + 5}" text-anchor="middle" font-size="14" font-weight="600" fill="${colour}" font-family="var(--mono)">${v}</text>`);
          pieces.push(`<text x="${ox + ci * CELL + 4}" y="${top + ri * CELL + 11}" font-size="8" fill="var(--ink-3)" font-family="var(--mono)">${row}</text>`);
        });
      });
      terms.forEach((imp, ti) => {
        const rowsHit = [];
        const colsHit = [];
        m.rows.forEach((_, ri) => {
          m.cols.forEach((__, ci) => {
            if (L.covers(imp, m.cell(ri, ci))) {
              if (!rowsHit.includes(ri)) {
                rowsHit.push(ri);
              }
              if (!colsHit.includes(ci)) {
                colsHit.push(ci);
              }
            }
          });
        });
        const inset = 3 + (ti % 4) * 2.5;
        const colour = LOOP_COLOURS[ti % LOOP_COLOURS.length];
        for (const [r0, r1] of L.cyclicRuns(rowsHit, m.rows.length)) {
          for (const [c0, c1] of L.cyclicRuns(colsHit, m.cols.length)) {
            const segsR = r1 >= r0 ? [[r0, r1]] : [[r0, m.rows.length - 1], [0, r1]];
            const segsC = c1 >= c0 ? [[c0, c1]] : [[c0, m.cols.length - 1], [0, c1]];
            for (const [a, b] of segsR) {
              for (const [c, d] of segsC) {
                pieces.push(`<rect x="${ox + c * CELL + inset}" y="${top + a * CELL + inset}" width="${(d - c + 1) * CELL - 2 * inset}" height="${(b - a + 1) * CELL - 2 * inset}" rx="12" fill="none" stroke="${colour}" stroke-width="2.4" opacity="0.9"/>`);
              }
            }
          }
        }
      });
    });
    const W = left + gridCols * (mapW + 56);
    const H = 50 + gridRows * (mapH + 62) - 50;
    return fixVars(`<svg viewBox="0 0 ${W} ${H}" width="${W}" height="${H}" role="img" aria-label="K map of ${esc(out)}">${pieces.join("")}</svg>`);
  }

  // The K map view for every output
  function renderKmaps() {
    const view = $("view-kmap");
    const spec = S.spec;
    if (L.specProblems(spec).length) {
      view.innerHTML = emptyState("No K-maps yet", L.specProblems(spec)[0]);
      return;
    }
    const mini = S.minimize;
    const showAll = view.dataset.all === "1";
    let html = `<div class="kmap-tools"><label class="check"><input type="checkbox" id="kmapAll" ${showAll ? "checked" : ""}> Show every prime implicant, not only the chosen cover</label>${mini ? "" : "<span class=\"muted\">Finding prime implicants</span>"}</div><div class="kmaps">`;
    for (const o of spec.outputs) {
      const m = mini ? mini[o] : null;
      const terms = m ? (showAll ? m.primes : m.cover) : [];
      const sop = terms.length ? terms.map((t, k) => `<span style="color:${LOOP_COLOURS[k % LOOP_COLOURS.length]}">${esc(L.termText(t, spec.inputs))}</span>`).join(" + ") : (L.cellValue(spec, o, 0) === 1 && (spec.on[o] || []).length === rowCount() ? "1" : "0");
      const counts = m ? `${m.primes.length} prime implicants, ${m.cover.length} in the minimal cover` : "";
      html += `<div class="kmap-card"><h2>${esc(o)}</h2>${kmapSvg(spec, o, m, showAll)}<div class="sop">${esc(o)} = ${sop}</div><div class="muted" style="font-size:12px;margin-top:4px">${counts}</div></div>`;
    }
    view.innerHTML = html + "</div>";
    $("kmapAll").onchange = (e) => {
      view.dataset.all = e.target.checked ? "1" : "0";
      renderKmaps();
    };
  }

  // A small line chart as SVG
  function lineChart(values, label) {
    if (!values || values.length < 2) {
      return "<p class=\"muted\">Not enough points to draw</p>";
    }
    const W = 600;
    const H = 150;
    const pad = { l: 52, r: 12, t: 10, b: 26 };
    const lo = Math.min(...values);
    const hi = Math.max(...values);
    const span = hi - lo || 1;
    const x = (i) => pad.l + (i / (values.length - 1)) * (W - pad.l - pad.r);
    const y = (v) => pad.t + (1 - (v - lo) / span) * (H - pad.t - pad.b);
    const pts = values.map((v, i) => `${x(i).toFixed(1)},${y(v).toFixed(1)}`).join(" ");
    return fixVars(`<svg class="chart" viewBox="0 0 ${W} ${H}" role="img" aria-label="${esc(label)}">
      <line x1="${pad.l}" y1="${H - pad.b}" x2="${W - pad.r}" y2="${H - pad.b}" stroke="var(--rule)"/>
      <line x1="${pad.l}" y1="${pad.t}" x2="${W - pad.r}" y2="${pad.t}" stroke="var(--rule-2)"/>
      <text x="${pad.l - 6}" y="${pad.t + 4}" text-anchor="end" font-size="10" fill="var(--ink-3)">${hi.toFixed(1)}</text>
      <text x="${pad.l - 6}" y="${H - pad.b + 3}" text-anchor="end" font-size="10" fill="var(--ink-3)">${lo.toFixed(1)}</text>
      <text x="${W - pad.r}" y="${H - 6}" text-anchor="end" font-size="10" fill="var(--ink-3)">${esc(label)}</text>
      <polyline points="${pts}" fill="none" stroke="var(--ink)" stroke-width="1.8" stroke-linejoin="round"/>
      <circle cx="${x(values.length - 1)}" cy="${y(values[values.length - 1])}" r="3.2" fill="var(--high)"/></svg>`);
  }

  // Short text for a chip bill like 1 x 7400, 1 x 7486
  function billText(bill) {
    const parts = Object.keys(bill).sort().map((p) => `${bill[p]} x ${p}`);
    return parts.length ? parts.join(", ") : "no chips";
  }

  // One step of the search story
  function stageRow(num, title, what, body) {
    return `<div class="stage-row"><div class="rail"><i>${num}</i></div><div class="body"><h2>${esc(title)}</h2><div class="what">${what}</div>${body}</div></div>`;
  }

  // Numbers in a row with small labels
  function numbers(list) {
    return `<div class="numbers">${list.map(([v, l]) => `<div><b>${v}</b><span>${esc(l)}</span></div>`).join("")}</div>`;
  }

  // The story of how the answer was found, stage by stage
  function renderSearch() {
    const view = $("view-search");
    const r = S.result;
    if (!r) {
      view.innerHTML = emptyState("Nothing to explain yet", "Solve a circuit and this page walks through every stage of the search.");
      return;
    }
    const st = r.stats;
    const t = r.trace || {};
    const spec = r.spec;
    let k = 1;
    let html = "<div class=\"search-flow\">";
    const mini = Object.keys(r.minimize).map((o) => {
      const m = r.minimize[o];
      const sop = m.cover.length ? m.cover.map((x) => L.termText(x, spec.inputs)).join(" + ") : "0";
      return `<tr><td class="mono">${esc(o)}</td><td class="num">${m.primes.length}</td><td class="num">${m.cover.length}</td><td class="mono">${esc(sop)}</td></tr>`;
    }).join("");
    html += stageRow(k++, "Minimise each output", "Quine-McCluskey finds every prime implicant, then Petrick's method picks the smallest cover, essential primes first.",
      `<table class="data"><thead><tr><th>Output</th><th class="num">Primes</th><th class="num">Cover</th><th>Minimal sum of products</th></tr></thead><tbody>${mini}</tbody></table>`);
    const cands = t.candidates || [];
    if (cands.length) {
      const maxCost = Math.max(...cands.map((c) => c.chip_cost), 1);
      const rows = cands.map((c) => `<tr class="${c.outcome === "best" ? "win" : ""}"><td>${c.sources.map((s) => `<span class="tag">${esc(METHOD_NAMES[s] || s)}</span>`).join("")}</td><td class="num">${c.gates}</td><td>${esc(billText(c.bill))}</td><td class="num">${pkr(c.chip_cost)}</td><td style="width:140px"><div class="bar" style="width:${(100 * c.chip_cost) / maxCost}%"></div></td><td><span class="tag ${c.outcome}">${esc({ best: "chosen", built: "built, dearer", failed: "did not verify", skipped: "skipped by bound", too_big: "does not fit" }[c.outcome] || c.outcome)}</span></td></tr>`).join("");
      const what = r.options.gates === "best"
        ? "Every method proposes a circuit. Candidates are built from the cheapest chips up, and branch and bound skips any whose chips alone cost more than the best full build so far."
        : `The ${esc(METHOD_NAMES[r.options.gates] || r.options.gates)} method chose the gates on its own.`;
      html += stageRow(k++, "Choose the gates", what, `<table class="data"><thead><tr><th>Made by</th><th class="num">Gates</th><th>Chips</th><th class="num">Chip cost</th><th></th><th>Outcome</th></tr></thead><tbody>${rows}</tbody></table>`);
    }
    if (t.astar) {
      const a = t.astar;
      html += stageRow(k++, "A* over gate networks", "Adds one gate at a time. The cost so far is the chip price, the heuristic counts gates still needed and never overestimates, so the first finished circuit has the lowest chip cost.",
        numbers([[a.expanded.toLocaleString(), "states expanded"], [a.generated.toLocaleString(), "states generated"], [a.max_frontier.toLocaleString(), "largest frontier"], [secs(a.seconds), "time"], [a.proven ? "yes" : "no", "search finished, cost proven"]]));
    }
    if (t.cgp_history && t.cgp_history.length) {
      const h = t.cgp_history;
      html += stageRow(k++, "Cartesian genetic programming", `A (1 + 4) evolution strategy mutates the best circuit and keeps any child that is correct and no dearer. Chip cost went from ${pkr(h[0])} to ${pkr(h[h.length - 1])} PKR.`,
        lineChart(h, "best chip cost, every 100 generations"));
    }
    html += stageRow(k++, "Place the chips", "Backtracking with the minimum remaining values rule and forward checking puts each gate in a chip slot, then the chip order with the shortest signals is chosen.",
      numbers([[r.chips.length, "chips"], [st.place_nodes !== undefined ? st.place_nodes : "", "search nodes"], [st.place_backtracks !== undefined ? st.place_backtracks : "", "backtracks"], [r.slots.filter((s) => s.morphed).length, "spare slots used as NOT"]]));
    const length = r.wires.reduce((s, w) => s + w.length, 0);
    const wireText = r.history && r.history.length > 1 ? lineChart(r.history, `cost with straight wires, each ${esc(r.options.improve)} step`) : "";
    html += stageRow(k++, "Wire the board", `Kruskal's minimum spanning tree joins each net with at most five holes per strip, A* routes each wire over free holes${r.options.improve !== "none" ? `, then ${esc({ hc: "hill climbing", sa: "simulated annealing", tabu: "tabu search" }[r.options.improve] || r.options.improve)} moves chips and gates to shorten the wires` : ""}.`,
      numbers([[r.wires.length, "wires"], [length, "holes of wire"], [pkr(r.cost.wires), "PKR of wire"]]) + wireText);
    const checks = r.verified
      ? "<p>Union-find joins the strips each wire connects, every net has exactly one driver, Kahn's algorithm orders the gates, and a bit-parallel simulation of the physical board matches the spec on every row.</p>"
      : `<p class="msg err">${r.problems.map(esc).join("<br>")}</p>`;
    html += stageRow(k++, r.verified ? "Verified on the board" : "Verification failed", "The check looks only at the physical build, never at the logic circuit.", checks);
    html += stageRow(k++, "Time", "Where the time went.", numbers([
      [secs(r.seconds), "total"],
      ...(st.seconds_astar !== undefined ? [[secs(st.seconds_astar), "A*"]] : []),
      ...(st.seconds_cgp !== undefined ? [[secs(st.seconds_cgp), "genetic programming"]] : []),
      ...(st.seconds_build !== undefined ? [[secs(st.seconds_build), "place, wire, improve"]] : []),
      [r.engine === "cpp" ? "C++" : "Python", "engine"],
    ]));
    view.innerHTML = html + "</div>";
  }

  // The build guide, a checklist beside the board with the current step marked
  function renderGuide() {
    const view = $("view-guide");
    const r = S.result;
    if (!r) {
      view.innerHTML = emptyState("No build guide yet", "Solve a circuit to get step by step build instructions.");
      return;
    }
    const steps = L.guideSteps(r);
    S.guideStep = Math.min(S.guideStep, steps.length - 1);
    const cur = steps[S.guideStep];
    const done = S.guideDone.size;
    const list = steps.map((s, i) => `<li class="${i === S.guideStep ? "cur" : ""}${S.guideDone.has(i) ? " done" : ""}" data-step="${i}"><input type="checkbox" data-done="${i}" ${S.guideDone.has(i) ? "checked" : ""} aria-label="Step ${i + 1} done"><span class="n">${i + 1}</span><span class="txt">${esc(s.text)}</span></li>`).join("");
    const opt = { labels: true, highlight: cur.holes, focusChip: cur.kind === "chip" ? cur.chip : null, focusWire: cur.kind === "wire" ? cur.wire : null };
    view.innerHTML = `<div class="guide"><div class="guide-board"><div class="svg-host" id="guideHost">${boardSvg(r, opt)}</div></div>
      <div class="guide-now"><span class="mono muted">${S.guideStep + 1}/${steps.length}</span><span class="txt">${esc(cur.text)}</span><button class="btn small" data-move="-1">Back</button><button class="btn small primary" data-move="1">Done, next</button></div>
      <div class="guide-list"><div class="guide-head"><b>${done} of ${steps.length} steps done</b><div class="bar"><span style="width:${(100 * done) / steps.length}%"></span></div></div><ol class="steps" id="guideSteps">${list}</ol></div></div>`;
    const svg = $("guideHost").querySelector("svg");
    if (cur.kind === "wire") {
      svg.classList.add("has-focus");
    }
    panZoom($("guideHost"), "guide");
    const li = view.querySelector("li.cur");
    if (li) {
      li.scrollIntoView({ block: "nearest" });
    }
  }

  // Move through the build steps, marking the one left as done when going forward
  function guideMove(d) {
    if (!S.result) {
      return;
    }
    const count = L.guideSteps(S.result).length;
    if (d > 0) {
      S.guideDone.add(S.guideStep);
    }
    S.guideStep = Math.max(0, Math.min(count - 1, S.guideStep + d));
    renderGuide();
  }

  // The compare view, several gate methods on the same function
  function renderCompare() {
    const view = $("view-compare");
    const picks = view.dataset.picks ? view.dataset.picks.split(",") : ["canonical", "sop", "formula", "astar", "best"];
    const checks = ["canonical", "sop", "formula", "astar", "ucs", "greedy", "cgp", "best"].map((m) => `<label><input type="checkbox" data-m="${m}" ${picks.includes(m) ? "checked" : ""}> ${esc(METHOD_NAMES[m])}</label>`).join("");
    let table = "";
    const runs = S.compare.filter((x) => x.key === specKey(S.spec));
    if (runs.length) {
      const ok = runs.filter((x) => x.r);
      const maxCost = Math.max(1, ...ok.map((x) => x.r.cost.total));
      const best = ok.length ? Math.min(...ok.map((x) => x.r.cost.total)) : null;
      table = `<table class="data"><thead><tr><th>Method</th><th class="num">Gates</th><th class="num">Chips</th><th class="num">Wires</th><th class="num">Cost PKR</th><th style="width:160px"></th><th>Checks</th><th class="num">Time</th></tr></thead><tbody>` +
        runs.map((x, i) => x.r
          ? `<tr class="${x.r.cost.total === best ? "win" : ""}" data-run="${S.compare.indexOf(x)}" style="cursor:pointer"><td>${esc(METHOD_NAMES[x.method])}</td><td class="num">${x.r.circuit.gates.length}</td><td class="num">${x.r.chips.length}</td><td class="num">${x.r.wires.length}</td><td class="num">${pkr(x.r.cost.total)}</td><td><div class="bar" style="width:${(100 * x.r.cost.total) / maxCost}%"></div></td><td>${x.r.verified ? "<span class=\"tag best\">verified</span>" : "<span class=\"tag\">not verified</span>"}${x.r.proven ? "<span class=\"tag\">proven</span>" : ""}</td><td class="num">${secs(x.r.seconds)}</td></tr>`
          : `<tr data-i="${i}"><td>${esc(METHOD_NAMES[x.method])}</td><td colspan="7" class="muted">${esc(x.error || "running")}</td></tr>`).join("") + "</tbody></table><p class=\"hint\">Click a row to open that build.</p>";
    }
    view.innerHTML = `<div class="compare-tools">${checks}<select id="cmpTime" aria-label="Time per method"><option value="5">5 s each</option><option value="20">20 s each</option></select><button class="btn primary" id="cmpRun">Run comparison</button></div>${table || emptyState("Compare gate methods", "Pick methods and run them on the current function, for example canonical against best.").replace("class=\"empty\"", "class=\"empty\" style=\"position:static;padding-top:60px\"")}`;
  }

  // Run every picked method one after the other
  async function runCompare() {
    const view = $("view-compare");
    const methods = [...view.querySelectorAll("input[data-m]:checked")].map((x) => x.dataset.m);
    view.dataset.picks = methods.join(",");
    const seconds = Number($("cmpTime").value);
    const key = specKey(S.spec);
    S.compare = S.compare.filter((x) => x.key !== key);
    for (const method of methods) {
      if (method === "formula" && !Object.keys(S.spec.exprs).length) {
        continue;
      }
      const entry = { key, method, r: null, error: null };
      S.compare.push(entry);
      renderCompare();
      status(`Comparing, running ${METHOD_NAMES[method]}`);
      try {
        const { status: code, data } = await call("POST", `/api/solve?${query(method, seconds)}`, solveBody());
        if (code === 200) {
          entry.r = data;
        } else {
          entry.error = data.error;
        }
      } catch (e) {
        entry.error = "the engine did not answer";
      }
      renderCompare();
    }
    status("Comparison finished");
  }

  // The request body, the circuit file plus a chip file when prices were changed
  function solveBody() {
    let text = L.circuitText(S.spec);
    if (S.prices && S.info) {
      text += "@catalog\n" + L.catalogWithPrices(S.info.catalog_text, S.prices, S.wire);
    }
    return text;
  }

  // The query string for a solve
  function query(gates, seconds) {
    const o = S.opts;
    const q = new URLSearchParams({ gates, time: String(seconds), mode: o.mode, seed: String(o.seed), morph: o.morph ? "1" : "0", strip: o.strip ? "1" : "0" });
    if (o.improve) {
      q.set("improve", o.improve);
    }
    return q.toString();
  }

  // What the solver does in order, and the share of the time each part takes
  function stagesFor(gates) {
    if (gates === "best") {
      return [["Minimise with Quine-McCluskey and Petrick", 0.02], ["Search gate networks with A*", 0.42], ["Evolve with genetic programming", 0.72], ["Place, wire and improve each candidate", 0.98], ["Verify on the simulated board", 1]];
    }
    const search = ["astar", "ucs", "greedy", "cgp"].includes(gates);
    return [[`Choose gates, ${METHOD_NAMES[gates]}`, search ? 0.9 : 0.1], ["Place with backtracking", search ? 0.94 : 0.4], ["Wire with spanning trees and A* routing", search ? 0.98 : 0.8], ["Verify on the simulated board", 1]];
  }

  // Solve the current spec with the chosen method
  async function solve() {
    if (S.solving) {
      return;
    }
    const problems = L.specProblems(S.spec);
    if (problems.length) {
      toast(problems[0], true);
      return;
    }
    const gates = $("methodSelect").value;
    const seconds = Number($("timeSelect").value);
    const controller = new AbortController();
    const started = performance.now();
    const stages = stagesFor(gates);
    const quick = ["sop", "canonical", "formula"].includes(gates);
    const budget = quick ? 3 : seconds;
    $("solving").classList.remove("hidden");
    $("solvingTitle").textContent = `Solving ${S.spec.name}`;
    $("solvingSub").textContent = `${METHOD_NAMES[gates]}, up to ${seconds} s on the ${S.info && S.info.engine === "cpp" ? "C++" : "Python"} engine`;
    const tick = () => {
      const f = Math.min(0.99, (performance.now() - started) / 1000 / budget);
      $("progressBar").style.width = `${f * 100}%`;
      let lo = 0;
      $("solvingStages").innerHTML = stages.map(([label, hi]) => {
        const state = f >= hi ? "done" : f >= lo ? "now" : "";
        lo = hi;
        return `<li class="${state}">${esc(label)}</li>`;
      }).join("");
    };
    tick();
    S.solving = { controller, timer: setInterval(tick, 200) };
    status(`Solving ${S.spec.name}`);
    try {
      const { status: code, data } = await call("POST", `/api/solve?${query(gates, seconds)}`, solveBody(), controller.signal);
      if (code === 200) {
        S.libraryId = S.libraryId && S.library.find((x) => x.id === S.libraryId && specKey(x.spec) === specKey(S.spec)) ? S.libraryId : null;
        showResult(data, false);
        status(`Solved ${data.spec.name} in ${secs(data.seconds)}, ${count(data.chips.length, "chip", "chips")}, ${data.wires.length} wires, ${pkr(data.cost.total)} PKR${data.proven ? ", chip cost proven lowest" : ""}`);
        if (S.view === "kmap" || S.view === "compare") {
          setView("board");
        }
      } else {
        toast(data.error || `The engine answered ${code}`, true);
        status(data.error || "Solve failed");
      }
    } catch (e) {
      if (e.name !== "AbortError") {
        toast("The engine did not answer, is it still running", true);
        status("No answer from the engine");
      } else {
        status("Stopped waiting, the engine may still finish in the background");
      }
    } finally {
      clearInterval(S.solving.timer);
      S.solving = null;
      $("solving").classList.add("hidden");
      $("progressBar").style.width = "0";
    }
  }

  // Make a result the one on show
  function showResult(r, fromCache) {
    S.result = r;
    S.fromCache = fromCache;
    S.pinned = null;
    S.guideStep = 0;
    S.guideDone = new Set();
    S.minimize = r.minimize;
    S.boxes = {};
    renderAll();
  }

  // The right panel with cost, parts, selection and downloads
  function renderInspector() {
    const box = $("inspector");
    const r = S.result;
    if (!r) {
      const spec = S.spec;
      box.innerHTML = `<div class="summary"><div class="price muted">No build</div><p class="muted" style="margin-top:6px">Press Solve to find the cheapest verified build of <span class="mono">${esc(spec.name)}</span> on one 830 point breadboard.</p></div>
        <div class="ins-sec"><h2>Specification</h2><dl class="kv"><dt>Inputs</dt><dd>${esc(spec.inputs.join(" ")) || "none"}</dd><dt>Outputs</dt><dd>${esc(spec.outputs.join(" ")) || "none"}</dd><dt>Rows</dt><dd>${spec.inputs.length <= L.MAX_INPUTS ? rowCount() : "too many"}</dd></dl></div>
        <div class="ins-sec"><h2>Export</h2><div class="exports"><button class="btn" data-export="circuit">Circuit file</button></div></div>`;
      return;
    }
    const length = r.wires.reduce((s, w) => s + w.length, 0);
    const stale = isStale();
    const badges = [
      r.verified ? "<span class=\"badge good\">Verified on the board</span>" : "<span class=\"badge bad\">Not verified</span>",
      r.proven ? "<span class=\"badge good\">Cheapest chips proven</span>" : "",
      S.fromCache ? "<span class=\"badge cache\">Saved build</span>" : "",
      stale ? "<span class=\"badge bad\">Out of date, solve again</span>" : "",
    ].join("");
    const total = r.cost.total || 1;
    const parts = [["Chips", r.cost.chips, "var(--ink)"], ["Wires", r.cost.wires, "var(--ink-3)"], ["Failure risk", r.cost.risk, "var(--select)"]].filter((x) => x[1] > 0);
    const bar = parts.map(([, v, c]) => `<span style="width:${(100 * v) / total}%;background:${c}"></span>`).join("");
    const legend = parts.map(([l, v, c]) => `<i style="background:${c}"></i><span>${l}</span><b>${pkr(v)}</b>`).join("");
    const bom = r.bill.map((b) => `<tr><td class="mono">${esc(b.part)}</td><td>${esc(b.kind)}</td><td class="num">${b.count}</td><td class="num">${pkr(b.price)}</td><td class="num">${pkr(b.count * b.price)}</td></tr>`).join("");
    let sel = "<p class=\"muted\">Click a chip or a wire on the board.</p>";
    if (S.pinned && S.pinned.kind === "chip" && r.chips[S.pinned.index]) {
      const ci = S.pinned.index;
      const pins = chipPins(r, ci);
      const rows = [];
      for (let p = 1; p <= 14; p++) {
        rows.push(`<dt>pin ${p}</dt><dd>${esc(pins[p] || "unused, tied to GND")}</dd>`);
      }
      const slots = r.slots.filter((s) => s.chip === ci).map((s) => `<div>slot ${s.slot + 1}${s.morphed ? ", used as NOT" : ""}, <span class="mono">${esc(driverText(r, r.signals[r.circuit.n_inputs + s.gate].name))}</span></div>`).join("");
      sel = `<div class="sel-card"><div class="title">${esc(r.chips[ci].part)} #${ci + 1}, ${esc(r.chips[ci].kind)}</div><p>Pin 1 in hole <span class="mono">${esc(L.holeName(L.pinHole(r.chips[ci].col, 1)))}</span></p>${slots}<dl class="kv" style="margin-top:8px">${rows.join("")}</dl></div>`;
    } else if (S.pinned && S.pinned.kind === "wire" && r.wires[S.pinned.index]) {
      const w = r.wires[S.pinned.index];
      sel = `<div class="sel-card"><div class="title">Wire on net <span class="mono">${esc(w.net)}</span></div><dl class="kv"><dt>From</dt><dd>${esc(L.holeName(w.a))}</dd><dt>To</dt><dd>${esc(L.holeName(w.b))}</dd><dt>Length</dt><dd>${w.length} holes</dd><dt>Signal</dt><dd>${esc(driverText(r, w.net))}</dd><dt>Row ${S.row}</dt><dd>${L.netValue(r, w.net, S.row)}</dd></dl></div>`;
    }
    box.innerHTML = `<div class="summary"><div class="price">${pkr(r.cost.total)}<small>PKR</small></div>
      <div class="facts"><span>${count(r.chips.length, "chip", "chips")}</span><span>${count(r.circuit.gates.length, "gate", "gates")}</span><span>${r.wires.length} wires</span><span>${length} holes</span></div>
      <div class="badges">${badges}</div></div>
      <div class="ins-sec"><h2>Cost</h2><div class="costbar">${bar}</div><div class="legend">${legend}</div>${r.cost.risk ? "<p class=\"hint\">Risk uses our own failure assumptions.</p>" : ""}</div>
      <div class="ins-sec"><h2>Parts to buy<button class="btn ghost small" data-export="bom">CSV</button></h2><table class="bom"><thead><tr><th>Part</th><th>Gates</th><th class="num">Qty</th><th class="num">Each</th><th class="num">Total</th></tr></thead><tbody>${bom}<tr><td>Jumper</td><td>wire</td><td class="num">${r.wires.length}</td><td></td><td class="num">${pkr(r.cost.wires)}</td></tr></tbody><tfoot><tr><td colspan="4">Total</td><td class="num">${pkr(r.cost.total)}</td></tr></tfoot></table>
      <p class="hint" style="margin-top:8px">Plus ${count(r.spec.inputs.length, "switch", "switches")}, ${count(r.spec.outputs.length, "LED", "LEDs")} and ${count(r.spec.outputs.length, "resistor", "resistors")} of 330 ohm.</p></div>
      <div class="ins-sec"><h2>Selection</h2>${sel}</div>
      <div class="ins-sec"><h2>Export</h2><div class="exports">
        <button class="btn" data-export="circuit">Circuit file</button><button class="btn" data-export="guide">guide.txt</button>
        <button class="btn" data-export="svg">board.svg</button><button class="btn" data-export="stats">stats.txt</button>
        <button class="btn" data-export="bom">Parts CSV</button><button class="btn" data-export="json">Result JSON</button></div></div>
      <div class="ins-sec"><h2>Run</h2><dl class="kv"><dt>Method</dt><dd>${esc(METHOD_NAMES[r.options.gates] || r.options.gates)}</dd><dt>Improve</dt><dd>${esc(r.options.improve)}</dd><dt>Cost</dt><dd>${esc(r.options.mode)}</dd><dt>Limit</dt><dd>${r.options.time} s, seed ${r.options.seed}</dd><dt>Took</dt><dd>${secs(r.seconds)}, ${r.engine === "cpp" ? "C++" : "Python"} engine</dd></dl></div>`;
  }

  // Save one of the files on offer
  function exportFile(kind) {
    const r = S.result;
    const name = S.spec.name;
    const files = {
      circuit: () => download(`${name}.txt`, L.circuitText(S.spec)),
      guide: () => download(`${name}-guide.txt`, r.files["guide.txt"]),
      svg: () => download(`${name}-board.svg`, r.files["board.svg"], "image/svg+xml"),
      stats: () => download(`${name}-stats.txt`, r.files["stats.txt"]),
      bom: () => download(`${name}-parts.csv`, L.billCsv(r), "text/csv"),
      json: () => download(`${name}-result.json`, JSON.stringify(r, null, 2), "application/json"),
    };
    if (kind !== "circuit" && !r) {
      return;
    }
    files[kind]();
  }

  // The chip price table in the settings dialog
  function renderPrices() {
    const info = S.info;
    if (!info) {
      return;
    }
    const prices = S.prices || {};
    const wire = S.wire || info.wire;
    const rows = info.chips.map((c) => `<tr><td class="mono">${esc(c.part)}</td><td>${esc(c.kind)}</td><td class="num"><input type="number" min="0" step="0.5" data-part="${esc(c.part)}" value="${prices[c.part] !== undefined ? prices[c.part] : c.price}"></td></tr>`).join("");
    $("priceTable").innerHTML = `<thead><tr><th>Part</th><th>Gates</th><th class="num">Price PKR</th></tr></thead><tbody>${rows}
      <tr><td>Wire</td><td>per wire</td><td class="num"><input type="number" min="0" step="0.1" data-wire="price_per_wire" value="${wire.price_per_wire}"></td></tr>
      <tr><td>Wire</td><td>per hole of length</td><td class="num"><input type="number" min="0" step="0.01" data-wire="price_per_hole" value="${wire.price_per_hole}"></td></tr></tbody>`;
  }

  // Read the price table back after an edit
  function readPrices() {
    const prices = {};
    let changed = false;
    document.querySelectorAll("#priceTable input[data-part]").forEach((el) => {
      const v = Number(el.value);
      const base = S.info.chips.find((c) => c.part === el.dataset.part).price;
      prices[el.dataset.part] = v;
      if (v !== base) {
        changed = true;
      }
    });
    const wire = Object.assign({}, S.info.wire);
    document.querySelectorAll("#priceTable input[data-wire]").forEach((el) => {
      wire[el.dataset.wire] = Number(el.value);
      if (Number(el.value) !== S.info.wire[el.dataset.wire]) {
        changed = true;
      }
    });
    S.prices = changed ? prices : null;
    S.wire = changed ? wire : null;
    save("bbPrices", S.prices ? { prices, wire } : null);
  }

  // Wire up the settings dialog
  function bindSettings() {
    const dlg = $("settings");
    $("settingsBtn").onclick = () => {
      $("optImprove").value = S.opts.improve;
      $("optMode").value = S.opts.mode;
      $("optTime").value = $("timeSelect").value;
      $("optSeed").value = S.opts.seed;
      $("optMorph").checked = S.opts.morph;
      $("optStrip").checked = S.opts.strip;
      renderPrices();
      dlg.showModal();
    };
    dlg.addEventListener("click", (e) => {
      if (e.target.closest("[data-close]") || e.target === dlg) {
        dlg.close();
      }
    });
    dlg.addEventListener("close", () => {
      S.opts = { improve: $("optImprove").value, mode: $("optMode").value, seed: Math.max(0, Math.round(Number($("optSeed").value) || 0)), morph: $("optMorph").checked, strip: $("optStrip").checked };
      const t = String(Math.max(1, Math.min(600, Math.round(Number($("optTime").value) || 20))));
      if (![...$("timeSelect").options].some((o) => o.value === t)) {
        $("timeSelect").add(new Option(`${t} s`, t));
      }
      $("timeSelect").value = t;
      readPrices();
      save("bbOpts", S.opts);
      status(S.prices ? "Custom chip prices are used for every solve" : "Settings saved");
    });
    $("resetPrices").onclick = () => {
      S.prices = null;
      S.wire = null;
      save("bbPrices", null);
      renderPrices();
    };
  }

  // Keys that work anywhere on the page
  function bindKeys() {
    document.addEventListener("keydown", (e) => {
      if ((e.ctrlKey || e.metaKey) && e.key === "Enter") {
        e.preventDefault();
        solve();
        return;
      }
      const typing = e.target.closest("input, textarea, select, table.tt");
      if (typing || e.ctrlKey || e.metaKey || e.altKey || $("settings").open) {
        return;
      }
      const n = Number(e.key);
      if (n >= 1 && n <= 6) {
        setView(VIEWS[n - 1]);
      } else if (e.key === "[") {
        setRow(S.row - 1);
      } else if (e.key === "]") {
        setRow(S.row + 1);
      } else if (e.key === "f" || e.key === "F") {
        fit();
      } else if (S.view === "guide" && (e.key === "ArrowDown" || e.key === "j")) {
        guideMove(1);
        e.preventDefault();
      } else if (S.view === "guide" && (e.key === "ArrowUp" || e.key === "k")) {
        guideMove(-1);
        e.preventDefault();
      }
    });
  }

  // Wire up every control that does not belong to one view
  function bindAll() {
    $("specTabs").onclick = (e) => {
      const b = e.target.closest("button[data-pane]");
      if (b) {
        setPane(b.dataset.pane);
      }
    };
    $("viewTabs").onclick = (e) => {
      const b = e.target.closest("button[data-view]");
      if (b) {
        setView(b.dataset.view);
      }
    };
    $("solveBtn").onclick = solve;
    $("cancelBtn").onclick = () => S.solving && S.solving.controller.abort();
    $("fitBtn").onclick = fit;
    $("labelsToggle").onchange = renderView;
    $("themeBtn").onclick = () => {
      const dark = document.documentElement.dataset.theme !== "dark";
      document.documentElement.dataset.theme = dark ? "dark" : "light";
      try {
        localStorage.setItem("bbTheme", dark ? "dark" : "light");
      } catch (e) {
        return;
      }
    };
    $("circuitName").onchange = () => {
      const name = $("circuitName").value.trim().replace(/[^A-Za-z0-9_]+/g, "_") || "my_circuit";
      $("circuitName").value = name;
      S.spec = Object.assign({}, S.spec, { name });
      renderMeters();
    };
    $("exprEditor").addEventListener("input", () => {
      clearTimeout(onExprInput.timer);
      onExprInput.timer = setTimeout(onExprInput, 250);
    });
    $("libList").onclick = (e) => {
      const b = e.target.closest("[data-id]");
      if (b) {
        openLibrary(b.dataset.id);
      }
    };
    $("probe").onclick = (e) => {
      const flip = e.target.closest("[data-flip]");
      const step = e.target.closest("[data-step]");
      if (flip) {
        flipInput(Number(flip.dataset.flip));
      } else if (step) {
        setRow(S.row + Number(step.dataset.step));
      } else if (e.target.id === "playBtn") {
        togglePlay();
      }
    };
    $("inspector").onclick = (e) => {
      const b = e.target.closest("[data-export]");
      if (b) {
        exportFile(b.dataset.export);
      }
    };
    $("view-guide").addEventListener("click", (e) => {
      const done = e.target.closest("[data-done]");
      if (done) {
        const i = Number(done.dataset.done);
        if (done.checked) {
          S.guideDone.add(i);
        } else {
          S.guideDone.delete(i);
        }
        renderGuide();
        return;
      }
      const mv = e.target.closest("[data-move]");
      if (mv) {
        guideMove(Number(mv.dataset.move));
        return;
      }
      const li = e.target.closest("li[data-step]");
      if (li) {
        S.guideStep = Number(li.dataset.step);
        renderGuide();
      }
    });
    $("view-compare").addEventListener("click", (e) => {
      if (e.target.id === "cmpRun") {
        runCompare();
        return;
      }
      const row = e.target.closest("tr[data-run]");
      if (row) {
        const x = S.compare[Number(row.dataset.run)];
        showResult(x.r, false);
        setView("board");
        status(`Showing the ${METHOD_NAMES[x.method]} build`);
      }
    });
    $("view-compare").addEventListener("change", (e) => {
      if (e.target.dataset.m) {
        $("view-compare").dataset.picks = [...$("view-compare").querySelectorAll("input[data-m]:checked")].map((x) => x.dataset.m).join(",");
      }
    });
    const colourTools = document.createElement("select");
    colourTools.id = "wireColour";
    colourTools.setAttribute("aria-label", "Wire colour");
    colourTools.innerHTML = "<option value=\"net\">Colour wires by net</option><option value=\"logic\">Colour wires by logic level</option>";
    colourTools.style.height = "26px";
    colourTools.onchange = () => {
      S.wireColour = colourTools.value;
      renderView();
    };
    $("zoomTools").prepend(colourTools);
    bindTable();
    bindCombine();
    bindSettings();
    bindKeys();
  }

  // Load the engine facts, the library and the saved builds, then draw the page
  async function start() {
    bindAll();
    S.opts = Object.assign(S.opts, load("bbOpts", {}));
    const saved = load("bbPrices", null);
    if (saved) {
      S.prices = saved.prices;
      S.wire = saved.wire;
    }
    setSpec(S.spec, "init");
    setView("board");
    try {
      const info = await call("GET", "/api/info");
      S.info = info.data;
      const engine = S.info.engine === "cpp" ? "C++ engine" : "Python engine";
      $("engine").className = "engine";
      $("engine").querySelector("span").textContent = engine;
      document.title = `Breadboard Studio, ${engine}`;
      const lib = await call("GET", "/api/library");
      S.library = lib.data;
      renderLibrary();
      renderCombine();
      status(`Connected to the ${engine}, ${S.library.length} test circuits loaded`);
      await Promise.all(S.library.filter((x) => x.cached).map(async (x) => {
        const res = await call("GET", `/api/cached?id=${encodeURIComponent(x.id)}`);
        if (res.status === 200) {
          S.cache[x.id] = res.data;
        }
      }));
      renderLibrary();
      if (S.library.length && !S.result) {
        setPane("library");
        openLibrary(S.library.find((x) => x.id === "full_adder") ? "full_adder" : S.library[0].id);
      }
    } catch (e) {
      $("engine").querySelector("span").textContent = "Engine offline";
      status("Cannot reach the engine, start it with python -m bbopt studio or bbopt studio");
    }
  }

  start();
})();
