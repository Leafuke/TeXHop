// The only adapter for the pinned KaTeX API. Report diagnostics as facts.
// C++ decides label context, admissible structure, and Office representation.
(() => {
  "use strict";
  const fixed = new Set(["msub","msup","msubsup","munder","mover","munderover","mfrac","mroot"]);
  // KaTeX 0.19.1 emits a DocumentFragment for a named operator. In a
  // fixed slot it must serialize as one child, including ApplyFunction.
  function operatorFragment(node) {
    if (node.type || node.children?.length !== 2) return false;
    const [name, apply] = node.children;
    return name.type === "mi" && name.children.length > 0 &&
      name.children.every(c => typeof c.text === "string") &&
      apply.type === "mo" && apply.children.length === 1 && apply.children[0].text === "\u2061";
  }

  // Work only on the pinned renderer's own tree, never on clipboard MathML.
  function renderTree(tex, options, dual) {
    const output = globalThis.katex.__renderToDomTree(tex, options);
    const katex = dual && options.displayMode ? output.children[0] : output;
    const math = dual ? katex.children[0].children[0] : katex.children[0];
    const semantics = math.children[0];
    if (math.type !== "math" || semantics.type !== "semantics") return output.toMarkup();
    const annotated = /\\(?:overset|underset|stackrel)(?![a-zA-Z])/.test(tex);
    const repaired = new Set();
    function visit(node, depth) {
      if (!node.children || depth >= 128) return node;
      const children = node.children;
      const slots = fixed.has(node.type);
      for (let i = 0; i < children.length; ++i) {
        const child = visit(children[i], depth + 1);
        children[i] = slots && operatorFragment(child) ? new node.constructor("mrow",child.children) : child;
      }
      // KaTeX wraps relation labels and their bases in extra token elements.
      if (!annotated || (node.type !== "mo" && node.type !== "mi") || children.length !== 1 ||
          Object.keys(node.attributes).some(k => k !== "lspace" && k !== "rspace")) return node;
      const limit = children[0];
      if ((limit.type !== "mover" && limit.type !== "munder") || limit.children.length !== 2 ||
          Object.keys(limit.attributes).length) return node;
      const [op, label] = limit.children;
      if (op.type !== "mo" || Object.keys(op.attributes).length ||
          !op.children.length || !op.children.every(child => child.type)) return node;
      let base = op.children[0];
      if (op.children.length > 1) {
        op.type = "mrow";
        base = op;
      }
      if (base.type === "mo") Object.assign(base.attributes, node.attributes);
      // Merge only two wrappers we recognized, never accents or existing limits.
      if (repaired.has(base) && base.type !== limit.type) {
        const [symbol, other] = base.children;
        limit.children = limit.type === "munder" ? [symbol, label, other] : [symbol, other, label];
        limit.type = "munderover";
      } else {
        limit.children[0] = base;
        repaired.add(limit);
      }
      return limit;
    }
    semantics.children[0] = visit(semantics.children[0], 0);
    return output.toMarkup();
  }

  globalThis.renderKaTeX = (tex,displayMode,dual) => {
    const facts = {blocked:false, failed:false, expansions:false, unknown:false, symbols:[]};
    const options = {
      output: dual ? "htmlAndMathml" : "mathml", displayMode, throwOnError:true,
      maxExpand:800, maxSize:100, macros:{},
      trust() { facts.blocked=true; return false; },
      strict(code, _message, symbol) {
        if (code === "htmlExtension") facts.blocked=true;
        const kind = code==="unicodeTextInMathMode" ? 1 : code==="unknownSymbol" ? 2 : 0;
        if (!kind || symbol?.text?.length!==1 || symbol.loc?.lexer?.input!==tex ||
            tex[symbol.loc.start]!==symbol.text) facts.unknown=true;
        else facts.symbols.push(kind,symbol.text.charCodeAt(0),symbol.loc.start);
        return "ignore";
      }
    };
    try {
      facts.raw = /\\[a-zA-Z]/.test(tex)
        ? renderTree(tex,options,dual) : globalThis.katex.renderToString(tex,options);
    } catch (error) {
      // Interruptions and allocation failures must reach the native host.
      if (!(error instanceof globalThis.katex.ParseError)) throw error;
      facts.failed=true;
      facts.expansions=error.rawMessage.startsWith("Too many expansions:");
    }
    return facts;
  };
})();
