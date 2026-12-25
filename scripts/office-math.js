// The adapter receives ONLY validated KaTeX output. Never parse arbitrary
// HTML or rewrite an unfamiliar array by guessing from its cell contents.
(() => {
  "use strict";
  // OneNote's HTML importer drops <maligngroup/> without the space before '/'.
  const alignmentMarker = "<maligngroup />";
  const outer = /^\s*\\begin\{(align\*?|aligned|gather\*?|gathered|cases|[pbBvV]?matrix)\}([\s\S]*)\\end\{\1\}\s*$/;
  function prepare(tex, display) {
    const m = display && outer.exec(tex);
    if (!m || !/^(?:align|gather)\*?$/.test(m[1])) return tex;
    // Clipboard expressions have no surrounding LaTeX equation counter.
    // Keep explicit tags intact for the strict renderer to handle or reject.
    if (/\\(?:tag|label)\b/.test(m[2])) return tex;
    const name = m[1].startsWith("align") ? "aligned" : "gathered";
    return "\\begin{" + name + "}" + m[2] + "\\end{" + name + "}";
  }

  function adapt(tex, tree) {
    const env = outer.exec(tex)?.[1];
    if (!env || !tree.includes("<mtable ") || tree.indexOf("<mtable ") !== tree.lastIndexOf("<mtable "))
      return tree;
    const first = tree.indexOf("<mtable ");
    const last = tree.indexOf("</mtable>", first);
    const start = tree.indexOf(">", first) + 1;
    if (last < start) return tree;
    const rows = tree.slice(start, last).match(/<mtr>[\s\S]*?<\/mtr>/g);
    if (!rows || rows.join("") !== tree.slice(start, last)) return tree;
    const grid = [];
    for (const row of rows) {
      const body = row.slice(5, -6);
      const cells = body.match(/<mtd>[\s\S]*?<\/mtd>/g);
      if (!cells || body !== cells.join("")) return tree;
      grid.push(cells);
    }
    const before = tree.slice(0, first).replace('fence="true"', 'fence="true" stretchy="true"');
    const after = tree.slice(last).replace('fence="true"', 'fence="true" stretchy="true"');
    if (env === "cases" || env === "aligned") {
      // Word imported a single mtd with maligngroup as one editable eqArr.
      // The boundary is the actual TeX alignment point, not a guessed '='.
      if (grid.some(row => row.length !== 2)) return tree;
      const body = grid.map(([a, b]) => "<mtr><mtd><mrow>" + a.slice(5, -6) +
        alignmentMarker + b.slice(5, -6) + "</mrow></mtd></mtr>").join("");
      return before + '<mtable columnalign="center">' + body + after;
    }
    if (!env.endsWith("matrix")) return tree;
    const width = grid.reduce((n, row) => Math.max(n, row.length), 0);
    // No trimming: a blank matrix entry is a real, editable coordinate.
    const body = grid.map(row => "<mtr>" + row.join("") +
        "<mtd><mrow></mrow></mtd>".repeat(width - row.length) + "</mtr>").join("");
    return before + tree.slice(first, start) + body + after;
  }
  globalThis.officeMath = { prepare, adapt, alignmentMarker };
})();
