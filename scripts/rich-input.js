// Rich input is parsed once. parse5 never receives a network or scripting
// host. Text and approved attributes are re-encoded; source markup is never
// copied to the writer. Locations index the original, undecoded UTF-16 string.
(() => {
  "use strict";
  const { bytes, Rejection, scanText } = globalThis.texHopRules;
  const fail = (code = "UnsupportedRich") => { throw new Rejection(code); };
  const mismatch = () => fail("SourceMismatch");
  const limit = () => fail("LimitExceeded");
  const htmlNS = "http://www.w3.org/1999/xhtml";
  const mathNS = "http://www.w3.org/1998/Math/MathML";
  const set = s => new Set(s.split(" "));
  function attr(node, name) {
    const attrs = node.attrs;
    if (!attrs) return;
    for (let i = 0; i < attrs.length; ++i) {
      const a = attrs[i];
      if (a.name === name && !a.namespace) return a.value;
    }
  }
  const has = (node, name) => attr(node, name) !== undefined;
  const classes = (node, name) => {
    const value = attr(node, "class");
    return value === name || (value?.includes(name) && value.split(/\s+/).includes(name));
  };
  // An arbitrary data-tex field on a code editor or preview is not evidence
  // that the surrounding text is an equation. Require an explicit math role.
  const markedSource = n => has(n,"data-math-source") ||
    (attr(n,"role")==="math" && (has(n,"data-latex") || has(n,"data-tex")));
  const mathElement = n => n.tagName === "math" || markedSource(n) ||
    classes(n,"katex") || classes(n,"katex-display");
  const children = node => (node.childNodes || []).filter(c => c.tagName ||
      (c.nodeName === "#text" && c.value.trim()));
  const folded = s => s.replace(/[\s\u200b\ufeff]+/g, "");
  const normalize = s => s.replace(/\r\n?/g, "\n").trim();
  const noControl = s => !/[\0-\x08\x0b\x0c\x0e-\x1f\ufffe\uffff\ud800-\udfff]/u.test(s);
  const permittedMath = set("mrow mtable mtr mtd mi mn mo mtext mspace maligngroup msup msub msubsup mover munder munderover msqrt mroot mfrac menclose mstyle mpadded mphantom");
  const mathFields = set("mathvariant mathcolor mathbackground mathsize displaystyle scriptlevel notation linethickness fence separator stretchy largeop accent accentunder lspace rspace minsize maxsize width height depth voffset columnalign columnspacing columnlines rowspacing rowlines rowalign linebreak form symmetric movablelimits align columnspan rowspan");
  const mathTokens = set("mi mn mo mtext");
  const arity = { mfrac: 2, mroot: 2, msup: 2, msub: 2, msubsup: 3, mover: 2,
                  munder: 2, munderover: 3, mspace: 0 };
  const blocked = set("iframe object embed video audio canvas svg picture input button select textarea option foreignobject noscript frame frameset applet map area");
  const transparent = set("span strong b i em u ins del s strike sub sup small big mark font a abbr cite time var label kbd samp wbr");
  const containers = set("html body div main header footer article section nav aside figure figcaption center address p");
  const structural = set("h1 h2 h3 h4 h5 h6 ol ul li blockquote table thead tbody tfoot tr td th");
  const lineBreak = "\n";
  const colors = { red:"#ff0000", yellow:"#ffff00", orange:"#ffa500", blue:"#0000ff",
                   green:"#008000", purple:"#800080", black:"#000000", white:"#ffffff" };
  function color(s) {
    if (!s) return "";
    if (Object.hasOwn(colors, s)) return colors[s];
    if (/^#[0-9a-f]{6}$/.test(s)) return s;
    if (/^#[0-9a-f]{3}$/.test(s)) return "#" + [...s.slice(1)].map(c => c+c).join("");
    const rgb = /^rgba?\(\s*(\d{1,3})[, ]+\s*(\d{1,3})[, ]+\s*(\d{1,3})\s*(?:,\s*1(?:\.0+)?)?\)$/.exec(s);
    if (!rgb || rgb.slice(1).some(v => +v > 255)) return "";
    return "#" + rgb.slice(1).map(v => (+v).toString(16).padStart(2,"0")).join("");
  }
  function declarations(el) {
    const result = Object.create(null);
    const inline = attr(el,"style") || "";
    if (inline.length > 16384) limit();
    for (const part of inline.split(";")) {
      const i = part.indexOf(":");
      if (i > 0) result[part.slice(0,i).trim().toLowerCase()] =
        part.slice(i+1).replace(/\s*!important\s*$/i,"").trim().toLowerCase();
    }
    return result;
  }
  const hidden=(n,css=declarations(n))=>has(n,"hidden") || css.display==="none" ||
      css.visibility==="hidden" || attr(n,"aria-hidden")==="true";

  // Store the effective values. When normal interrupts an inherited bold
  // range the writer will close and reopen strong at the precise boundaries.
  function styleFor(el, parent, css) {
    const s = { ...parent };
    const tag = el.tagName;
    if (tag === "a") {
      // Only explicit HTTPS hyperlinks. Never resolve relative paths using
      // SourceURL, carry credentials or enable scripts, downloads or handlers.
      const href = attr(el,"href") || "";
      if (href.length <= 2048 &&
          /^https:\/\/[a-zA-Z0-9-]+(?:\.[a-zA-Z0-9-]+)+(?:[/?#][a-zA-Z0-9_./~?&=%+#:@!$,-]*)?$/.test(href))
        s.link = href.replace(/&/g,"&amp;");
    }
    if (tag === "strong" || tag === "b") s.bold = true;
    if (tag === "em" || tag === "i" || tag === "cite") s.italic = true;
    if (tag === "u" || tag === "ins") s.underline = true;
    if (["s", "strike", "del"].includes(tag)) s.strike = true;
    const script = scriptStyle(el, css);
    if (script) s.script = script;
    if (tag === "mark") s.mark = true;
    const weight = css["font-weight"];
    if (/^(?:bold|bolder|[6-9]00|1000)$/.test(weight)) s.bold = true;
    if (/^(?:normal|lighter|[1-5]00)$/.test(weight)) s.bold = false;
    if (/^(?:italic|oblique|normal)$/.test(css["font-style"])) s.italic = css["font-style"] !== "normal";
    const deco = css["text-decoration-line"] || css["text-decoration"] || "";
    if (deco.includes("underline")) s.underline = true;
    if (deco.includes("line-through")) s.strike = true;
    s.fg = color(css.color || attr(el,"color")?.toLowerCase()) || s.fg;
    s.bg = color(css["background-color"] || css.background) || s.bg;
    if (/^h[1-6]$/.test(tag)) s.heading = true;
    const size = /^(\d+(?:\.\d+)?)(px|pt|%|em|rem)$/.exec(css["font-size"]);
    if (size) {
      const n = +size[1], parentSize = s.size || 16;
      const px = {px:n, pt:n*4/3, "%":n*parentSize/100, em:n*parentSize, rem:n*16}[size[2]];
      if (px >= 6 && px <= 100) s.size = Math.round(px);
    }
    if (tag === "small") s.size = 0.85*(s.size || 16);
    if (tag === "big") s.size = 1.2*(s.size || 16);
    return s;
  }

  function wrappers(s, base) {
    const stack = [];
    const add = (tag, attrs = "") => stack.push([tag, attrs]);
    if (s.link) add("a", ' href="' + s.link + '"');
    if (s.bold) add("strong");
    if (s.italic) add("em");
    if (s.underline) add("u");
    if (s.strike) add("s");
    if (s.script) add(s.script);
    const css = [];
    if (s.fg && s.fg !== base.fg && !/^#(?:ffffff|000000)$/.test(s.fg))
      css.push("color:" + s.fg);
    const bg = s.bg && s.bg !== base.bg && s.bg !== "#000000" && s.bg !== "#ffffff" ? s.bg : "";
    if (s.mark || bg) css.push("background-color:" + (bg || "#fff2a8"));
    if (s.size && !s.heading && base.size) {
      const ratio = s.size / base.size;
      if (ratio > 1.13) css.push("font-size:120%");
      if (ratio < 0.90) css.push("font-size:85%");
    }
    if (css.length) add("span", ' style="' + css.join(";") + '"');
    if (s.code) add("code");
    return stack;
  }

  // Preserve the validated Presentation MathML tree, not an external XML
  // string. Strip annotations and visual siblings only within the same atom.
  function nativeTree(root, escape, display) {
    const xml = root.attrs.find(a => a.name === "xmlns")?.value;
    if (root.namespaceURI !== mathNS || (xml !== undefined && xml !== mathNS)) fail();
    for (const a of root.attrs) {
      if (a.name !== "xmlns" && a.namespace) fail();
      if (!["xmlns","display","class","id","alttext","aria-label","data-math-source",
            "data-math-display"].includes(a.name)) fail();
    }
    const mode = attr(root,"display");
    if (mode && mode !== "inline" && mode !== "block") fail();
    if (mode && display !== undefined && (mode === "block") !== display) mismatch();
    display ??= mode === "block";
    let parts = children(root);
    let source;
    if (parts.length === 1 && parts[0].tagName === "semantics") {
      const [primary, ...annotations] = children(parts[0]);
      if (!primary) fail();
      for (const a of annotations) {
        if (a.tagName !== "annotation" || a.childNodes.some(n => n.nodeName !== "#text")) fail();
        if (attr(a,"encoding")?.toLowerCase() === "application/x-tex") {
          if (source !== undefined) mismatch();
          source = a.childNodes.map(n => n.value).join("");
        }
      }
      parts = [primary];
    }
    function serialize(node, parent, depth) {
      if (depth > 96) limit();
      const name = node.tagName;
      if (!permittedMath.has(name) || node.namespaceURI !== mathNS) fail();
      if ((parent === "mtr") !== (name === "mtd") ||
          (parent === "mtable") !== (name === "mtr")) fail();
      if (name === "maligngroup") {
        if (node.attrs.length || node.childNodes.length || parent !== "mrow" ||
            node.parentNode?.parentNode?.tagName !== "mtd") fail();
        return globalThis.officeMath.alignmentMarker;
      }
      let attrs = "";
      for (const a of node.attrs) {
        if (a.name === "class" || a.name === "id") continue;
        if (a.namespace || !mathFields.has(a.name) ||
            !/^[a-zA-Z0-9 +.#%_-]{1,512}$/.test(a.value)) fail();
        attrs += " " + a.name + '="' + a.value + '"';
      }
      let body = "";
      if (mathTokens.has(name)) {
        for (const child of node.childNodes) {
          if (child.nodeName !== "#text") fail();
          body += escape(child.value);
        }
      } else {
        const sub = children(node);
        if (Object.hasOwn(arity, name) && sub.length !== arity[name]) fail();
        if ((name === "mtr" || name === "mtable") && !sub.length) fail();
        body = sub.map(c => serialize(c, name, depth+1)).join("");
      }
      return "<" + name + attrs + ">" + body + "</" + name + ">";
    }
    if (!parts.length) fail();
    let tree = parts.map(n => serialize(n, "math", 1)).join("");
    if (parts.length > 1) tree = "<mrow>" + tree + "</mrow>";
    return {source, display, native:'<math xmlns="' + mathNS + '"' +
      (display ? ' display="block">' : ">") + tree + "</math>"};
  }

  function unpack(value) {
    const s = normalize(value);
    for (const [a,b,display] of [["\\[","\\]",true],["\\(","\\)",false],["$$","$$",true],["$","$",false]]) {
      if (s.startsWith(a) && s.endsWith(b) && s.length >= a.length+b.length)
        return {tex:normalize(s.slice(a.length,-b.length)), display, wrapped:true};
    }
    return {tex:s};
  }


  // Compare representation, never algebraic equivalence. Keep script runs
  // delimited: x2, x², x₂ and x²³ cannot collapse to the same text.
  const scripts = [
    ["^", "⁰¹²³⁴⁵⁶⁷⁸⁹⁺⁻⁼⁽⁾ⁿⁱ", "0123456789+-=()ni"],
    ["_", "₀₁₂₃₄₅₆₇₈₉₊₋₌₍₎ₐₑₕᵢⱼₖₗₘₙₒₚᵣₛₜᵤᵥₓ", "0123456789+-=()aehijklmnoprstuvx"]
  ];
  const symbolText = s => folded(s).replace(/\u2212/g,"-").replace(/[\u2061\u2062]/g,"");
  function scriptRun(key,s) { return key + "\x01" + s + "\x02"; }
  function scriptStyle(el, css) {
    if (css["vertical-align"] === "super") return "sup";
    if (css["vertical-align"] === "sub") return "sub";
    if (el.tagName === "sup" || el.tagName === "sub") return el.tagName;
  }
  function visualShape(s) {
    let result = symbolText(s);
    for (const [key,from,to] of scripts)
      result = result.replace(new RegExp("["+from+"]+","gu"),
        value => scriptRun(key,Array.from(value,c=>to[from.indexOf(c)]).join("")));
    return result;
  }
  function markupShape(html) {
    // The writer only calls this on its own serialized Presentation MathML.
    const math = TeXHopHTML.parseFragment(html).childNodes[0];
    function visit(node,depth) {
      if (depth > 128) limit();
      if (node.nodeName === "#text") return symbolText(node.value);
      const values = node.childNodes.map(n => visit(n,depth+1));
      switch (node.tagName) {
        case "msup": return values[0] + scriptRun("^",values[1]);
        case "msub": return values[0] + scriptRun("_",values[1]);
        case "msubsup": return values[0] + scriptRun("_",values[1]) + scriptRun("^",values[2]);
        case "math": case "mrow": case "mstyle": case "mi": case "mo":
        case "mn": case "mtext": case "mspace": return values.join("");
        default: return "\x03" + node.tagName + "\x01" + values.join("\x04") + "\x02";
      }
    }
    return visit(math,0);
  }

  // A selection can expose native scripts as Unicode even when textContent
  // of the same MathML subtree has lost the script position. Project only
  // script runs representable without ambiguity in Unicode.
  function unicodeProjection(shape) {
    const plain = shape.replace(/([_^])\x01([^\x01-\x04]+)\x02/g, (whole,key,value) => {
      const [,to,from] = scripts[Number(key === "_")];
      let result="";
      for (const c of value) {
        const i=from.indexOf(c);
        if (i<0) return whole;
        result+=to[i];
      }
      return result;
    });
    return /[\x01-\x04]/.test(plain) ? "" : plain;
  }

  function conflict(number, kind) {
    const error = new Rejection("SourceMismatch", undefined, number);
    error.reason.conflict = kind;
    throw error;
  }
  function compareShape(a,b,number) {
    if (a === b) return;
    let i=0;
    while (i<a.length && i<b.length && a[i]===b[i]) ++i;
    if ("+-".includes(a[i] || " ") || "+-".includes(b[i] || " ")) conflict(number,"Sign");
    const scope = [];
    for (let j=0;j<i;j++) {
      if (a[j]==="\x01") scope.push(a[j-1]);
      if (a[j]==="\x02") scope.pop();
    }
    if (scope.at(-1)==="_" || a[i]==="_" || b[i]==="_") conflict(number,"Subscript");
    if (scope.at(-1)==="^" || a[i]==="^" || b[i]==="^") conflict(number,"Exponent");
    conflict(number, "Value");
  }
  // The visual copy is never serialized to the output. Only accept drawing
  // nodes that match the bundled renderer for this exact TeX and mode.
  function visualData(root) {
    const drawings=[], frame=[];
    function geometry(n) {
      if (n.namespaceURI!=="http://www.w3.org/2000/svg" ||
          (n.tagName!=="svg" && n.tagName!=="path")) fail();
      return [n.tagName,n.attrs.map(a=>[a.namespace,a.name,a.value]).sort(),children(n).map(geometry)];
    }
    function visit(n) {
      if (n.nodeName==="#text") {
        frame.push(["text",n.value]);
        return n.value;
      }
      if (n.tagName==="svg") {
        drawings.push(geometry(n));
        return "";
      }
      if (n!==root && hidden(n)) fail();
      if (n.tagName!=="span" || n.namespaceURI!==htmlNS ||
          n.attrs.some(a=>a.namespace || a.name.startsWith("on") ||
            a.name==="href" || a.name==="src" || (a.name==="style" && /url\s*\(/i.test(a.value)))) fail();
      frame.push(["span",attr(n,"class") || ""]);
      const value=n.childNodes.map(visit).join("");
      frame.push(null);
      return value;
    }
    const text=visit(root);
    return {text, drawings:drawings.length ? JSON.stringify(drawings) : "",frame:JSON.stringify(frame)};
  }
  globalThis.verifyRichFormula = function(t, markup, location, render) {
    if (!t.evidence) return;
    const number = location.number;
    // Correspondence already examined this token's exact native MathML.
    // Every occurrence still checks its own annotation and visual copy.
    const shape = t.evidence.nativeShape ?? markupShape(markup);
    if (t.native) {
      // A native tree is authoritative only when it agrees with its TeX.
      if (t.evidence.source) {
        let expected;
        try { expected = render(); }
        catch(e) {
          if (!(e instanceof Rejection) || e.reason.code !== "ParseFailed") throw e;
          throw new Rejection("UnsupportedRich",undefined,number);
        }
        if (expected.markup !== markup) compareShape(shape,markupShape(expected.markup),number);
        if (t.evidence.dual && (t.evidence.drawings || shape.includes("\x03") ||
            expected.visual.includes("<svg"))) {
          const generated = visualData(TeXHopHTML.parseFragment(expected.visual).childNodes[0]);
          // A sanitizer may remove *all* SVG while leaving the original
          // spans. Require independent delimited Unicode, matching annotation,
          // MathML, and the exact remaining renderer structure in this case.
          const stripped=!t.evidence.drawings && t.confirmedLiteral && t.evidence.annotation &&
                         generated.frame===t.evidence.frame;
          if (generated.drawings!==t.evidence.drawings && !stripped)
            throw new Rejection("UnsupportedRich",undefined,number);
          compareShape(symbolText(generated.text),symbolText(t.visible),number);
        }
      }
      if (!t.evidence.dual) return;
      // KaTeX's accessibility and visual copies may flatten superscripts.
      // Their independent structured sources were checked immediately above.
      if (t.evidence.source && (shape.includes("\x03") ||
          symbolText(t.visible)===symbolText(t.evidence.flat))) return;
    }
    if (shape.includes("\x03")) throw new Rejection("UnsupportedRich",undefined,number);
    compareShape(shape,t.evidence.visible,number);
  };

  function atom(el, doc, getText) {
    let explicit;
    let display;
    const field = attr(el,"data-math-display");
    if (field !== undefined) {
      if (/^(?:block|true|1|display)$/i.test(field)) display = true;
      else if (/^(?:inline|false|0)$/i.test(field)) display = false;
      else fail();
    }
    if (classes(el,"katex-display")) {
      if (display === false) mismatch();
      display = true;
    }
    let native, annotation, visual, drawings, frame, treeNode, visualNode;
    function inspect(n) {
      if (n !== el && (n.tagName === "pre" || n.tagName === "code" || structural.has(n.tagName))) fail();
      const visualCopy=classes(n,"katex-html") && attr(n,"aria-hidden")==="true";
      if (n!==el && hidden(n)) {
        const css=declarations(n);
        if (!visualCopy || has(n,"hidden") || css.display==="none" || css.visibility==="hidden") fail();
      }
      if (markedSource(n)) for (const key of ["data-math-source","data-latex","data-tex"]) {
        const source=attr(n,key);
        if (source===undefined) continue;
        const candidate=unpack(source);
        if (explicit!==undefined && candidate.tex!==unpack(explicit).tex) mismatch();
        if (candidate.display!==undefined && display!==undefined && candidate.display!==display) mismatch();
        display??=candidate.display;
        explicit = source;
      }
      if (n.tagName === "math") {
        if (native) mismatch();
        treeNode=n;
        const result = nativeTree(n, doc.escape, display);
        native = result.native;
        display = result.display;
        annotation = result.source;
      } else if (visualCopy) {
        if (visual !== undefined) mismatch();
        visualNode=n;
        ({text:visual,drawings,frame}=visualData(n));
      } else {
        if (blocked.has(n.tagName) || ["script","style","template"].includes(n.tagName)) fail();
        for (const child of n.childNodes || []) if (child.tagName) inspect(child);
      }
    }
    inspect(el);
    if (explicit === undefined && !native) fail();
    const visible = visual ?? getText(el);
    const literal = explicit ?? annotation;
    const source = literal === undefined ? null : unpack(literal);
    // Some sources wrap the complete KaTeX output in their own source
    // attribute. Verify the siblings, not the class of the outer wrapper.
    const pair=visualNode?.parentNode;
    const siblings=pair && children(pair);
    const paired=!!(pair && treeNode && classes(pair,"katex") &&
        classes(treeNode.parentNode,"katex-mathml") && treeNode.parentNode.parentNode===pair &&
        siblings.length===2 && siblings[0]===treeNode.parentNode &&
        children(treeNode.parentNode).length===1);
    if (visualNode && !paired) fail();
    if (drawings && (!annotation || !source)) fail();
    if (paired) {
      for (let n=pair;n!==el;n=n.parentNode) {
        if (!n.parentNode || children(n.parentNode).length!==1) fail();
      }
    }
    if (literal !== undefined && bytes(literal) > doc.options.maxFormulaBytes + 4) limit();
    if (source && bytes(source.tex) > doc.options.maxFormulaBytes) limit();
    if (source && (!source.tex || !noControl(source.tex))) fail();
    if (annotation !== undefined && explicit !== undefined && unpack(annotation).tex !== source.tex)
      mismatch();
    const printed = unpack(visible);
    if (printed.wrapped && source && source.tex !== printed.tex) mismatch();
    for (const hint of [source?.display, printed.display]) {
      if (hint !== undefined && display !== undefined && display !== hint) mismatch();
      display ??= hint;
    }
    const content = source?.tex || visible;
    if (!content || (!visible.trim() && !explicit)) fail();
    let evidence;
    if (native && visual !== undefined) doc.dual = true;
    // textContent alone cannot distinguish x2 from x<sup>2</sup>. Even a
    // literal match with the source must account for child script styles.
    let scripted = false;
    function styled(n) {
      if (n.nodeName === "#text") return visualShape(n.value);
      if (n.tagName === "annotation") return "";
      const body=(n.childNodes || []).map(styled).join("");
      const script=n!==el && scriptStyle(n,declarations(n));
      if (!script || !body) return body;
      scripted = true;
      return scriptRun(script==="sup" ? "^" : "_",body);
    }
    const shape = !native && visual===undefined ? styled(el) : visualShape(visible);
    if (native || scripted || (visible.trim() && !printed.wrapped && normalize(visible)!==content)) {
      evidence={source:!!source,dual:visual!==undefined,flat:native ? getText(treeNode) : "",
                visible:shape, scripted,drawings,frame, annotation:paired ? annotation : undefined};
    }
    return { content, native, display, visible, evidence, defaultDisplay:el.tagName === "div",
             literal:printed.wrapped ? visible : literal };

  }

  // HTML text can wrap at a space even when the same equation also has
  // real line breaks. Keep the comparison one-to-one, including TeX spaces.
  function sameWrappedText(source, printed, breaks) {
    if (source === printed) return true;
    if (source.length !== printed.length || printed.includes("%")) return false;
    for (let i = 0; i < source.length; ++i) {
      if (source[i] === printed[i]) continue;
      if (source[i] !== " ") return false;
      if (printed[i] === "\u00a0") continue;
      if (printed[i] !== "\n" || breaks?.has(i)) return false;
    }
    return true;
  }

  // Cross-check the selection in document order. Do not search for a
  // convenient match elsewhere or merge the two clipboard representations.
  class Correspondence {
    constructor(text, grid, maxFormulaBytes) {
      this.original = text;
      this.input = folded(text);
      this.grid = grid;
      this.maxFormulaBytes = maxFormulaBytes;
      this.edge = 0;
      this.pos = 0;
      this.raw = 0;
      this.mapped = 0;
      this.canReflow = true;
    }
    offset(to) {
      while (this.mapped < to && this.raw < this.original.length) {
        if (!/[\s\u200b\ufeff]/.test(this.original[this.raw])) ++this.mapped;
        ++this.raw;
      }
      return this.raw;
    }
    match(text) {
      const key = folded(text);
      if (!this.input.startsWith(key, this.pos)) mismatch();
      this.pos += key.length;
    }
    boundary(mark) {
      if (!this.grid || !mark) return;
      const expected = this.grid[this.edge++];
      if (expected?.mark !== mark || expected.pos !== this.pos) mismatch();
    }
    finish() {
      if (this.pos !== this.input.length || (this.grid && this.edge !== this.grid.length)) mismatch();
    }
    bullet(kind, number, body) {
      let from=this.offset(this.pos);
      while (/[\s\u200b\ufeff]/.test(this.original[from] || "")) ++from;
      const next=this.original.slice(from,from+12);
      // Never infer a list token from folded whitespace, a sign or a decimal
      // point. Compact CJK numbering (including nested copied lists) is common.
      const marker=/^(?:[•◦▪]|[*+-](?=\s)|\d{1,9}[.)](?!\d))/.exec(next)?.[0];
      if (!marker) return;
      const content=folded(body());
      if (content.startsWith(marker) && this.input.startsWith(content,this.pos)) return;
      const ordered=/^\d/.test(marker);
      if (ordered ? kind!=="ol" || Number(marker.slice(0,-1))!==number : kind!=="ul") mismatch();
      return marker;
    }
    // Measure the content column in the original line only after consuming
    // a marker for this HTML item. A folded "1." alone is insufficient.
    listIndent(marker, parent) {
      const ordered = parent === "ol" && /^\d/.test(marker);
      const bullet = parent === "ul" && (marker === "-" || marker === "*");
      if (!ordered && !bullet) return;
      const text = this.original;
      const end = this.offset(this.pos), start = end - marker.length;
      if (text.slice(start,end) !== marker) return;
      let line = start, body = end;
      while (text[line-1] === " ") --line;
      while (text[body] === " ") ++body;
      // Markdown allows up to three leading spaces and one to four after
      // the marker. Tabs and code indentation need a different accounting.
      if ((line && !/[\r\n]/.test(text[line-1])) || start-line > 3 ||
          body === end || body-end > 4 || !/\S/.test(text[body] || "")) return;
      return " ".repeat(body-line);
    }
    formula(t, indent, breaks, joined = false) {
      // Include the exact source delimiter when it is available. Do not add
      // one to an HTML-only source which had none.
      this.boundary("math");
      const start = this.pos;
      const variants = [];
      if (t.display === undefined) {
        const next = this.input.slice(start, start+2);
        t.display = next === "\\[" || next === "$$" ||
                    (!(next === "\\(" || next.startsWith("$")) && t.defaultDisplay);
      }
      if (!t.native || t.literal || /^[a-zA-Z0-9]$/.test(t.content)) {
        const tex = normalize(t.content);
        for (const [a,b] of t.display ? [["\\[","\\]"],["$$","$$"]] :
                                      [["\\(","\\)"],["$","$"]]) {
          variants.push(a + tex + b);
        }
      }
      if (t.native) {
        this.canReflow = false;
        if (bytes(t.native)>30000) limit();
        t.evidence.nativeShape = markupShape(t.native);
      }
      if (t.native || t.evidence?.scripted) {
        const projection=unicodeProjection(t.evidence.nativeShape ?? t.evidence.visible);
        if (projection) variants.push(projection.replaceAll("-","−"),projection);
      }
      if (t.visible && !unpack(t.visible).wrapped) variants.push(t.visible);
      // Accept the exact source or the full dual textContent only for
      // siblings at this location. Never collapse separate occurrences.
      if (t.evidence?.annotation) {
        const {flat,annotation}=t.evidence;
        variants.push(annotation);
        if (flat && t.visible && folded(flat)!==folded(annotation))
          variants.push(flat+annotation+t.visible);
      }
      if (!t.native && t.visible && !unpack(t.visible).wrapped) variants.push(t.content);
      variants.sort((a,b) => folded(b).length - folded(a).length);
      for (const value of variants) {
        const key = folded(value);
        if (!key || !this.input.startsWith(key, start)) continue;
        const left = this.offset(start);
        const right = this.offset(start+key.length);
        const match = this.original.slice(left, right).trimStart();
        if (joined) {
          // A standalone paragraph must not swallow adjacent Unicode prose.
          if (left && !/[\r\n]/.test(this.original.slice(left,right-match.length))) mismatch();
          let after = right;
          while (this.original[after] === " " || this.original[after] === "\t") ++after;
          if (after < this.original.length && !/[\r\n]/.test(this.original[after])) mismatch();
        }
        // Some Markdown copies indent every continuation, including the
        // closing delimiter. Reconstruct that exact spelling from HTML.
        // Keep the original match for literal fallback and WPS sources.
        let comparison = match;
        if (indent && t.display && t.literal && !t.evidence && !match.includes("%") &&
            /[\r\n]/.test(match) &&
            normalize(match) === normalize(t.literal).replaceAll("\n","\n"+indent)) {
          if (bytes(match) > this.maxFormulaBytes + 4) limit();
          comparison = t.literal;
        }
        const raw = unpack(comparison);
        if (raw.wrapped && t.literal) {
          if (raw.display !== t.display) mismatch();
          // Include delimiters when checking hard breaks. Trimming the
          // body would hide a missing first or last paragraph boundary.
          const htmlTex = normalize(t.content);
          if (breaks) {
            if (!sameWrappedText(normalize(comparison),t.literal,breaks)) mismatch();
          } else if (raw.tex !== htmlTex && (t.visible !== undefined ||
                     !sameWrappedText(raw.tex,htmlTex))) mismatch();
          if (raw.tex !== htmlTex) t.content = raw.tex;
        }
        if (raw.wrapped) {
          t.confirmedLiteral=true;
          t.sourceRange={begin:right-match.length,end:right};
          if (!t.native) t.literal = match;
        } else this.canReflow = false;
        this.pos += key.length;
        this.boundary("/math");
        return;
      }
      mismatch();
    }
  }

  // Only the Unicode comparison can change on a Markdown retry. Parse and
  // check the original HTML and its selection boundaries once per conversion.
  function parseSelection(doc, options) {
    const { html, begin, end } = options;
    if (!Number.isInteger(begin) || !Number.isInteger(end) || begin < 0 || begin >= end ||
        end > html.length || !noControl(html)) fail();
    const parser = globalThis.TeXHopHTML;
    const config = { sourceCodeLocationInfo: true, scriptingEnabled: false, onParseError(e) {
      if (e.code !== "missing-doctype" && e.startOffset < end && e.endOffset >= begin) fail();
    }};
    const root = /<(?:html|body|!doctype)(?:\s|>)/i.test(html) ?
      parser.parse(html, config) : parser.parseFragment(html, config);
    const cutsTag = tag => tag && ((tag.startOffset < begin && begin < tag.endOffset) ||
                                  (tag.startOffset < end && end < tag.endOffset));
    // Bound depth even for hidden and unselected subtrees. Visit in reverse
    // sibling order as before, without allocating a stack entry per sibling.
    let nodes = 0;
    function check(n, depth) {
      if (++nodes > 50000 || depth > 96) limit();
      const loc = n.sourceCodeLocation;
      if (loc && loc.startOffset < end && loc.endOffset > begin) {
        const partial = loc.startOffset < begin || loc.endOffset > end;
        if (n.tagName?.includes(":") && n.tagName !== "o:p") fail();
        if (n.tagName === "table") doc.hasTable = true;
        // Report images even when hidden or represented by their alt text.
        if (n.tagName === "img" || n.tagName === "object" || n.tagName === "embed" ||
            /url\s*\(/i.test(attr(n,"style") || "")) doc.hasObjects = true;
        if (partial && mathElement(n)) fail();
        if (n.nodeName === "#comment" && (partial || /^\s*\[if/i.test(n.data))) fail();
      }
      if (loc && (cutsTag(loc.startTag) || cutsTag(loc.endTag))) fail();
      const children = n.childNodes;
      if (children) for (let i=children.length-1; i>=0; --i) check(children[i],depth+1);
    }
    check(root,0);
    return root;
  }

  function sameFormulas(expected, actual) {
    return expected.length === actual.length && expected.every(({token,location},i) =>
      normalize(token.content) === normalize(actual[i].token.content) &&
      location.display === actual[i].location.display);
  }

  // HTML can use header cells in the first column or omit thead entirely.
  // Preserve its markup, but compare every row and cell in document order.
  function tableMark(tag) {
    switch (tag) {
      case "table": case "/table": case "tr": case "/tr": return tag;
      case "th": case "td": return "cell";
      case "/th": case "/td": return "/cell";
    }
  }

  // markdown-it trims trailing tabs from inline content. Reattach the real
  // separators only when the token projection accounts for every other
  // character aside from the permitted heading/emphasis markers.
  function restoreTabs(source,projection) {
    const wanted=folded(projection);
    let index=0;
    const result=source.replace(/[^\s\u200b\ufeff]/g,c=>{
      if (wanted[index]===c) { ++index; return c; }
      if (c==="*" || c==="_" || c==="#") return "";
      mismatch();
    });
    if (index!==wanted.length) mismatch();
    return result;
  }

  // Compare separators at the exact folded positions consumed by the HTML
  // walk. Only a tab within this table's text makes it a TSV selection.
  class TabularText {
    constructor(seen) { this.seen=seen; this.depth=0; }
    boundary(tag,attrs="",position=this.seen.pos) {
      if (tag==="table") {
        if (this.depth++) { this.complex=true; return; }
        this.start=this.seen.offset(position);
        this.pos=position;
        this.row=this.cell=this.complex=this.uncertain=false;
        this.edges=[];
      } else if (tag==="/table") {
        if (!--this.depth) this.check(this.seen.offset(position));
      } else if (this.depth===1) {
        if (tag==="tr") {
          if (this.row) this.edges.push(["\n",position]);
          this.row=true;
          this.cell=false;
        } else if (tag==="td" || tag==="th") {
          if (this.cell) this.edges.push(["\t",position]);
          this.cell=true;
          if (/rowspan="(?!1")/.test(attrs)) this.complex=true;
          this.columns=Number(/colspan="(\d+)"/.exec(attrs)?.[1] || 1);
        } else if (tag==="/td" || tag==="/th") {
          // Merged cells are only ambiguous when the text starts in the
          // same column and all remaining columns are explicitly empty.
          if (this.columns>1) {
            if (this.edges.length+this.columns>50000) limit();
            for (let i=1;i<this.columns;++i) this.edges.push(["\t",position]);
            this.uncertain=true;
          }
        } else if (tag==="br") {
          this.edges.push(["\n",position]);
          this.uncertain=true;
        }
      }
    }
    check(end) {
      const text=this.seen.original;
      let start=this.start;
      let left=start===0;
      if (start && start<end) {
        // Skip a newline separating a preceding paragraph from this table.
        let p=start;
        while (p<end && /[ \t]/.test(text[p])) ++p;
        if (text[p]==="\r" || text[p]==="\n") {
          start=p+(text.startsWith("\r\n",p)?2:1);
          left=true;
        }
      }
      let tail=end,lastBreak=-1;
      while (tail<text.length && /[\s\u200b\ufeff]/.test(text[tail])) {
        if (text[tail]==="\n" || text[tail]==="\r") lastBreak=tail;
        ++tail;
      }
      const right=tail===text.length || lastBreak!==-1;
      const value=text.slice(start,tail!==text.length && lastBreak!==-1 ? lastBreak : tail);
      if (!value.includes("\t")) return;
      if (!left || !right || this.complex) mismatch();
      const body=value.replace(/\r\n?/g,"\n");
      let lo=0,hi=body.length;
      while (lo<hi && (body[lo]===" " || body[lo]==="\n")) ++lo;
      while (lo<hi && (body[hi-1]===" " || body[hi-1]==="\n")) --hi;
      let i=0, pos=this.pos;
      for (let j=lo;j<hi;++j) {
        const c=body[j];
        if (c==="\t" || c==="\n") {
          const edge=this.edges[i++];
          if (!edge || edge[0]!==c || edge[1]!==pos) mismatch();
        } else if (!/[\s\u200b\ufeff]/.test(c)) ++pos;
      }
      if (i!==this.edges.length) mismatch();
      if (this.uncertain) this.seen.unverified=true;
    }
  }

  function matchSelection(root, md, doc, text, options, grid) {
    if (!noControl(text)) fail();
    const { html, begin, end } = options;
    const seen = new Correspondence(text,grid,options.maxFormulaBytes);
    const checkTable=grid?.some(e=>e.mark==="table");
    const tabs=!checkTable && doc.hasTable && text.includes("\t") ? new TabularText(seen) : null;
    const events = [];
    let debt = 0, last = -1, fallback = false, code = false;
    const weights = {fg:new Map(), bg:new Map(), size:new Map()};
    const inputBudget = options.maxInputBytes ?? 1048576;
    const account = s => {
      debt += bytes(s);
      if (debt > inputBudget) limit();
    };
    function getText(n) {
      if (n.nodeName === "#text") return n.value;
      if (classes(n,"katex-html") && attr(n,"aria-hidden")==="true") return visualData(n).text;
      if (n.tagName === "annotation" || n.tagName === "annotation-xml") return "";
      if (n.tagName === "br") return lineBreak;
      if (n.tagName === "script" || n.tagName === "style" || n.tagName === "template" ||
          blocked.has(n.tagName)) fail();
      return (n.childNodes || []).map(getText).join("");
    }
    function clip(node) {
      const loc = node.sourceCodeLocation;
      if (!loc) fail();
      const a = Math.max(begin,loc.startOffset), b = Math.min(end,loc.endOffset);
      if (a >= b) return "";
      if (a < last) mismatch();
      last = b;
      if (a === loc.startOffset && b === loc.endOffset) return node.value;
      const raw = html.slice(loc.startOffset,loc.endOffset);
      const parts = [html.slice(loc.startOffset,a),html.slice(a,b),html.slice(b,loc.endOffset)];
      const decode = part => TeXHopHTML.decodeHTML(part.replace(/\r\n?/g,"\n"));
      const decoded = parts.map(decode);
      if (decoded.join("") !== node.value || decode(raw) !== node.value)
        fail();
      return decoded[1];
    }
    const track = (s, str) => {
      const length = str.trim().length;
      if (s.heading || s.code || !length) return;
      for (const field of Object.keys(weights)) {
        const val = s[field] || (field === "size" ? 16 : "");
        weights[field].set(val,(weights[field].get(val)||0)+length);
      }
    };
    const addText = (str, s) => {
      if (!str) return;
      account(str);
      track(s, str);
      events.push({str,s});
    };
    function addEquation(t,s) {
      if (t.native && bytes(t.native) > options.maxFormulaBytes) limit();
      account(t.content);
      const token = {...t,type:"rich_formula",rich:true};
      doc.record(token,0,token,t.display);
      events.push({token,s});
    }
    function oneBreak(position) {
      const start=seen.offset(position);
      let end=start;
      while (end<text.length && /\s/.test(text[end])) ++end;
      return /^[ \t]*(?:\r\n?|\n)[ \t]*$/.test(text.slice(start,end));
    }
    // A delimiter can cross spans (e.g. a browser colors a variable).
    // Locate it once on the joined run, then redistribute only the prose
    // to its original styles. Block boundaries normally end the run. The
    // only exception is a complete display from alignedParagraphs below.
    let pending = [];
    function flush(joined = false) {
      if (!pending.length) return;
      const segments = pending;
      pending = [];
      const string = segments.map(e => e.str).join("");
      const decorated=string.includes("\n\n");
      let cursor = 0, index = 0, offset = 0;
      function take(length, prose) {
        const initialScript = segments[index]?.s.script;
        let breaks;
        const start = cursor, until = start + length;
        let position=seen.pos;
        while (cursor < until) {
          const segment = segments[index];
          if (!segment) fail();
          const size = Math.min(segment.str.length - offset, until - cursor);
          if (tabs && segment.s.cell && segment.br) tabs.boundary("br","",position);
          if (prose) {
            if (segment.br) events.push({br:true});
            else {
              let part=segment.str.slice(offset,offset+size);
              // Ignore only a source-formatting LF after an explicit break
              // when Unicode confirms a single line break at that position.
              if (decorated && !segment.s.code && events.at(-1)?.br && part.startsWith("\n") &&
                  oneBreak(position)) part=part.slice(1);
              addText(part,segment.s);
            }
          } else if (segment.br) {
            (breaks ??= new Set()).add(cursor - start);
          } else if (segment.s.script !== initialScript &&
                     segment.str.slice(offset,offset+size).trim()) {
            // A script change *inside* delimited TeX would be silently
            // flattened. Uniform styling around an entire formula is fine.
            const script = segment.s.script || initialScript;
            conflict(doc.formulas.length+1,script==="sup" ? "Exponent" : "Subscript");
          }
          if ((decorated || tabs) && !segment.br)
            position+=folded(segment.str.slice(offset,offset+size)).length;
          cursor += size;
          offset += size;
          if (offset === segment.str.length) { ++index; offset = 0; }
        }
        return breaks;
      }
      const match = (s) => { take(s.length,true); seen.match(s); };
      if (segments[0].s.code || !/[$\\]/.test(string)) match(string);
      else scanText(md,string,match,t => {
        const token = { display:t.type === "math_display", content:t.content, literal:t.literal };
        if (joined) {
          const env = /^\\begin\{aligned\}([\s\S]*)\\end\{aligned\}$/.exec(t.content.trim());
          if (!token.display || token.literal !== string || !env || !env[1].trim() ||
              /%|\\(?:begin|end)\b/.test(env[1])) fail("UnclosedDelimiter");
        }
        const style = segments[index].s;
        const breaks = take(t.literal.length,false);
        seen.formula(token,style.listIndent,breaks,joined);
        if (breaks && !token.confirmedLiteral) mismatch();
        if (joined && bytes(token.literal) > doc.options.maxFormulaBytes + 4) limit();
        addEquation(token,style);
      });
      if (cursor !== string.length) fail();
    }
    function boundary(tag = "", attrs = "") {
      flush();
      if (checkTable) seen.boundary(tableMark(tag));
      if (tabs) tabs.boundary(tag,attrs);
      events.push({tag,attrs});
    }
    const optionalEnd = set("html head body p li tr td th thead tbody tfoot colgroup");
    function listNumber(value) {
      if (!/^\d{1,9}$/.test(value)) fail();
      return Number(value);
    }
    // Count only direct items. An intervening nested list has its own
    // counter; value resets, even before the selected range, affect start.
    const ordinals=new Map();
    function listStart(list) {
      if (has(list,"reversed")) fail();
      const start=attr(list,"start");
      let number=start===undefined ? 1 : listNumber(start);
      let first;
      for (const item of list.childNodes) {
        if (item.tagName!=="li") continue;
        const loc=item.sourceCodeLocation;
        if (!loc || loc.startOffset>=end) break;
        if (hidden(item)) continue;
        if (has(item,"value")) number=listNumber(attr(item,"value"));
        if (number>999999999) limit();
        if (loc.endOffset>begin) {
          first??=number;
          ordinals.set(item,number);
        }
        ++number;
      }
      number=first ?? number;
      return number===1 && start===undefined ? "" : ' start="'+number+'"';
    }
    // Emit a closed set of point sizes, never source CSS.
    function spacing(css) {
      const parts=[];
      for (const side of ["top","bottom"]) {
        const value=css["margin-"+side] ?? css.margin;
        const m=/^(\d{1,3}(?:\.\d+)?)(px|pt|em|rem)?$/.exec(value || "");
        if (!m || (!m[2] && +m[1]!==0)) continue;
        const pt=+m[1]*(m[2]==="px" ? 0.75 : m[2]?.endsWith("em") ? 12 : 1);
        parts.push("margin-"+side+":"+(pt===0 ? 0 : pt<=6 ? 4 : 8)+"pt");
      }
      return parts.length ? ' style="'+parts.join(";")+'"' : "";
    }
    // A OneNote display can occupy several complete sibling paragraphs.
    // Probe only inert text and spans. Never consume a partial paragraph,
    // substitute hidden text, or walk past a structural or object boundary.
    const canJoin = text === doc.source && text.includes("\\[") && text.includes("\\begin{aligned}");
    function alignedParagraphs(nodes, first, s) {
      const parts = [];
      function collect(n) {
        if (n.nodeName === "#text") {
          if (n.value) parts.push({str:n.value,s});
          return true;
        }
        const loc = n.sourceCodeLocation;
        if (!loc || loc.startOffset < begin || loc.endOffset > end ||
            n.namespaceURI !== htmlNS || mathElement(n) || has(n,"hidden") ||
            has(n,"role") || attr(n,"aria-hidden") === "true" ||
            /url\s*\(/i.test(attr(n,"style") || "")) return false;
        const css = declarations(n);
        if (css.display === "none" || css.visibility === "hidden" || css["mso-hide"] === "all" ||
            scriptStyle(n,css)) return false;
        if (n.tagName === "br") {
          parts.push({str:"\n",br:true,s});
          return true;
        }
        return (n.tagName === "p" || n.tagName === "span") && loc.endTag && n.childNodes.every(collect);
      }
      let previous = last, size = 0;
      for (let i = first; i < nodes.length; ++i) {
        const p = nodes[i];
        if (p.nodeName === "#text" && /^[ \t\r\n]*$/.test(p.value)) continue;
        if (p.tagName !== "p" || p.sourceCodeLocation?.startOffset < previous) return;
        const start = parts.length;
        if (!collect(p)) return;
        const line = parts.slice(start).map(e => e.str).join("");
        if (!line.trim()) return;
        if (i === first) {
          if (line !== "\\[") return;
          for (let a = p.parentNode; a?.tagName; a = a.parentNode)
            if (!containers.has(a.tagName) || a.tagName === "p") return;
        } else if (line === "\\]") {
          boundary();
          pending = parts;
          flush(true);
          boundary();
          last = p.sourceCodeLocation.endOffset;
          seen.canReflow = false;
          return i;
        } else if (line === "\\[") return;
        previous = p.sourceCodeLocation.endOffset;
        size += line.length + 1;
        if (size > doc.options.maxFormulaBytes + 4) limit();
        parts.push({str:"\n",br:true,s});
      }
    }
    function walkChildren(parent, s) {
      const nodes = parent.childNodes;
      for (let i = 0; i < nodes.length; ++i) {
        const child = nodes[i];
        if (canJoin && child.tagName === "p" && !s.code && !s.link && !s.cell && !s.heading && !s.script) {
          const close = alignedParagraphs(nodes,i,s);
          if (close !== undefined) { i = close; continue; }
        }
        walk(child,s);
      }
    }
    function walk(n, s) {
      const loc = n.sourceCodeLocation;
      if (loc && (loc.endOffset <= begin || loc.startOffset >= end)) return;
      if (n.nodeName === "#text") {
        const str = clip(n);
        if (!str) return;
        pending.push({str,s});
        return;
      }
      const tag = n.tagName;
      if (!tag) return;
      if (tag === "head" || tag === "meta" || tag === "title" || tag === "style" ||
          tag === "script" || tag === "template" || tag === "link" || tag === "base") {
        flush();
        return;
      }
      const css = declarations(n);
      if (hidden(n,css)) { flush(); return; }
      // Word appends an empty paragraph marker to ordinary selections.
      // Do not unwrap Office math, drawings or arbitrary XML.
      if (tag === "o:p" && loc?.endTag &&
          n.childNodes.every(c => c.nodeName === "#text" && !c.value.trim())) return;
      if (tag === "embed" || (tag === "object" && loc?.endTag && !n.childNodes.length)) {
        // A complete, empty object can only be dropped after confirmation.
        if (!loc || loc.startOffset < begin || loc.endOffset > end) fail();
        flush();
        if (seen.input[seen.pos] === "\ufffc") seen.match("\ufffc");
        seen.canReflow = false;
        return;
      }
      if (blocked.has(tag) || tag.includes(":")) fail();
      if (!s.code && mathElement(n)) {
        flush();
        if (!loc?.endTag || loc.startOffset < begin || loc.endOffset > end || loc.startOffset < last)
          fail();
        last = loc.endOffset;
        let t;
        const number=doc.formulas.length+1;
        try {
          t = atom(n,doc,getText);
          seen.formula(t,s.listIndent);
          if (t.evidence) seen.canReflow=false;
        } catch (e) {
          if (e instanceof Rejection && e.reason.code==="SourceMismatch") conflict(number,"Value");
          throw e;
        }
        addEquation(t,styleFor(n,s,css));
        return;
      }
      if (n.namespaceURI !== htmlNS || tag === "annotation") fail();
      if (tag === "img") {
        // Only a text-only candidate for explicit confirmation. Never
        // fetch the image. Check any alternative against the same position.
        flush();
        const alt = seen.input[seen.pos] === "\ufffc" ? "\ufffc" : attr(n,"alt");
        if (alt?.trim()) { seen.match(alt); addText(alt,s); }
        seen.canReflow = false;
        return;
      }
      if (tag === "br") {
        pending.push({str:"\n",br:true,s});
        return;
      }
      if (tag === "hr") { boundary("hr"); return; }
      if (tag === "wbr" || tag === "col") return;
      if (tag === "colgroup") {
        if (children(n).some(child=>child.tagName!=="col")) fail();
        return;
      }
      if (loc?.startTag && !loc.endTag && !optionalEnd.has(tag)) fail();
      const next = styleFor(n,s,css);
      let group = tag;
      if (attr(n,"role") === "heading" && /^[1-6]$/.test(attr(n,"aria-level"))) {
        group = "h"+attr(n,"aria-level"); next.heading = true;
      }
      if (s.code) {
        for (const child of n.childNodes) walk(child,s);
        return;
      }
      if (group === "code" || group === "pre") {
        flush(); seen.canReflow = false; code = true;
        next.code = true;
        if (group === "pre") boundary("pre");
        for (const child of n.childNodes) walk(child,next);
        flush();
        if (group === "pre") boundary("/pre");
        return;
      }
      if (group === "li") {
        flush();
        const marker = seen.bullet(n.parentNode.tagName,ordinals.get(n),()=>getText(n));
        next.listIndent = undefined;
        if (marker) {
          seen.match(marker);
          if (text === doc.source && !s.cell) next.listIndent = seen.listIndent(marker,n.parentNode.tagName);
        }
      }
      let attrs = "";
      if (group === "ol") attrs=listStart(n);
      if (group === "li" && has(n,"value")) {
        if (n.parentNode?.tagName!=="ol") fail();
        attrs=' value="'+listNumber(attr(n,"value"))+'"';
      }
      if (next.heading && /^h[1-6]$/.test(group)) attrs=spacing(css);
      if (group==="p" && s.cell && n.parentNode===s.cell.node) {
        flush();
        if (s.cell.hasParagraph) {
          if (tabs) tabs.boundary("br");
          events.push({br:true});
        }
        s.cell.hasParagraph=true;
      }
      if (group === "td" || group === "th") {
        next.listIndent = undefined;
        next.cell={node:n,hasParagraph:false};
        for (const field of ["rowspan","colspan"]) {
          const value = attr(n,field);
          if (value !== undefined) {
            if (!/^[1-9]\d{0,2}$/.test(value) ||
                (loc && (loc.startOffset < begin || loc.endOffset > end))) fail();
            if (checkTable && value !== "1") mismatch();
            attrs += " " + field + '="' + value + '"';
          }
        }
      }
      if (group === "table") {
        if (checkTable && (!loc?.endTag || loc.startOffset < begin || loc.endOffset > end)) mismatch();
        seen.canReflow = false;
      }
      if (structural.has(group)) boundary(group,attrs);
      else if (containers.has(group)) boundary("",group==="p" ? spacing(css) : "");
      else if (!transparent.has(group)) {
        // Reflow only if the original text independently accounts for every
        // selected character and expression. Never discard unknown children.
        fallback = true; boundary();
      }
      if (group === "a") flush();
      walkChildren(n,next);
      if (group === "a") flush();
      if (structural.has(group)) boundary("/"+group);
      else if (containers.has(group) || !transparent.has(group)) boundary();
    }
    walkChildren(root,{});
    flush();
    seen.finish();
    doc.unverified=!!seen.unverified;
    if (fallback) {
      if (!seen.canReflow || code) fail();
      const expected = doc.formulas;
      doc.formulas = [];
      const tokens = md.parse(text,doc);
      if (!sameFormulas(expected,doc.formulas)) mismatch();
      for (let i=0;i<expected.length;++i) {
        const original=expected[i].token.sourceRange, next=doc.range(doc.formulas[i]);
        if (!original || !next || original.begin!==next.begin || original.end!==next.end) mismatch();
      }
      doc.route = 2;
      return tokens;
    }
    doc.route = 1;
    const base = {};
    for (const [k,hist] of Object.entries(weights)) {
      let maximum = 0;
      for (const [v,w] of hist) if (w > maximum) { maximum = w; base[k] = v; }
      // Page and body defaults are not a paragraph's local emphasis.
      if (hist.has("") && hist.get("") > 0) base[k] = "";
    }
    return emit(events,doc,base);
  }

  function emit(events,doc,base) {
    const output = [], groups = [];
    const raw = content => output.push({type:"rich_markup",content});
    const inlineParent = set("h1 h2 h3 h4 h5 h6 td th pre");
    const blockOnly = set("ol ul tr thead tbody tfoot table");
    let marks = [], paragraph = false, paragraphAttrs = "";
    function change(next) {
      let i = 0;
      while (i < marks.length && i < next.length &&
        marks[i][0] === next[i][0] && marks[i][1] === next[i][1]) ++i;
      for (let j=marks.length-1;j>=i;--j) raw("</"+marks[j][0]+">");
      for (let j=i;j<next.length;++j) raw("<"+next[j][0]+next[j][1]+">");
      marks = next;
    }
    function endLine() {
      change([]);
      if (paragraph) raw("</p>");
      paragraph = false;
    }
    for (const e of events) {
      const parent = groups.at(-1);
      if (e.tag !== undefined) {
        endLine();
        paragraphAttrs=e.tag ? "" : e.attrs;
        if (!e.tag) continue;
        if (e.tag === "hr") { raw("<hr />"); continue; }
        if (e.tag.startsWith("/")) {
          if (groups.pop() !== e.tag.slice(1)) fail();
        } else groups.push(e.tag);
        raw("<"+e.tag+e.attrs+">");
        continue;
      }
      if (e.token?.display) {
        if (parent && (blockOnly.has(parent) || /^h[1-6]$/.test(parent))) fail();
        endLine();
        output.push(e.token);
        continue;
      }
      if (e.str !== undefined && !e.str.trim() && !e.s.code && !paragraph &&
          !inlineParent.has(parent)) continue;
      if (blockOnly.has(parent)) fail();
      if (!paragraph && !inlineParent.has(parent)) { raw("<p"+paragraphAttrs+">"); paragraph = true; }
      if (e.br) { raw("<br />"); continue; }
      change(wrappers(e.s,base));
      if (e.token) output.push(e.token);
      else raw(doc.escape(e.str));
    }
    endLine();
    if (groups.length) fail();
    return output;
  }

  // A text-only comparison lets cells trade content, or a literal and an
  // identical equation trade places. Index the same folded positions that
  // Correspondence consumes, including both edges of empty cells.
  function projectMarkdown(tokens, grid, error) {
    let projected = "", pos = 0, inTable = false;
    function append(value, math = false) {
      if (math) grid.push({mark:"math",pos});
      pos += folded(value).length;
      if (math) grid.push({mark:"/math",pos});
      projected += value;
    }
    for (const tok of tokens) {
      if (tok.type === "math_block") append(tok.literal + "\n",true);
      else if (tok.type === "list_item_open") {
        // Preserve each item's actual source marker, including restarts.
        append(tok.info+tok.markup+" ");
      } else if (tok.type === "inline") {
        // Reject padding invented by GFM for a short row. An explicitly
        // empty cell has source metadata like every other real cell.
        if (inTable && !tok.meta?.cell) throw error;
        for (const t of tok.children) {
          if (t.type === "text") append(t.content);
          else if (t.literal) append(t.literal,true);
          else if (t.type === "hardbreak" || t.type === "softbreak") projected += "\n";
          else if (!["strong","em","s"].includes(t.tag)) throw error;
        }
        projected += "\n";
      } else {
        const mark = tableMark(tok.nesting < 0 ? "/" + tok.tag : tok.tag);
        if (mark) {
          if (tok.tag === "table") inTable = tok.nesting > 0;
          grid.push({mark,pos});
        } else if (!["p","h1","h2","h3","h4","h5","h6","ol","ul","li","blockquote",
                     "thead","tbody"].includes(tok.tag)) throw error;
      }
    }
    return projected;
  }

  // "Copy answer" can supply Markdown markers only in Unicode. Permit a
  // second comparison against the visible text of a restricted Markdown
  // document, never an unconstrained search or removal of literal '*'.
  globalThis.readRich = (md, doc, text, options) => {
    const root = parseSelection(doc,options);
    try {
      return matchSelection(root,md,doc,text,options);
    } catch (error) {
      if (!(error instanceof Rejection) || error.reason.code !== "SourceMismatch") throw error;
      const marked = /(?:\*\*|__|^#{1,6} )/m.test(text);
      if (!marked && !(doc.hasTable && text.includes("|"))) throw error;
      const reference = new globalThis.texHopRules.Document(text,options);
      const tokens = md.parse(text,reference);
      const table = tokens.some(tok => tok.type === "table_open");
      if (!reference.formulas.length || (table ? !doc.hasTable : !marked)) throw error;
      const grid=[];
      let projected = projectMarkdown(tokens,grid,error);
      if (!table && doc.hasTable && text.includes("\t"))
        projected=restoreTabs(text,projected);
      if (folded(projected) === folded(text)) throw error;
      doc.formulas = []; doc.dual = false;
      const result = matchSelection(root,md,doc,projected,options,grid);
      if (doc.route !== 1 || !sameFormulas(reference.formulas,doc.formulas)) throw error;
      // Projected offsets are never treated as original Unicode offsets.
      // Both sets of math edges were checked in order above.
      for (let i=0;i<doc.formulas.length;++i) {
        const token=doc.formulas[i].token;
        token.sourceRange=token.confirmedLiteral ? reference.range(reference.formulas[i]) : undefined;
        if (token.sourceRange && !token.native)
          token.literal=text.slice(token.sourceRange.begin,token.sourceRange.end);
        if (!token.sourceRange) token.confirmedLiteral=false;
      }
      return result;
    }
  };
})();
