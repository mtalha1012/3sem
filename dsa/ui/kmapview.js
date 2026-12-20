// K-map drawing taken from Mantiq, a normal grid, an endless wrap view and a 3D cube lattice
(function (root) {
  "use strict";

  const LOOP_COLORS = ["#007AFF", "#34C759", "#FF3B30", "#FF9500", "#AF52DE", "#5856D6", "#FF2D55", "#5AC8FA", "#FFCC00", "#00C7BE", "#A2845E", "#FF6B22", "#E586C6", "#8D99AE", "#4B8A08", "#B53A15"];
  const WRAP_CELL_SIZE = 44;
  const SVG_NS = "http://www.w3.org/2000/svg";

  let mode = "normal";
  let data = null;
  let hoverTerm = null;
  let lastSVG = null;
  let lastWrap = null;
  let wrapInitialized = false;
  const wrapDrag = { isDragging: false, startX: 0, startY: 0, offX: 0, offY: 0, hasMoved: false };

  const $ = (id) => document.getElementById(id);

  function esc(s) {
    return String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", "\"": "&quot;" }[c]));
  }

  function grayCode(bits) {
    if (bits <= 0) {
      return [""];
    }
    if (bits === 1) {
      return ["0", "1"];
    }
    const prev = grayCode(bits - 1);
    return prev.map((g) => "0" + g).concat(prev.slice().reverse().map((g) => "1" + g));
  }

  function shown(term) {
    return hoverTerm === null || term === hoverTerm;
  }

  function cellValue(m) {
    if (data.dontCares.includes(m)) {
      return "X";
    }
    return data.minterms.includes(m) ? "1" : "0";
  }

  function cornerHtml(colVars, rowVars, style) {
    return `<th class="kmap-corner"${style || ""}><svg><line x1="0" y1="0" x2="100%" y2="100%" stroke="var(--rule)" stroke-width="1.5"/></svg><div class="kmap-corner-col">${esc(colVars.join(""))}</div><div class="kmap-corner-row">${esc(rowVars.join(""))}</div></th>`;
  }

  function splitBits(n) {
    if (n === 4) {
      return [2, 2];
    }
    if (n === 3) {
      return [1, 2];
    }
    return [1, 1];
  }

  // The mode a map of this size can use, wrap for four inputs or fewer and 3D above
  function fixMode() {
    const n = data.variables.length;
    if (n <= 4 && mode === "3d") {
      mode = "wrap";
    }
    if (n > 4 && mode === "wrap") {
      mode = "3d";
    }
  }

  function render(opts) {
    data = opts;
    hoverTerm = null;
    fixMode();
    const n = data.variables.length;
    if (n < 2) {
      stop3D();
      $("kmap-grid-container").style.display = "block";
      $("kmap-grid-container").innerHTML = "<div class=\"kmap-unavailable-note\"><span>K-Map is only available for <strong>2 or more inputs</strong>.</span></div>";
      $("kmap-svg-overlay").innerHTML = "";
      $("kmap-wrap-container").style.display = "none";
      $("kmap-3d-container").style.display = "none";
      return;
    }
    if (n <= 4) {
      stop3D();
      if (mode === "wrap") {
        renderWrap();
      } else {
        render2D();
      }
    } else if (mode === "3d") {
      render3D();
    } else {
      stop3D();
      renderPlanes();
    }
  }

  function render2D() {
    const container = $("kmap-grid-container");
    const svg = $("kmap-svg-overlay");
    $("kmap-3d-container").style.display = "none";
    $("kmap-wrap-container").style.display = "none";
    container.style.display = "block";
    container.style.gridTemplateColumns = "unset";
    container.style.gap = "0";
    container.style.transform = "none";
    svg.style.display = "block";

    const { variables } = data;
    const n = variables.length;
    const [rowsBits, colsBits] = splitBits(n);
    const rowVars = variables.slice(0, rowsBits);
    const colVars = variables.slice(rowsBits);
    const rowGray = grayCode(rowsBits);
    const colGray = grayCode(colsBits);

    let html = "<table class=\"kmap-table\">";
    html += `<tr>${cornerHtml(colVars, rowVars)}`;
    colGray.forEach((c) => { html += `<th>${c}</th>`; });
    html += "</tr>";
    rowGray.forEach((rg) => {
      html += `<tr><th>${rg}</th>`;
      colGray.forEach((cg) => {
        const m = parseInt(rg + cg, 2);
        const v = cellValue(m);
        html += `<td id="kmap-cell-${m}" class="kmap-cell val-${v}" data-minterm="${m}"><div class="kmap-minterm-label">${m}</div>${v}</td>`;
      });
      html += "</tr>";
    });
    container.innerHTML = html + "</table>";

    const wrapper = $("kmap-visual-wrapper");
    const rect = container.getBoundingClientRect();
    const availW = wrapper.clientWidth - 40;
    const availH = wrapper.clientHeight - 40;
    const mobile = window.innerWidth <= 900;
    let scale = Math.min(availW / rect.width, availH / rect.height);
    if (!isFinite(scale) || scale <= 0) {
      scale = 1;
    }
    if (mobile) {
      scale = Math.min(scale, 1);
    } else if (scale > 2.2) {
      scale = 2.2;
    }
    // A 4 by 4 map sets the largest cell size, smaller maps never get bigger cells than that
    const refGridPx = 50 + 4 * 80;
    let maxScale4 = Math.min(availW / refGridPx, availH / refGridPx);
    if (!isFinite(maxScale4) || maxScale4 <= 0) {
      maxScale4 = scale;
    }
    maxScale4 = Math.min(maxScale4, 2.2);
    if (n < 4) {
      scale = Math.min(scale, maxScale4);
    }
    container.style.transform = `scale(${scale})`;
    container.style.transformOrigin = "center center";
    lastSVG = { rowsBits, colsBits, rowGray, colGray, numPlanes: 1, zGray: null, scale };
    requestAnimationFrame(redrawSVG);
  }

  function renderPlanes() {
    const container = $("kmap-grid-container");
    const svg = $("kmap-svg-overlay");
    $("kmap-3d-container").style.display = "none";
    $("kmap-wrap-container").style.display = "none";
    container.style.display = "grid";
    container.style.gap = "20px";
    container.style.justifyContent = "center";
    container.style.alignItems = "center";
    container.style.gridTemplateColumns = "repeat(2, max-content)";
    container.style.transform = "none";
    svg.style.display = "block";

    const { variables } = data;
    const n = variables.length;
    const sub = variables.slice(n - 4);
    const rowVars = sub.slice(0, 2);
    const colVars = sub.slice(2);
    const rowGray = grayCode(2);
    const colGray = grayCode(2);
    const zVars = variables.slice(0, n - 4);
    const zGray = grayCode(n - 4);

    let html = "";
    zGray.forEach((zp) => {
      const planeName = zVars.map((v, i) => `${v}=${zp[i]}`).join(", ");
      html += `<div class="kmap-plane-wrapper"><div class="kmap-plane-name">${esc(planeName)}</div><table class="kmap-table">`;
      html += `<tr>${cornerHtml(colVars, rowVars)}`;
      colGray.forEach((c) => { html += `<th>${c}</th>`; });
      html += "</tr>";
      rowGray.forEach((rg) => {
        html += `<tr><th>${rg}</th>`;
        colGray.forEach((cg) => {
          const m = parseInt(zp + rg + cg, 2);
          const v = cellValue(m);
          html += `<td id="kmap-cell-${m}" class="kmap-cell val-${v}" data-minterm="${m}"><div class="kmap-minterm-label">${m}</div>${v}</td>`;
        });
        html += "</tr>";
      });
      html += "</table></div>";
    });
    container.innerHTML = html;

    const wrapper = $("kmap-visual-wrapper");
    const mobile = window.innerWidth <= 900;
    void container.offsetWidth;
    const rect = container.getBoundingClientRect();
    const pad = mobile ? 24 : 40;
    let scale = Math.min((wrapper.clientWidth - pad) / rect.width, (wrapper.clientHeight - pad) / rect.height);
    if (!isFinite(scale) || scale <= 0) {
      scale = 1;
    }
    scale = mobile ? Math.min(scale, 1) : Math.min(scale, 1.6);
    container.style.transform = `scale(${scale})`;
    container.style.transformOrigin = "center center";
    void container.offsetWidth;
    lastSVG = { rowsBits: 2, colsBits: 2, rowGray, colGray, numPlanes: zGray.length, zGray, scale };
    redrawSVG();
  }

  function redrawSVG() {
    if (!lastSVG || !data) {
      return;
    }
    const svg = $("kmap-svg-overlay");
    svg.setAttribute("width", svg.parentElement.clientWidth);
    svg.setAttribute("height", svg.parentElement.clientHeight);
    svg.innerHTML = "";
    const { rowsBits, colsBits, rowGray, colGray, numPlanes, zGray, scale } = lastSVG;
    if (numPlanes > 1) {
      zGray.forEach((z) => drawSVGLoops(rowsBits, colsBits, rowGray, colGray, z, scale));
    } else {
      drawSVGLoops(rowsBits, colsBits, rowGray, colGray, "", scale);
    }
  }

  // Pulls apart groups whose edges sit on the same grid line, measured in cells so scaling never hides a clash
  function shrinkGrid(boxes) {
    const extra = boxes.map(() => ({ top: 0, bottom: 0, left: 0, right: 0 }));
    const STEP = 6;
    const CAP = 18;
    const bump = (side, edge) => { side[edge] = Math.min(side[edge] + STEP, CAP); };
    for (let i = 0; i < boxes.length; i++) {
      for (let j = i + 1; j < boxes.length; j++) {
        const a = boxes[i];
        const b = boxes[j];
        if (a.idx === b.idx) {
          continue;
        }
        const rowOverlap = Math.min(a.rowHi, b.rowHi) - Math.max(a.rowLo, b.rowLo) + 1;
        const colOverlap = Math.min(a.colHi, b.colHi) - Math.max(a.colLo, b.colLo) + 1;
        if (colOverlap > 0) {
          if (a.rowLo === b.rowLo) {
            bump(extra[j], "top");
          }
          if (a.rowHi === b.rowHi) {
            bump(extra[j], "bottom");
          }
        }
        if (rowOverlap > 0) {
          if (a.colLo === b.colLo) {
            bump(extra[j], "left");
          }
          if (a.colHi === b.colHi) {
            bump(extra[j], "right");
          }
        }
      }
    }
    // Every piece of one wrapped group gets the same inset so the loop reads as one shape
    const byGroup = new Map();
    boxes.forEach((box, i) => {
      if (!byGroup.has(box.idx)) {
        byGroup.set(box.idx, []);
      }
      byGroup.get(box.idx).push(i);
    });
    byGroup.forEach((list) => {
      if (list.length <= 1) {
        return;
      }
      const max = { top: 0, bottom: 0, left: 0, right: 0 };
      list.forEach((i) => { Object.keys(max).forEach((s) => { max[s] = Math.max(max[s], extra[i][s]); }); });
      list.forEach((i) => { extra[i] = Object.assign({}, max); });
    });
    return extra;
  }

  function shrinkPixels(rects) {
    const extra = new Array(rects.length).fill(0);
    const eps = 2;
    for (let i = 0; i < rects.length; i++) {
      if (!rects[i]) {
        continue;
      }
      for (let j = i + 1; j < rects.length; j++) {
        if (!rects[j]) {
          continue;
        }
        const a = rects[i];
        const b = rects[j];
        const xo = Math.min(a.maxX, b.maxX) - Math.max(a.minX, b.minX);
        const yo = Math.min(a.maxY, b.maxY) - Math.max(a.minY, b.minY);
        const near = (p, q) => Math.abs(p - q) < eps;
        const h = xo > eps && (near(a.minY, b.minY) || near(a.minY, b.maxY) || near(a.maxY, b.minY) || near(a.maxY, b.maxY));
        const v = yo > eps && (near(a.minX, b.minX) || near(a.minX, b.maxX) || near(a.maxX, b.minX) || near(a.maxX, b.maxX));
        if (h || v) {
          extra[j] = Math.min(extra[j] + 4, 14);
        }
      }
    }
    return extra;
  }

  // Splits one cyclic axis into runs, flagging the side where a run continues across the map edge
  function axisRuns(present) {
    const L = present.length;
    if (present.every(Boolean)) {
      return [{ lo: 0, hi: L - 1, wrapLow: false, wrapHigh: false }];
    }
    const runs = [];
    let i = 0;
    while (i < L) {
      if (!present[i]) {
        i++;
        continue;
      }
      let j = i;
      while (j + 1 < L && present[j + 1]) {
        j++;
      }
      runs.push({ lo: i, hi: j });
      i = j + 1;
    }
    if (runs.length <= 1) {
      return runs.map((r) => ({ lo: r.lo, hi: r.hi, wrapLow: false, wrapHigh: false }));
    }
    return runs.map((r) => ({ lo: r.lo, hi: r.hi, wrapLow: r.lo === 0, wrapHigh: r.hi === L - 1 }));
  }

  // One rectangle of a loop, open and square on the sides where the group carries on past the wall
  function drawPiece(svg, x, y, w, h, color, wrap, scale) {
    const r = Math.min(12 * scale, w / 2, h / 2);
    const sw = Math.max(1, 3 * scale);
    const x2 = x + w;
    const y2 = y + h;
    const tl = !(wrap.top || wrap.left) ? r : 0;
    const tr = !(wrap.top || wrap.right) ? r : 0;
    const br = !(wrap.bottom || wrap.right) ? r : 0;
    const bl = !(wrap.bottom || wrap.left) ? r : 0;
    const fillPath = `M ${x + tl} ${y} L ${x2 - tr} ${y} ` +
      (tr > 0 ? `A ${tr} ${tr} 0 0 1 ${x2} ${y + tr} ` : `L ${x2} ${y} `) +
      `L ${x2} ${y2 - br} ` +
      (br > 0 ? `A ${br} ${br} 0 0 1 ${x2 - br} ${y2} ` : `L ${x2} ${y2} `) +
      `L ${x + bl} ${y2} ` +
      (bl > 0 ? `A ${bl} ${bl} 0 0 1 ${x} ${y2 - bl} ` : `L ${x} ${y2} `) +
      `L ${x} ${y + tl} ` +
      (tl > 0 ? `A ${tl} ${tl} 0 0 1 ${x + tl} ${y} ` : `L ${x} ${y} `) + "Z";
    const fill = document.createElementNS(SVG_NS, "path");
    fill.setAttribute("d", fillPath);
    fill.setAttribute("fill", color);
    fill.setAttribute("fill-opacity", "0.2");
    svg.appendChild(fill);
    const segs = [
      !wrap.top && `M ${x + tl} ${y} L ${x2 - tr} ${y}`,
      tr > 0 && `M ${x2 - tr} ${y} A ${tr} ${tr} 0 0 1 ${x2} ${y + tr}`,
      !wrap.right && `M ${x2} ${y + tr} L ${x2} ${y2 - br}`,
      br > 0 && `M ${x2} ${y2 - br} A ${br} ${br} 0 0 1 ${x2 - br} ${y2}`,
      !wrap.bottom && `M ${x2 - br} ${y2} L ${x + bl} ${y2}`,
      bl > 0 && `M ${x + bl} ${y2} A ${bl} ${bl} 0 0 1 ${x} ${y2 - bl}`,
      !wrap.left && `M ${x} ${y2 - bl} L ${x} ${y + tl}`,
      tl > 0 && `M ${x} ${y + tl} A ${tl} ${tl} 0 0 1 ${x + tl} ${y}`,
    ].filter(Boolean);
    if (!segs.length) {
      return;
    }
    const stroke = document.createElementNS(SVG_NS, "path");
    stroke.setAttribute("d", segs.join(" "));
    stroke.setAttribute("fill", "none");
    stroke.setAttribute("stroke", color);
    stroke.setAttribute("stroke-width", String(sw));
    svg.appendChild(stroke);
  }

  function drawSVGLoops(rowsBits, colsBits, rowGray, colGray, zOffset, scale) {
    const svg = $("kmap-svg-overlay");
    const solution = data.solution;
    if (!solution || !solution.length) {
      return;
    }
    const wrapperRect = svg.parentElement.getBoundingClientRect();
    const zBits = data.variables.length - rowsBits - colsBits;
    const pieces = [];
    solution.forEach((term, idx) => {
      if (!shown(term)) {
        return;
      }
      const zPart = term.slice(0, zBits);
      for (let k = 0; k < zBits; k++) {
        if (zPart[k] !== "-" && zPart[k] !== zOffset[k]) {
          return;
        }
      }
      const rowBits = term.slice(zBits, zBits + rowsBits);
      const colBits = term.slice(zBits + rowsBits);
      const match = (bits, g) => [...g].every((ch, k) => bits[k] === "-" || bits[k] === ch);
      const rowPresent = rowGray.map((g) => match(rowBits, g));
      const colPresent = colGray.map((g) => match(colBits, g));
      if (!rowPresent.some(Boolean) || !colPresent.some(Boolean)) {
        return;
      }
      axisRuns(rowPresent).forEach((rr) => {
        axisRuns(colPresent).forEach((cr) => {
          const tl = $(`kmap-cell-${parseInt(zOffset + rowGray[rr.lo] + colGray[cr.lo], 2)}`);
          const br = $(`kmap-cell-${parseInt(zOffset + rowGray[rr.hi] + colGray[cr.hi], 2)}`);
          if (!tl || !br) {
            return;
          }
          const a = tl.getBoundingClientRect();
          const b = br.getBoundingClientRect();
          pieces.push({
            idx,
            rect: { minX: a.left - wrapperRect.left, minY: a.top - wrapperRect.top, maxX: b.right - wrapperRect.left, maxY: b.bottom - wrapperRect.top },
            rowLo: rr.lo, rowHi: rr.hi, colLo: cr.lo, colHi: cr.hi,
            wrapTop: rr.wrapLow, wrapBottom: rr.wrapHigh, wrapLeft: cr.wrapLow, wrapRight: cr.wrapHigh,
          });
        });
      });
    });
    if (!pieces.length) {
      return;
    }
    const extra = shrinkGrid(pieces);
    pieces.forEach((p, i) => {
      const color = LOOP_COLORS[p.idx % LOOP_COLORS.length];
      const r = p.rect;
      const s = extra[i];
      const pt = p.wrapTop ? 0 : (5 + s.top) * scale;
      const pb = p.wrapBottom ? 0 : (5 + s.bottom) * scale;
      const pl = p.wrapLeft ? 0 : (5 + s.left) * scale;
      const pr = p.wrapRight ? 0 : (5 + s.right) * scale;
      const w = Math.max(2, r.maxX - r.minX - pl - pr);
      const h = Math.max(2, r.maxY - r.minY - pt - pb);
      drawPiece(svg, r.minX + pl, r.minY + pt, w, h, color, { top: p.wrapTop, bottom: p.wrapBottom, left: p.wrapLeft, right: p.wrapRight }, scale);
    });
  }

  // The endless wrap view, tiles of the map repeat so groups that cross an edge read as one
  function renderWrap() {
    const wrapContainer = $("kmap-wrap-container");
    const surface = $("kmap-wrap-surface");
    const wrapSvg = $("kmap-wrap-svg-overlay");
    const wrapper = $("kmap-visual-wrapper");
    $("kmap-grid-container").style.display = "none";
    $("kmap-svg-overlay").style.display = "none";
    $("kmap-3d-container").style.display = "none";
    wrapContainer.style.display = "block";

    const { variables } = data;
    const n = variables.length;
    const [rowsBits, colsBits] = splitBits(n);
    const rowVars = variables.slice(0, rowsBits);
    const colVars = variables.slice(rowsBits);
    const rowGray = grayCode(rowsBits);
    const colGray = grayCode(colsBits);
    const C = WRAP_CELL_SIZE;

    let tile = "<table class=\"wrap-tile\">";
    rowGray.forEach((rg) => {
      tile += "<tr>";
      colGray.forEach((cg) => {
        const m = parseInt(rg + cg, 2);
        const v = cellValue(m);
        tile += `<td class="kmap-cell val-${v}" data-minterm="${m}" style="width:${C}px;height:${C}px;min-width:${C}px;min-height:${C}px;font-size:${Math.round(C * 0.4)}px"><div class="kmap-minterm-label">${m}</div>${v}</td>`;
      });
      tile += "</tr>";
    });
    tile += "</table>";

    const w = colGray.length * C;
    const h = rowGray.length * C;
    const tilesX = Math.ceil(wrapper.clientWidth / w) + 3;
    const tilesY = Math.ceil(wrapper.clientHeight / h) + 3;
    let grid = `<div class="wrap-grid" style="grid-template-columns:repeat(${tilesX}, max-content);grid-template-rows:repeat(${tilesY}, max-content)">`;
    for (let i = 0; i < tilesX * tilesY; i++) {
      grid += `<div id="wrap-tile-${i}">${tile}</div>`;
    }
    grid += "</div>";

    let head = `<div id="wrap-corner" class="kmap-corner"><svg><line x1="0" y1="0" x2="100%" y2="100%" stroke="var(--rule)" stroke-width="1.5"/></svg><div class="kmap-corner-col">${esc(colVars.join(""))}</div><div class="kmap-corner-row">${esc(rowVars.join(""))}</div></div>`;
    head += "<div id=\"wrap-top-header\">";
    for (let i = 0; i < tilesX; i++) {
      colGray.forEach((c) => { head += `<div style="width:${C}px">${c}</div>`; });
    }
    head += "</div><div id=\"wrap-left-header\">";
    for (let i = 0; i < tilesY; i++) {
      rowGray.forEach((r) => { head += `<div style="height:${C}px">${r}</div>`; });
    }
    head += "</div>";
    surface.innerHTML = head + grid;
    surface.appendChild(wrapSvg);

    const update = () => {
      let tx = wrapDrag.offX % w;
      if (tx > 0) {
        tx -= w;
      }
      let ty = wrapDrag.offY % h;
      if (ty > 0) {
        ty -= h;
      }
      const gridEl = surface.children[3];
      gridEl.style.transform = `translate(${tx - w + 50}px, ${ty - h + 50}px)`;
      wrapSvg.style.transform = `translate(${tx - w + 50}px, ${ty - h + 50}px)`;
      $("wrap-top-header").style.transform = `translateX(${tx - w}px)`;
      $("wrap-left-header").style.transform = `translateY(${ty - h}px)`;
    };
    lastWrap = { rowsBits, colsBits, rowGray, colGray, tilesX, tilesY, update };

    if (!wrapInitialized) {
      wrapInitialized = true;
      let pending = false;
      const move = (x, y) => {
        const dx = x - wrapDrag.startX;
        const dy = y - wrapDrag.startY;
        if (Math.abs(dx) > 1 || Math.abs(dy) > 1) {
          wrapDrag.hasMoved = true;
        }
        wrapDrag.offX += dx;
        wrapDrag.offY += dy;
        wrapDrag.startX = x;
        wrapDrag.startY = y;
        if (!pending) {
          pending = true;
          requestAnimationFrame(() => {
            pending = false;
            if (lastWrap) {
              lastWrap.update();
            }
          });
        }
      };
      wrapContainer.addEventListener("mousedown", (e) => {
        wrapDrag.isDragging = true;
        wrapDrag.startX = e.clientX;
        wrapDrag.startY = e.clientY;
        wrapDrag.hasMoved = false;
        wrapContainer.style.cursor = "grabbing";
      });
      window.addEventListener("mousemove", (e) => {
        if (wrapDrag.isDragging) {
          move(e.clientX, e.clientY);
        }
      });
      window.addEventListener("mouseup", () => {
        wrapDrag.isDragging = false;
        wrapContainer.style.cursor = "grab";
      });
      wrapContainer.addEventListener("touchstart", (e) => {
        if (e.touches.length === 1) {
          wrapDrag.isDragging = true;
          wrapDrag.startX = e.touches[0].clientX;
          wrapDrag.startY = e.touches[0].clientY;
          wrapDrag.hasMoved = false;
        }
      }, { passive: false });
      window.addEventListener("touchmove", (e) => {
        if (wrapDrag.isDragging && e.touches.length === 1) {
          e.preventDefault();
          move(e.touches[0].clientX, e.touches[0].clientY);
        }
      }, { passive: false });
      window.addEventListener("touchend", () => { wrapDrag.isDragging = false; });
    }
    update();
    requestAnimationFrame(drawWrapLoops);
  }

  function cyclicRun(matches, len) {
    if (matches.length >= len) {
      return { start: 0, count: len };
    }
    const set = new Set(matches);
    for (const m of matches) {
      if (!set.has((m - 1 + len) % len)) {
        return { start: m, count: matches.length };
      }
    }
    return { start: matches[0], count: matches.length };
  }

  function drawWrapLoops() {
    const wrapSvg = $("kmap-wrap-svg-overlay");
    const surface = $("kmap-wrap-surface");
    if (!lastWrap || !wrapSvg || !surface.children[3]) {
      return;
    }
    const { rowsBits, rowGray, colGray, tilesX, tilesY } = lastWrap;
    const solution = data.solution || [];
    wrapSvg.innerHTML = "";
    const gridEl = surface.children[3];
    wrapSvg.setAttribute("width", gridEl.scrollWidth);
    wrapSvg.setAttribute("height", gridEl.scrollHeight);
    const sRect = gridEl.getBoundingClientRect();
    const C = WRAP_CELL_SIZE;
    const k = C / 80;
    for (let i = 0; i < tilesX * tilesY; i++) {
      const tile = $(`wrap-tile-${i}`);
      if (!tile) {
        continue;
      }
      const tRect = tile.getBoundingClientRect();
      const ox = tRect.left - sRect.left;
      const oy = tRect.top - sRect.top;
      const rects = solution.map((term) => {
        if (!shown(term)) {
          return null;
        }
        const rm = [];
        rowGray.forEach((g, r) => {
          if ([...g].every((ch, b) => term[b] === "-" || term[b] === ch)) {
            rm.push(r);
          }
        });
        const cm = [];
        colGray.forEach((g, c) => {
          if ([...g].every((ch, b) => term[rowsBits + b] === "-" || term[rowsBits + b] === ch)) {
            cm.push(c);
          }
        });
        if (!rm.length || !cm.length) {
          return null;
        }
        const rr = cyclicRun(rm, rowGray.length);
        const cr = cyclicRun(cm, colGray.length);
        const minX = ox + cr.start * C;
        const minY = oy + rr.start * C;
        return { minX, minY, maxX: minX + cr.count * C, maxY: minY + rr.count * C };
      });
      const extra = shrinkPixels(rects);
      rects.forEach((r, idx) => {
        if (!r) {
          return;
        }
        const color = LOOP_COLORS[idx % LOOP_COLORS.length];
        const pad = (5 + extra[idx]) * k;
        const w = Math.max(2, r.maxX - r.minX - pad * 2);
        const h = Math.max(2, r.maxY - r.minY - pad * 2);
        const rect = document.createElementNS(SVG_NS, "rect");
        rect.setAttribute("x", r.minX + pad);
        rect.setAttribute("y", r.minY + pad);
        rect.setAttribute("width", w);
        rect.setAttribute("height", h);
        rect.setAttribute("fill", color);
        rect.setAttribute("fill-opacity", "0.2");
        rect.setAttribute("stroke", color);
        rect.setAttribute("stroke-width", String(Math.max(1, 3 * k)));
        rect.setAttribute("rx", String(Math.min(12 * k, w / 2, h / 2)));
        wrapSvg.appendChild(rect);
      });
    }
  }

  // The 3D view, one cube per cell with the five and six input maps stacked as layers
  const K3 = {
    exploded: false, wireframeOnly: false, ctx: null, raf: null, renderer: null, scene: null, camera: null,
    cubes: [], helpers: [], rot: { theta: 0.7, phi: 1.05, radius: 8.5 }, vel: { theta: 0, phi: 0 },
    drag: { active: false, moved: false, startX: 0, startY: 0, lastX: 0, lastY: 0 }, onResize: null, onMove: null, onUp: null,
  };
  const K3_COLOR = { one: 0x34C759, dc: 0x8A8F98, zero: 0xFF3B30 };
  const ICONS = {
    explode: "<svg viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\"><path d=\"M12 3v5M12 16v5M4 12h5M15 12h5M6 6l3 3M18 6l-3 3M6 18l3-3M18 18l-3-3\"/></svg>",
    reset: "<svg viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\"><path d=\"M3 12a9 9 0 1 0 3-6.7\"/><path d=\"M3 4v5h5\"/></svg>",
    wireframe: "<svg viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\"><path d=\"M12 2l9 5v10l-9 5-9-5V7z\"/><path d=\"M3 7l9 5 9-5M12 12v10\"/></svg>",
  };

  function fitRadius(w, h) {
    const aspect = w / h;
    return aspect < 1 ? 11 / aspect : 11;
  }

  function stop3D() {
    if (K3.raf) {
      cancelAnimationFrame(K3.raf);
    }
    K3.raf = null;
    ["onResize", "onMove", "onUp"].forEach((key, i) => {
      if (K3[key]) {
        window.removeEventListener(["resize", "mousemove", "mouseup"][i], K3[key]);
        K3[key] = null;
      }
    });
    if (K3.renderer) {
      K3.renderer.dispose();
    }
    K3.renderer = null;
    K3.scene = null;
    K3.camera = null;
    K3.cubes = [];
    K3.helpers = [];
    K3.ctx = null;
  }

  function render3D() {
    const box = $("kmap-3d-container");
    $("kmap-grid-container").style.display = "none";
    $("kmap-svg-overlay").style.display = "none";
    $("kmap-wrap-container").style.display = "none";
    box.style.display = "block";
    const { variables } = data;
    const n = variables.length;
    const prevN = K3.ctx ? K3.ctx.n : null;
    stop3D();
    box.innerHTML = "";
    if (typeof THREE === "undefined") {
      box.innerHTML = "<div class=\"kmap-unavailable-note\">3D engine failed to load.</div>";
      return;
    }
    const numLayers = n === 5 ? 2 : 4;
    const zVars = variables.slice(0, n - 4);
    const zGray = grayCode(n - 4);
    const rowGray = grayCode(2);
    const colGray = grayCode(2);
    box.innerHTML = `<div class="kmap-3d-toolbar"><div class="kmap-3d-tbtn" id="kmap3d-explode-btn" title="Explode or collapse the lattice">${ICONS.explode}</div><div class="kmap-3d-tbtn" id="kmap3d-wireframe-btn" title="Wireframe only">${ICONS.wireframe}</div><div class="kmap-3d-tbtn" id="kmap3d-reset-btn" title="Reset view">${ICONS.reset}</div></div>
      <div class="kmap-3d-legend"><span><i style="background:#34C759"></i>1</span><span><i style="background:#FF3B30"></i>0</span><span><i style="background:#8A8F98"></i>X</span></div>
      <div class="kmap-3d-canvas-wrap" id="kmap-3d-canvas-wrap"></div>
      <div class="kmap-3d-controls"><span class="ctrl-hint">Drag to rotate &bull; scroll to zoom &bull; click a cube to toggle it &bull; Explode pulls the lattice apart</span></div>`;
    const wrap = $("kmap-3d-canvas-wrap");
    const width = wrap.clientWidth || 600;
    const height = wrap.clientHeight || 380;
    if (prevN === null || prevN !== n) {
      K3.rot.radius = fitRadius(width, height);
    }
    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera(45, width / height, 0.1, 100);
    const renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true, preserveDrawingBuffer: true });
    renderer.setSize(width, height);
    renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    wrap.appendChild(renderer.domElement);
    scene.add(new THREE.AmbientLight(0xffffff, 0.75));
    const light = new THREE.DirectionalLight(0xffffff, 0.55);
    light.position.set(5, 7, 6);
    scene.add(light);
    Object.assign(K3, { renderer, scene, camera, ctx: { n, numLayers, zGray, rowGray, colGray } });

    const cubeSize = 0.85;
    const spacing = 1.25;
    const explodeGap = 1.45;
    const axisPos = (i, count, gap) => (i - (count - 1) / 2) * gap;
    const cubeGeo = new THREE.BoxGeometry(cubeSize, cubeSize, cubeSize);
    const edgesGeo = new THREE.EdgesGeometry(cubeGeo);
    const sphereGeo = new THREE.SphereGeometry(cubeSize * 0.16, 16, 12);
    for (let l = 0; l < numLayers; l++) {
      for (let r = 0; r < 4; r++) {
        for (let c = 0; c < 4; c++) {
          const minterm = parseInt(zGray[l] + rowGray[r] + colGray[c], 2);
          const val = cellValue(minterm);
          const stateColor = K3_COLOR[val === "1" ? "one" : val === "X" ? "dc" : "zero"];
          const material = new THREE.MeshStandardMaterial({ color: K3_COLOR.dc, transparent: true, opacity: 0.2, depthWrite: false, side: THREE.DoubleSide });
          const mesh = new THREE.Mesh(cubeGeo, material);
          mesh.visible = !K3.wireframeOnly;
          const outline = thickEdges(edgesGeo, 0xffffff, 0.45);
          outline.visible = !K3.wireframeOnly;
          const sphere = new THREE.Mesh(sphereGeo, new THREE.MeshStandardMaterial({ color: stateColor, roughness: 0.35, metalness: 0.1 }));
          const label = makeLabel(minterm);
          label.position.set(0, cubeSize / 2 + 0.28, 0);
          const holder = new THREE.Group();
          holder.add(mesh, outline, sphere, label);
          const base = { x: axisPos(c, 4, spacing), y: -axisPos(l, numLayers, spacing), z: axisPos(r, 4, spacing) };
          const exploded = { x: axisPos(c, 4, spacing + explodeGap), y: -axisPos(l, numLayers, spacing + explodeGap), z: axisPos(r, 4, spacing + explodeGap) };
          const start = K3.exploded ? exploded : base;
          holder.position.set(start.x, start.y, start.z);
          mesh.userData.minterm = minterm;
          scene.add(holder);
          K3.cubes.push({ mesh, holder, outline, sphere, r, c, l, minterm, base, exploded });
        }
      }
    }
    for (let l = 0; l < numLayers; l++) {
      const tag = makeLabel(`${zVars.join("")}=${zGray[l]}`, true);
      const tx = axisPos(0, 4, spacing) - 1.3;
      const tz = axisPos(0, 4, spacing) + 1.3;
      const by = -axisPos(l, numLayers, spacing);
      const ey = -axisPos(l, numLayers, spacing + explodeGap);
      tag.position.set(tx, K3.exploded ? ey : by, tz);
      scene.add(tag);
      K3.cubes.push({ mesh: tag, isLayerTag: true, base: { x: tx, y: by, z: tz }, exploded: { x: tx, y: ey, z: tz } });
    }
    updateGroups3D();
    toolbar3D();
    wire3D();
    camera3D();
    K3.raf = requestAnimationFrame(animate3D);
  }

  function thickEdges(edgesGeo, color, opacity) {
    const group = new THREE.Group();
    const halo = new THREE.LineSegments(edgesGeo, new THREE.LineBasicMaterial({ color, transparent: true, opacity: opacity * 0.5 }));
    halo.scale.setScalar(1.045);
    group.add(halo);
    group.add(new THREE.LineSegments(edgesGeo, new THREE.LineBasicMaterial({ color, transparent: true, opacity })));
    return group;
  }

  function makeLabel(text, muted) {
    const str = String(text);
    const cw = muted ? 256 : 128;
    const ch = 128;
    const canvas = document.createElement("canvas");
    canvas.width = cw;
    canvas.height = ch;
    const ctx = canvas.getContext("2d");
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillStyle = muted ? "rgba(148,163,184,0.95)" : "rgba(255,255,255,0.95)";
    let size = muted ? 52 : 56;
    ctx.font = `bold ${size}px system-ui, sans-serif`;
    while (ctx.measureText(str).width > cw * 0.86 && size > 16) {
      size -= 2;
      ctx.font = `bold ${size}px system-ui, sans-serif`;
    }
    ctx.fillText(str, cw / 2, ch / 2 + size * 0.05);
    const texture = new THREE.CanvasTexture(canvas);
    const sprite = new THREE.Sprite(new THREE.SpriteMaterial({ map: texture, transparent: true, depthTest: false }));
    sprite.scale.set(0.42 * (cw / ch), 0.42, 1);
    return sprite;
  }

  function shrink3D(boxes) {
    const extra = new Array(boxes.length).fill(0);
    const eps = 0.05;
    const near = (p, q) => Math.abs(p - q) < eps;
    const same = (a, b, lo, hi) => near(a[lo], b[lo]) || near(a[lo], b[hi]) || near(a[hi], b[lo]) || near(a[hi], b[hi]);
    for (let i = 0; i < boxes.length; i++) {
      for (let j = i + 1; j < boxes.length; j++) {
        const a = boxes[i];
        const b = boxes[j];
        const xo = Math.min(a.maxX, b.maxX) - Math.max(a.minX, b.minX);
        const yo = Math.min(a.maxY, b.maxY) - Math.max(a.minY, b.minY);
        const zo = Math.min(a.maxZ, b.maxZ) - Math.max(a.minZ, b.minZ);
        const face = (yo > eps && zo > eps && same(a, b, "minX", "maxX")) || (xo > eps && zo > eps && same(a, b, "minY", "maxY")) || (xo > eps && yo > eps && same(a, b, "minZ", "maxZ"));
        if (face) {
          extra[j] = Math.min(extra[j] + 0.07, 0.22);
        }
      }
    }
    return extra;
  }

  function edgeTube(p1, p2, radius, material) {
    const a = new THREE.Vector3(...p1);
    const b = new THREE.Vector3(...p2);
    const dir = new THREE.Vector3().subVectors(b, a);
    const len = dir.length();
    if (len < 1e-6) {
      return null;
    }
    const mesh = new THREE.Mesh(new THREE.CylinderGeometry(radius, radius, len, 6, 1, false), material);
    mesh.position.copy(a).addScaledVector(dir, 0.5);
    mesh.quaternion.setFromUnitVectors(new THREE.Vector3(0, 1, 0), dir.normalize());
    return mesh;
  }

  function boxEdge(group, p1, p2, dashed, material) {
    const add = (a, b) => {
      const t = edgeTube(a, b, 0.032, material);
      if (t) {
        group.add(t);
      }
    };
    if (!dashed) {
      add(p1, p2);
      return;
    }
    const a = new THREE.Vector3(...p1);
    const b = new THREE.Vector3(...p2);
    const total = a.distanceTo(b);
    const dir = new THREE.Vector3().subVectors(b, a).normalize();
    for (let t = 0; t < total; t += 0.29) {
      const sa = a.clone().addScaledVector(dir, t);
      const sb = a.clone().addScaledVector(dir, Math.min(t + 0.16, total));
      add([sa.x, sa.y, sa.z], [sb.x, sb.y, sb.z]);
    }
  }

  function groupWireframe(box, color, wf) {
    const center = box.getCenter(new THREE.Vector3());
    const E = 0.28;
    const x0 = box.min.x - center.x - (wf.xLow ? E : 0);
    const x1 = box.max.x - center.x + (wf.xHigh ? E : 0);
    const y0 = box.min.y - center.y - (wf.yLow ? E : 0);
    const y1 = box.max.y - center.y + (wf.yHigh ? E : 0);
    const z0 = box.min.z - center.z - (wf.zLow ? E : 0);
    const z1 = box.max.z - center.z + (wf.zHigh ? E : 0);
    const group = new THREE.Group();
    group.position.copy(center);
    const m = new THREE.MeshBasicMaterial({ color });
    const e = (p, q, d) => boxEdge(group, p, q, d, m);
    e([x0, y0, z0], [x1, y0, z0], wf.yLow || wf.zLow);
    e([x0, y0, z1], [x1, y0, z1], wf.yLow || wf.zHigh);
    e([x0, y1, z0], [x1, y1, z0], wf.yHigh || wf.zLow);
    e([x0, y1, z1], [x1, y1, z1], wf.yHigh || wf.zHigh);
    e([x0, y0, z0], [x0, y1, z0], wf.xLow || wf.zLow);
    e([x0, y0, z1], [x0, y1, z1], wf.xLow || wf.zHigh);
    e([x1, y0, z0], [x1, y1, z0], wf.xHigh || wf.zLow);
    e([x1, y0, z1], [x1, y1, z1], wf.xHigh || wf.zHigh);
    e([x0, y0, z0], [x0, y0, z1], wf.xLow || wf.yLow);
    e([x1, y0, z0], [x1, y0, z1], wf.xHigh || wf.yLow);
    e([x0, y1, z0], [x0, y1, z1], wf.xLow || wf.yHigh);
    e([x1, y1, z0], [x1, y1, z1], wf.xHigh || wf.yHigh);
    return group;
  }

  function updateGroups3D() {
    const ctx = K3.ctx;
    const scene = K3.scene;
    if (!ctx || !scene) {
      return;
    }
    K3.helpers.forEach((h) => {
      scene.remove(h);
      h.traverse((o) => {
        if (o.geometry) {
          o.geometry.dispose();
        }
        if (o.material) {
          o.material.dispose();
        }
      });
    });
    K3.helpers = [];
    const solution = data.solution || [];
    const { numLayers, zGray, rowGray, colGray } = ctx;
    const zBits = ctx.n - 4;
    const pieces = [];
    const match = (bits, g) => [...g].every((ch, k) => bits[k] === "-" || bits[k] === ch);
    solution.forEach((term, idx) => {
      if (!shown(term)) {
        return;
      }
      const color = parseInt(LOOP_COLORS[idx % LOOP_COLORS.length].slice(1), 16);
      const lp = [];
      for (let l = 0; l < numLayers; l++) {
        lp.push(match(term.slice(0, zBits), zGray[l]));
      }
      const rp = rowGray.map((g) => match(term.slice(zBits, zBits + 2), g));
      const cp = colGray.map((g) => match(term.slice(zBits + 2), g));
      if (!lp.some(Boolean) || !rp.some(Boolean) || !cp.some(Boolean)) {
        return;
      }
      axisRuns(lp).forEach((lr) => {
        axisRuns(rp).forEach((rr) => {
          axisRuns(cp).forEach((cr) => {
            const members = K3.cubes.filter((q) => !q.isLayerTag && q.l >= lr.lo && q.l <= lr.hi && q.r >= rr.lo && q.r <= rr.hi && q.c >= cr.lo && q.c <= cr.hi);
            if (members.length) {
              pieces.push({ color, members, wf: { xLow: cr.wrapLow, xHigh: cr.wrapHigh, yLow: lr.wrapHigh, yHigh: lr.wrapLow, zLow: rr.wrapLow, zHigh: rr.wrapHigh } });
            }
          });
        });
      });
    });
    const boxOf = (p, pad) => {
      const b = new THREE.Box3();
      p.members.forEach((m) => {
        const q = K3.exploded ? m.exploded : m.base;
        b.expandByPoint(new THREE.Vector3(q.x - pad, q.y - pad, q.z - pad));
        b.expandByPoint(new THREE.Vector3(q.x + pad, q.y + pad, q.z + pad));
      });
      return b;
    };
    const extra = shrink3D(pieces.map((p) => {
      const b = boxOf(p, 0.55);
      return { minX: b.min.x, maxX: b.max.x, minY: b.min.y, maxY: b.max.y, minZ: b.min.z, maxZ: b.max.z };
    }));
    pieces.forEach((p, i) => {
      const helper = groupWireframe(boxOf(p, Math.max(0.25, 0.55 - extra[i])), p.color, p.wf);
      scene.add(helper);
      K3.helpers.push(helper);
    });
  }

  function toolbar3D() {
    const ex = $("kmap3d-explode-btn");
    const wf = $("kmap3d-wireframe-btn");
    if (ex) {
      ex.classList.toggle("active", K3.exploded);
    }
    if (wf) {
      wf.classList.toggle("active", K3.wireframeOnly);
    }
  }

  function wire3D() {
    const wrap = $("kmap-3d-canvas-wrap");
    const dom = K3.renderer.domElement;
    $("kmap3d-explode-btn").addEventListener("click", () => {
      K3.exploded = !K3.exploded;
      updateGroups3D();
      toolbar3D();
    });
    $("kmap3d-wireframe-btn").addEventListener("click", () => {
      K3.wireframeOnly = !K3.wireframeOnly;
      K3.cubes.forEach((q) => {
        if (!q.isLayerTag) {
          q.mesh.visible = !K3.wireframeOnly;
          q.outline.visible = !K3.wireframeOnly;
        }
      });
      toolbar3D();
    });
    $("kmap3d-reset-btn").addEventListener("click", () => {
      K3.exploded = false;
      K3.wireframeOnly = false;
      K3.cubes.forEach((q) => {
        if (!q.isLayerTag) {
          q.mesh.visible = true;
          q.outline.visible = true;
        }
      });
      K3.rot = { theta: 0.7, phi: 1.05, radius: fitRadius(wrap.clientWidth || 600, wrap.clientHeight || 380) };
      K3.vel = { theta: 0, phi: 0 };
      updateGroups3D();
      camera3D();
      toolbar3D();
    });
    const raycaster = new THREE.Raycaster();
    const mouse = new THREE.Vector2();
    let lastT = 0;
    const down = (x, y) => {
      Object.assign(K3.drag, { active: true, moved: false, startX: x, startY: y, lastX: x, lastY: y });
      K3.vel = { theta: 0, phi: 0 };
      lastT = performance.now();
      dom.style.cursor = "grabbing";
    };
    const move = (x, y) => {
      if (!K3.drag.active) {
        return;
      }
      const dx = x - K3.drag.lastX;
      const dy = y - K3.drag.lastY;
      if (Math.hypot(x - K3.drag.startX, y - K3.drag.startY) > 10) {
        K3.drag.moved = true;
      }
      K3.rot.theta -= dx * 0.008;
      K3.rot.phi = Math.min(Math.max(K3.rot.phi - dy * 0.008, 0.25), Math.PI - 0.25);
      K3.drag.lastX = x;
      K3.drag.lastY = y;
      const now = performance.now();
      const dt = Math.min(Math.max(now - lastT, 1), 100);
      lastT = now;
      K3.vel.theta = K3.vel.theta * 0.5 + dx * 0.008 * (16.6 / dt) * 0.5;
      K3.vel.phi = K3.vel.phi * 0.5 + dy * 0.008 * (16.6 / dt) * 0.5;
      camera3D();
    };
    const up = (x, y) => {
      if (K3.drag.active && !K3.drag.moved && data.onCell) {
        const rect = dom.getBoundingClientRect();
        mouse.x = ((x - rect.left) / rect.width) * 2 - 1;
        mouse.y = -((y - rect.top) / rect.height) * 2 + 1;
        raycaster.setFromCamera(mouse, K3.camera);
        const hits = raycaster.intersectObjects(K3.cubes.filter((q) => !q.isLayerTag).map((q) => q.mesh), false);
        if (hits.length) {
          data.onCell(hits[0].object.userData.minterm);
        }
      }
      K3.drag.active = false;
      dom.style.cursor = "grab";
    };
    dom.style.cursor = "grab";
    dom.style.touchAction = "none";
    dom.addEventListener("mousedown", (e) => down(e.clientX, e.clientY));
    K3.onMove = (e) => move(e.clientX, e.clientY);
    K3.onUp = (e) => up(e.clientX, e.clientY);
    window.addEventListener("mousemove", K3.onMove);
    window.addEventListener("mouseup", K3.onUp);
    dom.addEventListener("wheel", (e) => {
      e.preventDefault();
      K3.rot.radius = Math.min(Math.max(K3.rot.radius + e.deltaY * 0.01, 4), 50);
      camera3D();
    }, { passive: false });
    let pinch = 0;
    dom.addEventListener("touchstart", (e) => {
      e.preventDefault();
      if (e.touches.length === 1) {
        down(e.touches[0].clientX, e.touches[0].clientY);
      } else if (e.touches.length === 2) {
        K3.drag.active = false;
        pinch = Math.hypot(e.touches[0].clientX - e.touches[1].clientX, e.touches[0].clientY - e.touches[1].clientY);
      }
    }, { passive: false });
    dom.addEventListener("touchmove", (e) => {
      e.preventDefault();
      if (e.touches.length === 1) {
        move(e.touches[0].clientX, e.touches[0].clientY);
      } else if (e.touches.length === 2) {
        const d = Math.hypot(e.touches[0].clientX - e.touches[1].clientX, e.touches[0].clientY - e.touches[1].clientY);
        if (pinch > 0) {
          K3.rot.radius = Math.min(Math.max(K3.rot.radius - (d - pinch) * 0.03, 4), 50);
          camera3D();
        }
        pinch = d;
      }
    }, { passive: false });
    dom.addEventListener("touchend", (e) => {
      const t = e.changedTouches && e.changedTouches[0];
      up(t ? t.clientX : K3.drag.lastX, t ? t.clientY : K3.drag.lastY);
      pinch = 0;
    });
    K3.onResize = () => {
      const w = wrap.clientWidth;
      const h = wrap.clientHeight;
      if (!w || !h || !K3.renderer) {
        return;
      }
      K3.camera.aspect = w / h;
      K3.camera.updateProjectionMatrix();
      K3.renderer.setSize(w, h);
      K3.rot.radius = Math.max(K3.rot.radius, fitRadius(w, h));
      camera3D();
    };
    window.addEventListener("resize", K3.onResize);
  }

  function camera3D() {
    if (!K3.camera) {
      return;
    }
    const { theta, phi, radius } = K3.rot;
    K3.camera.position.set(radius * Math.sin(phi) * Math.sin(theta), radius * Math.cos(phi), radius * Math.sin(phi) * Math.cos(theta));
    K3.camera.lookAt(0, 0, 0);
  }

  function animate3D() {
    if (!K3.renderer || !K3.scene || !K3.camera) {
      return;
    }
    if (!K3.drag.active) {
      const v = K3.vel;
      if (Math.abs(v.theta) > 0.00008 || Math.abs(v.phi) > 0.00008) {
        K3.rot.theta -= v.theta;
        K3.rot.phi = Math.min(Math.max(K3.rot.phi - v.phi, 0.25), Math.PI - 0.25);
        v.theta *= 0.945;
        v.phi *= 0.945;
        camera3D();
      }
    }
    K3.cubes.forEach((q) => {
      const t = K3.exploded ? q.exploded : q.base;
      const p = (q.holder || q.mesh).position;
      const dx = t.x - p.x;
      const dy = t.y - p.y;
      const dz = t.z - p.z;
      if (Math.abs(dx) + Math.abs(dy) + Math.abs(dz) > 0.002) {
        p.x += dx * 0.15;
        p.y += dy * 0.15;
        p.z += dz * 0.15;
      } else {
        p.set(t.x, t.y, t.z);
      }
    });
    K3.renderer.render(K3.scene, K3.camera);
    K3.raf = requestAnimationFrame(animate3D);
  }

  // Shows only one group while its term is under the mouse, null shows them all again
  function hover(term) {
    if (hoverTerm === term || !data) {
      return;
    }
    hoverTerm = term;
    if (mode === "wrap") {
      drawWrapLoops();
    } else if (mode === "3d") {
      updateGroups3D();
    } else {
      redrawSVG();
    }
  }

  function toggle() {
    if (!data) {
      return;
    }
    mode = mode === "normal" ? (data.variables.length <= 4 ? "wrap" : "3d") : "normal";
    render(data);
  }

  function modeLabel() {
    if (!data || mode !== "normal") {
      return "2D";
    }
    return data.variables.length <= 4 ? "WRP" : "3D";
  }

  // Cell clicks in the 2D and wrap views, a drag in the wrap view is not a click
  document.addEventListener("click", (e) => {
    const cell = e.target.closest("#kmap-visual-wrapper .kmap-cell");
    if (!cell || !data || !data.onCell || (mode === "wrap" && wrapDrag.hasMoved)) {
      return;
    }
    data.onCell(Number(cell.dataset.minterm));
  });

  function refit() {
    if (data && mode !== "3d" && $("kmap-visual-wrapper")) {
      render(data);
    }
  }

  let resizePending = false;
  window.addEventListener("resize", () => {
    const w = $("kmap-visual-wrapper");
    if (resizePending || !w || !w.offsetParent) {
      return;
    }
    resizePending = true;
    requestAnimationFrame(() => {
      resizePending = false;
      refit();
    });
  });

  root.KMapView = { render, hover, toggle, modeLabel, refit, stop: stop3D, colours: LOOP_COLORS, get mode() { return mode; } };
})(typeof window !== "undefined" ? window : this);
