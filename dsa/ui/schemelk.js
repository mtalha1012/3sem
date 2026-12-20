// Gate diagram layout with ELK layered, the engine schematic tools use, falls back to schemlayout.js
// Each gate is a node with fixed pins, a first run lets ELK pick which input goes on top,
// a second run pins that order, and the cleanest of a few placement styles wins
(function (root) {
  "use strict";

  const GATE_W = 50;
  const BOX_H = 46;
  const SYM_Y = 15;
  const PIN = 8;

  function port(id, x, y, side) {
    return { id, x, y, width: 0, height: 0, layoutOptions: { "elk.port.side": side } };
  }

  function graph(circuit, outputNames, freeSides, placement) {
    const n = circuit.n_inputs;
    const children = [];
    const edges = [];
    for (let i = 0; i < n; i++) {
      children.push({ id: `n${i}`, width: 10, height: 16, layoutOptions: { "elk.portConstraints": "FIXED_POS", "elk.layered.layering.layerConstraint": "FIRST" }, ports: [port(`n${i}_o`, 10, 8, "EAST")] });
    }
    const nets = new Map();
    const add = (src, target) => {
      if (!nets.has(src)) {
        nets.set(src, []);
      }
      nets.get(src).push(target);
    };
    circuit.gates.forEach((g, gi) => {
      const sid = n + gi;
      const two = !(g.b === null || g.b === undefined);
      const ports = [port(`n${sid}_o`, GATE_W, SYM_Y, "EAST")];
      if (two) {
        ports.push(port(`n${sid}_i0`, 0, SYM_Y - PIN, "WEST"), port(`n${sid}_i1`, 0, SYM_Y + PIN, "WEST"));
        add(g.a, `n${sid}_i0`);
        add(g.b, `n${sid}_i1`);
      } else {
        ports.push(port(`n${sid}_i0`, 0, SYM_Y, "WEST"));
        add(g.a, `n${sid}_i0`);
      }
      children.push({ id: `n${sid}`, width: GATE_W, height: BOX_H, layoutOptions: { "elk.portConstraints": freeSides && two ? "FIXED_SIDE" : "FIXED_POS" }, ports });
    });
    outputNames.forEach((o, k) => {
      const src = circuit.outputs[o];
      if (src >= 0) {
        children.push({ id: `o${k}`, width: 20, height: 16, layoutOptions: { "elk.portConstraints": "FIXED_POS", "elk.layered.layering.layerConstraint": "LAST" }, ports: [port(`o${k}_i`, 0, 8, "WEST")] });
        add(src, `o${k}_i`);
      }
    });
    nets.forEach((targets, src) => targets.forEach((t, k) => edges.push({ id: `e${src}_${k}`, sources: [`n${src}_o`], targets: [t] })));
    const options = {
      "elk.algorithm": "layered",
      "elk.direction": "RIGHT",
      "elk.edgeRouting": "ORTHOGONAL",
      "elk.spacing.nodeNode": "22",
      "elk.layered.spacing.nodeNodeBetweenLayers": "36",
      "elk.spacing.edgeEdge": "10",
      "elk.spacing.edgeNode": "12",
      "elk.layered.spacing.edgeEdgeBetweenLayers": "10",
      "elk.layered.spacing.edgeNodeBetweenLayers": "12",
      "elk.layered.mergeEdges": "true",
      "elk.layered.thoroughness": "100",
      "elk.layered.crossingMinimization.greedySwitch.type": "TWO_SIDED",
      "elk.padding": "[top=30,left=72,bottom=30,right=64]",
      "elk.layered.nodePlacement.strategy": placement,
    };
    if (placement === "BRANDES_KOEPF") {
      options["elk.layered.nodePlacement.bk.fixedAlignment"] = "BALANCED";
    }
    return { id: "root", layoutOptions: options, children, edges };
  }

  // Square wire segments of a result, for scoring
  function segments(res) {
    const H = [];
    const V = [];
    res.edges.forEach((e) => {
      const net = e.sources[0];
      (e.sections || []).forEach((s) => {
        const pts = [s.startPoint, ...(s.bendPoints || []), s.endPoint];
        for (let i = 0; i + 1 < pts.length; i++) {
          const a = pts[i];
          const b = pts[i + 1];
          if (Math.abs(a.y - b.y) < 0.01) {
            H.push([net, a.y, Math.min(a.x, b.x), Math.max(a.x, b.x)]);
          } else {
            V.push([net, a.x, Math.min(a.y, b.y), Math.max(a.y, b.y)]);
          }
        }
      });
    });
    return { H, V };
  }

  function score(res) {
    const { H, V } = segments(res);
    let crossings = 0;
    H.forEach((h) => V.forEach((v) => {
      if (h[0] !== v[0] && v[1] > h[2] + 0.5 && v[1] < h[3] - 0.5 && h[1] > v[2] + 0.5 && h[1] < v[3] - 0.5) {
        crossings++;
      }
    }));
    const bends = new Set(V.map((v) => `${v[0]} ${v[1]} ${v[2]} ${v[3]}`)).size;
    return { crossings, bends, cost: crossings * 1000 + bends * 20 + res.width * 0.05 + res.height * 0.1 };
  }

  // Inputs of each two input gate in the order the free run chose, top pin first
  function pinnedCircuit(circuit, res) {
    const c = JSON.parse(JSON.stringify(circuit));
    const n = c.n_inputs;
    res.children.forEach((ch) => {
      const m = ch.id.match(/^n(\d+)$/);
      if (!m || Number(m[1]) < n) {
        return;
      }
      const g = c.gates[Number(m[1]) - n];
      if (g.b === null || g.b === undefined) {
        return;
      }
      const p0 = ch.ports.find((p) => p.id.endsWith("_i0"));
      const p1 = ch.ports.find((p) => p.id.endsWith("_i1"));
      if (p0 && p1 && p0.y > p1.y) {
        const t = g.a;
        g.a = g.b;
        g.b = t;
        g.swapped = true;
      }
    });
    return c;
  }

  // Turn an ELK result into what the renderer draws
  function shape(res, circuit, outputNames, gateOut, sc) {
    const n = circuit.n_inputs;
    const nodes = {};
    res.children.forEach((ch) => {
      const m = ch.id.match(/^n(\d+)$/);
      if (m) {
        const sid = Number(m[1]);
        if (sid < n) {
          nodes[sid] = { x: ch.x + 10, y: ch.y + 8 };
        } else {
          const g = circuit.gates[sid - n];
          nodes[sid] = { x: ch.x, y: ch.y + SYM_Y, out: ch.x + (gateOut[g.kind] || 40), kind: g.kind };
        }
      } else {
        const k = Number(ch.id.slice(1));
        nodes[`o${k}`] = { x: ch.x, y: ch.y + 8 };
      }
    });
    const wires = [];
    res.edges.forEach((e) => {
      const net = Number(e.sources[0].match(/^n(\d+)_o$/)[1]);
      (e.sections || []).forEach((s) => {
        const pts = [s.startPoint, ...(s.bendPoints || []), s.endPoint];
        wires.push({ net, d: "M" + pts.map((p) => `${p.x} ${p.y}`).join("L") });
      });
    });
    // Short stubs from the box edge to the real pin of each gate symbol
    circuit.gates.forEach((g, gi) => {
      const p = nodes[n + gi];
      const sid = n + gi;
      if (p.out < p.x + GATE_W) {
        wires.push({ net: sid, d: `M${p.out} ${p.y}L${p.x + GATE_W} ${p.y}` });
      }
      const inset = g.kind === "OR" || g.kind === "NOR" ? 4 : g.kind === "XOR" ? -2 : 0;
      if (inset > 0) {
        const ys = g.b === null || g.b === undefined ? [[g.a, p.y]] : [[g.a, p.y - PIN], [g.b, p.y + PIN]];
        ys.forEach(([src, y]) => wires.push({ net: src, d: `M${p.x} ${y}L${p.x + inset} ${y}` }));
      }
    });
    const dots = [];
    const seen = new Set();
    res.edges.forEach((e) => (e.junctionPoints || []).forEach((jp) => {
      const key = `${jp.x} ${jp.y}`;
      if (!seen.has(key)) {
        seen.add(key);
        dots.push({ net: Number(e.sources[0].match(/^n(\d+)_o$/)[1]), x: jp.x, y: jp.y });
      }
    }));
    let height = res.height;
    const outX = res.width - 64;
    outputNames.forEach((o, k) => {
      if (circuit.outputs[o] < 0) {
        nodes[`o${k}`] = { x: outX, y: height };
        height += 36;
      }
    });
    return { nodes, wires, dots, width: res.width, height, crossings: sc.crossings, bends: sc.bends, engine: "elk", circuit };
  }

  async function layout(circuit, outputNames, gateOut) {
    if (typeof ELK === "undefined") {
      return Object.assign(root.SchemLayout.layout(circuit, outputNames, gateOut), { circuit });
    }
    const elk = new ELK();
    let best = null;
    for (const placement of ["NETWORK_SIMPLEX", "BRANDES_KOEPF"]) {
      const free = await elk.layout(graph(circuit, outputNames, true, placement));
      const pinned = pinnedCircuit(circuit, free);
      const tries = [[circuit, await elk.layout(graph(circuit, outputNames, false, placement))], [pinned, await elk.layout(graph(pinned, outputNames, false, placement))]];
      tries.forEach(([c, res]) => {
        const sc = score(res);
        if (!best || sc.cost < best.sc.cost) {
          best = { c, res, sc };
        }
      });
    }
    return shape(best.res, best.c, outputNames, gateOut, best.sc);
  }

  const api = { layout, graph, score };
  if (typeof module !== "undefined" && module.exports) {
    module.exports = api;
  } else {
    root.SchemElk = api;
  }
})(typeof window !== "undefined" ? window : this);
