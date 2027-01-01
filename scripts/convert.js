// The host evaluates this file once and passes the input only as a JS_Call
// argument. No DOM, network, filesystem or logging API is required.
(() => {
  "use strict";
  const { bytes, Rejection, Document, createParser } = globalThis.texHopRules;
  const invalid = () => { throw new Rejection("InvalidStructure"); };
  const mathStart = '<math xmlns="http://www.w3.org/1998/Math/MathML"';
  const fields = new Set([
    "mathvariant", "mathcolor", "mathbackground", "mathsize", "displaystyle", "scriptlevel",
    "notation", "linethickness", "fence", "separator", "stretchy", "largeop", "accent",
    "accentunder", "lspace", "rspace", "minsize", "maxsize", "width", "height", "depth",
    "voffset", "columnalign", "columnspacing", "columnlines", "rowspacing", "rowlines", "linebreak"
  ]);
  const leaves = new Set(["mi", "mn", "mo", "mtext"]);
  const containers = new Set(["mrow", "mstyle", "mphantom", "mpadded", "menclose",
                              "msqrt", "mtable", "mtr", "mtd", "mspace"]);
  const arity = { mfrac: 2, mroot: 2, mover: 2, munder: 2, msup: 2, msub: 2,
                  msubsup: 3, munderover: 3 };

  // Recognize only the fixed MathML serialization emitted by this KaTeX
  // version. Verify each formula separately, before counting it. The native
  // XmlLite pass independently checks the entire assembled XHTML fragment.
  function validTree(tree, labels) {
    const tag = /<(\/?)(m[a-z]+)((?: [a-z]+="[a-zA-Z0-9 +.#%_-]*")*)(\/?)>/y;
    const stack = [];
    let i = 0;
    while (i < tree.length) {
      const parent = stack.at(-1);
      if (tree[i] !== "<") {
        if (!parent || !leaves.has(parent.name)) return false;
        const end = tree.indexOf("<", i);
        if (end < 0) return false;
        const text = tree.slice(i, end);
        if (/&(?!amp;|gt;|lt;|quot;|#x27;)/.test(text) ||
            /^\\(?:href|url|includegraphics|html[A-Z][a-z]*)$/.test(text)) return false;
        // A tolerated diagnostic must still produce the corresponding text.
        // The second child of a script/limit is the lower argument.
        if (labels?.size && parent.name === "mtext") {
          const lower = stack.some(n => n.children === 2 &&
            (n.name === "msub" || n.name === "msubsup" || n.name === "munder" || n.name === "munderover"));
          for (const c of text) {
            const count = labels.get(c);
            if (!count || (han.test(c) && !lower)) continue;
            if (count === 1) labels.delete(c);
            else labels.set(c, count - 1);
          }
        }
        parent.visible = /[^\s\u200b-\u200f\u2061-\u2064]/.test(text);
        i = end;
        continue;
      }
      tag.lastIndex = i;
      const match = tag.exec(tree);
      if (!match) return false;
      const [, closing, name, attrs, empty] = match;
      i = tag.lastIndex;
      if (closing) {
        if (!parent || parent.name !== name || attrs || empty) return false;
        if (arity[name] && parent.children !== arity[name]) return false;
        stack.pop();
        const visible = parent.visible && name !== "mphantom";
        if (!stack.length) return i === tree.length && visible && !labels?.size;
        const outer = stack.at(-1);
        // Empty nodes occur in aligned equations and blank matrix cells.
        // A fraction with an empty operand would lose mathematical meaning.
        if (outer.name === "mfrac" && !visible) return false;
        outer.visible ||= visible;
      } else {
        if (stack.length >= 128 || (empty && name !== "mspace")) return false;
        if (!parent && name !== "mrow" && name !== "mtable") return false;
        if (!leaves.has(name) && !containers.has(name) && !arity[name]) return false;
        if (attrs) {
          for (const [, key] of attrs.matchAll(/ ([a-z]+)=/g)) {
            if (!fields.has(key)) return false;
          }
        }
        if (parent) {
          if (leaves.has(parent.name) || parent.name === "mspace") return false;
          ++parent.children;
        }
        if (!empty) stack.push({ name, children: 0, visible: false });
      }
    }
    return false;
  }

  const han = /^[\u4e00-\u9fff]$/;
  const circled = /^[①-⑳]$/;
  // These literal marks survive as mtext. Fullwidth operators and fences
  // would need mathematical structure and cannot use this exception.
  const punctuation = /^[、，。；：！？]$/;

  // Only inspect the original input when KaTeX actually reports a candidate.
  // Track the argument of _, ^ and \text through groups. An escaped marker
  // or one in a comment cannot start a label. Never expand user macros here.
  function labelOffsets(tex) {
    const offsets = new Set();
    const groups = [];
    let next;
    for (const match of tex.matchAll(/\\(?:[a-zA-Z]+|.)|%[^\r\n]*|\S/gs)) {
      const word = match[0];
      if (word.startsWith("%")) continue;
      const context = next ?? groups.at(-1);
      next = undefined;
      if (word === "{") groups.push(context);
      else if (word === "}") groups.pop();
      else if (word === "_") next = han;
      else if (word === "^") next = false;
      else if (word === "\\text") next = circled;
      else if (word === "$") return new Set(); // Nested math changes the text context.
      else if (word === "℃" || punctuation.test(word) || (context && context.test(word)))
        offsets.add(match.index);
    }
    return offsets;
  }

  // KaTeX 0.19.1 wraps these annotations in a math-class token and the
  // base in an operator token. Both would illegally contain child elements.
  // Work only on the pinned renderer's own tree, never on clipboard MathML.
  function renderAnnotated(tex, options, dual) {
    const output = globalThis.katex.__renderToDomTree(tex, options);
    const katex = dual && options.displayMode ? output.children[0] : output;
    const math = dual ? katex.children[0].children[0] : katex.children[0];
    const semantics = math.children[0];
    if (math.type !== "math" || semantics.type !== "semantics") return output.toMarkup();
    const repaired = new Set();
    function visit(node, depth) {
      if (!node.children || depth >= 128) return node;
      const children = node.children;
      for (let i = 0; i < children.length; ++i) children[i] = visit(children[i], depth + 1);
      if ((node.type !== "mo" && node.type !== "mi") || children.length !== 1 ||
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

  function renderFormula(doc, token, location) {
    const tex = globalThis.officeMath.prepare(token.content, location.display);
    const dual = token.native && token.evidence?.dual;
    let blocked = false;
    let strictIssue = false;
    let raw, visual, offsets, labels;
    try {
      const options = {
        output: dual ? "htmlAndMathml" : "mathml", displayMode: location.display, throwOnError: true,
        maxExpand: 800, maxSize: 100, macros: {},
        trust() { blocked = true; return false; },
        strict(code, _message, symbol) {
          if (code === "htmlExtension") blocked = true;
          const c = symbol?.text;
          if (((code === "unicodeTextInMathMode" && (han.test(c) || punctuation.test(c))) ||
               (code === "unknownSymbol" && (circled.test(c) || c === "℃"))) &&
              symbol.loc?.lexer?.input === tex && tex[symbol.loc.start] === c &&
              (offsets ??= labelOffsets(tex)).has(symbol.loc.start)) {
            labels ??= new Map();
            labels.set(c, (labels.get(c) || 0) + 1);
          } else strictIssue = true;
          return "ignore";
        }
      };
      raw = /\\(?:overset|underset|stackrel)(?![a-zA-Z])/.test(tex)
        ? renderAnnotated(tex, options, dual) : globalThis.katex.renderToString(tex, options);
    } catch (error) {
      // Never suppress a QuickJS allocation/stack failure or interruption.
      if (!(error instanceof globalThis.katex.ParseError)) throw error;
      if (blocked) doc.fail("ForbiddenCommand", location);
      const limit = error.rawMessage.startsWith("Too many expansions:");
      doc.fail(limit ? "LimitExceeded" : "ParseFailed", location);
    }
    if (blocked) doc.fail("ForbiddenCommand", location);
    if (strictIssue) doc.fail("ParseFailed", location);

    const root = mathStart + (location.display ? ' display="block">' : ">");
    const before = (dual && location.display ? '<span class="katex-display">' : "") +
      '<span class="katex">' + (dual ? '<span class="katex-mathml">' : "") + root + "<semantics>";
    const encoded = doc.escape(tex).replace(/'/g, "&#x27;");
    const after = '<annotation encoding="application/x-tex">' + encoded +
                  "</annotation></semantics></math></span>";
    if (dual && typeof raw === "string") {
      const at = raw.indexOf(after);
      const close = location.display ? "</span></span>" : "</span>";
      if (at < 0 || !raw.endsWith(close)) doc.fail("InvalidStructure",location);
      visual = raw.slice(at + after.length, -close.length);
      raw = raw.slice(0,at + after.length);
    }
    if (typeof raw !== "string" || !raw.startsWith(before) || !raw.endsWith(after)) {
      doc.fail("InvalidStructure", location);
    }
    const tree = raw.slice(before.length, -after.length);
    if (!validTree(tree, labels)) doc.fail("InvalidStructure", location);
    // Keep a rendered visual copy only for the duration of its comparison.
    return { markup:root + tree + "</math>", visual };
  }

  const blocks = new Set(["p", "h1", "h2", "h3", "h4", "h5", "h6", "ol", "ul", "li",
                          "blockquote", "table", "thead", "tbody", "tr", "th", "td"]);
  const marks = new Set(["strong", "em", "s"]);

  class Writer {
    constructor(doc) {
      this.doc = doc;
      this.parts = [];
      // Formula-local macros make identical inputs deterministic. These small
      // maps live only as long as this document. Count and budget every use.
      this.rendered = [new Map(), new Map()];
      this.remaining = doc.options.maxOutputBytes;
      this.outputBytes = doc.options.outputBytes || bytes;
      this.inlineCount = 0;
      this.displayCount = 0;
      this.seen = 0;
      this.literal = 0;
      this.preserved = 0;
      if (doc.options.compareSources || doc.hasObjects || doc.unverified) this.occurrences=[];
      if (doc.options.wps) {
        this.sources = [];
        this.tables = [];
      }
    }

    append(text, location) {
      this.remaining -= this.outputBytes(text);
      if (this.remaining < 0) this.doc.fail("LimitExceeded", location);
      this.parts.push(text);
    }

    remember(entry, literal) {
      if (!this.occurrences) return;
      const range=this.doc.range(entry);
      if (!range || entry.token.native) {
        this.occurrences=undefined;
        return;
      }
      this.occurrences.push({...range,tex:entry.token.content.replace(/\r\n?/g,"\n").trim(),
                             display:Number(entry.location.display),literal:Number(literal)});
    }

    formula(owner, token, display) {
      const entry = this.doc.formulas[this.seen];
      if (!entry || entry.token !== token || entry.location.owner !== owner ||
          entry.location.display !== display) invalid();
      ++this.seen;
      const cache = this.rendered[Number(display)];
      let markup = token.native || cache.get(token.content);
      if (token.native) ++this.preserved;
      if (markup === undefined) {
        try {
          markup = renderFormula(this.doc, token, entry.location).markup;
        } catch (e) {
          // Recover ONLY a local, ordinary TeX error. Never mask a security,
          // budget, incomplete delimiter or output-integrity failure.
          if (!(e instanceof Rejection) || e.reason.code !== "ParseFailed" || !token.literal) throw e;
          // A failed rendering cannot verify a separate visual assertion.
          // A hidden attribute is never a substitute for selected text.
          if (token.rich && (!token.confirmedLiteral || token.evidence))
            throw new Rejection("SourceMismatch",undefined,entry.location.number);
          this.firstFailure ??= e;
          this.doc.retainedLiteral=true;
          ++this.literal;
          this.remember(entry,true);
          const text = this.doc.escape(token.literal).replace(/\r\n?|\n/g, "<br />");
          this.append(display ? "<p>" + text + "</p>" : text, entry.location);
          return;
        }
        if (cache.size < 64 && token.content.length <= 1024 && markup.length <= 8192)
          cache.set(token.content, markup);
      }
      if (token.evidence)
        globalThis.verifyRichFormula(token,markup,entry.location,
          () => renderFormula(this.doc,token,entry.location));
      this.remember(entry,false);
      // Capture only verified source. Raw MathML's visible text is not TeX.
      if (this.sources) {
        const source = (!token.native || token.evidence?.source) ? token.literal : "";
        this.sources.push({number:this.seen, source:source || ""});
      }
      // Cache and verify the source representation. Office's alignment
      // groups intentionally change the number of cells in some arrays.
      if ((!token.native || token.evidence?.source) && markup.includes("<mtable ")) {
        const start = markup.indexOf(">") + 1;
        const tex = globalThis.officeMath.prepare(token.content, display);
        const word = markup.slice(0,start) + globalThis.officeMath.adapt(tex,markup.slice(start,-7)) + "</math>";
        if (this.tables && word !== markup) this.tables.push([this.parts.length,markup]);
        markup = word;
      }
      this.append(markup, entry.location);
      if (display) ++this.displayCount;
      else ++this.inlineCount;
    }

    inline(owner, paragraph = false) {
      const escape = this.doc.escape;
      let depth = 0;
      let opened = false;
      const children = owner.children;
      for (let i = 0; i < children.length; ++i) {
        const token = children[i];
        if (token.type === "math_display") {
          if (!paragraph || depth !== 0) {
            const entry = this.doc.formulas[this.seen];
            this.doc.fail("InvalidStructure", entry?.location);
          }
          if (opened) this.append("</p>");
          this.formula(owner, token, true);
          opened = false;
          continue;
        }
        if (token.type === "softbreak" &&
            (children[i + 1]?.type === "math_display" || children[i - 1]?.type === "math_display")) {
          continue;
        }
        if (token.type === "text" && !token.content) continue;
        if (token.type === "text" && !token.content.trim() &&
            children[i + 1]?.type === "math_display" && children[i - 1]?.type === "math_display") {
          continue;
        }
        if (paragraph && !opened) {
          this.append("<p>");
          opened = true;
        }
        depth += token.nesting;
        switch (token.type) {
          case "link_open": case "link_close": break;
          case "image": case "text": this.append(escape(token.content)); break;
          case "code_inline": this.append("<code>" + escape(token.content) + "</code>"); break;
          case "hardbreak": case "softbreak": this.append("<br />"); break;
          case "math_inline": this.formula(owner, token, false); break;
          default:
            if (!marks.has(token.tag) || !token.nesting) invalid();
            this.append((token.nesting < 0 ? "</" : "<") + token.tag + ">");
        }
      }
      if (depth !== 0) invalid();
      if (opened) this.append("</p>");
    }

    render(tokens) {
      const ordinals=[];
      for (let i = 0; i < tokens.length; ++i) {
        const token = tokens[i];
        switch (token.type) {
          case "paragraph_open":
            if (tokens[i + 1]?.type !== "inline" || tokens[i + 2]?.type !== "paragraph_close") {
              invalid();
            }
            this.inline(tokens[i + 1], true);
            i += 2;
            break;
          case "inline": this.inline(token); break;
          case "rich_markup": this.append(token.content); break;
          case "rich_formula": this.formula(token, token, token.display); break;
          case "math_block": this.formula(token, token, true); break;
          case "fence": case "code_block":
            this.append("<pre><code>" + this.doc.escape(token.content) + "</code></pre>");
            break;
          case "hr": this.append("<hr />"); break;
          default: {
            if (!blocks.has(token.tag) || !token.nesting) invalid();
            let attr = "";
            if (token.type === "ordered_list_open" && token.attrGet("start") !== null) {
              const start = String(token.attrGet("start"));
              if (!/^[0-9]{1,9}$/.test(start)) invalid();
              attr = ' start="' + start + '"';
            }
            // In a checked fallback, retain explicit source ordinals. The
            // ordinary Markdown path keeps its usual automatic numbering.
            if (this.doc.route===2 || (this.doc.options.compareSources && !this.doc.options.html)) {
              if (token.type==="ordered_list_open") ordinals.push(Number(token.attrGet("start") ?? 1));
              if (token.type==="bullet_list_open") ordinals.push(null);
              if (token.type==="ordered_list_close" || token.type==="bullet_list_close") ordinals.pop();
              if (token.type==="list_item_open" && ordinals.at(-1)!=null) {
                if (!/^\d{1,9}$/.test(token.info)) invalid();
                const value=Number(token.info);
                if (value!==ordinals.at(-1)) attr=' value="'+value+'"';
                ordinals[ordinals.length-1]=value+1;
              }
            }
            this.append((token.nesting < 0 ? "</" : "<") + token.tag + attr + ">");
          }
        }
      }
      const total = this.doc.formulas.length;
      if (total !== this.seen || total !== this.inlineCount + this.displayCount + this.literal) invalid();
      // A native equation is useful output on its own when WPS needs a DOCX.
      // With no valid equations at all, retain the existing rejection.
      if (this.inlineCount + this.displayCount === this.preserved &&
          !(this.sources && this.preserved) && (!this.doc.dual || this.literal))
        throw this.firstFailure || new Rejection("AlreadyStructured");
      const html = this.parts.join("");
      let wpsHtml;
      if (this.tables?.length) {
        // Word collapses columns into alignment groups. WPS needs the cells.
        for (const [index,original] of this.tables) this.parts[index] = original;
        wpsHtml = this.parts.join("");
        if (this.outputBytes(wpsHtml) > this.doc.options.maxOutputBytes) this.doc.fail("LimitExceeded");
      }
      return { html, wpsHtml, sources:this.sources, occurrences:this.occurrences,
               unverified:this.doc.unverified ? 1 : 0, inlineCount: this.inlineCount, displayCount: this.displayCount,
               preserved: this.preserved, literal: this.literal, total, route: this.doc.route || 0,
               hasObjects: this.doc.hasObjects ? 1 : 0, firstIssue: this.firstFailure?.reason };
    }
  }

  globalThis.convert = (markdown, options) => {
    try {
      if (typeof markdown !== "string" ||
          /[\0-\x08\x0b\x0c\x0e-\x1f\ufffe\uffff\ud800-\udfff]/u.test(markdown)) {
        return { code: "InvalidInput" };
      }
      const doc = new Document(markdown, options);
      const md = createParser(options.enableSingleDollar);
      doc.escape = md.utils.escapeHtml;
      const tokens = options.html === undefined ? md.parse(markdown, doc) :
        globalThis.readRich(md, doc, markdown, options);
      if (!doc.formulas.length) return { code: "NoMath" };
      if (options.onMath) options.onMath();
      return new Writer(doc).render(tokens);
    } catch (error) {
      if (error instanceof Rejection) return error.reason;
      throw error;
    }
  };
})();
