// Breadboard Studio page, talks to the engine over the JSON API
(function () {
  "use strict";

  const L = window.Logic;
  const $ = (id) => document.getElementById(id);
  const PALETTE = ["#2f6fdb", "#8e44ad", "#00897b", "#c2185b", "#6d4c41", "#3949ab", "#ef6c00", "#0097a7", "#7cb342", "#5e35b1"];
  const LOOP_COLOURS = ["#0a84ff", "#30b94d", "#ff3b30", "#a855f7", "#f59e0b", "#06b6d4", "#ec4899", "#84cc16"];
  const VIEWS = ["board", "guide", "schematic", "table", "kmap", "search", "compare", "combine"];
  const VIEW_INFO = {
    board: ["Breadboard", "Every chip and wire where it goes on one 830 point breadboard. Click a chip or wire to see what it does, flip the switches below to test it"],
    guide: ["Build steps", "Follow these steps on your own breadboard, one wire at a time"],
    schematic: ["Gate diagram", "The gates that were chosen and which chip each one sits on"],
    table: ["Truth table", "What each output should be for every input, you can edit it here"],
    kmap: ["Karnaugh maps", "The loops used to find the simplest form of each output"],
    search: ["How it was found", "Every stage of the search, from minimising to placing and wiring"],
    compare: ["Compare methods", "Run several methods on the same function and compare their cost"],
    combine: ["Combine examples", "Put several examples on one board"],
  };
  const HELP = {
    board: ["Reading the breadboard", "Every chip and jumper sits exactly where it goes on one 830 point breadboard. The coloured wires carry one signal each, the same colours as the gate diagram. Flip the switches in the bar below and the wires that carry a 1 light up.", "Click a chip to see what sits on each of its 14 pins, or click a wire to see where it starts and ends."],
    guide: ["Building it yourself", "The steps go in the order a person would build it, chips first, then power, then every signal wire. The board highlights the holes for the step you are on.", "Tick a step in the list on the right when it is done, or use the arrow keys to move through them."],
    schematic: ["Reading the gate diagram", "These are the standard gate symbols. Signals flow from the inputs on the left to the outputs on the right. Each wire keeps the colour it has on the breadboard, and wires that carry a 1 for the inputs below glow.", "The small label under each gate names the chip and the slot it uses, so you can find it on the board."],
    table: ["The truth table", "One row for every combination of the inputs, with what each output should be. Click an output cell to switch it between 0, 1 and x, or select it and type. Arrow keys move, and you can paste a column from a spreadsheet.", "Mark a row x when you do not care about it. The search can then pick whichever value gives the cheaper circuit."],
    waveform: ["The waveform", "Every row of the table drawn as signals over time, inputs in blue and outputs in green. It is how a logic analyser would show the circuit stepping through every input.", "Look for outputs that change at the same moments, they often share gates."],
    kmap: ["The Karnaugh map", "The truth table folded into a grid where neighbouring cells differ by one input. Each loop of 1s, 2s, 4s or 8s becomes one product term, and bigger loops mean fewer inputs in that term.", "The edges wrap around, so a loop can leave one side and come back on the other. Try the wrap view to see it."],
    kmap_panel: ["What the map tells you", "The canonical form lists every row that is 1. The minimal cover is the fewest loops that cover every 1, and the prime implicants are every loop that cannot grow any bigger.", "When two covers cost the same, the search tries both and keeps the one that needs fewer chips."],
    search: ["How the build was found", "Each stage on the left is one step of the search, from minimising the function to choosing gates, placing chips and routing wires. The numbers show how much work each stage did.", "Click a step at the top to jump straight to it."],
    compare: ["Comparing methods", "Runs several gate methods on the same function so you can see what each one costs in chips and wire.", "Best already runs most of these and keeps the cheapest, this view shows you why it won."],
    combine: ["Combining examples", "Puts several examples on one breadboard. Inputs with the same name share one switch.", "Rename outputs that clash, and untick outputs you do not need to save chips."],
    result: ["The result", "The cheapest build that was found, checked on every input. The price adds up the chips, the jumper wire and a small cost for the chance of a loose wire.", "Click any chip or wire on the board to see its details here."],
  };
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
    glow: false,
    chipLevel: false,
    boxes: {},
  };

  // Small functions to try from an empty board
  const TRIES = [["Majority", "A B + B C + A C"], ["Odd parity", "A ^ B ^ C"], ["Half adder", "S = A ^ B; C = A B"], ["From minterms", "inputs A B C; F = m(1,2,5,7) + d(0)"]];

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
  function toast(text, isError, isGood) {
    const t = $("toast");
    t.textContent = text;
    t.className = "toast show" + (isError ? " err" : "") + (isGood ? " good" : "");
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
      $("formula").value = formulaText(spec);
    }
    renderMeters();
    scheduleParse();
    renderInspector();
    renderProbe();
    renderButtons();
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
        renderLive();
        return;
      }
      const key = specKey(S.spec);
      try {
        const { status: code, data } = await call("POST", "/api/parse", L.circuitText(S.spec));
        if (code === 200 && key === specKey(S.spec)) {
          S.minimize = data.minimize;
          renderLive();
          if (S.view === "kmap") {
            renderView();
          }
        }
      } catch (e) {
        S.minimize = null;
      }
    }, 250);
  }

  // The spec as one line for the formula bar
  function formulaText(spec) {
    if (spec.outputs.every((o) => !spec.exprs[o] && !(spec.on[o] || []).length)) {
      return "";
    }
    const lines = L.definitionsText(spec).trim().split("\n");
    const sorted = [...spec.inputs].sort((a, b) => a.localeCompare(b, undefined, { numeric: true }));
    // Keep the inputs line when a name like EN would otherwise be read as E and N
    const plain = spec.outputs.every((o) => spec.exprs[o]) && sorted.join(" ") === spec.inputs.join(" ") && !spec.inputs.some((i) => /^[A-Z]{2,6}$/.test(i));
    return (plain ? lines.slice(1) : lines).join("; ");
  }

  // Read the formula bar into the definitions the parser knows
  function onFormulaInput() {
    const text = $("formula").value.trim();
    if (S.libraryId) {
      S.libraryId = null;
      S.spec = Object.assign({}, S.spec, { name: "my_circuit" });
      $("circuitName").value = "my_circuit";
      renderLibrary();
    }
    if (!text) {
      $("exprMsgs").innerHTML = "";
      $("live").innerHTML = "";
      return;
    }
    const lines = text.split(/[;\n]+/).map((x) => x.trim()).filter(Boolean).map((x) => (L.isDefinition(x) || /^(inputs|name)\b/i.test(x) ? x : `F = ${x}`));
    $("exprEditor").value = lines.join("\n");
    onExprInput();
  }

  // The formula of each output as the built circuit computes it, with every gate written out in place of its n name
  function circuitFormulas(r) {
    const c = r.circuit;
    const n = c.n_inputs;
    // Binding strength, a bigger number binds tighter, and the text of each signal in the circuit
    const BIND = { OR: 1, XOR: 2, AND: 3, atom: 5 };
    const cache = {};
    const wrap = (t, need) => (t.bind < need ? `(${t.text})` : t.text);
    function build(sid) {
      if (sid === -1 || sid === -2) {
        return { text: sid === -1 ? "0" : "1", bind: BIND.atom };
      }
      if (cache[sid]) {
        return cache[sid];
      }
      let out;
      if (sid < n) {
        out = { text: r.signals[sid].name, bind: BIND.atom };
      } else {
        const g = c.gates[sid - n];
        const a = build(g.a);
        const b = g.b === null || g.b === undefined ? null : build(g.b);
        if (g.kind === "NOT") {
          out = { text: `${wrap(a, BIND.atom)}'`, bind: BIND.atom };
        } else if (g.kind === "AND") {
          out = { text: `${wrap(a, BIND.AND)} ${wrap(b, BIND.AND)}`, bind: BIND.AND };
        } else if (g.kind === "OR") {
          out = { text: `${wrap(a, BIND.OR)} + ${wrap(b, BIND.OR)}`, bind: BIND.OR };
        } else if (g.kind === "XOR") {
          out = { text: `${wrap(a, BIND.XOR)} \u2295 ${wrap(b, BIND.XOR)}`, bind: BIND.XOR };
        } else if (g.kind === "NAND") {
          out = { text: `(${wrap(a, BIND.AND)} ${wrap(b, BIND.AND)})'`, bind: BIND.atom };
        } else {
          out = { text: `(${wrap(a, BIND.OR)} + ${wrap(b, BIND.OR)})'`, bind: BIND.atom };
        }
      }
      cache[sid] = out;
      return out;
    }
    return S.spec.outputs.filter((o) => r.circuit.outputs[o] !== undefined).map((o) => ({ name: o, text: build(r.circuit.outputs[o]).text }));
  }

  // The simplest form of each output, shown as soon as the function is known, or the formula the built circuit uses
  function renderLive() {
    const box = $("live");
    const m = S.minimize;
    const modes = $("liveMode");
    const built = Boolean(S.result) && !isStale() && !L.specProblems(S.spec).length;
    modes.style.display = built ? "" : "none";
    if (!built) {
      S.liveMode = "sop";
    }
    modes.querySelectorAll("button").forEach((b) => b.classList.toggle("on", b.dataset.m === (S.liveMode || "sop")));
    if (!m || L.specProblems(S.spec).length || !$("formula").value.trim()) {
      box.innerHTML = "";
      return;
    }
    let results;
    if (built && S.liveMode === "circuit") {
      results = circuitFormulas(S.result);
    } else {
      results = S.spec.outputs.filter((o) => m[o]).map((o) => {
        const cover = m[o].cover;
        return { name: o, text: cover.length ? cover.map((t) => L.termText(t, S.spec.inputs)).join(" + ") : "0" };
      });
    }
    const lines = results.map((x) => `<span class="chip"><span class="o">${esc(x.name)}</span> = ${esc(x.text)}<button class="chip-copy" data-copy="${esc(`${x.name} = ${x.text}`)}" title="Copy" aria-label="Copy ${esc(x.name)}"><svg viewBox="0 0 24 24"><rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15V5a2 2 0 0 1 2-2h10"/></svg></button></span>`).join("");
    box.innerHTML = lines ? `<span class="live-k">Simplest</span>${lines}` : "";
    S.liveResults = results;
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

  // Keep the build button and its neighbour in step with the result
  function renderButtons() {
    const fresh = Boolean(S.result) && !isStale();
    $("solveBtn").classList.toggle("busy", Boolean(S.solving));
    $("solveLabel").textContent = S.solving ? "Building" : "Build";
    $("solveBtn").classList.toggle("ready", !fresh && !S.solving && !L.specProblems(S.spec).length);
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
    html += "<th class=\"mt\">Minterm</th></tr></thead><tbody>";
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
      html += `<td class="mt">m${r}</td></tr>`;
    }
    t.innerHTML = html + "</tbody>";
    t.tabIndex = 0;
    renderNotation();
    renderWave();
  }

  // Every row of the table drawn as square waves, inputs first and outputs after
  function renderWave() {
    const box = $("wave");
    const spec = S.spec;
    const n = spec.inputs.length;
    if (n < 1 || n > L.MAX_INPUTS) {
      box.innerHTML = "";
      return;
    }
    const rows = 1 << n;
    const lanes = spec.inputs.map((x, i) => [x, (r) => L.bit(r, i, n), false]).concat(spec.outputs.map((o) => [o, (r) => L.cellValue(spec, o, r), true]));
    // Drawn at the real pixel size of the panel, so text and lines never stretch
    const W = Math.max(320, (box.clientWidth || 640) - 2);
    const left = 70;
    const laneH = Math.max(46, Math.min(90, ((box.clientHeight || 540) - 24) / lanes.length));
    const step = (W - left - 10) / rows;
    const out = [];
    for (let r = 0; r <= rows; r++) {
      out.push(`<line x1="${left + r * step}" y1="0" x2="${left + r * step}" y2="${lanes.length * laneH}" stroke="var(--rule-2)"/>`);
    }
    lanes.forEach(([name, value, isOut], li) => {
      const hi = li * laneH + laneH * 0.22;
      const lo = li * laneH + laneH * 0.78;
      let d = "";
      for (let r = 0; r < rows; r++) {
        const v = value(r);
        const y = v === 1 ? hi : v === "x" ? (hi + lo) / 2 : lo;
        d += `${r === 0 ? "M" : "L"}${left + r * step},${y} L${left + (r + 1) * step},${y} `;
      }
      const colour = isOut ? "var(--good)" : "var(--accent)";
      out.push(`<text x="12" y="${(hi + lo) / 2 + 4}" font-size="13" font-weight="600" fill="${isOut ? "var(--good)" : "var(--ink)"}" font-family="var(--ui)">${esc(name)}</text>`);
      out.push(`<path d="${d}" fill="none" stroke="${colour}" stroke-width="2"/>`);
    });
    box.innerHTML = fixVars(`<svg viewBox="0 0 ${W} ${lanes.length * laneH}" width="${W}" height="${lanes.length * laneH}" style="display:block">${out.join("")}</svg>`);
    // Draw again when the panel changes size, like in full screen
    if (!box.dataset.watch && window.ResizeObserver) {
      box.dataset.watch = "1";
      let last = box.clientWidth;
      new ResizeObserver(() => {
        if (Math.abs(box.clientWidth - last) > 8) {
          last = box.clientWidth;
          renderWave();
        }
      }).observe(box);
    }
  }

  // Minterm notation under the table
  function renderNotation() {
    const spec = S.spec;
    // One line for each output, the minterms and then the formula, the line slides sideways when it is long
    $("ttNotation").innerHTML = spec.outputs.map((o) => {
      const terms = L.termNotation(spec, o);
      const text = spec.exprs[o] || "";
      return `<div class="nt-line" title="${esc(`${o} = ${terms}${text ? `   ${text}` : ""}`)}"><b>${esc(o)}</b><span class="nt-m">${esc(terms)}</span>${text ? `<span class="nt-e">${esc(text)}</span>` : ""}</div>`;
    }).join("");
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
    renderWave();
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
      $("live").innerHTML = "";
      // Show the part with the mistake and mark the spot, so it is clear where to look
      const lines = $("exprEditor").value.split("\n");
      box.innerHTML = errors.map((e) => {
        const src = e.line ? lines[e.line - 1] || "" : "";
        const at = Math.min(Math.max(0, e.col || 0), src.length);
        const spot = src ? `<code class="err-at">${esc(src.slice(0, at))}<mark>${esc(src.slice(at, at + 1) || " ")}</mark>${esc(src.slice(at + 1))}</code>` : "";
        return `<div class="msg err"><span>${e.line && lines.length > 1 ? `Part ${e.line}` : "Check"}</span><span>${esc(e.message)}</span>${spot}</div>`;
      }).join("");
      return;
    }
    box.innerHTML = "";
    setSpec(spec, "expr");
  }

  // The list of test circuits with their saved best builds
  function renderLibrary() {
    const q = ($("libFilter") ? $("libFilter").value : "").trim().toLowerCase();
    const items = S.library.filter((x) => !q || `${x.id} ${x.title} ${x.spec.inputs.join(" ")} ${x.spec.outputs.join(" ")}`.toLowerCase().includes(q));
    $("libList").innerHTML = items.map((x) => {
      const c = S.cache[x.id];
      const parts = x.title.split(", ");
      const name = parts.shift();
      const what = parts.join(", ");
      const pins = (list, k) => list.map((v) => `<span class="pin ${k}">${esc(v)}</span>`).join("");
      const foot = c ? `<span class="li-chips">${count(c.chips.length, "chip", "chips")}, ${c.wires.length} wires</span><b>${pkr(c.cost.total)} <small>PKR</small></b>` : `<span class="li-chips">${x.cached ? "Loading" : "Not built yet"}</span>`;
      return `<button class="lib-item${S.libraryId === x.id ? " active" : ""}" data-id="${esc(x.id)}">
        <span class="t">${esc(name)}</span>
        <span class="d">${esc((what || x.id).replace(/^./, (ch) => ch.toUpperCase()))}</span>
        <span class="io">${pins(x.spec.inputs, "i")}<span class="arrow">&rarr;</span>${pins(x.spec.outputs, "o")}</span>
        <span class="li-foot">${foot}</span></button>`;
    }).join("") || "<p class=\"muted\">No example matches that.</p>";
  }

  // Open one library circuit and its saved build
  function openLibrary(id) {
    const item = S.library.find((x) => x.id === id);
    if ($("examples").open) {
      $("examples").close();
    }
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
      status(`Opened ${id}, press Build circuit to build it`);
    }
    renderLibrary();
  }

  // The block editor for combining test circuits
  function renderCombine() {
    const pins = (list, k) => list.map((v) => `<span class="pin ${k}">${esc(v)}</span>`).join("");
    const nice = (x) => x.title.split(", ")[0];
    // The textbook K map problems are left out, they are exercises and not parts to combine
    $("combinePicks").innerHTML = S.library.filter((x) => !x.id.startsWith("kmap_")).map((x) => `<button class="cmb-pick" data-add="${esc(x.id)}" title="${esc(x.title)}"><span class="t">${esc(nice(x))}</span><span class="plus">+</span><span class="io">${pins(x.spec.inputs, "i")}<span class="arrow">&rarr;</span>${pins(x.spec.outputs, "o")}</span></button>`).join("");
    $("combineBlocks").innerHTML = S.combine.map((b, bi) => {
      const item = S.library.find((x) => x.id === b.id);
      const ins = item.spec.inputs.map((i) => `<span class="map-pin"><span class="pin i">${esc(i)}</span><span class="arrow">&rarr;</span><input data-b="${bi}" data-in="${esc(i)}" value="${esc(b.inputs[i] || i)}" spellcheck="false" aria-label="Shared name for ${esc(i)}"></span>`).join("");
      const outs = item.spec.outputs.map((o) => `<span class="map-pin${b.skip[o] ? " off" : ""}"><label class="keep" title="Keep this output"><input type="checkbox" data-b="${bi}" data-keep="${esc(o)}" ${b.skip[o] ? "" : "checked"}><span class="pin o">${esc(o)}</span></label><span class="arrow">&rarr;</span><input data-b="${bi}" data-out="${esc(o)}" value="${esc(b.outputs[o] || o)}" spellcheck="false" aria-label="New name for ${esc(o)}"></span>`).join("");
      return `<div class="block"><div class="block-head"><b>${esc(nice(item))}</b><span class="sub">${esc(item.id)}</span><span class="spacer"></span><button class="btn ghost small" data-remove="${bi}">Remove</button></div>
        <div class="map-sec"><span class="k">Inputs</span><div class="map-row">${ins}</div><span class="hint-s">Give two inputs the same name to share one switch</span></div>
        <div class="map-sec"><span class="k">Outputs</span><div class="map-row">${outs}</div><span class="hint-s">Click an output to leave it out, rename it if it clashes</span></div></div>`;
    }).join("") || "<div class=\"cmb-empty\">Nothing yet. Pick two or more examples above to put them on one board.</div>";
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
    $("combinePicks").addEventListener("click", (e) => {
      const pick = e.target.closest("[data-add]");
      if (!pick) {
        return;
      }
      const id = pick.dataset.add;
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
        el.closest(".map-pin").classList.toggle("off", !el.checked);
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
      toast(`Combination ready, ${spec.inputs.length} inputs and ${spec.outputs.length} outputs. Press Build circuit to build it`);
    });
  }

  // Pick a different view in the centre
  function setView(view) {
    S.view = view;
    document.querySelectorAll("#viewTabs button").forEach((b) => b.setAttribute("aria-selected", String(b.dataset.view === view)));
    for (const v of VIEWS) {
      $(`view-${v}`).classList.toggle("hidden", v !== view);
    }
    $("zoomTools").classList.toggle("hidden", !["board", "schematic"].includes(view));
    $("zoomControls").classList.toggle("hidden", !["board", "schematic"].includes(view));
    $("app").dataset.view = view;
    // Nothing from the build steps stays behind in another view, the steps panel is drawn again only in its own view
    if (view !== "guide") {
      $("view-guide").innerHTML = "";
    }
    $("inspector").innerHTML = "";
    if (view !== "kmap" && window.KMapView) {
      KMapView.stop();
    }
    $("viewTitle").textContent = VIEW_INFO[view][0];
    $("viewHelp").dataset.help = view;
    $("probe").classList.toggle("hidden", !["board", "schematic", "table"].includes(view));
    renderView();
    renderInspector();
  }

  // A small help card under a question mark button, like a note in the margin
  function showHelp(btn) {
    const open = document.querySelector(".help-pop");
    const same = open && open.dataset.for === btn.dataset.help;
    closeHelp();
    const note = HELP[btn.dataset.help];
    if (same || !note) {
      return;
    }
    const pop = document.createElement("div");
    pop.className = "help-pop";
    pop.dataset.for = btn.dataset.help;
    pop.setAttribute("role", "dialog");
    pop.innerHTML = `<div class="hp-head"><b>${esc(note[0])}</b><button class="hp-x" aria-label="Close">&times;</button></div><p>${esc(note[1])}</p><div class="hp-tip"><b>Tip</b> ${esc(note[2])}</div>`;
    document.body.appendChild(pop);
    const a = btn.getBoundingClientRect();
    const b = pop.getBoundingClientRect();
    let top = a.bottom + 8;
    let left = a.left - 12;
    if (top + b.height > innerHeight - 8) {
      top = a.top - b.height - 8;
    }
    if (left + b.width > innerWidth - 16) {
      left = innerWidth - b.width - 16;
    }
    pop.style.top = `${Math.max(8, top)}px`;
    pop.style.left = `${Math.max(16, left)}px`;
  }

  // Remove the help card if one is showing
  function closeHelp() {
    const open = document.querySelector(".help-pop");
    if (open) {
      open.remove();
    }
  }

  // Draw the view that is showing
  function renderView() {
    const draw = { board: renderBoardView, schematic: renderSchematic, kmap: renderKmaps, search: renderSearch, guide: renderGuide, compare: renderCompare, table: paintCells, combine: renderCombine };
    draw[S.view]();
  }

  // Redraw everything that depends on the result
  function renderAll() {
    renderLive();
    renderView();
    renderInspector();
    renderProbe();
    renderButtons();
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
    // The lanes outside the outer rails sit half a step beyond them
    if (row === "top.5") {
      return hy(ROWS[0]) - P / 2;
    }
    if (row.endsWith(".5")) {
      const base = row.slice(0, -2);
      const next = ROWS[ROWS.indexOf(base) + 1];
      if (next === undefined) {
        return hy(base) + P / 2;
      }
      return (hy(base) + hy(next)) / 2;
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
    out.push(`<svg class="board-svg" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" data-w="${W}" data-h="${H}" data-fit="${fitX} 0 ${fitW} ${H}" data-content="${MX - 30} ${MY - 30} ${W - 2 * MX + 60} ${H - 2 * MY + 60}">`);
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
      if (opt.names !== false) {
        out.push(`<text x="${(x0 + x1) / 2}" y="${(y0 + y1) / 2 + 3.5}" font-size="10.5" fill="#e9edf2" text-anchor="middle" font-family="var(--mono)" font-weight="600" pointer-events="none">${esc(c.part)} #${ci + 1}</text>`);
      }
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
      if (live && S.glow) {
        out.push(`<polyline class="wire-glow" points="${pts}" stroke="var(--high)" stroke-width="8" pointer-events="none"/>`);
      }
      out.push(`<polyline class="wire${live}${focus}" data-net="${esc(w.net)}" points="${pts}" stroke="${colour}" stroke-width="3"/>`);
      for (const h of [w.a, w.b]) {
        out.push(`<circle cx="${hx(h[1])}" cy="${hy(h[0])}" r="2.6" fill="${colour}" pointer-events="none"/>`);
      }
      out.push(`<polyline class="wire-hit" data-wire="${wi}" data-net="${esc(w.net)}" points="${pts}"/>`);
    });
    for (const x of r.io) {
      const cx = hx(x.hole[1]);
      const cy = hy(x.hole[0]);
      // Switches and LEDs point away from the centre gap, so they sit over the edge of the board and not over the wires
      const s = cy < (hy("e") + hy("f")) / 2 ? -1 : 1;
      if (x.kind === "switch") {
        const i = r.spec.inputs.indexOf(x.name);
        const on = L.bit(S.row, i, n);
        const top = s < 0 ? cy - 26 : cy + 13;
        out.push(`<g class="switch" data-input="${i}" tabindex="0" role="switch" aria-checked="${on ? "true" : "false"}" aria-label="Switch ${esc(x.name)}">`);
        out.push(`<line x1="${cx}" y1="${cy + s * 13}" x2="${cx}" y2="${cy}" stroke="var(--ink-2)" stroke-width="1.4"/>`);
        out.push(`<rect class="sw-body" x="${cx - 7.5}" y="${top}" width="15" height="13" rx="6.5" fill="${on ? "var(--high)" : "var(--panel)"}" stroke="var(--ink-2)" stroke-width="1.2"/>`);
        out.push(`<circle cx="${on ? cx + 2.4 : cx - 2.4}" cy="${top + 6.5}" r="3.8" fill="${on ? "#fff" : "var(--ink-2)"}"/>`);
        out.push(`<text x="${cx}" y="${s < 0 ? cy - 30 : cy + 38}" font-size="10.5" fill="var(--ink)" text-anchor="middle" font-family="var(--mono)" font-weight="600">${esc(x.name)}</text>`);
        out.push(`<circle cx="${cx}" cy="${cy}" r="3" fill="var(--ink-2)"/></g>`);
      } else {
        const v = L.outputValue(r, x.name, S.row);
        const lit = v ? `fill="var(--led)" filter="url(#glow)"` : `fill="var(--panel)"`;
        out.push(`<g class="led-g" data-led="${esc(x.name)}"><line x1="${cx}" y1="${cy}" x2="${cx}" y2="${cy + s * 16}" stroke="var(--ink-2)" stroke-width="1.4"/>`);
        out.push(`<circle cx="${cx}" cy="${cy + s * 22}" r="7" ${lit} stroke="var(--led)" stroke-width="1.6"/>`);
        out.push(`<text x="${cx}" y="${s > 0 ? cy + 44 : cy - 34}" font-size="10.5" fill="var(--ink)" text-anchor="middle" font-family="var(--mono)" font-weight="600">${esc(x.name)}</text>`);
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
    // The part of the drawing that must stay in view, the whole board or the whole diagram
    const [cx, cy, cw, ch] = svg.dataset.content ? svg.dataset.content.split(" ").map(Number) : [0, 0, W, H];
    // The smallest zoom shows all of the content with a little room around it, like Mantiq's circuit zoom
    const fitScale = (rect) => Math.min(rect.width / (cw / 0.9), rect.height / (ch / 0.9));
    // Keep the view inside the content, and centred once all of it fits
    const keepInside = () => {
      const rect = svg.getBoundingClientRect();
      if (!rect.width || !rect.height) {
        return;
      }
      const scale = Math.min(rect.width / box.w, rect.height / box.h);
      const floor = fitScale(rect);
      if (scale < floor) {
        const k = scale / floor;
        const midX = box.x + box.w / 2;
        const midY = box.y + box.h / 2;
        box.w *= k;
        box.h *= k;
        box.x = midX - box.w / 2;
        box.y = midY - box.h / 2;
      }
      const seeW = rect.width / Math.max(scale, floor);
      const seeH = rect.height / Math.max(scale, floor);
      let midX = box.x + box.w / 2;
      let midY = box.y + box.h / 2;
      // A little room is allowed past the edge of the content, so the drawing never sticks to the border of the box
      const roomX = seeW * 0.08;
      const roomY = seeH * 0.08;
      midX = seeW >= cw ? cx + cw / 2 : Math.max(cx + seeW / 2 - roomX, Math.min(cx + cw - seeW / 2 + roomX, midX));
      midY = seeH >= ch ? cy + ch / 2 : Math.max(cy + seeH / 2 - roomY, Math.min(cy + ch - seeH / 2 + roomY, midY));
      box.x = midX - box.w / 2;
      box.y = midY - box.h / 2;
    };
    const apply = () => {
      keepInside();
      svg.setAttribute("viewBox", `${box.x} ${box.y} ${box.w} ${box.h}`);
    };
    apply();
    // Zoom about a point of the screen, f above 1 zooms out and below 1 zooms in
    const zoomAt = (clientX, clientY, f) => {
      const rect = svg.getBoundingClientRect();
      const scale = Math.min(rect.width / box.w, rect.height / box.h);
      const px = box.x + (clientX - rect.left - (rect.width - box.w * scale) / 2) / scale;
      const py = box.y + (clientY - rect.top - (rect.height - box.h * scale) / 2) / scale;
      const nw = Math.max(W * 0.12, Math.min(box.w * scale / fitScale(rect), box.w * f));
      const k = nw / box.w;
      box.x = px - (px - box.x) * k;
      box.y = py - (py - box.y) * k;
      box.w = nw;
      box.h = box.h * k;
      apply();
    };
    // The plus and minus buttons zoom about the middle of the view
    host.zoomBy = (f) => {
      const rect = svg.getBoundingClientRect();
      zoomAt(rect.left + rect.width / 2, rect.top + rect.height / 2, f);
    };
    host.onwheel = (e) => {
      e.preventDefault();
      // A pinch on a trackpad arrives as a wheel with the control key down, it sends small steps
      zoomAt(e.clientX, e.clientY, Math.exp(e.deltaY * (e.ctrlKey ? 0.01 : 0.0015)));
    };
    // One finger or the mouse pans, two fingers pinch
    const pointers = new Map();
    let pinch = 0;
    let drag = null;
    host.onpointerdown = (e) => {
      if (e.target.closest(".switch, .chip-g, .wire-hit")) {
        return;
      }
      pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      host.setPointerCapture(e.pointerId);
      if (pointers.size === 2) {
        const [a, b] = Array.from(pointers.values());
        pinch = Math.hypot(a.x - b.x, a.y - b.y);
        drag = null;
      } else {
        drag = { x: e.clientX, y: e.clientY, bx: box.x, by: box.y };
        host.classList.add("dragging");
      }
    };
    host.onpointermove = (e) => {
      if (!pointers.has(e.pointerId)) {
        return;
      }
      pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      if (pointers.size === 2 && pinch > 0) {
        const [a, b] = Array.from(pointers.values());
        const dist = Math.hypot(a.x - b.x, a.y - b.y);
        if (dist > 0) {
          zoomAt((a.x + b.x) / 2, (a.y + b.y) / 2, pinch / dist);
          pinch = dist;
        }
        return;
      }
      if (!drag) {
        return;
      }
      const rect = svg.getBoundingClientRect();
      const scale = Math.min(rect.width / box.w, rect.height / box.h);
      box.x = drag.bx - (e.clientX - drag.x) / scale;
      box.y = drag.by - (e.clientY - drag.y) / scale;
      apply();
    };
    host.onpointerup = host.onpointercancel = (e) => {
      pointers.delete(e.pointerId);
      pinch = 0;
      drag = null;
      // A finger left after a pinch carries on panning from where it is
      if (pointers.size === 1) {
        const [left] = Array.from(pointers.values());
        drag = { x: left.x, y: left.y, bx: box.x, by: box.y };
      } else {
        host.classList.remove("dragging");
      }
    };
  }

  // Save the board or the gate diagram as a PNG picture, with every style written into the drawing
  function saveImage() {
    const host = $(S.view === "board" ? "boardHost" : "schemHost");
    const svg = host && host.querySelector("svg");
    if (!svg) {
      return;
    }
    const copy = svg.cloneNode(true);
    const props = ["fill", "stroke", "stroke-width", "stroke-dasharray", "stroke-linecap", "stroke-linejoin", "opacity", "fill-opacity", "font-family", "font-size", "font-weight", "paint-order", "display", "filter"];
    const from = svg.querySelectorAll("*");
    copy.querySelectorAll("*").forEach((el, i) => {
      const cs = getComputedStyle(from[i]);
      el.setAttribute("style", props.map((k) => `${k}:${cs.getPropertyValue(k)}`).join(";"));
    });
    const [x, y, w, h] = (svg.dataset.fit || `0 0 ${svg.dataset.w} ${svg.dataset.h}`).split(" ").map(Number);
    copy.setAttribute("viewBox", `${x} ${y} ${w} ${h}`);
    copy.setAttribute("width", w);
    copy.setAttribute("height", h);
    const bg = getComputedStyle(document.body).getPropertyValue("--panel").trim() || "#fff";
    copy.insertAdjacentHTML("afterbegin", `<rect x="${x}" y="${y}" width="${w}" height="${h}" fill="${bg}"/>`);
    const url = URL.createObjectURL(new Blob([new XMLSerializer().serializeToString(copy)], { type: "image/svg+xml" }));
    const img = new Image();
    img.onload = () => {
      const scale = 3;
      const canvas = document.createElement("canvas");
      canvas.width = w * scale;
      canvas.height = h * scale;
      const ctx = canvas.getContext("2d");
      ctx.scale(scale, scale);
      ctx.drawImage(img, 0, 0, w, h);
      URL.revokeObjectURL(url);
      canvas.toBlob((blob) => {
        const a = document.createElement("a");
        a.href = URL.createObjectURL(blob);
        a.download = `${S.spec.name}-${S.view === "board" ? "breadboard" : "gate-diagram"}.png`;
        a.click();
        setTimeout(() => URL.revokeObjectURL(a.href), 2000);
      }, "image/png");
    };
    img.src = url;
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
      view.innerHTML = `<div class="empty"><b>Type a function above and press Build</b><span>Or try one of these</span><div class="quick">${TRIES.map(([label, text]) => `<button data-try="${esc(text)}">${esc(label)}</button>`).join("")}</div></div>`;
      return;
    }
    const focusChip = S.pinned && S.pinned.kind === "chip" ? S.pinned.index : null;
    view.innerHTML = `<div class="svg-host" id="boardHost">${boardSvg(r, { labels: $("labelsToggle").checked, names: $("icToggle").checked, focusChip })}</div>`;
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
    let html = `<span class="group"><span class="lbl">${r ? "Flip a switch" : "Inputs"}</span>`;
    spec.inputs.forEach((x, i) => {
      const on = L.bit(S.row, i, n);
      html += `<button class="toggle${on ? " on" : ""}" data-flip="${i}" aria-pressed="${on ? "true" : "false"}"><i></i>${esc(x)}</button>`;
    });
    html += `</span><span class="group"><span class="lbl">${r ? "Lights" : "Wanted"}</span>`;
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

  // Pins of each gate on a standard chip, the inputs first and the output last
  const CHIP_SLOTS = {
    AND: [[1, 2, 3], [4, 5, 6], [9, 10, 8], [12, 13, 11]],
    NAND: [[1, 2, 3], [4, 5, 6], [9, 10, 8], [12, 13, 11]],
    OR: [[1, 2, 3], [4, 5, 6], [9, 10, 8], [12, 13, 11]],
    XOR: [[1, 2, 3], [4, 5, 6], [9, 10, 8], [12, 13, 11]],
    NOR: [[2, 3, 1], [5, 6, 4], [8, 9, 10], [11, 12, 13]],
    NOT: [[1, 2], [3, 4], [5, 6], [9, 8], [11, 10], [13, 12]],
  };

  // The inside of every chip drawn like the data sheet, pin 1 at the bottom left, pins 14 to 8 along the top
  // Each gate sits by its own pins, a gate with the output on the left is drawn the other way round
  function renderChipInsides(view, r) {
    const c = r.circuit;
    const n = c.n_inputs;
    const val = (sid) => (sid === "VCC" ? 1 : L.maskBit(r.signals[sid].mask, S.row));
    const palette = netColours(r);
    const nameOf = (sid) => (sid === "VCC" ? "VCC" : r.signals[sid].name);
    // Colour by net or by logic level, the same choice as the gate level view
    const colourOf = (sid) => {
      if (sid === "VCC") {
        return "var(--vcc)";
      }
      if (S.wireColour === "logic") {
        return val(sid) ? "var(--high)" : "var(--low)";
      }
      return palette[r.signals[sid].name] || "var(--ink-3)";
    };
    const PITCH = 58;
    const SIDE = 28;
    const BW = SIDE * 2 + 6 * PITCH;
    const BH = 190;
    const PADX = 24;
    const BY = 78;
    const CW = BW + PADX * 2;
    const CH = BY + BH + 46;
    const SCALE = 0.95;
    const px = (p) => PADX + SIDE + (p <= 7 ? p - 1 : 14 - p) * PITCH;
    const cards = r.chips.map((chip, ci) => {
      const layout = CHIP_SLOTS[chip.kind] || CHIP_SLOTS.AND;
      const used = {};
      r.slots.filter((x) => x.chip === ci).forEach((x) => { used[x.output] = x; });
      const out = [`<rect class="ci-card" x="0" y="0" width="${CW}" height="${CH}" rx="12"/>`,
        `<text class="ci-title" x="${PADX}" y="26">Chip ${ci + 1}, ${esc(chip.part)}</text>`,
        `<text class="ci-sub" x="${PADX}" y="42">${esc(chip.kind)} gates, seen from above with the notch on the left</text>`,
        `<rect class="ci-body" x="${PADX}" y="${BY}" width="${BW}" height="${BH}" rx="6"/>`,
        `<path class="ci-notch" d="M${PADX} ${BY + BH / 2 - 11} A11 11 0 0 1 ${PADX} ${BY + BH / 2 + 11}"/>`];
      for (let p = 1; p <= 14; p++) {
        const top = p >= 8;
        const x = px(p);
        out.push(`<rect class="ci-leg" x="${x - 5}" y="${top ? BY - 11 : BY + BH}" width="10" height="11" rx="1.5"/>`);
        out.push(`<text class="ci-pn" x="${x}" y="${top ? BY - 16 : BY + BH + 24}" text-anchor="middle">${p}</text>`);
      }
      out.push(`<text class="ci-rail" x="${px(14) + 6}" y="${BY + 14}">Vcc</text><text class="ci-rail" x="${px(7) + 6}" y="${BY + BH - 7}">Gnd</text>`);
      layout.forEach((pins) => {
        const outPin = pins[pins.length - 1];
        const inPins = pins.slice(0, -1);
        const slot = used[outPin];
        const top = pins.some((p) => p >= 8);
        const yEdge = top ? BY : BY + BH;
        const dir = top ? 1 : -1;
        const cy = top ? BY + 74 : BY + BH - 74;
        const kind = chip.kind;
        const xs = inPins.map(px);
        const mirrored = px(outPin) < Math.min(...xs);
        // The signal on each input pin and on the output pin
        let ins = [];
        let outSid = null;
        if (slot) {
          const g = c.gates[slot.gate];
          outSid = n + slot.gate;
          ins = inPins.length === 2 ? [g.a, g.kind === "NOT" ? (kind === "XOR" ? "VCC" : g.a) : g.b] : [g.a];
        }
        // The symbol starts a little past the nearest input pin, going away from the output pin on the mirrored ones
        const edge = mirrored ? Math.min(...xs) - 8 : Math.max(...xs) + 8;
        const sign = mirrored ? -1 : 1;
        const tip = edge + sign * GATE_OUT[kind] * SCALE;
        const grp = [`<g class="ci-gate${slot ? "" : " unused"}"${slot ? ` data-gate="${slot.gate}"` : ""}>`];
        const place = `translate(${edge} ${cy - 15 * SCALE}) scale(${sign * SCALE} ${SCALE})`;
        grp.push(`<path class="gate-shape" transform="${place}" d="${gatePath(kind)}"/>`);
        if (kind === "XOR") {
          grp.push(`<path class="gate-shape back" transform="translate(${edge - sign * 6 * SCALE} ${cy - 15 * SCALE}) scale(${sign * SCALE} ${SCALE})" d="M0 0 Q12 15 0 30" fill="none"/>`);
        }
        if (BUBBLE[kind]) {
          grp.push(`<circle class="gate-shape" cx="${edge + sign * BUBBLE[kind] * SCALE}" cy="${cy}" r="${3.6 * SCALE}"/>`);
        }
        // The input nearest to the output pin side takes the inner row, so the leads never cross
        const far = mirrored ? Math.max(...xs) : Math.min(...xs);
        inPins.forEach((p, j) => {
          const x = px(p);
          let y = cy;
          if (inPins.length === 2) {
            y = x === far ? cy + dir * 7 : cy - dir * 7;
          }
          const sid = ins[j];
          const hi = sid !== undefined && val(sid);
          // The back of an OR gate curves in, so the leads must reach the curve and not stop at the corner
          const end = edge + sign * (kind === "XOR" ? -1.5 : kind === "OR" || kind === "NOR" ? 4.5 : 0) * SCALE;
          if (hi && S.glow && sid !== "VCC") {
            grp.push(`<path class="net-glow" d="M${x} ${yEdge} V${y} H${end}"/>`);
          }
          grp.push(`<path class="ci-lead${hi ? " hi" : ""}" d="M${x} ${yEdge} V${y} H${end}" style="${sid === undefined ? "" : `stroke:${colourOf(sid)}`}"/>`);
          if (sid !== undefined) {
            grp.push(`<text class="ci-sig${hi ? " hi" : ""}" x="${x + 4}" y="${yEdge + dir * 14}">${esc(nameOf(sid))}</text>`);
          }
        });
        const ohi = outSid !== null && val(outSid);
        if (ohi && S.glow) {
          grp.push(`<path class="net-glow" d="M${tip} ${cy} H${px(outPin)} V${yEdge}"/>`);
        }
        grp.push(`<path class="ci-lead${ohi ? " hi" : ""}" d="M${tip} ${cy} H${px(outPin)} V${yEdge}" style="${outSid === null ? "" : `stroke:${colourOf(outSid)}`}"/>`);
        if (outSid !== null) {
          grp.push(`<text class="ci-sig${ohi ? " hi" : ""}" x="${px(outPin) + 4}" y="${yEdge + dir * 14}">${esc(nameOf(outSid))}</text>`);
        } else {
          grp.push(`<text class="ci-un" x="${(edge + tip) / 2}" y="${cy - dir * 30}" text-anchor="middle">unused</text>`);
        }
        grp.push("</g>");
        out.push(grp.join(""));
      });
      return out.join("");
    });
    const perRow = Math.min(2, cards.length);
    const rows = Math.ceil(cards.length / perRow);
    const W = perRow * CW + (perRow + 1) * 24;
    const H = rows * CH + (rows + 1) * 24;
    const parts = [`<svg class="schem chip-inside" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" data-w="${W}" data-h="${H}">`];
    cards.forEach((svg, k) => {
      parts.push(`<g transform="translate(${24 + (k % perRow) * (CW + 24)} ${24 + Math.floor(k / perRow) * (CH + 24)})">${svg}</g>`);
    });
    parts.push("</svg>");
    view.innerHTML = `<div class="svg-host" id="schemHost">${fixVars(parts.join(""))}</div>`;
    panZoom($("schemHost"), "inside");
  }

  // The schematic view, a layered drawing with square wires, see schemlayout.js for the layout
  function renderSchematic() {
    const view = $("view-schematic");
    const r = S.result;
    if (!r) {
      view.innerHTML = emptyState("No schematic yet", "Press Build circuit to see the gates and how they sit on the chips.");
      return;
    }
    if (S.chipLevel) {
      renderChipInsides(view, r);
      return;
    }
    const c = r.circuit;
    const n = c.n_inputs;
    // The layout depends only on the circuit, so it is worked out once and kept while the rows change
    if (!S.schemCache || S.schemCache.r !== r) {
      const entry = { r, lay: null };
      S.schemCache = entry;
      SchemElk.layout(c, r.spec.outputs, GATE_OUT).catch(() => SchemLayout.layout(c, r.spec.outputs, GATE_OUT)).then((lay) => {
        entry.lay = lay;
        if (S.schemCache === entry && S.view === "schematic") {
          renderSchematic();
        }
      });
    }
    const lay = S.schemCache.lay;
    if (!lay) {
      view.innerHTML = emptyState("Arranging the gates", "Finding the cleanest way to draw this circuit.");
      return;
    }
    const W = lay.width;
    const H = lay.height;
    const val = (sid) => L.maskBit(r.signals[sid].mask, S.row);
    const parts = [`<svg class="schem" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" data-w="${W}" data-h="${H}">`];
    // Wires take the same colour as on the breadboard and glow while they carry a 1
    const palette = netColours(r);
    const colourOf = (sid) => {
      if (S.wireColour === "logic") {
        return val(sid) ? "var(--high)" : "var(--low)";
      }
      return palette[r.signals[sid].name] || "var(--ink-3)";
    };
    const glow = lay.wires.filter((w) => S.glow && val(w.net)).map((w) => `<path class="net-glow" d="${w.d}"/>`);
    const wires = glow.concat(lay.wires.map((w) => `<path class="net${val(w.net) ? " hi" : ""}" data-net="${w.net}" d="${w.d}" style="stroke:${colourOf(w.net)}"/>`));
    const dots = lay.dots.map((d) => `<circle class="junction" cx="${d.x}" cy="${d.y}" r="3" fill="${colourOf(d.net)}"/>`);
    const shapes = [];
    c.gates.forEach((g, gi) => {
      const sid = n + gi;
      const p = lay.nodes[sid];
      const slot = r.slots[gi];
      const chip = r.chips[slot.chip];
      const on = val(sid);
      shapes.push(`<g data-gate="${gi}" class="gate${on ? " hi" : ""}"><path class="gate-shape" transform="translate(${p.x} ${p.y - 15})" d="${gatePath(g.kind)}"/>`);
      if (g.kind === "XOR") {
        shapes.push(`<path class="gate-shape back" transform="translate(${p.x - 6} ${p.y - 15})" d="M0 0 Q12 15 0 30" fill="none"/>`);
      }
      if (BUBBLE[g.kind]) {
        shapes.push(`<circle class="gate-shape" cx="${p.x + BUBBLE[g.kind]}" cy="${p.y}" r="3.6"/>`);
      }
      const mid = { AND: 16, NAND: 16, OR: 21, NOR: 21, XOR: 22 };
      if (mid[g.kind]) {
        shapes.push(`<text class="gk" x="${p.x + mid[g.kind]}" y="${p.y + 3}" text-anchor="middle">${esc(g.kind)}</text>`);
      }
      const label = `${chip.part} #${slot.chip + 1}.${slot.slot + 1}`;
      const tip = slot.morphed ? `${chip.part} gate wired as NOT` : `${chip.part} chip ${slot.chip + 1}, gate ${slot.slot + 1}`;
      if ($("icToggle").checked) {
        shapes.push(`<text class="lab" x="${p.x + 18}" y="${p.y + 25}" text-anchor="middle"><title>${esc(tip)}</title>${esc(label)}</text>`);
      }
      const name = r.signals[sid].name;
      if (!/^n\d+$/.test(name) && !Object.values(c.outputs).includes(sid)) {
        shapes.push(`<text class="sig" x="${p.out + 4}" y="${p.y - 6}">${esc(name)}</text>`);
      }
      shapes.push("</g>");
    });
    for (let i = 0; i < n; i++) {
      const p = lay.nodes[i];
      const on = val(i);
      shapes.push(`<g class="in-pin${on ? " hi" : ""}"><text x="${p.x - 30}" y="${p.y + 4.5}" text-anchor="end">${esc(r.spec.inputs[i])}</text><rect class="bit" x="${p.x - 24}" y="${p.y - 8}" width="16" height="16" rx="4"/><text class="bit-t" x="${p.x - 16}" y="${p.y + 4}" text-anchor="middle">${on}</text><circle cx="${p.x}" cy="${p.y}" r="3.2" class="pin-dot"/></g>`);
    }
    r.spec.outputs.forEach((o, k) => {
      const p = lay.nodes[`o${k}`];
      const sid = c.outputs[o];
      const v = L.outputValue(r, o, S.row);
      shapes.push(`<circle cx="${p.x + 8}" cy="${p.y}" r="6.5" fill="${v ? "var(--led)" : "var(--panel)"}" stroke="var(--led)" stroke-width="1.6"/><text x="${p.x + 21}" y="${p.y + 4.5}" class="out-t">${esc(o)}${sid < 0 ? (sid === L.CONST1 ? " = 1" : " = 0") : ""}</text>`);
    });
    parts.push(wires.join(""), dots.join(""), shapes.join(""), "</svg>");
    view.innerHTML = `<div class="svg-host" id="schemHost">${fixVars(parts.join(""))}</div>`;
    panZoom($("schemHost"), "schematic");
  }

  // A product term as a pattern string like 1-0, one place per input and a dash where the input drops out
  function termPattern(imp, n) {
    let out = "";
    for (let i = 0; i < n; i++) {
      const b = 1 << (n - 1 - i);
      out += imp[1] & b ? "-" : imp[0] & b ? "1" : "0";
    }
    return out;
  }

  // One analysis section with an uppercase title, a count and term boxes
  function kmapSection(title, count, body, open) {
    return `<details class="ka"${open ? " open" : ""}><summary><span class="ka-title">${esc(title)}</span><span class="count">${count}</span><svg class="chev" viewBox="0 0 24 24"><path d="M6 9l6 6 6-6"/></svg></summary><div class="ka-body">${body}</div></details>`;
  }

  // Term boxes, coloured like their loops when asked
  function termBoxes(terms, spec, coloured) {
    if (!terms.length) {
      return "<span class=\"muted\">None</span>";
    }
    const colours = window.KMapView ? KMapView.colours : LOOP_COLOURS;
    return `<div class="term-boxes">${terms.map((t, k) => {
      const c = colours[k % colours.length];
      const style = coloured ? ` style="color:${c};border-color:${c}66;background:${c}14"` : "";
      return `<span class="term-box"${style} data-term="${k}" data-pattern="${termPattern(t, spec.inputs.length)}">${esc(L.termText(t, spec.inputs))}</span>`;
    }).join("")}</div>`;
  }

  // The K map view, the map on the left and what it shows on the right
  function renderKmaps() {
    const view = $("view-kmap");
    const spec = S.spec;
    if (L.specProblems(spec).length) {
      view.innerHTML = `<div class="split"><section class="kpanel">${emptyState("No K-map yet", L.specProblems(spec)[0])}</section></div>`;
      return;
    }
    const mini = S.minimize;
    const showAll = view.dataset.all === "1";
    const o = spec.outputs.includes(view.dataset.out) ? view.dataset.out : spec.outputs[0];
    const m = mini ? mini[o] : null;
    const n = spec.inputs.length;
    const pills = spec.outputs.length > 1 ? `<div class="out-pills">${spec.outputs.map((x) => `<button class="pill${x === o ? " on" : ""}" data-out="${esc(x)}">${esc(x)}</button>`).join("")}</div>` : "";
    const minterms = spec.on[o] || [];
    const dcs = spec.dc[o] || [];
    const canonTerms = minterms.map((r) => [r, 0]);
    const canon = `<div class="ka-sub">&Sigma;m(${minterms.join(", ")})${dcs.length ? ` + d(${dcs.join(", ")})` : ""}</div>${n <= 4 ? termBoxes(canonTerms, spec, false) : ""}`;
    const sections = m
      ? kmapSection("Canonical form (SOP)", minterms.length, canon, false) +
        kmapSection("Minimal expression", m.cover.length, termBoxes(m.cover, spec, true), true) +
        kmapSection("Prime implicants", m.primes.length, termBoxes(m.primes, spec, false), false)
      : "<p class=\"muted\">Finding prime implicants</p>";
    const fsIcon = "<svg viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M8 3H5a2 2 0 0 0-2 2v3\"/><path d=\"M21 8V5a2 2 0 0 0-2-2h-3\"/><path d=\"M3 16v3a2 2 0 0 0 2 2h3\"/><path d=\"M16 21h3a2 2 0 0 0 2-2v-3\"/></svg>";
    const wasFull = Boolean(view.querySelector(".kmap-panel-fullscreen"));
    view.innerHTML = `<div class="split kmap-split">
      <section class="kpanel kmap-panel${wasFull ? " kmap-panel-fullscreen" : ""}">${pills}
        <div id="kmap-visual-wrapper"><div id="kmap-grid-container"></div><svg id="kmap-svg-overlay"></svg>
          <div id="kmap-wrap-container"><div id="kmap-wrap-surface"></div><svg id="kmap-wrap-svg-overlay"></svg></div>
          <div id="kmap-3d-container"></div></div>
        <div class="kmap-controls">
          <button class="kmap-fs-btn${showAll ? " active" : ""}" id="kmapAll" title="Show every prime implicant, not only the chosen cover"><span>ALL</span></button>
          <button class="kmap-fs-btn" id="kmapMode" title="Switch view"><span>WRP</span></button>
          <button class="kmap-fs-btn" id="kmapFs" title="Fullscreen">${fsIcon}</button>
        </div></section>
      <section class="kpanel"><div class="kp-head"><h2>Karnaugh Map</h2><button class="qmark" data-help="kmap_panel" aria-label="What is this?">?</button></div><div class="ka-board">${sections}</div></section></div>`;
    const terms = m ? (showAll ? m.primes : m.cover) : [];
    const k = spec.outputs.indexOf(o);
    KMapView.render({
      variables: spec.inputs,
      minterms,
      dontCares: dcs,
      solution: terms.map((t) => termPattern(t, n)),
      onCell: (r) => setCell(r, k, cycle(L.cellValue(S.spec, o, r))),
    });
    const modeBtn = $("kmapMode");
    const syncMode = () => {
      modeBtn.innerHTML = `<span>${KMapView.modeLabel()}</span>`;
      modeBtn.classList.toggle("active", KMapView.mode !== "normal");
      modeBtn.title = KMapView.mode === "normal" ? `Switch to ${n <= 4 ? "wrap" : "3D"} view` : "Switch to the flat view";
    };
    syncMode();
    modeBtn.onclick = () => {
      KMapView.toggle();
      syncMode();
    };
    $("kmapFs").onclick = () => {
      view.querySelector(".kmap-panel").classList.toggle("kmap-panel-fullscreen");
      requestAnimationFrame(() => KMapView.refit());
    };
    $("kmapAll").onclick = () => {
      view.dataset.all = showAll ? "0" : "1";
      renderKmaps();
    };
    view.querySelectorAll("[data-out]").forEach((b) => {
      b.onclick = () => {
        view.dataset.out = b.dataset.out;
        renderKmaps();
      };
    });
    view.querySelectorAll(".ka .term-box[data-pattern]").forEach((b) => {
      b.onmouseenter = () => KMapView.hover(b.dataset.pattern);
      b.onmouseleave = () => KMapView.hover(null);
    });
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

  // A local search run, every layout it tried in grey and the best so far as a green step line that only goes down
  function searchChart(values, label) {
    if (!values || values.length < 2) {
      return "";
    }
    const best = [];
    values.forEach((v, i) => best.push(i ? Math.min(best[i - 1], v) : v));
    const start = values[0];
    const low = best[best.length - 1];
    const at = values.indexOf(low);
    const W = 600;
    const H = 150;
    const pad = { l: 52, r: 12, t: 12, b: 26 };
    const lo = Math.min(...values);
    const hi = Math.max(...values);
    const span = hi - lo || 1;
    const x = (i) => pad.l + (i / (values.length - 1)) * (W - pad.l - pad.r);
    const y = (v) => pad.t + (1 - (v - lo) / span) * (H - pad.t - pad.b);
    const tried = values.map((v, i) => `${x(i).toFixed(1)},${y(v).toFixed(1)}`).join(" ");
    let steps = `M${x(0).toFixed(1)},${y(best[0]).toFixed(1)}`;
    for (let i = 1; i < best.length; i++) {
      steps += ` H${x(i).toFixed(1)} V${y(best[i]).toFixed(1)}`;
    }
    const saved = start - low;
    const head = saved > 1e-9
      ? `<div class="sc-head"><span class="sc-big good">&minus;${pkr(saved)} PKR</span><span>The best layout was found at step ${at + 1} of ${values.length}, ${((100 * saved) / start).toFixed(1)} percent cheaper than the start.</span></div>`
      : `<div class="sc-head"><span class="sc-big">${pkr(start)} PKR</span><span>The starting layout was already the cheapest of the ${values.length} it tried, so it was kept.</span></div>`;
    return head + fixVars(`<svg class="chart" viewBox="0 0 ${W} ${H}" role="img" aria-label="${esc(label)}">
      <line x1="${pad.l}" y1="${H - pad.b}" x2="${W - pad.r}" y2="${H - pad.b}" stroke="var(--rule)"/>
      <text x="${pad.l - 6}" y="${pad.t + 4}" text-anchor="end" font-size="10" fill="var(--ink-3)">${hi.toFixed(1)}</text>
      <text x="${pad.l - 6}" y="${H - pad.b + 3}" text-anchor="end" font-size="10" fill="var(--ink-3)">${lo.toFixed(1)}</text>
      <polyline points="${tried}" fill="none" stroke="var(--low)" stroke-width="1.2" stroke-dasharray="3 3" opacity="0.8"/>
      <path d="${steps}" fill="none" stroke="var(--high)" stroke-width="2.4" stroke-linejoin="round"/>
      <circle cx="${x(at)}" cy="${y(low)}" r="4" fill="var(--high)"/>
      <text x="${pad.l}" y="${H - 6}" font-size="10" fill="var(--ink-3)"><tspan fill="var(--high)">&#9632;</tspan> best so far &#160; <tspan fill="var(--low)">&#9632;</tspan> layouts tried, worse ones on purpose to escape dead ends</text>
      <text x="${W - pad.r}" y="${H - 6}" text-anchor="end" font-size="10" fill="var(--ink-3)">${esc(label)}</text></svg>`);
  }

  // Short text for a chip bill like 1 x 7400, 1 x 7486
  function billText(bill) {
    const parts = Object.keys(bill).sort().map((p) => `${bill[p]} x ${p}`);
    return parts.length ? parts.join(", ") : "no chips";
  }

  // Small line icons for each stage of the search story
  const STAGE_ICONS = {
    minimise: "<path d=\"M4 6h16M7 12h10M10 18h4\"/>",
    gates: "<path d=\"M3 9h4M3 15h4M17 12h4\"/><path d=\"M7 6h5a6 6 0 0 1 0 12H7z\"/>",
    astar: "<circle cx=\"10.5\" cy=\"10.5\" r=\"6.5\"/><path d=\"M15.5 15.5L21 21M10.5 7.5v6M7.5 10.5h6\"/>",
    cgp: "<path d=\"M6 3c0 6 12 6 12 12M18 3c0 6-12 6-12 12M6 21h12M7 8h10M7 16h10\"/>",
    place: "<rect x=\"6\" y=\"6\" width=\"12\" height=\"12\" rx=\"2\"/><path d=\"M9 3v3M12 3v3M15 3v3M9 18v3M12 18v3M15 18v3\"/>",
    wire: "<path d=\"M4 18c4 0 4-12 8-12s4 12 8 12\"/><circle cx=\"4\" cy=\"18\" r=\"1.5\"/><circle cx=\"20\" cy=\"18\" r=\"1.5\"/>",
    verify: "<path d=\"M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z\"/><path d=\"M8.5 12l2.5 2.5 4.5-5\"/>",
    fail: "<circle cx=\"12\" cy=\"12\" r=\"9\"/><path d=\"M9 9l6 6M15 9l-6 6\"/>",
    time: "<circle cx=\"12\" cy=\"13\" r=\"8\"/><path d=\"M12 9v4l2.5 2.5M9 2h6\"/>",
  };

  // One step of the search story, a node on the timeline and a panel with what happened
  function stageRow(num, title, what, body, icon, time, state) {
    const svg = `<svg viewBox="0 0 24 24">${STAGE_ICONS[icon] || ""}</svg>`;
    const chip = time ? `<span class="st-time">${esc(time)}</span>` : "";
    return `<section class="stage-row${state ? ` ${state}` : ""}" id="stage-${num}"><div class="st-rail"><i>${svg}</i></div><div class="body"><div class="st-head"><span class="st-num">Step ${num}</span><h2>${esc(title)}</h2>${chip}</div><div class="what">${what}</div>${body}</div></section>`;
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
      view.innerHTML = emptyState("Nothing to explain yet", "Press Build circuit and this page walks through every stage of the search.");
      return;
    }
    const st = r.stats;
    const t = r.trace || {};
    const spec = r.spec;
    let k = 1;
    const primes = Object.values(r.minimize).reduce((a, m) => a + m.primes.length, 0);
    const tried = (t.candidates || []).length;
    const stages = ["Minimise", "Gates", ...(t.astar ? ["A*"] : []), ...(t.cgp_history && t.cgp_history.length ? ["Evolve"] : []), "Place", "Wire", r.verified ? "Verified" : "Check", "Time"];
    const hero = `<div class="sf-hero"><div class="sf-title"><div class="sf-price">${pkr(r.cost.total)}<small>PKR</small></div><p>${r.verified ? "Verified on every input" : "Not verified"}, found in <b>${secs(r.seconds)}</b> from ${spec.inputs.length} inputs and ${spec.outputs.length} output${spec.outputs.length > 1 ? "s" : ""}</p></div>
      <div class="sf-stats">${[[primes, "prime implicants"], [tried || 1, "circuits weighed"], [r.chips.length, "chips"], [r.wires.length, "wires"]].map(([v, l]) => `<div><b>${v}</b><span>${l}</span></div>`).join("")}</div></div>
      <nav class="sf-steps">${stages.map((x, i) => `<a href="#stage-${i + 1}" data-jump="stage-${i + 1}"><i>${i + 1}</i>${esc(x)}</a>`).join("<span class=\"sf-arrow\"></span>")}</nav>`;
    let html = `${hero}<div class="search-flow">`;
    const mini = Object.keys(r.minimize).map((o) => {
      const m = r.minimize[o];
      const sop = m.cover.length ? m.cover.map((x) => L.termText(x, spec.inputs)).join(" + ") : "0";
      return `<tr><td class="mono">${esc(o)}</td><td class="num">${m.primes.length}</td><td class="num">${m.cover.length}</td><td class="mono">${esc(sop)}</td></tr>`;
    }).join("");
    html += stageRow(k++, "Minimise each output", "Quine-McCluskey finds every prime implicant, then Petrick's method picks the smallest cover, essential primes first.",
      `<table class="data"><thead><tr><th>Output</th><th class="num">Primes</th><th class="num">Cover</th><th>Minimal sum of products</th></tr></thead><tbody>${mini}</tbody></table>`, "minimise");
    const cands = t.candidates || [];
    if (cands.length) {
      const maxCost = Math.max(...cands.map((c) => c.chip_cost), 1);
      const rows = cands.map((c) => `<tr class="${c.outcome === "best" ? "win" : ""}"><td>${c.sources.map((s) => `<span class="tag">${esc(METHOD_NAMES[s] || s)}</span>`).join("")}</td><td class="num">${c.gates}</td><td>${esc(billText(c.bill))}</td><td class="num">${pkr(c.chip_cost)}</td><td style="width:140px"><div class="bar" style="width:${(100 * c.chip_cost) / maxCost}%"></div></td><td><span class="tag ${c.outcome}">${esc({ best: "chosen", built: "built, dearer", failed: "did not verify", skipped: "skipped by bound", too_big: "does not fit" }[c.outcome] || c.outcome)}</span></td></tr>`).join("");
      const what = r.options.gates === "best"
        ? "Every method proposes a circuit. Candidates are built from the cheapest chips up, and branch and bound skips any whose chips alone cost more than the best full build so far."
        : `The ${esc(METHOD_NAMES[r.options.gates] || r.options.gates)} method chose the gates on its own.`;
      html += stageRow(k++, "Choose the gates", what, `<table class="data"><thead><tr><th>Made by</th><th class="num">Gates</th><th>Chips</th><th class="num">Chip cost</th><th></th><th>Outcome</th></tr></thead><tbody>${rows}</tbody></table>`, "gates");
    }
    if (t.astar) {
      const a = t.astar;
      html += stageRow(k++, "A* over gate networks", "Adds one gate at a time. The cost so far is the chip price, the heuristic counts gates still needed and never overestimates, so the first finished circuit has the lowest chip cost.",
        numbers([[a.expanded.toLocaleString(), "states expanded"], [a.generated.toLocaleString(), "states generated"], [a.max_frontier.toLocaleString(), "largest frontier"], [secs(a.seconds), "time"], [a.proven ? "yes" : "no", "search finished, cost proven"]]), "astar", secs(a.seconds));
    }
    if (t.cgp_history && t.cgp_history.length) {
      const h = t.cgp_history;
      html += stageRow(k++, "Cartesian genetic programming", `A (1 + 4) evolution strategy mutates the best circuit and keeps any child that is correct and no dearer. Chip cost went from ${pkr(h[0])} to ${pkr(h[h.length - 1])} PKR.`,
        Math.min(...h) === Math.max(...h)
          ? `<div class="flat-note"><b>${pkr(h[0])} PKR</b><span>The circuit it started from was already the cheapest it could find, so ${count(h.length * 100, "generation", "generations")} of mutations found nothing better. This is common when A* or the minimised SOP has already reached the lowest chip cost.</span></div>`
          : lineChart(h, "best chip cost, every 100 generations"), "cgp", st.seconds_cgp !== undefined ? secs(st.seconds_cgp) : "");
    }
    html += stageRow(k++, "Place the chips", "Backtracking with the minimum remaining values rule and forward checking puts each gate in a chip slot, then the chip order with the shortest signals is chosen.",
      numbers([[r.chips.length, "chips"], [st.place_nodes !== undefined ? st.place_nodes : "", "search nodes"], [st.place_backtracks !== undefined ? st.place_backtracks : "", "backtracks"], [r.slots.filter((s) => s.morphed).length, "spare slots used as NOT"]]), "place");
    const length = r.wires.reduce((s, w) => s + w.length, 0);
    const wireText = r.history && r.history.length > 1 ? searchChart(r.history, `${esc(r.options.improve)} steps, straight wire cost`) : "";
    html += stageRow(k++, "Wire the board", `Kruskal's minimum spanning tree joins each net with at most five holes per strip, A* routes each wire over free holes${r.options.improve !== "none" ? `, then ${esc({ hc: "hill climbing", sa: "simulated annealing", tabu: "tabu search" }[r.options.improve] || r.options.improve)} moves chips and gates to shorten the wires` : ""}.`,
      numbers([[r.wires.length, "wires"], [length, "holes of wire"], [pkr(r.cost.wires), "PKR of wire"]]) + wireText, "wire", st.seconds_build !== undefined ? secs(st.seconds_build) : "");
    const checks = r.verified
      ? "<p>Union-find joins the strips each wire connects, every net has exactly one driver, Kahn's algorithm orders the gates, and a bit-parallel simulation of the physical board matches the spec on every row.</p>"
      : `<p class="msg err">${r.problems.map(esc).join("<br>")}</p>`;
    html += stageRow(k++, r.verified ? "Verified on the board" : "Verification failed", "The check looks only at the physical build, never at the logic circuit.", checks, r.verified ? "verify" : "fail", "", r.verified ? "ok" : "bad");
    html += stageRow(k++, "Time", "Where the time went.", numbers([
      [secs(r.seconds), "total"],
      ...(st.seconds_astar !== undefined ? [[secs(st.seconds_astar), "A*"]] : []),
      ...(st.seconds_cgp !== undefined ? [[secs(st.seconds_cgp), "genetic programming"]] : []),
      ...(st.seconds_build !== undefined ? [[secs(st.seconds_build), "place, wire, improve"]] : []),
      [r.engine === "cpp" ? "C++" : "Python", "engine"],
    ]), "time", secs(r.seconds));
    view.innerHTML = html + "</div>";
  }

  // The build guide, a checklist beside the board with the current step marked
  function renderGuide() {
    const view = $("view-guide");
    const r = S.result;
    if (!r) {
      view.innerHTML = emptyState("No steps yet", "Press Build circuit to get step by step wiring instructions.");
      return;
    }
    const steps = L.guideSteps(r);
    S.guideStep = Math.min(S.guideStep, steps.length - 1);
    const cur = steps[S.guideStep];
    const kind = cur.kind === "chip" ? "Place chip" : cur.kind === "wire" ? "Wire" : "Step";
    const opt = { labels: true, highlight: cur.holes, focusChip: cur.kind === "chip" ? cur.chip : null, focusWire: cur.kind === "wire" ? cur.wire : null };
    view.innerHTML = `<div class="guide"><div class="guide-board"><div class="svg-host" id="guideHost">${boardSvg(r, opt)}</div></div>
      <div class="guide-now"><span class="gn-num">${S.guideStep + 1}<small>/${steps.length}</small></span><div class="gn-text"><span class="gn-kind">${kind}</span><span class="txt">${esc(cur.text)}</span></div><button class="btn small" data-move="-1" ${S.guideStep === 0 ? "disabled" : ""}>Back</button><button class="btn small primary" data-move="1">${S.guideStep === steps.length - 1 ? "Finish" : "Done, next"}</button></div></div>`;
    const svg = $("guideHost").querySelector("svg");
    if (cur.kind === "wire") {
      svg.classList.add("has-focus");
    }
    panZoom($("guideHost"), "guide");
    renderInspector();
  }

  // Every build step as a checklist for the right panel, the current one marked
  function guideCard(r) {
    const steps = L.guideSteps(r);
    const done = S.guideDone.size;
    const list = steps.map((s, i) => `<li class="${i === S.guideStep ? "cur" : ""}${S.guideDone.has(i) ? " done" : ""}" data-gstep="${i}"><input type="checkbox" data-done="${i}" ${S.guideDone.has(i) ? "checked" : ""} aria-label="Step ${i + 1} done"><span class="n">${i + 1}</span><span class="txt">${esc(s.text)}</span></li>`).join("");
    return `<div class="card side gsteps"><div class="card-head"><h2>Build steps</h2><span class="count">${done}/${steps.length}</span></div>
      <div class="gbar"><span style="width:${(100 * done) / steps.length}%"></span></div><ol class="steps" id="guideSteps">${list}</ol></div>`;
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
    const checks = ["canonical", "sop", "formula", "astar", "ucs", "greedy", "cgp", "best"].map((m) => `<label class="mchip"><input type="checkbox" data-m="${m}" ${picks.includes(m) ? "checked" : ""}>${esc(METHOD_NAMES[m])}</label>`).join("");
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
    view.innerHTML = `<div class="cmp-bar"><div class="cmp-top"><span class="k">Methods to compare</span><span class="hint-s">Pick any, each one builds the circuit its own way</span></div><div class="cmp-methods">${checks}</div><div class="cmp-run"><span class="hint-s">How hard each one looks</span><select id="cmpTime" aria-label="Time per method"><option value="5">Quick, about 10 to 40 s each</option><option value="20">Balanced, about 30 to 70 s each</option></select><button class="btn primary" id="cmpRun">Run comparison</button></div></div>${table || emptyState("Compare gate methods", "Pick methods and run them on the current function, for example canonical against best.").replace("class=\"empty\"", "class=\"empty\" style=\"position:static;padding-top:60px\"")}`;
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
      return [["Minimise with Quine-McCluskey and Petrick", 0.02], ["Search gate networks with A*", 0.08], ["Evolve with genetic programming", 0.7], ["Place, route and tidy the wires", 1], ["Check on the simulated board, under a millisecond", 1.01]];
    }
    const search = ["astar", "ucs", "greedy", "cgp"].includes(gates);
    return [[`Choose gates, ${METHOD_NAMES[gates]}`, search ? 0.5 : 0.05], ["Place with backtracking", search ? 0.55 : 0.1], ["Route and tidy the wires", 1], ["Check on the simulated board, under a millisecond", 1.01]];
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
    // Routing on a crowded board often runs past the search time, so the bar plans for about twice as long
    const budget = quick ? 6 : seconds * 2.2;
    $("solving").classList.remove("hidden");
    $("solvingTitle").textContent = `Building ${S.spec.name}`;
    $("solvingSub").textContent = quick ? "Placing and routing the wires, usually 10 to 40 seconds" : `Searching gates for ${seconds} s, then placing and routing the wires, ${{ 5: "about 10 to 40 s", 20: "about 30 to 70 s", 60: "about 1 to 2 min" }[seconds] || "a while"} in all`;
    // The engine tells which step it is on, so the list shows real progress for the best method
    let real = -1;
    let stepStart = performance.now();
    const poll = async () => {
      try {
        const r = await call("GET", "/api/progress");
        if (r.data.stage !== real) {
          stepStart = performance.now();
        }
        real = r.data.stage;
      } catch (e) {
        real = -1;
      }
    };
    const tick = () => {
      const f = Math.min(0.99, (performance.now() - started) / 1000 / budget);
      // With the real step known, the bar sits at that step and creeps a little inside it
      const inStep = Math.min(0.9, (performance.now() - stepStart) / 1000 / Math.max(5, seconds));
      const shown = gates === "best" && real >= 0 ? Math.min(0.99, (real + inStep) / stages.length) : f;
      $("progressBar").style.width = `${shown * 100}%`;
      let lo = 0;
      let at = 0;
      $("solvingStages").innerHTML = stages.map(([label, hi]) => {
        const k = at++;
        const state = gates === "best" && real >= 0 ? (k < real ? "done" : k === real ? "now" : "") : f >= hi ? "done" : f >= lo ? "now" : "";
        lo = hi;
        return `<li class="${state}">${esc(label)}${state === "now" ? ` <small>${Math.round((performance.now() - started) / 1000)} s</small>` : ""}</li>`;
      }).join("");
    };
    tick();
    const pollTimer = gates === "best" ? setInterval(poll, 700) : null;
    S.solving = { controller, timer: setInterval(tick, 200), pollTimer };
    renderButtons();
    status(`Solving ${S.spec.name}`);
    try {
      const { status: code, data } = await call("POST", `/api/solve?${query(gates, seconds)}`, solveBody(), controller.signal);
      if (code === 200) {
        S.libraryId = S.libraryId && S.library.find((x) => x.id === S.libraryId && specKey(x.spec) === specKey(S.spec)) ? S.libraryId : null;
        showResult(data, false);
        celebrate(data);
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
      clearInterval(S.solving.pollTimer);
      S.solving = null;
      $("solving").classList.add("hidden");
      $("progressBar").style.width = "0";
      renderButtons();
    }
  }

  // A short happy moment when a fresh build arrives
  function celebrate(r) {
    const stage = $("stage");
    stage.classList.remove("reveal");
    void stage.offsetWidth;
    stage.classList.add("reveal");
    toast(r.verified ? "Ready, checked on every input" : "Built, but the check found a problem", !r.verified);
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
    $("app").classList.remove("landing");
    renderAll();
  }

  // The right panel with cost, parts, selection and downloads
  function renderInspector() {
    const box = $("inspector");
    const r = S.result;
    if (!r) {
      const spec = S.spec;
      box.innerHTML = `<div class="card side"><div class="card-head"><h2>Result</h2></div><p class="muted">Type a function above and press Build. The price, the shopping list and the check of every input appear here.</p></div>`;
      return;
    }
    if (S.view === "guide") {
      box.innerHTML = guideCard(r);
      const li = box.querySelector("li.cur");
      if (li) {
        li.scrollIntoView({ block: "nearest" });
      }
      return;
    }
    const length = r.wires.reduce((s, w) => s + w.length, 0);
    const stale = isStale();
    const badges = [
      r.verified ? "<span class=\"badge good\">Checked on every input</span>" : "<span class=\"badge bad\">Not verified</span>",
      r.proven ? "<span class=\"badge\">Fewest chips possible</span>" : "",
      S.fromCache ? "<span class=\"badge\">Saved build</span>" : "",
    ].join("");
    const parts = [["Chips", r.cost.chips, "var(--accent)"], ["Wires", r.cost.wires, "var(--ink-3)"], ["Failure risk", r.cost.risk, "var(--select)"]].filter((x) => x[1] > 0);
    const legend = parts.map(([l, v, c]) => `<i style="background:${c}"></i><span>${l}</span><b>${pkr(v)}</b>`).join("");
    const bom = r.bill.map((b) => `<tr><td class="mono">${esc(b.part)}</td><td>${esc(b.kind)}</td><td class="num">${b.count}</td><td class="num">${pkr(b.price)}</td><td class="num">${pkr(b.count * b.price)}</td></tr>`).join("");
    const sel = selectedCard(r);
    const lead = stale ? "<div class=\"stale-note\"><b>You changed the function</b><span>This board is for the old one.</span><button class=\"btn primary wide\" data-act=\"solve\">Build again</button></div>" : "";
    box.innerHTML = `<div class="card side summary${stale ? " stale" : ""}"><div class="card-head"><h2>Result</h2><button class="qmark" data-help="result" aria-label="What is this?">?</button></div><div class="price">${pkr(r.cost.total)}<small>PKR</small></div>
      <p class="facts">${count(r.chips.length, "chip", "chips")}, ${count(r.circuit.gates.length, "gate", "gates")}, ${r.wires.length} wires</p>
      <div class="badges">${badges}</div>${lead}</div>
      ${sel}
      <div class="card side"><div class="card-head"><h2>Cost</h2><span class="count">${pkr(r.cost.total)}</span></div><div class="legend">${legend}</div>${r.cost.risk ? "<p class=\"hint\">Risk uses our own failure assumptions.</p>" : ""}</div>
      <div class="card side"><div class="card-head"><h2>Shopping list</h2><span class="count">${r.chips.length + r.wires.length}</span><button class="mini" data-export="bom">CSV</button></div><table class="bom"><thead><tr><th>Part</th><th>Gates</th><th class="num">Qty</th><th class="num">Each</th><th class="num">Total</th></tr></thead><tbody>${bom}<tr><td>Jumper</td><td>wire</td><td class="num">${r.wires.length}</td><td></td><td class="num">${pkr(r.cost.wires)}</td></tr></tbody><tfoot><tr><td colspan="4">Total</td><td class="num">${pkr(r.cost.total)}</td></tr></tfoot></table>
      <p class="hint" style="margin-top:8px">Plus ${count(r.spec.inputs.length, "switch", "switches")}, ${count(r.spec.outputs.length, "LED", "LEDs")} and ${count(r.spec.outputs.length, "resistor", "resistors")} of 330 ohm.</p></div>
      <div class="card side"><div class="card-head"><h2>Download</h2></div><div class="exports">
        <button class="dl" data-export="guide"><span class="dl-t"><b>Build guide</b><small>Step by step text, guide.txt</small></span><svg viewBox="0 0 24 24"><path d="M12 4v11M7 10l5 5 5-5M5 20h14"/></svg></button>
        <button class="dl" data-export="bom"><span class="dl-t"><b>Parts list</b><small>What to buy, CSV for a spreadsheet</small></span><svg viewBox="0 0 24 24"><path d="M12 4v11M7 10l5 5 5-5M5 20h14"/></svg></button>
        <button class="dl" data-export="circuit"><span class="dl-t"><b>Circuit file</b><small>The function, to open again later</small></span><svg viewBox="0 0 24 24"><path d="M12 4v11M7 10l5 5 5-5M5 20h14"/></svg></button>
        <button class="dl" data-export="stats"><span class="dl-t"><b>Numbers</b><small>Wire length, chips and timing, stats.txt</small></span><svg viewBox="0 0 24 24"><path d="M12 4v11M7 10l5 5 5-5M5 20h14"/></svg></button>
        <button class="dl" data-export="json"><span class="dl-t"><b>Everything</b><small>The full result as JSON</small></span><svg viewBox="0 0 24 24"><path d="M12 4v11M7 10l5 5 5-5M5 20h14"/></svg></button></div></div>
      <div class="card side"><div class="card-head"><h2>Run details</h2></div><dl class="kv"><dt>Method</dt><dd>${esc(METHOD_NAMES[r.options.gates] || r.options.gates)}</dd><dt>Improve</dt><dd>${esc(r.options.improve)}</dd><dt>Cost</dt><dd>${esc(r.options.mode)}</dd><dt>Limit</dt><dd>${r.options.time} s, seed ${r.options.seed}</dd><dt>Took</dt><dd>${secs(r.seconds)}, ${r.engine === "cpp" ? "C++" : "Python"} engine</dd></dl></div>`;
  }

  // The picked chip drawn as a little DIP with what sits on every pin, or the picked wire end to end
  function selectedCard(r) {
    const p = S.pinned;
    const close = "<button class=\"sel-x\" data-act=\"unpin\" aria-label=\"Close\">&times;</button>";
    if (p && p.kind === "chip" && r.chips[p.index]) {
      const ci = p.index;
      const chip = r.chips[ci];
      const pins = chipPins(r, ci);
      // The nets wired into the strip of each hole, so an unused pin tied to a rail shows that rail
      const half = (h) => (h[0].length === 1 ? `${"abcde".includes(h[0]) ? "top" : "bottom"} ${h[1]}` : "rail");
      const railOf = {};
      for (const w of r.wires) {
        if (w.net === "GND" || w.net === "VCC") {
          railOf[half(w.a)] = w.net;
          railOf[half(w.b)] = w.net;
        }
      }
      const pin = (k) => {
        let text = pins[k];
        if (k === 7 || k === 14) {
          text = k === 7 ? "GND, power" : "VCC, power";
        } else if (!text) {
          const rail = railOf[half(L.pinHole(chip.col, k))];
          text = rail ? `${rail}, unused input tied to ${rail}` : "open, unused";
        }
        const [name, role = ""] = text.split(", ");
        const live = /output|input/.test(role) && L.netValue(r, name, S.row) === 1;
        const kind = /unused/.test(role) ? (/tied/.test(role) ? "pw" : "nc") : /output/.test(role) ? "out" : /input|NOT/.test(role) ? "in" : /power/.test(role) ? "pw" : "nc";
        return { name, role, live, kind };
      };
      const row = (k, side) => {
        const x = pin(k);
        return `<div class="dip-pin ${side} ${x.kind}${x.live ? " live" : ""}" title="${esc(x.role || x.name)}"><span class="pn">${k}</span><span class="nm">${esc(x.name)}</span></div>`;
      };
      let left = "";
      let right = "";
      for (let k = 1; k <= 7; k++) {
        left += row(k, "l");
        right += row(15 - k, "r");
      }
      const gates = r.slots.filter((s) => s.chip === ci).map((s) => {
        const sig = r.signals[r.circuit.n_inputs + s.gate].name;
        const on = L.netValue(r, sig, S.row) === 1;
        return `<li><span class="slot">Gate ${s.slot + 1}</span><span class="mono">${esc(driverText(r, sig))}</span>${s.morphed ? "<span class=\"tag\">as NOT</span>" : ""}<i class="${on ? "on" : ""}">${on ? 1 : 0}</i></li>`;
      }).join("");
      return `<div class="card side sel"><div class="card-head"><h2>${esc(chip.part)} #${ci + 1}</h2><span class="count">${esc(chip.kind)}</span>${close}</div>
        <p class="sel-sub">Pin 1 sits in hole <b class="mono">${esc(L.holeName(L.pinHole(chip.col, 1)))}</b>, notch to the left</p>
        <div class="dip"><div class="dip-col">${left}</div><div class="dip-body"><span>${esc(chip.part)}</span></div><div class="dip-col">${right}</div></div>
        <ul class="sel-gates">${gates}</ul></div>`;
    }
    if (p && p.kind === "wire" && r.wires[p.index]) {
      const w = r.wires[p.index];
      const colour = netColours(r)[w.net];
      const v = L.netValue(r, w.net, S.row);
      return `<div class="card side sel"><div class="card-head"><h2>Wire</h2><span class="count" style="color:${colour}">${esc(w.net)}</span>${close}</div>
        <div class="wire-ends"><span class="hole mono">${esc(L.holeName(w.a))}</span><span class="wire-line" style="background:${colour}"></span><span class="hole mono">${esc(L.holeName(w.b))}</span></div>
        <div class="sel-facts"><div><b>${w.length}</b><span>holes long</span></div><div><b class="${v ? "on" : ""}">${v}</b><span>on row ${S.row}</span></div></div>
        <p class="sel-sub">${esc(driverText(r, w.net))}</p></div>`;
    }
    return "";
  }

  // The minimal expression of each output as term boxes
  function simplestSection() {
    const m = S.minimize;
    if (!m) {
      return "";
    }
    const rows = S.spec.outputs.filter((o) => m[o]).map((o) => {
      const terms = m[o].cover.map((t, k) => `<span class="term-box t${k % 4}">${esc(L.termText(t, S.spec.inputs))}</span>`).join("") || "<span class=\"term-box\">0</span>";
      return `<div class="term-row"><span class="term-out">${esc(o)}</span><div class="term-boxes">${terms}</div></div>`;
    }).join("");
    const total = S.spec.outputs.reduce((n, o) => n + (m[o] ? m[o].cover.length : 0), 0);
    return `<div class="card side"><div class="card-head"><h2>Minimal expression</h2><span class="count">${total}</span></div>${rows}</div>`;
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
    $("timeSelect").onchange = () => {
      $("optTime").value = $("timeSelect").value;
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
      if (typing || e.ctrlKey || e.metaKey || e.altKey || document.querySelector("dialog[open]")) {
        return;
      }
      const n = Number(e.key);
      if (n >= 1 && n <= VIEWS.length) {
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

  // Show which level is chosen and hide the tools that only the gate level uses
  function syncLevelSwitch() {
    document.querySelectorAll("#levelSwitch button").forEach((b) => {
      const on = (b.dataset.level === "chip") === S.chipLevel;
      b.classList.toggle("on", on);
      b.setAttribute("aria-pressed", on);
    });
    document.querySelector(".app").dataset.chip = S.chipLevel ? "1" : "0";
  }

  // Wire up every control that does not belong to one view
  function bindAll() {
    $("viewTabs").onclick = (e) => {
      const b = e.target.closest("button[data-view]");
      if (b) {
        setView(b.dataset.view);
      }
    };
    $("solveBtn").onclick = solve;
    $("cancelBtn").onclick = () => S.solving && S.solving.controller.abort();
    $("fitBtn").onclick = fit;
    $("zoomIn").onclick = () => {
      const host = $(S.view === "board" ? "boardHost" : "schemHost");
      host.zoomBy && host.zoomBy(1 / 1.25);
    };
    $("zoomOut").onclick = () => {
      const host = $(S.view === "board" ? "boardHost" : "schemHost");
      host.zoomBy && host.zoomBy(1.25);
    };
    $("labelsToggle").onchange = renderView;
    $("icToggle").onchange = renderView;
    $("levelSwitch").onclick = (e) => {
      const b = e.target.closest("button[data-level]");
      if (!b) {
        return;
      }
      S.chipLevel = b.dataset.level === "chip";
      syncLevelSwitch();
      delete S.boxes.schematic;
      renderView();
    };
    document.addEventListener("click", (e) => {
      const c = e.target.closest("[data-copy]");
      if (c) {
        navigator.clipboard.writeText(c.dataset.copy).then(() => {
          c.classList.add("done");
          setTimeout(() => c.classList.remove("done"), 1200);
          toast("Copied", false, true);
        });
      }
    });
    $("saveImg").onclick = saveImage;
    $("glowToggle").onchange = () => {
      S.glow = $("glowToggle").checked;
      renderView();
    };
    // Full screen for the board, the gate diagram and each half of the truth table view
    document.addEventListener("click", (e) => {
      const b = e.target.closest("[data-fs]");
      if (!b) {
        return;
      }
      if (document.fullscreenElement) {
        document.exitFullscreen();
      } else {
        const box = b.closest(".kpanel") || b.closest(".canvas");
        if (box && box.requestFullscreen) {
          box.requestFullscreen();
        }
      }
    });
    document.addEventListener("fullscreenchange", () => {
      // Wait for the page to take its new size, then fit the drawing to it
      setTimeout(() => {
        if (["board", "schematic"].includes(S.view)) {
          delete S.boxes[S.view];
        }
        renderView();
      }, 150);
    });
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
      const gs = e.target.closest("li[data-gstep]");
      if (gs) {
        S.guideStep = Number(gs.dataset.gstep);
        renderGuide();
        return;
      }
      const b = e.target.closest("[data-export]");
      if (b) {
        exportFile(b.dataset.export);
      }
      const act = e.target.closest("[data-act]");
      if (act && act.dataset.act === "solve") {
        solve();
      } else if (act && act.dataset.act === "guide") {
        setView("guide");
      } else if (act && act.dataset.act === "unpin") {
        S.pinned = null;
        renderInspector();
        renderView();
      }
    };
    $("formula").addEventListener("input", () => {
      clearTimeout(onFormulaInput.timer);
      onFormulaInput.timer = setTimeout(onFormulaInput, 250);
    });
    $("formula").addEventListener("keydown", (e) => {
      if (e.key === "Enter" && !e.ctrlKey && !e.metaKey) {
        e.preventDefault();
        clearTimeout(onFormulaInput.timer);
        onFormulaInput();
        solve();
      }
    });
    $("clearBtn").onclick = () => {
      $("formula").value = "";
      onFormulaInput();
      $("formula").focus();
    };
    for (const id of ["view-board", "app"]) {
      $(id).addEventListener("click", (e) => {
        const b = e.target.closest("[data-try]");
        if (b && !e.defaultPrevented) {
          e.preventDefault();
          $("formula").value = b.dataset.try;
          clearTimeout(onFormulaInput.timer);
          onFormulaInput();
          solve();
        }
      });
    }
    $("examplesBtn").onclick = () => {
      $("libFilter").value = "";
      renderLibrary();
      $("examples").showModal();
    };
    $("libFilter").addEventListener("input", renderLibrary);
    $("formats").addEventListener("click", (e) => {
      const b = e.target.closest("[data-try]");
      if (b) {
        $("formats").close();
        $("formula").value = b.dataset.try;
        clearTimeout(onFormulaInput.timer);
        onFormulaInput();
        solve();
      }
    });
    document.addEventListener("click", (e) => {
      const q = e.target.closest("[data-help]");
      if (q) {
        e.preventDefault();
        showHelp(q);
      } else if (!e.target.closest(".help-pop") || e.target.closest(".hp-x")) {
        closeHelp();
      }
    });
    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape") {
        closeHelp();
      }
    });
    addEventListener("resize", closeHelp);
    $("ttCsv").onclick = () => {
      const spec = S.spec;
      const n = spec.inputs.length;
      const lines = [spec.inputs.concat(spec.outputs, ["minterm"]).join(",")];
      for (let r = 0; r < 1 << n; r++) {
        lines.push(spec.inputs.map((_, i) => L.bit(r, i, n)).concat(spec.outputs.map((o) => L.cellValue(spec, o, r)), [`m${r}`]).join(","));
      }
      download(`${spec.name}-truth-table.csv`, lines.join("\n") + "\n", "text/csv");
    };
    $("formatsBtn").onclick = () => $("formats").showModal();
    for (const id of ["examples", "formats", "results"]) {
      $(id).addEventListener("click", (e) => {
        if (e.target.closest("[data-close]") || e.target === $(id)) {
          $(id).close();
        }
      });
    }
    $("view-guide").addEventListener("click", (e) => {
      const mv = e.target.closest("[data-move]");
      if (mv) {
        guideMove(Number(mv.dataset.move));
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
    // Stage chips on the search story jump to their stage
    document.addEventListener("click", (e) => {
      const a = e.target.closest("[data-jump]");
      if (a) {
        e.preventDefault();
        const el = $(a.dataset.jump);
        if (el) {
          el.scrollIntoView({ behavior: "smooth", block: "start" });
        }
      }
    });
    const colourTools = document.createElement("div");
    colourTools.id = "wireColour";
    colourTools.className = "seg";
    colourTools.setAttribute("role", "group");
    colourTools.setAttribute("aria-label", "Wire colour");
    colourTools.innerHTML = "<button type=\"button\" class=\"on\" data-colour=\"net\" title=\"Each net, a group of joined holes, gets its own colour\">Net</button><button type=\"button\" data-colour=\"logic\" title=\"Colour by logic level, 1 or 0 on the chosen input row\">Logic level</button>";
    colourTools.onclick = (e) => {
      const pick = e.target.closest("[data-colour]");
      if (!pick) {
        return;
      }
      S.wireColour = pick.dataset.colour;
      colourTools.querySelectorAll("button").forEach((x) => x.classList.toggle("on", x === pick));
      renderView();
    };
    const colourCap = document.createElement("span");
    colourCap.className = "tool-cap";
    colourCap.textContent = "Coloring";
    $("zoomTools").prepend(colourTools);
    $("zoomTools").prepend(colourCap);
    syncLevelSwitch();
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
    } catch (e) {
      $("engine").querySelector("span").textContent = "Engine offline";
      status("Cannot reach the engine, start it with python -m bbopt studio or bbopt studio");
    }
  }

  // The solutions bar stays on one line, drag it, use the wheel, or press the round badge to slide along it
  function slideOnOneLine(box, more) {
    let down = false;
    let moved = false;
    let startX = 0;
    let startLeft = 0;
    // Show how many results are cut off at the edges of the bar
    function updateBadge() {
      requestAnimationFrame(() => {
        const chips = Array.from(box.children).filter((c) => c.offsetWidth > 0);
        if (chips.length <= 1 || box.scrollWidth <= box.clientWidth + 1) {
          more.style.display = "none";
          return;
        }
        const left = box.scrollLeft;
        const right = left + box.clientWidth;
        const hidden = chips.filter((c) => c.offsetLeft < left - 1 || c.offsetLeft + c.offsetWidth > right + 1).length;
        more.textContent = hidden > 0 ? `+${hidden}` : "";
        more.style.display = hidden > 0 ? "flex" : "none";
      });
    }
    box.addEventListener("pointerdown", (e) => {
      if (e.target.closest("button")) {
        return;
      }
      down = true;
      moved = false;
      startX = e.clientX;
      startLeft = box.scrollLeft;
    });
    window.addEventListener("pointermove", (e) => {
      if (!down) {
        return;
      }
      if (Math.abs(e.clientX - startX) > 3) {
        moved = true;
        box.classList.add("dragging");
      }
      box.scrollLeft = startLeft - (e.clientX - startX) * 2;
    });
    window.addEventListener("pointerup", () => {
      down = false;
      box.classList.remove("dragging");
    });
    box.addEventListener("click", (e) => {
      if (moved) {
        e.preventDefault();
        e.stopPropagation();
        moved = false;
      }
    }, true);
    box.addEventListener("wheel", (e) => {
      if (e.deltaY !== 0 && box.scrollWidth > box.clientWidth) {
        e.preventDefault();
        box.scrollLeft += e.deltaY;
      }
    }, { passive: false });
    // The badge opens a list of every result
    more.addEventListener("click", () => {
      const items = (S.liveResults || []).map((r) => `<div class="res-item"><span class="res-expr"><span class="o">${esc(r.name)}</span> = ${esc(r.text)}</span><button class="chip-copy" data-copy="${esc(`${r.name} = ${r.text}`)}" title="Copy" aria-label="Copy ${esc(r.name)}"><svg viewBox="0 0 24 24"><rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15V5a2 2 0 0 1 2-2h10"/></svg></button></div>`);
      $("resList").innerHTML = items.join("");
      $("results").showModal();
    });
    box.addEventListener("scroll", updateBadge);
    new ResizeObserver(updateBadge).observe(box);
    new MutationObserver(updateBadge).observe(box, { childList: true });
    updateBadge();
  }

  // The results bar runs under the round buttons, so it needs their width
  const topRight = document.querySelector(".top-right");
  if (topRight) {
    new ResizeObserver(() => document.documentElement.style.setProperty("--top-right-w", `${topRight.offsetWidth}px`)).observe(topRight);
  }
  // Keep the clear cross right beside the Build button, whatever width the button has
  function placeClear() {
    const go = $("solveBtn");
    const bar = go.parentElement;
    const gap = bar.getBoundingClientRect().right - go.getBoundingClientRect().left;
    if (gap > 0) {
      bar.style.setProperty("--clear-right", `${Math.round(gap + 6)}px`);
    }
  }
  new ResizeObserver(placeClear).observe($("solveBtn"));
  window.addEventListener("resize", placeClear);
  placeClear();
  slideOnOneLine($("live"), $("liveMore"));
  $("liveMode").addEventListener("click", (e) => {
    const b = e.target.closest("button");
    if (b) {
      S.liveMode = b.dataset.m;
      renderLive();
    }
  });
  start();
})();
