// Tests for the page logic of Breadboard Studio, run them with node test
const test = require("node:test");
const assert = require("node:assert/strict");
const path = require("node:path");
const L = require(path.join(__dirname, "..", "bbopt", "studio", "static", "logic.js"));

test("operators bind in the file order, not then and then xor then or", () => {
  const tree = L.parseExpr("A | B & C ^ D");
  assert.equal(L.toFileExpr(tree), "A | B&C ^ D");
  assert.deepEqual(L.evaluate(L.parseExpr("A&B | C"), ["A", "B", "C"]), [0, 1, 0, 1, 0, 1, 1, 1]);
});

test("textbook notation is accepted and written back in file form", () => {
  const tree = L.parseExpr("A'B + (A+B)'");
  assert.equal(L.toFileExpr(tree), "!A&B | !(A | B)");
  assert.equal(L.toFileExpr(L.parseExpr("A B' + (A+B)C")), "A&!B | (A | B)&C");
  assert.equal(L.toFileExpr(L.parseExpr("AB")), "AB");
  assert.equal(L.toFileExpr(L.parseExpr("AB", L.nameSplitter(null))), "A&B");
  assert.deepEqual(L.evaluate(L.parseExpr("~A ⊕ B"), ["A", "B"]), [1, 0, 0, 1]);
});

test("syntax errors know their column", () => {
  assert.throws(() => L.parseExpr("A & & B"), (err) => err.col === 4);
  assert.throws(() => L.parseExpr("A & (B"), (err) => /never closed/.test(err.message) && err.col === 4);
  assert.throws(() => L.parseExpr("A + B)"), /no opening bracket/);
  assert.throws(() => L.parseExpr("A B +"), /missing after \+/);
});

test("capitals run together are one input each, declared names stay whole", () => {
  let r = L.parseDefinitions("F = AB'C + A'B");
  assert.deepEqual(r.errors, []);
  assert.deepEqual(r.spec.inputs, ["A", "B", "C"]);
  assert.deepEqual(r.spec.on.F, [2, 3, 5]);
  r = L.parseDefinitions("inputs A B Cin\nF = ACin + EN");
  assert.equal(r.errors.length, 1);
  r = L.parseDefinitions("inputs EN D\nQ = EN D'");
  assert.deepEqual(r.spec.on.Q, [2]);
});

test("operator words and symbols from other tools are read", () => {
  const same = (text, rows) => assert.deepEqual(L.parseDefinitions(`F = ${text}`).spec.on.F, rows, text);
  same("A and B or not C", [0, 2, 4, 6, 7]);
  same("A && B || !C", [0, 2, 4, 6, 7]);
  same("A NAND B", [0, 1, 2]);
  same("A nor B", [0]);
  same("A xnor B", [0, 3]);
  same("A == B", [0, 3]);
  same("A -> B", [0, 1, 3]);
  same("A ↑ B", [0, 1, 2]);
  same("Ā B + A B̄", [1, 2]);
  same("[A + B].{C}", [3, 5, 7]);
});

test("minterm forms name their own inputs", () => {
  let r = L.parseDefinitions("F(A,B,C) = Σm(1,2,4)");
  assert.deepEqual(r.spec.inputs, ["A", "B", "C"]);
  assert.deepEqual(r.spec.on.F, [1, 2, 4]);
  r = L.parseDefinitions("F = m1 + m3 + m5");
  assert.deepEqual(r.spec.inputs, ["A", "B", "C"]);
  r = L.parseDefinitions("F = ΠM(0,3)·D(5)");
  assert.deepEqual(r.spec.on.F, [1, 2, 4, 6, 7]);
  assert.deepEqual(r.spec.dc.F, [5]);
});

test("definitions find inputs in natural order", () => {
  const { spec, errors } = L.parseDefinitions("S = A ^ B ^ Cin\nCout = A&B | Cin&(A^B)\n");
  assert.deepEqual(errors, []);
  assert.deepEqual(spec.inputs, ["A", "B", "Cin"]);
  assert.deepEqual(spec.on.S, [1, 2, 4, 7]);
  assert.deepEqual(spec.on.Cout, [3, 5, 6, 7]);
  assert.equal(spec.exprs.S, "A ^ B ^ Cin");
});

test("names with digits sort high bit first", () => {
  const { spec } = L.parseDefinitions("GT = A1&!B1 | A0&!B0\n");
  assert.deepEqual(spec.inputs, ["A1", "A0", "B1", "B0"]);
});

test("minterm and maxterm notation", () => {
  const { spec, errors } = L.parseDefinitions("inputs A B C\nF = m(1,2,4-5) + d(7)\nG = M(0,3)\n");
  assert.deepEqual(errors, []);
  assert.deepEqual(spec.on.F, [1, 2, 4, 5]);
  assert.deepEqual(spec.dc.F, [7]);
  assert.deepEqual(spec.on.G, [1, 2, 4, 5, 6, 7]);
  assert.equal(spec.exprs.F, undefined);
});

test("limits and bad rows are reported", () => {
  assert.match(L.parseDefinitions("F = A&B&C&D&E&G&H\n").errors[0].message, /at most 6/);
  assert.match(L.parseDefinitions("inputs A B\nF = m(4)\n").errors[0].message, /row 4 does not exist/);
  assert.match(L.parseDefinitions("B = A & B\n").errors[0].message, /both an input and an output/);
});

