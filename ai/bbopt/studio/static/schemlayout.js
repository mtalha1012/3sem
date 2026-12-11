// Layered gate diagram layout, the Sugiyama way with nets instead of single edges
// Steps, layers by longest path, a dummy per layer for every net that skips a layer,
// crossing reduction by barycenter and median sweeps with transposes, y placement by
// ordered least squares so wires run straight, and channel routing with one track per net
(function (root) {
  "use strict";

  const GATE_W = 50;
  const GATE_H = 30;
  const PIN = 8;
  const TRACK = 12;
  const CH_MIN = 44;
  const IN_COL = 70;
  const OUT_COL = 60;

  // The y offset of input pin k on a node, relative to its centre
  function pinOffset(node, k) {
    return node.ins === 2 ? (k === 0 ? -PIN : PIN) : 0;
  }

  function nodeHeight(node) {
    if (node.type === "gate") {
      return GATE_H + 26;
    }
    if (node.type === "dummy") {
      return 0;
    }
    return 22;
  }

  function separation(a, b) {
    const gap = a.type === "dummy" || b.type === "dummy" ? 14 : 22;
    return nodeHeight(a) / 2 + nodeHeight(b) / 2 + gap;
  }

  // Crossings between two adjacent layers, edges are pairs of positions
  function bilayerCrossings(edges) {
    let count = 0;
    for (let i = 0; i < edges.length; i++) {
      for (let j = i + 1; j < edges.length; j++) {
        const [a1, b1] = edges[i];
        const [a2, b2] = edges[j];
        if ((a1 - a2) * (b1 - b2) < 0) {
          count++;
        }
      }
    }
    return count;
  }

  // Ordered least squares, positions keep their order and their minimum gaps
  function placeOrdered(targets, weights, gaps) {
    const n = targets.length;
    const offset = [0];
    for (let k = 1; k < n; k++) {
      offset.push(offset[k - 1] + gaps[k - 1]);
    }
    const blocks = [];
    for (let k = 0; k < n; k++) {
      blocks.push({ sum: (targets[k] - offset[k]) * weights[k], w: weights[k], count: 1 });
      while (blocks.length > 1) {
        const b = blocks[blocks.length - 1];
        const a = blocks[blocks.length - 2];
        if (a.sum / a.w <= b.sum / b.w) {
          break;
        }
        blocks.pop();
        a.sum += b.sum;
        a.w += b.w;
        a.count += b.count;
      }
    }
    const out = [];
    let k = 0;
    blocks.forEach((b) => {
      const z = b.sum / b.w;
      for (let i = 0; i < b.count; i++, k++) {
        out.push(z + offset[k]);
      }
    });
    return out;
  }

  // Crossings, overlaps and bends of a set of square wires
  function countWires(wires) {
    const H = [];
    const V = [];
    wires.forEach((w) => {
      const m = w.d.match(/M([\d.-]+) ([\d.-]+)([HV])([\d.-]+)/);
      const x = Number(m[1]);
      const y = Number(m[2]);
      const v = Number(m[4]);
      if (m[3] === "H") {
        H.push([w.net, y, Math.min(x, v), Math.max(x, v)]);
      } else {
        V.push([w.net, x, Math.min(y, v), Math.max(y, v)]);
      }
    });
    let overlaps = 0;
    let crossings = 0;
    const lap = (list) => {
      for (let i = 0; i < list.length; i++) {
        for (let j = i + 1; j < list.length; j++) {
          const a = list[i];
          const b = list[j];
          if (a[0] !== b[0] && a[1] === b[1] && Math.min(a[3], b[3]) - Math.max(a[2], b[2]) > 0.5) {
            overlaps++;
          }
        }
      }
    };
    lap(H);
    lap(V);
    H.forEach((h) => V.forEach((v) => {
      if (h[0] !== v[0] && v[1] > h[2] + 0.5 && v[1] < h[3] - 0.5 && h[1] > v[2] + 0.5 && h[1] < v[3] - 0.5) {
        crossings++;
      }
    }));
    const bends = V.length;
    return { overlaps, crossings, bends, cost: overlaps * 100000 + crossings * 1000 + bends * 20 };
  }

  // Many tries with both layerings and shuffled starts, the cleanest drawing wins
  function layout(circuit, outputNames, gateOut) {
    let best = null;
    const tries = circuit.gates.length > 40 ? 4 : 12;
    const started = Date.now();
    for (const pull of [true, false]) {
      for (let seed = 0; seed < tries; seed++) {
        if (best && Date.now() - started > 300) {
          break;
        }
        const r = attempt(circuit, outputNames, gateOut, pull, seed);
        if (!best || r.cost < best.cost) {
          best = r;
        }
        if (best.crossings === 0 && best.overlaps === 0 && seed > 2) {
          break;
        }
      }
    }
    return best;
  }

  function attempt(circuit, outputNames, gateOut, pull, seed) {
    const n = circuit.n_inputs;
    const gates = circuit.gates;
    const nodes = [];
    for (let i = 0; i < n; i++) {
      nodes.push({ id: i, type: "input", layer: 0, ins: 0 });
    }
    gates.forEach((g, gi) => {
      const srcs = g.b === null || g.b === undefined ? [g.a] : [g.a, g.b];
      const layer = 1 + Math.max(...srcs.map((s) => nodes[s].layer));
      nodes.push({ id: n + gi, type: "gate", layer, ins: srcs.length, srcs, kind: g.kind, gi });
    });

    // Move each gate right next to its first reader when that shortens every wire it touches
    const readers = nodes.map(() => []);
    nodes.forEach((v) => (v.srcs || []).forEach((s) => readers[s].push(v)));
    let maxLayer = Math.max(1, ...nodes.map((v) => v.layer));
    const outputs = outputNames.map((name, k) => ({ id: `o${k}`, type: "output", name, src: circuit.outputs[name], ins: 1 }));
    outputs.forEach((o) => {
      if (o.src >= 0) {
        readers[o.src].push({ layer: maxLayer + 1 });
      }
    });
    for (let pass = 0; pass < (pull ? 3 : 0); pass++) {
      for (let k = nodes.length - 1; k >= n; k--) {
        const v = nodes[k];
        if (!readers[v.id].length) {
          continue;
        }
        const limit = Math.min(...readers[v.id].map((w) => w.layer)) - 1;
        if (limit > v.layer && readers[v.id].length >= v.ins) {
          v.layer = limit;
        }
      }
    }
    maxLayer = Math.max(1, ...nodes.map((v) => v.layer));
    const outLayer = maxLayer + 1;
    outputs.forEach((o) => { o.layer = outLayer; });
    const all = nodes.concat(outputs.filter((o) => o.src >= 0));
    const consts = outputs.filter((o) => o.src < 0);

    // Nets, each source with its sinks, and a dummy on every layer a net passes over
    const layers = [];
    for (let l = 0; l <= outLayer; l++) {
      layers.push([]);
    }
    const nets = new Map();
    const netOf = (s) => {
      if (!nets.has(s)) {
        nets.set(s, { src: s, sinks: [], dummies: {} });
      }
      return nets.get(s);
    };
    all.forEach((v) => {
      if (v.type === "gate") {
        v.srcs.forEach((s, k) => netOf(s).sinks.push({ node: v, pin: k }));
      } else if (v.type === "output") {
        netOf(v.src).sinks.push({ node: v, pin: 0 });
      }
    });
    const byId = new Map(all.map((v) => [v.id, v]));
    nets.forEach((net) => {
      const src = byId.get(net.src);
      const far = Math.max(...net.sinks.map((t) => t.node.layer));
      for (let l = src.layer + 1; l < far; l++) {
        const d = { id: `d${net.src}_${l}`, type: "dummy", layer: l, ins: 1, net: net.src };
        net.dummies[l] = d;
        all.push(d);
      }
    });
    all.forEach((v) => layers[v.layer].push(v));

    // Edges between layer l and l plus one, each with the sink pin it lands on
    const edgesAt = [];
    for (let l = 0; l < outLayer; l++) {
      edgesAt.push([]);
    }
    nets.forEach((net) => {
      const src = byId.get(net.src);
      const far = Math.max(...net.sinks.map((t) => t.node.layer));
      for (let l = src.layer; l < far; l++) {
        const from = l === src.layer ? src : net.dummies[l];
        net.sinks.filter((t) => t.node.layer === l + 1).forEach((t) => edgesAt[l].push({ from, to: t.node, pin: t.pin, net: net.src }));
        if (net.dummies[l + 1]) {
          edgesAt[l].push({ from, to: net.dummies[l + 1], pin: 0, net: net.src });
        }
      }
    });

    // Crossing reduction
    const setIndex = () => layers.forEach((layer) => layer.forEach((v, k) => { v.order = k; }));
    const sortByOrder = (layer) => layer.sort((a, b) => a.order - b.order);
    const between = (l) => (l < 0 || l >= edgesAt.length ? 0 : bilayerCrossings(edgesAt[l].map((e) => [e.from.order * 4 + e.pin, e.to.order * 4 + e.pin])));
    const totalCrossings = () => {
      let c = 0;
      edgesAt.forEach((es, l) => { c += between(l); });
      return c;
    };
    layers[0].sort((a, b) => a.id - b.id);
    let state = seed * 2654435761 + 1;
    const rand = () => {
      state = (state * 1103515245 + 12345) % 2147483648;
      return state / 2147483648;
    };
    for (let l = 1; l <= outLayer && seed > 0; l++) {
      const keys = new Map(layers[l].map((v) => [v, rand()]));
      layers[l].sort((a, b) => keys.get(a) - keys.get(b));
    }
    setIndex();
    const sweep = (down, useMedian) => {
      const range = down ? [...Array(outLayer).keys()].map((k) => k + 1) : [...Array(outLayer).keys()].reverse();
      range.forEach((l) => {
        if (l === 0) {
          return;
        }
        const layer = layers[l];
        const key = new Map();
        layer.forEach((v) => {
          const vals = down
            ? edgesAt[l - 1].filter((e) => e.to === v).map((e) => e.from.order)
            : (edgesAt[l] || []).filter((e) => e.from === v).map((e) => e.to.order + pinOffset(e.to, e.pin) / 100);
          if (!vals.length) {
            key.set(v, v.order);
            return;
          }
          vals.sort((a, b) => a - b);
          const mid = Math.floor(vals.length / 2);
          const median = vals.length % 2 ? vals[mid] : (vals[mid - 1] + vals[mid]) / 2;
          const mean = vals.reduce((a, b) => a + b, 0) / vals.length;
          key.set(v, useMedian ? median : mean);
        });
        layer.sort((a, b) => key.get(a) - key.get(b) || a.order - b.order);
        layer.forEach((v, k) => { v.order = k; });
      });
    };
    const transpose = () => {
      let improved = true;
      let guard = 0;
      while (improved && guard++ < 20) {
        improved = false;
        for (let l = 1; l <= outLayer; l++) {
          const layer = layers[l];
          for (let k = 0; k + 1 < layer.length; k++) {
            const before = between(l - 1) + between(l);
            layer[k].order = k + 1;
            layer[k + 1].order = k;
            if (between(l - 1) + between(l) < before) {
              [layer[k], layer[k + 1]] = [layer[k + 1], layer[k]];
              improved = true;
            } else {
              layer[k].order = k;
              layer[k + 1].order = k + 1;
            }
          }
        }
      }
    };
    let best = totalCrossings();
    let bestOrder = layers.map((layer) => layer.slice());
    for (let round = 0; round < 12 && best > 0; round++) {
      sweep(round % 2 === 0, round % 4 >= 2);
      transpose();
      const c = totalCrossings();
      if (c < best) {
        best = c;
        bestOrder = layers.map((layer) => layer.slice());
      }
    }
    bestOrder.forEach((layer, l) => {
      layers[l] = layer;
      layer.forEach((v, k) => { v.order = k; });
    });

    // Swap the two inputs of a gate when the lower source feeds the upper pin
    edgesAt.forEach((es) => es.forEach((e) => { e.fromOrder = e.from.order; }));
    all.filter((v) => v.type === "gate" && v.ins === 2).forEach((v) => {
      const inc = edgesAt[v.layer - 1].filter((e) => e.to === v);
      const top = inc.find((e) => e.pin === 0);
      const bot = inc.find((e) => e.pin === 1);
      if (top && bot && top.from.order > bot.from.order) {
        top.pin = 1;
        bot.pin = 0;
        v.swapped = true;
      }
    });

    const placeAll = () => {
    // Y placement, start stacked and then pull every node toward the pins it talks to
    layers.forEach((layer) => {
      let y = 0;
      layer.forEach((v, k) => {
        if (k > 0) {
          y += separation(layer[k - 1], v);
        }
        v.y = y;
      });
    });
    const placeLayer = (l, usePred, useSucc) => {
      const layer = layers[l];
      if (!layer.length) {
        return;
      }
      const targets = [];
      const weights = [];
      layer.forEach((v) => {
        const want = [];
        if (usePred && l > 0) {
          edgesAt[l - 1].filter((e) => e.to === v).forEach((e) => want.push(e.from.y - pinOffset(v, e.pin)));
        }
        if (useSucc && l < outLayer) {
          edgesAt[l].filter((e) => e.from === v).forEach((e) => want.push(e.to.y + pinOffset(e.to, e.pin)));
        }
        if (!want.length) {
          targets.push(v.y);
          weights.push(0.05);
          return;
        }
        want.sort((a, b) => a - b);
        const mid = Math.floor(want.length / 2);
        const median = want.length % 2 ? want[mid] : (want[mid - 1] + want[mid]) / 2;
        targets.push(median);
        weights.push(v.type === "dummy" ? 2 : want.length);
      });
      const gaps = layer.slice(1).map((v, k) => separation(layer[k], v));
      const ys = placeOrdered(targets, weights, gaps);
      layer.forEach((v, k) => { v.y = ys[k]; });
    };
    for (let it = 0; it < 24; it++) {
      if (it % 2 === 0) {
        for (let l = 1; l <= outLayer; l++) {
          placeLayer(l, true, it > 6);
        }
      } else {
        for (let l = outLayer - 1; l >= 0; l--) {
          placeLayer(l, it > 6, true);
        }
      }
    }
    for (let l = 1; l <= outLayer; l++) {
      placeLayer(l, true, false);
    }
    const shift = 60 - Math.min(...all.map((v) => v.y - nodeHeight(v) / 2));
    all.forEach((v) => { v.y = Math.round(v.y + shift); });

    };
    placeAll();
    const build = () => {
    // Channel routing, one vertical track per net that has to change height
    const channels = [];
    for (let l = 0; l < outLayer; l++) {
      const byNet = new Map();
      edgesAt[l].forEach((e) => {
        if (!byNet.has(e.net)) {
          byNet.set(e.net, { net: e.net, s: e.from.y, from: e.from, sinks: [] });
        }
        byNet.get(e.net).sinks.push({ y: e.to.y + pinOffset(e.to, e.pin), to: e.to, pin: e.pin });
      });
      const list = [...byNet.values()];
      list.forEach((c) => {
        const ys = [c.s, ...c.sinks.map((t) => t.y)];
        c.lo = Math.min(...ys);
        c.hi = Math.max(...ys);
        c.straight = c.hi - c.lo < 0.5;
      });
      const bent = list.filter((c) => !c.straight);
      // Pairwise cost of putting net a to the left of net b
      const cost = (a, b) => {
        let k = 0;
        // Wires lying on top of each other are far worse than a crossing
        if (b.sinks.some((t) => Math.abs(t.y - a.s) < 0.5) === false && a.sinks.some((t) => Math.abs(t.y - b.s) < 0.5)) {
          k += 100;
        }
        if (b.s > a.lo && b.s < a.hi) {
          k++;
        }
        a.sinks.forEach((t) => {
          if (t.y > b.lo && t.y < b.hi) {
            k++;
          }
        });
        return k;
      };
      bent.sort((a, b) => cost(a, b) - cost(b, a) || a.lo - b.lo);
      let swapped = true;
      let guard = 0;
      while (swapped && guard++ < 50) {
        swapped = false;
        for (let k = 0; k + 1 < bent.length; k++) {
          if (cost(bent[k + 1], bent[k]) < cost(bent[k], bent[k + 1])) {
            [bent[k], bent[k + 1]] = [bent[k + 1], bent[k]];
            swapped = true;
          }
        }
      }
      // Nets whose spans never overlap may share a track, first fit keeps the chosen order
      const tracks = [];
      bent.forEach((c) => {
        let t = tracks.length;
        for (let i = tracks.length - 1; i >= 0; i--) {
          if (tracks[i].every((o) => o.hi + 6 < c.lo || c.hi + 6 < o.lo)) {
            const later = bent.indexOf(c);
            if (tracks.slice(i + 1).every((tr) => tr.every((o) => bent.indexOf(o) < later))) {
              t = i;
            }
          } else {
            break;
          }
        }
        if (t === tracks.length) {
          tracks.push([]);
        }
        tracks[t].push(c);
        c.track = t;
      });
      channels.push({ nets: list, tracks: tracks.length });
    }

    // X positions, columns for nodes and channels sized by their tracks
    const colX = [];
    const chX = [];
    let x = IN_COL;
    for (let l = 0; l <= outLayer; l++) {
      colX.push(x);
      const nodeW = l === 0 ? 0 : l === outLayer ? OUT_COL : GATE_W;
      x += nodeW;
      if (l < outLayer) {
        const ch = channels[l];
        const w = Math.max(CH_MIN, (ch.tracks + 1) * TRACK + 16);
        chX.push({ x0: x, w });
        x += w;
      }
    }
    const width = x + 20;
    const nodeOut = (v) => {
      if (v.type === "input") {
        return colX[0];
      }
      if (v.type === "dummy") {
        return colX[v.layer] + GATE_W;
      }
      return colX[v.layer] + (gateOut[v.kind] || 40);
    };
    const nodeIn = (v) => {
      if (v.type === "gate") {
        return colX[v.layer] + (["OR", "NOR", "XOR"].includes(v.kind) ? 4 : 0) - (v.kind === "XOR" ? 6 : 0);
      }
      return colX[v.layer];
    };

    // Wires as polylines per net, with dots where three or more wire ends meet
    const wires = [];
    const dots = [];
    channels.forEach((ch, l) => {
      const { x0, w } = chX[l];
      const span = ch.tracks * TRACK;
      ch.nets.forEach((c) => {
        const fromX = nodeOut(c.from);
        if (c.straight) {
          c.sinks.forEach((t) => wires.push({ net: c.net, d: `M${fromX} ${c.s}H${nodeIn(t.to)}` }));
          if (c.sinks.length > 1) {
            dots.push({ net: c.net, x: x0 + 8, y: c.s });
          }
          return;
        }
        const tx = Math.round(x0 + (w - span) / 2 + c.track * TRACK + TRACK / 2);
        wires.push({ net: c.net, d: `M${fromX} ${c.s}H${tx}` });
        wires.push({ net: c.net, d: `M${tx} ${c.lo}V${c.hi}` });
        c.sinks.forEach((t) => wires.push({ net: c.net, d: `M${tx} ${t.y}H${nodeIn(t.to)}` }));
        const ys = new Map();
        const bump = (y) => ys.set(y, (ys.get(y) || 0) + 1);
        bump(c.s);
        c.sinks.forEach((t) => bump(t.y));
        ys.forEach((count, y) => {
          const degree = count + (y > c.lo ? 1 : 0) + (y < c.hi ? 1 : 0);
          if (degree >= 3) {
            dots.push({ net: c.net, x: tx, y });
          }
        });
      });
    });
    // Dummies carry the net straight across their column
    all.filter((v) => v.type === "dummy").forEach((v) => wires.push({ net: v.net, d: `M${colX[v.layer]} ${v.y}H${colX[v.layer] + GATE_W}` }));

      return { wires, dots, width, colX, nodeOut };
    };
    let built = build();
    let score = countWires(built.wires);
    // Try each gate with its two inputs the other way round and keep every swap that untangles wires
    const twoInput = all.filter((v) => v.type === "gate" && v.ins === 2);
    for (let round = 0; round < (twoInput.length <= 30 ? 3 : 0); round++) {
      let better = false;
      twoInput.forEach((v) => {
        const inc = edgesAt[v.layer - 1].filter((e) => e.to === v);
        inc.forEach((e) => { e.pin = 1 - e.pin; });
        const next = build();
        const sc = countWires(next.wires);
        if (sc.cost < score.cost) {
          built = next;
          score = sc;
          v.swapped = !v.swapped;
          better = true;
        } else {
          inc.forEach((e) => { e.pin = 1 - e.pin; });
        }
      });
      if (!better) {
        break;
      }
    }
    placeAll();
    built = build();
    score = countWires(built.wires);
    const { wires, dots, width, colX, nodeOut } = built;
    const placed = {};
    all.forEach((v) => {
      if (v.type !== "dummy") {
        placed[v.id] = { x: colX[v.layer], y: v.y, out: nodeOut(v), swapped: Boolean(v.swapped), layer: v.layer };
      }
    });
    const ys = all.map((v) => v.y);
    let constY = Math.max(...ys, 40) + 50;
    consts.forEach((o) => {
      placed[o.id] = { x: colX[outLayer], y: constY, layer: outLayer };
      constY += 40;
    });
    const height = Math.max(constY, Math.max(...ys) + 60);
    return { nodes: placed, wires, dots, width, height, crossings: score.crossings, overlaps: score.overlaps, bends: score.bends, cost: score.cost + height * 0.05 + width * 0.02, outLayer, colX };
  }

  const api = { layout, attempt, countWires, placeOrdered, bilayerCrossings };
  if (typeof module !== "undefined" && module.exports) {
    module.exports = api;
  } else {
    root.SchemLayout = api;
  }
})(typeof window !== "undefined" ? window : this);
