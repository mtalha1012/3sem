// Pure logic for Breadboard Studio, no page access so node can test it
(function (root) {
  "use strict";

  const MAX_INPUTS = 6;
  const MAX_OUTPUTS = 8;
  const NAME = /^[A-Za-z_][A-Za-z0-9_]*$/;
  const CONST0 = -1;
  const CONST1 = -2;

  // Value of input i in a row, input 0 is the most significant bit
  function bit(row, i, n) {
    return (row >> (n - 1 - i)) & 1;
  }

  // Rows where a truth table number has a 1
  function rowsOf(mask) {
    const rows = [];
    for (let r = 0; mask > 0; r++) {
      if (mask % 2 === 1) {
        rows.push(r);
      }
      mask = Math.floor(mask / 2);
    }
    return rows;
  }

  // Value of a truth table number on one row, safe above 31 bits
  function maskBit(mask, row) {
    // The engines send truth tables as hex text, since 64 rows do not fit a JavaScript number exactly
    if (typeof mask === "string") {
      const digit = parseInt(mask.charAt(mask.length - 1 - (row >> 2)) || "0", 16);
      return (digit >> (row & 3)) & 1;
    }
    return Math.floor(mask / Math.pow(2, row)) % 2;
  }

  // Operator words, read in any letter case
  const WORDS = { and: "and", or: "or", not: "not", xor: "xor", nand: "nand", nor: "nor", xnor: "xnor", true: "const1", false: "const0" };

  // Operator symbols, longest first so that a double and sign wins over a single one
  const SYMBOLS = [
    ["<->", "eqv"], ["<=>", "eqv"], ["->", "imp"], ["=>", "imp"], ["==", "xnor"], ["!=", "xor"], ["&&", "and"], ["||", "or"],
    ["!", "not"], ["~", "not"], ["¬", "not"], ["'", "post"], ["’", "post"], ["′", "post"], ["`", "post"], ["̄", "post"], ["̅", "post"],
    ["&", "and"], ["*", "and"], ["·", "and"], ["∙", "and"], [".", "and"], ["×", "and"], ["∧", "and"],
    ["^", "xor"], ["⊕", "xor"], ["⊻", "xor"], ["≠", "xor"], ["⊙", "xnor"], ["≡", "eqv"], ["↔", "eqv"], ["→", "imp"],
    ["↑", "nand"], ["↓", "nor"], ["|", "or"], ["+", "or"], ["∨", "or"],
    ["(", "("], ["[", "("], ["{", "("], [")", ")"], ["]", ")"], ["}", ")"], ["⊤", "const1"], ["⊥", "const0"],
  ];

  // Split an expression into tokens, each with its column for error messages
  function tokenize(text, split) {
    // Letters with a bar on top become the letter and a bar mark, read as not
    text = text.normalize("NFD");
    const tokens = [];
    let i = 0;
    while (i < text.length) {
      const ch = text[i];
      if (/\s/.test(ch)) {
        i++;
        continue;
      }
      const word = /^[A-Za-z_][A-Za-z0-9_]*/.exec(text.slice(i));
      if (word) {
        const kind = WORDS[word[0].toLowerCase()];
        if (kind === "const1" || kind === "const0") {
          tokens.push({ t: "const", v: kind === "const1" ? 1 : 0, col: i });
        } else if (kind) {
          tokens.push({ t: kind, v: word[0], col: i });
        } else {
          let col = i;
          for (const part of split ? split(word[0]) : [word[0]]) {
            tokens.push({ t: "id", v: part, col });
            col += part.length;
          }
        }
        i += word[0].length;
        continue;
      }
      if (ch === "0" || ch === "1") {
        tokens.push({ t: "const", v: Number(ch), col: i });
        i++;
        continue;
      }
      const sym = SYMBOLS.find(([k]) => text.startsWith(k, i));
      if (sym) {
        if (sym[1] === "const1" || sym[1] === "const0") {
          tokens.push({ t: "const", v: sym[1] === "const1" ? 1 : 0, col: i });
        } else {
          tokens.push({ t: sym[1], v: sym[0], col: i });
        }
        i += sym[0].length;
        continue;
      }
      if (/[2-9]/.test(ch)) {
        throw syntaxError(`${ch} is not a value, only 0 and 1 are, row numbers go inside m( )`, i);
      }
      if (ch === "=") {
        throw syntaxError("use == to test two signals are equal, a single = names an output", i);
      }
      throw syntaxError(`${ch} is not an operator, use ! & | ^ or a ' after a name`, i);
    }
    return tokens;
  }

  // An error that knows the column it happened at
  function syntaxError(message, col) {
    const err = new Error(message);
    err.col = col;
    return err;
  }

  // How each operator reads in an error message
  const OP_NAMES = { and: "and", or: "or", xor: "xor", nand: "nand", nor: "nor", xnor: "xnor", imp: "implies", eqv: "equals" };

  // Precedence climbing parser, from loosest to tightest equals, implies, or, xor, and, not
  function parseExpr(text, split) {
    const tokens = tokenize(text, split);
    let k = 0;
    let depth = 0;
    const peek = () => tokens[k];
    const isBinary = (tok) => tok && OP_NAMES[tok.t] !== undefined;
    const startsTerm = (tok) => tok && ["id", "const", "not", "("].includes(tok.t);
    const atom = () => {
      const tok = peek();
      if (!tok) {
        const last = tokens[k - 1];
        throw syntaxError(last ? `something is missing after ${last.v}` : "the expression is empty", text.length);
      }
      if (tok.t === "not") {
        k++;
        return { op: "not", a: unary() };
      }
      if (tok.t === "id") {
        k++;
        return { op: "var", name: tok.v, col: tok.col };
      }
      if (tok.t === "const") {
        k++;
        return { op: "const", value: tok.v };
      }
      if (tok.t === "(") {
        k++;
        if (++depth > 60) {
          throw syntaxError("brackets are nested too deeply", tok.col);
        }
        if (peek() && peek().t === ")") {
          throw syntaxError("these brackets are empty", tok.col);
        }
        const inner = level(0);
        if (!peek()) {
          throw syntaxError(`this ${tok.v} is never closed, add a )`, tok.col);
        }
        if (peek().t !== ")") {
          throw syntaxError(`unexpected ${peek().v}`, peek().col);
        }
        k++;
        depth--;
        return inner;
      }
      if (tok.t === ")") {
        throw syntaxError(k ? `this ) comes before anything to close, something is missing before it` : "this ) has no opening bracket", tok.col);
      }
      if (tok.t === "post") {
        throw syntaxError(`${tok.v} goes after a name, like A${tok.v}`, tok.col);
      }
      if (isBinary(tok)) {
        const prev = tokens[k - 1];
        throw syntaxError(prev && isBinary(prev) ? `two operators in a row, ${prev.v} then ${tok.v}` : `${tok.v} needs a signal on its left`, tok.col);
      }
      throw syntaxError(`unexpected ${tok.v}`, tok.col);
    };
    const unary = () => {
      let node = atom();
      while (peek() && peek().t === "post") {
        k++;
        node = { op: "not", a: node };
      }
      return node;
    };
    // Each level lists the operators it joins and the tree they make
    const LEVELS = [
      { eqv: (a, b) => ({ op: "not", a: { op: "xor", a, b } }) },
      { imp: (a, b) => ({ op: "or", a: { op: "not", a }, b }) },
      { or: (a, b) => ({ op: "or", a, b }), nor: (a, b) => ({ op: "not", a: { op: "or", a, b } }) },
      { xor: (a, b) => ({ op: "xor", a, b }), xnor: (a, b) => ({ op: "not", a: { op: "xor", a, b } }) },
      { and: (a, b) => ({ op: "and", a, b }), nand: (a, b) => ({ op: "not", a: { op: "and", a, b } }) },
    ];
    const level = (d) => {
      if (d === LEVELS.length) {
        return unary();
      }
      let left = level(d + 1);
      for (;;) {
        const tok = peek();
        if (tok && LEVELS[d][tok.t]) {
          k++;
          // Implies groups to the right, so a chain of them is read from the right end
          const right = tok.t === "imp" ? level(d) : level(d + 1);
          left = LEVELS[d][tok.t](left, right);
          if (tok.t === "imp") {
            return left;
          }
        } else if (d === LEVELS.length - 1 && startsTerm(tok)) {
          // A term right after another, like B after A prime, is joined to it with and
          left = { op: "and", a: left, b: unary() };
        } else {
          return left;
        }
      }
    };
    const tree = level(0);
    if (k < tokens.length) {
      const tok = tokens[k];
      throw syntaxError(tok.t === ")" ? "this ) has no opening bracket" : `unexpected ${tok.v}`, tok.col);
    }
    return tree;
  }

  // A way to cut a run of letters into input names, using the declared inputs when there are any
  function nameSplitter(declared) {
    if (declared && declared.length) {
      const known = new Set(declared);
      return (word) => {
        if (known.has(word)) {
          return [word];
        }
        // Cut the word into declared names, trying longer names first, like ACin into A and Cin
        const best = [];
        const go = (pos) => {
          if (pos === word.length) {
            return true;
          }
          for (let end = word.length; end > pos; end--) {
            if (known.has(word.slice(pos, end))) {
              best.push(word.slice(pos, end));
              if (go(end)) {
                return true;
              }
              best.pop();
            }
          }
          return false;
        };
        return go(0) ? best : [word];
      };
    }
    // Without declared inputs a run of capitals like ABC is one input per letter, the textbook way
    return (word) => (/^[A-Z]{2,6}$/.test(word) ? word.split("") : [word]);
  }

  // Every variable name in a tree, in the order they first appear
  function variables(tree, out) {
    out = out || [];
    if (tree.op === "var") {
      if (!out.includes(tree.name)) {
        out.push(tree.name);
      }
    } else if (tree.a) {
      variables(tree.a, out);
      if (tree.b) {
        variables(tree.b, out);
      }
    }
    return out;
  }

  // Truth table of a tree as an array of 0 and 1 per row
  function evaluate(tree, inputs) {
    const n = inputs.length;
    const rows = 1 << n;
    const out = [];
    for (let r = 0; r < rows; r++) {
      out.push(evalRow(tree, inputs, r, n));
    }
    return out;
  }

  // Value of a tree on one row
  function evalRow(tree, inputs, r, n) {
    switch (tree.op) {
      case "var": {
        const i = inputs.indexOf(tree.name);
        if (i < 0) {
          throw syntaxError(`${tree.name} is not an input`, tree.col || 0);
        }
        return bit(r, i, n);
      }
      case "const":
        return tree.value;
      case "not":
        return 1 - evalRow(tree.a, inputs, r, n);
      case "and":
        return evalRow(tree.a, inputs, r, n) & evalRow(tree.b, inputs, r, n);
      case "xor":
        return evalRow(tree.a, inputs, r, n) ^ evalRow(tree.b, inputs, r, n);
      default:
        return evalRow(tree.a, inputs, r, n) | evalRow(tree.b, inputs, r, n);
    }
  }

  // Binding strength of each operator, higher binds tighter
  const LEVEL = { or: 1, xor: 2, and: 3, not: 4, var: 5, const: 5 };

  // Write a tree in the circuit file grammar with only the brackets it needs
  function toFileExpr(tree, rename) {
    const name = (v) => (rename && rename[v] ? rename[v] : v);
    const go = (node, parentLevel) => {
      let text;
      if (node.op === "var") {
        return name(node.name);
      }
      if (node.op === "const") {
        return String(node.value);
      }
      if (node.op === "not") {
        const inner = go(node.a, LEVEL.not);
        return "!" + inner;
      }
      const sym = { and: "&", xor: "^", or: "|" }[node.op];
      const level = LEVEL[node.op];
      text = `${go(node.a, level)}${node.op === "and" ? "" : " "}${sym}${node.op === "and" ? "" : " "}${go(node.b, level + 0.5)}`;
      return level < parentLevel ? `(${text})` : text;
    };
    return go(tree, 0);
  }

  // Read a list of row numbers and ranges into rows, checking they fit
  function parseRowList(text, n, col) {
    const rows = [];
    const limit = 1 << n;
    for (const part of text.split(/[\s,]+/).filter(Boolean)) {
      const range = /^(\d+)-(\d+)$/.exec(part);
      if (range) {
        for (let r = Number(range[1]); r <= Number(range[2]); r++) {
          rows.push(r);
        }
      } else if (/^\d+$/.test(part)) {
        rows.push(Number(part));
      } else {
        throw syntaxError(`${part} is not a row number`, col);
      }
    }
    for (const r of rows) {
      if (r >= limit) {
        throw syntaxError(`row ${r} does not exist with ${n} inputs, the last row is ${limit - 1}`, col);
      }
    }
    return rows;
  }

  // Read sum of minterms or product of maxterms notation, or null if it is not that notation
  function parseTermNotation(rhs, n) {
    const text = rhs.trim().normalize("NFC");
    const DC = String.raw`(?:Σ|∑)?\s*(?:dc|d|D|x|X)\s*\(([^)]*)\)`;
    const sum = new RegExp(String.raw`^(?:(?:Σ|∑|sum)\s*m?|m)\s*\(([^)]*)\)\s*(?:\+?\s*${DC})?$`).exec(text);
    const prod = new RegExp(String.raw`^(?:(?:Π|∏|prod)\s*M?|M)\s*\(([^)]*)\)\s*(?:[*·.+]?\s*(?:Π|∏)?\s*(?:dc|d|D|x|X)\s*\(([^)]*)\))?$`).exec(text);
    const onlyDc = new RegExp(String.raw`^${DC}$`).exec(text);
    const single = /^m\d+(?:\s*\+\s*m\d+)*$/.test(text);
    const singleMax = /^M\d+(?:\s*[*·.]?\s*M\d+)*$/.test(text);
    if (!sum && !prod && !onlyDc && !single && !singleMax) {
      return null;
    }
    let listed;
    let dc = [];
    if (single || singleMax) {
      listed = (text.match(/\d+/g) || []).map(Number);
      parseRowList(listed.join(","), n, 0);
    } else if (onlyDc) {
      listed = [];
      dc = parseRowList(onlyDc[1], n, 0);
    } else {
      const m = sum || prod;
      listed = parseRowList(m[1], n, 0);
      dc = m[2] ? parseRowList(m[2], n, 0) : [];
    }
    const both = listed.filter((r) => dc.includes(r));
    if (both.length) {
      throw syntaxError(`row ${both[0]} is listed and also marked as don't care`, 0);
    }
    let on = [...new Set(listed)].sort((x, y) => x - y);
    if (prod || singleMax) {
      on = [];
      for (let r = 0; r < 1 << n; r++) {
        if (!listed.includes(r) && !dc.includes(r)) {
          on.push(r);
        }
      }
    }
    return { on, dc: [...new Set(dc)].sort((x, y) => x - y) };
  }

  // True when the right side looks like minterm or maxterm notation
  function looksLikeTerms(rhs) {
    const text = rhs.trim();
    return /^(?:Σ|∑|Π|∏|sum|prod)/.test(text) || /^[mM]\s*\(/.test(text) || /^m\d+(?:\s*\+\s*m\d+)*$/.test(text) || /^M\d+(?:\s*[*·.]?\s*M\d+)*$/.test(text);
  }

  // The highest row number in minterm notation, to guess how many inputs it needs
  function highestRow(rhs) {
    const text = rhs.replace(/^[^(\d]*/, "");
    let top = -1;
    for (const m of text.matchAll(/\d+(?:-(\d+))?/g)) {
      top = Math.max(top, Number(m[1] !== undefined ? m[1] : m[0]));
    }
    return top;
  }

  // Where an output is named, an equals sign that is not part of a longer operator
  const ASSIGN = /^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:\(([^()]*)\))?\s*=(?![=>])/;

  // True when a line names an output, with or without its inputs in brackets
  function isDefinition(line) {
    return ASSIGN.test(line);
  }

  // Read the expression editor text into a spec, collecting every error with its line
  function parseDefinitions(text) {
    const errors = [];
    const defs = [];
    let inputs = null;
    let name = null;
    const lines = text.split(/\r?\n/).map((raw) => raw.replace(/#.*$/, "").replace(/\/\/.*$/, ""));
    // Inputs can be given on their own line or in brackets after the output name, read before any expression
    for (const line of lines) {
      const head = /^\s*(inputs|name)\s*:?\s+(.*)$/i.exec(line);
      const call = ASSIGN.exec(line);
      if (head && !isDefinition(line)) {
        const words = head[2].split(/[\s,]+/).filter(Boolean);
        if (head[1].toLowerCase() === "name") {
          name = words[0] || null;
        } else {
          inputs = words;
        }
      } else if (call && call[2] !== undefined && !inputs) {
        inputs = call[2].split(/[\s,]+/).filter(Boolean);
      }
    }
    const declared = Boolean(inputs);
    const split = nameSplitter(inputs);
    lines.forEach((line, idx) => {
      if (!line.trim() || (/^\s*(inputs|name)\s*:?\s+/i.test(line) && !isDefinition(line))) {
        return;
      }
      const m = ASSIGN.exec(line);
      if (!m) {
        errors.push({ line: idx + 1, col: 0, message: "write each output as Name = expression" });
        return;
      }
      const out = m[1];
      const eq = m[0].length;
      const rhs = line.slice(eq);
      if (!rhs.trim()) {
        errors.push({ line: idx + 1, col: eq, message: `${out} = needs an expression after it` });
        return;
      }
      if (looksLikeTerms(rhs)) {
        defs.push({ out, kind: "terms", rhs, line: idx + 1, col: eq });
        return;
      }
      try {
        defs.push({ out, kind: "expr", tree: parseExpr(rhs, split), line: idx + 1, col: eq });
      } catch (err) {
        errors.push({ line: idx + 1, col: eq + (err.col || 0), message: err.message });
      }
    });
    if (!inputs) {
      inputs = [];
      for (const d of defs) {
        if (d.kind === "expr") {
          variables(d.tree, inputs);
        }
      }
      inputs.sort(naturalOrder);
      // Only row numbers were given, so name enough inputs A, B, C for the highest row
      if (!inputs.length && defs.length) {
        const top = Math.max(...defs.map((d) => highestRow(d.rhs || "")));
        const n = Math.max(2, Math.ceil(Math.log2(top + 1)));
        inputs = "ABCDEFGH".slice(0, n).split("");
      }
    }
    const result = finishSpec(name, inputs, defs, errors);
    result.declared = declared;
    return result;
  }

  // Sort names like A B Cin or A1 A0 in a natural way, letters first then numbers from high to low
  function naturalOrder(a, b) {
    const pa = /^(.*?)(\d*)$/.exec(a);
    const pb = /^(.*?)(\d*)$/.exec(b);
    if (pa[1] !== pb[1]) {
      return pa[1] < pb[1] ? -1 : 1;
    }
    return Number(pb[2] || 0) - Number(pa[2] || 0);
  }

  // Check the parsed lines against the limits and turn them into a spec
  function finishSpec(name, inputs, defs, errors) {
    const n = inputs.length;
    const spec = { name: name || "my_circuit", inputs, outputs: [], on: {}, dc: {}, exprs: {} };
    for (const i of inputs) {
      if (!NAME.test(i)) {
        errors.push({ line: 0, col: 0, message: `${i} is not a valid input name` });
      }
    }
    if (new Set(inputs).size !== inputs.length) {
      errors.push({ line: 0, col: 0, message: "an input name is listed twice" });
    }
    if (n > MAX_INPUTS) {
      errors.push({ line: 0, col: 0, message: `${n} inputs found, one board takes at most ${MAX_INPUTS}` });
    }
    for (const d of defs) {
      if (spec.outputs.includes(d.out)) {
        errors.push({ line: d.line, col: 0, message: `${d.out} is defined twice` });
        continue;
      }
      if (inputs.includes(d.out)) {
        errors.push({ line: d.line, col: 0, message: `${d.out} is both an input and an output` });
        continue;
      }
      if (n === 0 || n > MAX_INPUTS) {
        continue;
      }
      try {
        if (d.kind === "terms") {
          const t = parseTermNotation(d.rhs, n);
          if (!t) {
            throw syntaxError("write minterms as m(1,2) + d(3) or maxterms as M(0,3)", 0);
          }
          spec.on[d.out] = t.on;
          spec.dc[d.out] = t.dc;
        } else {
          const table = evaluate(d.tree, inputs);
          spec.on[d.out] = table.flatMap((v, r) => (v ? [r] : []));
          spec.dc[d.out] = [];
          spec.exprs[d.out] = toFileExpr(d.tree);
        }
        spec.outputs.push(d.out);
      } catch (err) {
        errors.push({ line: d.line, col: d.col + (err.col || 0), message: err.message });
      }
    }
    if (!defs.length && !errors.length) {
      errors.push({ line: 0, col: 0, message: "add at least one output, for example F = A & B" });
    }
    if (defs.length && n === 0) {
      errors.push({ line: 0, col: 0, message: "list the inputs on a line like inputs A B C" });
    }
    if (spec.outputs.length > MAX_OUTPUTS) {
      errors.push({ line: 0, col: 0, message: `${spec.outputs.length} outputs, one board takes at most ${MAX_OUTPUTS}` });
    }
    return { spec, errors };
  }

  // Problems that stop a spec from being solved, an empty list means it is fine
  function specProblems(spec) {
    const problems = [];
    if (!NAME.test(spec.name || "")) {
      problems.push("the circuit name must be one word of letters, digits or underscores");
    }
    if (spec.inputs.length < 1 || spec.inputs.length > MAX_INPUTS) {
      problems.push(`use 1 to ${MAX_INPUTS} inputs`);
    }
    if (spec.outputs.length < 1 || spec.outputs.length > MAX_OUTPUTS) {
      problems.push(`use 1 to ${MAX_OUTPUTS} outputs`);
    }
    const all = spec.inputs.concat(spec.outputs);
    for (const x of all) {
      if (!NAME.test(x)) {
        problems.push(`${x} is not a valid signal name`);
      }
    }
    if (new Set(all).size !== all.length) {
      problems.push("every input and output needs its own name");
    }
    return problems;
  }

  // The circuit file text for a spec, outputs with a formula keep it
  function circuitText(spec, title) {
    const lines = [];
    if (title) {
      lines.push(`# ${title}`);
    }
    lines.push(`name ${spec.name}`);
    lines.push(`inputs ${spec.inputs.join(" ")}`);
    lines.push(`outputs ${spec.outputs.join(" ")}`);
    for (const o of spec.outputs) {
      if (spec.exprs[o]) {
        lines.push(`expr ${o} = ${spec.exprs[o]}`);
      } else {
        lines.push(`minterms ${o} ${(spec.on[o] || []).join(" ")}`.trimEnd());
      }
      if ((spec.dc[o] || []).length) {
        lines.push(`dontcares ${o} ${spec.dc[o].join(" ")}`);
      }
    }
    return lines.join("\n") + "\n";
  }

  // The expression editor text for a spec
  function definitionsText(spec) {
    const lines = [`inputs ${spec.inputs.join(" ")}`];
    for (const o of spec.outputs) {
      if (spec.exprs[o]) {
        lines.push(`${o} = ${spec.exprs[o]}`);
      } else {
        const dc = (spec.dc[o] || []).length ? ` + d(${spec.dc[o].join(",")})` : "";
        lines.push(`${o} = m(${(spec.on[o] || []).join(",")})${dc}`);
      }
    }
    return lines.join("\n") + "\n";
  }

  // Value of one output on one row, 1, 0 or x
  function cellValue(spec, out, row) {
    if ((spec.dc[out] || []).includes(row)) {
      return "x";
    }
    return (spec.on[out] || []).includes(row) ? 1 : 0;
  }

  // Short sum of minterms notation for one output
  function termNotation(spec, out) {
    const on = (spec.on[out] || []).join(",");
    const dc = (spec.dc[out] || []).length ? ` + d(${spec.dc[out].join(",")})` : "";
    return `Σm(${on})${dc}`;
  }

  // Combine library circuits into one spec, each block maps its inputs and outputs to new names
  function compose(blocks, library) {
    const errors = [];
    const inputs = [];
    for (const b of blocks) {
      const item = library.find((x) => x.id === b.id);
      for (const i of item.spec.inputs) {
        const shared = (b.inputs[i] || i).trim();
        if (!inputs.includes(shared)) {
          inputs.push(shared);
        }
      }
    }
    const n = inputs.length;
    const spec = { name: "combined", inputs, outputs: [], on: {}, dc: {}, exprs: {} };
    for (const b of blocks) {
      const item = library.find((x) => x.id === b.id);
      const src = item.spec;
      const rename = {};
      for (const i of src.inputs) {
        rename[i] = (b.inputs[i] || i).trim();
      }
      for (const o of src.outputs) {
        if (b.skip && b.skip[o]) {
          continue;
        }
        const name = (b.outputs[o] || o).trim();
        if (spec.outputs.includes(name)) {
          errors.push(`${name} is used by two blocks, rename one of them`);
          continue;
        }
        spec.outputs.push(name);
        if (n > MAX_INPUTS) {
          continue;
        }
        spec.on[name] = [];
        spec.dc[name] = [];
        for (let r = 0; r < 1 << n; r++) {
          let srcRow = 0;
          for (let k = 0; k < src.inputs.length; k++) {
            const v = bit(r, inputs.indexOf(rename[src.inputs[k]]), n);
            srcRow = srcRow * 2 + v;
          }
          if (src.dc[o].includes(srcRow)) {
            spec.dc[name].push(r);
          } else if (src.on[o].includes(srcRow)) {
            spec.on[name].push(r);
          }
        }
        if (src.exprs[o]) {
          spec.exprs[name] = toFileExpr(parseExpr(src.exprs[o]), rename);
        }
      }
    }
    if (n > MAX_INPUTS) {
      errors.push(`${n} shared inputs, one board takes at most ${MAX_INPUTS}, map some inputs onto the same name`);
    }
    if (spec.outputs.length > MAX_OUTPUTS) {
      errors.push(`${spec.outputs.length} outputs, one board takes at most ${MAX_OUTPUTS}, leave some out`);
    }
    for (const x of inputs) {
      if (!NAME.test(x)) {
        errors.push(`${x || "an empty name"} is not a valid input name`);
      }
      if (spec.outputs.includes(x)) {
        errors.push(`${x} is both an input and an output`);
      }
    }
    if (!blocks.length) {
      errors.push("add a circuit to start");
    }
    return { spec, errors };
  }

  // Gray code order for k variables
  function gray(k) {
    const out = [];
    for (let i = 0; i < 1 << k; i++) {
      out.push(i ^ (i >> 1));
    }
    return out;
  }

  // How to draw the K maps of an n input function, one map or two for five inputs
  function kmapLayout(n) {
    const splits = { 1: [0, 1], 2: [1, 1], 3: [1, 2], 4: [2, 2], 5: [2, 2], 6: [2, 2] };
    const [rowVars, colVars] = splits[n];
    const maps = [];
    // Inputs beyond four pick one of several 4 by 4 maps, two maps for five inputs and four for six
    const lead = Math.max(0, n - 4);
    for (let m = 0; m < 1 << lead; m++) {
      const rows = gray(rowVars);
      const cols = gray(colVars);
      const cell = (ri, ci) => (lead ? m << 4 : 0) + (rows[ri] << colVars) + cols[ci];
      maps.push({ fixed: lead ? m : null, rows, cols, rowVars, colVars, cell });
    }
    return { maps, rowVars, colVars, lead };
  }

  // True when an implicant covers a row
  function covers(imp, row) {
    return (row & ~imp[1]) === imp[0];
  }

  // One product term written for people, with a prime mark for each NOT
  function termText(imp, inputs) {
    const n = inputs.length;
    const parts = [];
    for (let i = 0; i < n; i++) {
      const b = 1 << (n - 1 - i);
      if (!(imp[1] & b)) {
        parts.push(inputs[i] + (imp[0] & b ? "" : "'"));
      }
    }
    return parts.length ? parts.join(" ") : "1";
  }

  // Runs of positions on a ring of the given size, a run may wrap from the end to the start
  function cyclicRuns(positions, size) {
    if (!positions.length) {
      return [];
    }
    if (positions.length === size) {
      return [[0, size - 1]];
    }
    const set = new Set(positions);
    const runs = [];
    for (const p of [...set].sort((a, b) => a - b)) {
      if (set.has((p - 1 + size) % size)) {
        continue;
      }
      let end = p;
      while (set.has((end + 1) % size)) {
        end = (end + 1) % size;
      }
      runs.push([p, end]);
    }
    return runs;
  }

  // Name of a hole as printed on the board, like c12 or top plus rail 12
  function holeName(h) {
    const [row, col] = h;
    if (row.length === 2) {
      return `${row[0] === "T" ? "top" : "bottom"} ${row[1] === "+" ? "plus" : "minus"} rail ${col}`;
    }
    return `${row}${col}`;
  }

  // The hole of a chip pin, pins 1 to 7 on row f and 8 to 14 back along row e
  function pinHole(col, pin) {
    return pin <= 7 ? ["f", col + pin - 1] : ["e", col + 14 - pin];
  }

  // Build steps in the same order as the guide file, each with the holes it touches
  function guideSteps(r) {
    const steps = [];
    steps.push({ kind: "power", text: "Join the top outer rail to the bottom outer rail, and the top inner rail to the bottom inner rail, at the right edge of the board. The outer rails are the plus rails and the inner rails next to the chips are the minus rails.", holes: [["T+", 63], ["B+", 63], ["T-", 63], ["B-", 63]] });
    steps.push({ kind: "power", text: "Connect the 5 V supply to an outer rail and 0 V to an inner rail. Do not switch it on yet. The red and blue lines printed on the board do not matter.", holes: [["T+", 1], ["T-", 1]] });
    const order = r.chips.map((c, i) => i).sort((a, b) => r.chips[a].col - r.chips[b].col);
    for (const ci of order) {
      const c = r.chips[ci];
      steps.push({ kind: "chip", chip: ci, text: `Chip ${ci + 1}: push a ${c.part} across the centre gap with the notch to the left, pin 1 in hole ${holeName(pinHole(c.col, 1))} and pin 14 in hole ${holeName(pinHole(c.col, 14))}.`, holes: [pinHole(c.col, 1), pinHole(c.col, 14)] });
    }
    r.wires.forEach((w, wi) => {
      if (w.net === "VCC" || w.net === "GND") {
        steps.push({ kind: "wire", wire: wi, text: `Power wire ${w.net}: from ${holeName(w.a)} to ${holeName(w.b)}.`, holes: [w.a, w.b] });
      }
    });
    // Short straight wires go in first, then other short ones, then long straight ones, and the long bent wires last
    const rank = (w) => {
      const straight = w.path.length <= 2;
      const short = w.length <= 6;
      return short && straight ? 0 : short ? 1 : straight ? 2 : 3;
    };
    r.wires
      .map((w, wi) => ({ w, wi }))
      .filter((x) => x.w.net !== "VCC" && x.w.net !== "GND")
      .sort((p, q) => rank(p.w) - rank(q.w) || p.w.length - q.w.length || p.wi - q.wi)
      .forEach(({ w, wi }) => {
        steps.push({ kind: "wire", wire: wi, text: `Signal wire ${w.net}: from ${holeName(w.a)} to ${holeName(w.b)}, length ${w.length}.`, holes: [w.a, w.b] });
      });
    for (const x of r.io) {
      if (x.kind === "switch") {
        steps.push({ kind: "io", io: x.name, text: `Switch ${x.name}: plug its output lead into hole ${holeName(x.hole)}. Up gives 1, 5 V, down gives 0, 0 V.`, holes: [x.hole] });
      } else {
        steps.push({ kind: "io", io: x.name, text: `LED ${x.name}: long lead into hole ${holeName(x.hole)}, short lead through a 330 ohm resistor to a minus rail.`, holes: [x.hole] });
      }
    }
    steps.push({ kind: "test", text: "Switch the supply on and test every row of the truth table with the switches.", holes: [] });
    return steps;
  }

  // Value of a net on a row, VCC is 1, GND is 0, signals use their truth table
  function netValue(r, net, row) {
    if (net === "VCC") {
      return 1;
    }
    if (net === "GND") {
      return 0;
    }
    const s = r.signals.find((x) => x.name === net);
    return s ? maskBit(s.mask, row) : 0;
  }

  // Value an output LED shows on a row
  function outputValue(r, out, row) {
    const sid = r.circuit.outputs[out];
    if (sid === CONST0) {
      return 0;
    }
    if (sid === CONST1) {
      return 1;
    }
    return maskBit(r.signals[sid].mask, row);
  }

  // The parts bill as CSV text
  function billCsv(r) {
    const lines = ["part,kind,quantity,unit price PKR,total PKR"];
    for (const b of r.bill) {
      lines.push(`${b.part},${b.kind},${b.count},${b.price.toFixed(2)},${(b.count * b.price).toFixed(2)}`);
    }
    const length = r.wires.reduce((s, w) => s + w.length, 0);
    lines.push(`jumper wires,,${r.wires.length},,${r.cost.wires.toFixed(2)}`);
    lines.push(`total wire length in holes,,${length},,`);
    lines.push(`total,,,,${r.cost.total.toFixed(2)}`);
    return lines.join("\n") + "\n";
  }

  // A chip file with new prices, keeping everything else as it was
  function catalogWithPrices(text, prices, wire) {
    return text.split(/\r?\n/).map((line) => {
      const words = line.split("#")[0].trim().split(/\s+/);
      if (words[0] === "chip" && prices[words[1]] !== undefined) {
        return `chip ${words[1]} ${words[2]} ${prices[words[1]]} ${words[4]}`;
      }
      if (words[0] === "wire" && wire) {
        return `wire ${wire.price_per_wire} ${wire.price_per_hole} ${wire.p_fail} ${wire.repair_cost}`;
      }
      return line;
    }).join("\n");
  }

  const api = {
    MAX_INPUTS, MAX_OUTPUTS, CONST0, CONST1, bit, rowsOf, maskBit, tokenize, parseExpr, variables, evaluate,
    toFileExpr, parseRowList, parseTermNotation, looksLikeTerms, isDefinition, nameSplitter, parseDefinitions, finishSpec, specProblems, circuitText,
    definitionsText, cellValue, termNotation, compose, gray, kmapLayout, covers, termText, cyclicRuns,
    holeName, pinHole, guideSteps, netValue, outputValue, billCsv, catalogWithPrices, naturalOrder,
  };
  if (typeof module !== "undefined" && module.exports) {
    module.exports = api;
  } else {
    root.Logic = api;
  }
})(this);