test("circuit text round trips through the expression editor text", () => {
  const spec = { name: "x", inputs: ["A", "B"], outputs: ["F", "G"], on: { F: [3], G: [1] }, dc: { F: [], G: [2] }, exprs: { F: "A&B" } };
  assert.equal(L.circuitText(spec), "name x\ninputs A B\noutputs F G\nexpr F = A&B\nminterms G 1\ndontcares G 2\n");
  const back = L.parseDefinitions(L.definitionsText(spec)).spec;
  assert.deepEqual(back.on, spec.on);
  assert.deepEqual(back.dc.G, [2]);
});

test("composing maps inputs onto shared names", () => {
  const half = { id: "half_adder", spec: { inputs: ["A", "B"], outputs: ["S", "C"], on: { S: [1, 2], C: [3] }, dc: { S: [], C: [] }, exprs: { S: "A ^ B", C: "A & B" } } };
  const maj = { id: "majority_3", spec: { inputs: ["A", "B", "C"], outputs: ["M"], on: { M: [3, 5, 6, 7] }, dc: { M: [] }, exprs: {} } };
  const blocks = [
    { id: "half_adder", inputs: { A: "X", B: "Y" }, outputs: {}, skip: { C: true } },
    { id: "majority_3", inputs: { A: "X", B: "Y", C: "Z" }, outputs: {}, skip: {} },
  ];
  const { spec, errors } = L.compose(blocks, [half, maj]);
  assert.deepEqual(errors, []);
  assert.deepEqual(spec.inputs, ["X", "Y", "Z"]);
  assert.deepEqual(spec.outputs, ["S", "M"]);
  assert.deepEqual(spec.on.S, [2, 3, 4, 5]);
  assert.equal(spec.exprs.S, "X ^ Y");
  assert.deepEqual(spec.on.M, [3, 5, 6, 7]);
});

test("composing reports clashes and limits", () => {
  const half = { id: "h", spec: { inputs: ["A", "B"], outputs: ["S", "C"], on: { S: [1, 2], C: [3] }, dc: { S: [], C: [] }, exprs: {} } };
  const blocks = [0, 1, 2].map(() => ({ id: "h", inputs: {}, outputs: {}, skip: {} }));
  assert.match(L.compose(blocks, [half]).errors[0], /used by two blocks/);
  const many = [0, 1, 2, 3, 4].map((k) => ({ id: "h", inputs: { A: `A${k}`, B: `B${k}` }, outputs: { S: `S${k}`, C: `C${k}` }, skip: {} }));
  const errors = L.compose(many, [half]).errors.join(" ");
  assert.match(errors, /10 shared inputs/);
  assert.match(errors, /10 outputs/);
});

test("K map cells follow Gray code and cover the whole table once", () => {
  for (let n = 1; n <= 6; n++) {
    const lay = L.kmapLayout(n);
    const seen = [];
    for (const m of lay.maps) {
      m.rows.forEach((_, ri) => m.cols.forEach((__, ci) => seen.push(m.cell(ri, ci))));
    }
    assert.deepEqual(seen.slice().sort((a, b) => a - b), [...Array(1 << n).keys()]);
  }
  assert.deepEqual(L.gray(2), [0, 1, 3, 2]);
});

test("loops wrap around the map edges", () => {
  assert.deepEqual(L.cyclicRuns([0, 3], 4), [[3, 0]]);
  assert.deepEqual(L.cyclicRuns([1, 2], 4), [[1, 2]]);
  assert.deepEqual(L.cyclicRuns([0, 1, 2, 3], 4), [[0, 3]]);
});

test("terms, holes and prices", () => {
  assert.equal(L.termText([4, 1], ["A", "B", "C"]), "A B'");
  assert.equal(L.holeName(["T+", 3]), "top plus rail 3");
  assert.deepEqual(L.pinHole(10, 14), ["e", 10]);
  const text = "chip 7400 NAND 100 0.02\nslots 7400 1,2>3\nwire 2 0.1 0.01 50\n";
  assert.equal(L.catalogWithPrices(text, { 7400: 55 }, null).split("\n")[0], "chip 7400 NAND 55 0.02");
});

test("guide steps put chips in column order and finish with a test", () => {
  const r = {
    chips: [{ part: "7486", col: 20 }, { part: "7408", col: 6 }],
    wires: [{ net: "GND", a: ["f", 12], b: ["B-", 12], length: 6 }, { net: "A", a: ["a", 1], b: ["f", 6], length: 11 }],
    io: [{ name: "A", kind: "switch", hole: ["a", 1] }, { name: "F", kind: "led", hole: ["a", 60] }],
  };
  const steps = L.guideSteps(r);
  assert.equal(steps[2].chip, 1);
  assert.equal(steps[4].kind, "wire");
  assert.match(steps[4].text, /Power wire GND/);
  assert.equal(steps[steps.length - 1].kind, "test");
});

test("truth tables arrive as hex text and 64 rows read exactly", () => {
  assert.equal(L.maskBit("6", 1), 1);
  assert.equal(L.maskBit("6", 0), 0);
  assert.equal(L.maskBit("6", 40), 0);
  const top = "8000000000000000";
  assert.equal(L.maskBit(top, 63), 1);
  assert.equal(L.maskBit(top, 62), 0);
  assert.equal(L.maskBit(6, 2), 1);
});

test("six inputs give four K maps with the first two inputs fixed", () => {
  const lay = L.kmapLayout(6);
  assert.equal(lay.maps.length, 4);
  assert.equal(lay.lead, 2);
  assert.equal(lay.maps[3].cell(0, 0), 48);
  const { errors } = L.parseDefinitions("Y = A ^ B ^ C ^ D ^ E ^ F\n");
  assert.deepEqual(errors, []);
  assert.match(L.parseDefinitions("Y = A ^ B ^ C ^ D ^ E ^ F ^ G\n").errors[0].message, /at most 6/);
});
