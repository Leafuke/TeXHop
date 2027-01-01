// Embedded after markdown-it 15.2.1 and @mdit/plugin-tex 1.3.0.
// Source positions in markdown-it are UTF-16 indices into an LF-normalized copy.
// Only diagnostics and source byte limits refer back to the original input.
(() => {
  "use strict";

  function bytes(s, end = s.length) {
    let length = 0;
    for (let i = 0; i < end; ++i) {
      const c = s.charCodeAt(i);
      if (c < 128) ++length;
      else if (c < 2048) length += 2;
      else if (c >= 0xd800 && c <= 0xdbff) { length += 4; ++i; }
      else length += 3;
    }
    return length;
  }

  class Rejection {
    constructor(code, inputByte, formulaNumber) {
      this.reason = { code };
      if (inputByte !== undefined) this.reason.inputByte = inputByte;
      if (formulaNumber !== undefined) this.reason.formulaNumber = formulaNumber;
    }
  }

  class Document {
    constructor(source, options) {
      this.source = source;
      this.options = options;
      this.formulas = [];
      this.hasCRLF = source.includes("\r\n");
      this.starts = [0];
      this.breaks = /\r\n?|\n/g;
    }

    // Build just the part of the original line map needed by this request.
    start(line) {
      while (this.starts.length <= line) {
        // A failed global RegExp.exec resets lastIndex. Do not accidentally
        // scan from the beginning when ranges and diagnostics revisit a line.
        if (this.complete || !this.breaks.exec(this.source)) {
          this.complete=true;
          return this.source.length;
        }
        this.starts.push(this.breaks.lastIndex);
      }
      return this.starts[line];
    }

    position({ owner, pos }) {
      const line = owner.map[0];
      if (owner.type === "math_block") return this.start(line) + pos;
      const cell = owner.meta?.cell;
      if (cell) {
        // GFM removes the backslash in an escaped pipe in ordinary cell text.
        let i = 0;
        for (let n = 0; n < pos; ++n, ++i) {
          if (cell.raw[i] === "\\" && cell.raw[i + 1] === "|") ++i;
        }
        return this.start(line) + cell.column + i;
      }

      // The block parser strips e.g. "## ", "> " and list indentation.
      const content = owner.content;
      // Formulas arrive in order. Map a source line just once even when
      // hundreds of expressions share its prefix.
      let cursor=this.cursor;
      if (!cursor || cursor.owner!==owner || pos<cursor.left)
        this.cursor=cursor={owner,row:line,left:0,right:content.indexOf("\n")};
      while (cursor.right>=0 && pos>cursor.right) {
        ++cursor.row;
        cursor.left=cursor.right+1;
        cursor.right=content.indexOf("\n",cursor.left);
        cursor.offset=undefined;
      }
      const {row,left,right}=cursor;
      const start = this.start(row);
      if (cursor.offset===undefined)
        cursor.offset=this.source.slice(start,this.start(row+1)).indexOf(content.slice(left,right<0?undefined:right));
      if (cursor.offset>=0) return start+cursor.offset+pos-left;
      // A tab straddling the container indent can become spaces.
      const original = this.source.slice(start, this.start(row + 1));
      const text = content.slice(left, right < 0 ? content.length : right);
      const suffix = original.indexOf(text.slice(pos - left));
      return start + Math.max(suffix, 0);
    }

    range({location,token}) {
      if (location.owner.rich) return token.sourceRange;
      const begin=this.position(location);
      const literal=token.literal;
      if (!literal || begin<0) return;
      const match=indent=>{
        let end=begin;
        for (let i=0;i<literal.length;++i) {
          const c=this.source[end++];
          if (literal[i]==="\n" && c==="\r") {
            if (this.source[end]==="\n") ++end;
          } else if (c!==literal[i]) return;
          if (literal[i]==="\n" && indent) {
            if (!this.source.startsWith(indent,end)) return;
            end+=indent.length;
          }
        }
        return {begin,end};
      };
      const exact=match("");
      if (exact || !location.display || !literal.includes("\n") || literal.includes("%")) return exact;
      // Markdown strips the list's content column. Account for it exactly,
      // including the closing delimiter, using the original marker.
      const line=Math.max(this.source.lastIndexOf("\n",begin-1),this.source.lastIndexOf("\r",begin-1))+1;
      const marker=/^ {0,3}(?:\d{1,9}[.)]|[-*+]) {1,4}(?=\S)/.exec(this.source.slice(line,begin+1));
      if (marker) {
        const range=match(" ".repeat(marker[0].length));
        if (range && bytes(this.source.slice(begin,range.end))>this.options.maxFormulaBytes+4) return;
        return range;
      }
    }

    fail(code, location) {
      // Only the first retained literal is reported. Fatal errors always get
      // their own position, even if earlier formulas failed to parse.
      const needOffset=location && !location.owner.rich && !(code==="ParseFailed" && this.retainedLiteral);
      throw new Rejection(code, needOffset ? bytes(this.source,this.position(location)) : undefined,
                          location?.number);
    }

    ambiguous(line) {
      throw new Rejection("AmbiguousTable", bytes(this.source, this.start(line)));
    }

    record(owner, pos, token, display) {
      const location = { owner, pos, number: this.formulas.length + 1, display };
      if (!token) this.fail("UnclosedDelimiter", location);
      const tex = token.content;
      let size = bytes(tex);
      if (!owner.rich && tex.includes("\n") && this.hasCRLF) {
        // Count the original CRLF pairs even though KaTeX receives LF.
        let cursor = this.position(location);
        for (let i = tex.indexOf("\n"); i >= 0; i = tex.indexOf("\n", i + 1)) {
          while (this.source[cursor] !== "\r" && this.source[cursor] !== "\n" &&
                 cursor < this.source.length) ++cursor;
          if (this.source[cursor++] === "\r" && this.source[cursor] === "\n") {
            ++size;
            ++cursor;
          }
        }
      }
      if (size > this.options.maxFormulaBytes || location.number > this.options.maxFormulas) {
        this.fail("LimitExceeded", location);
      }
      if (!tex.trim()) this.fail("InvalidStructure", location);
      this.formulas.push({ token, location });
    }
  }

  // A TeX control symbol consumes the following character. This also handles
  // odd/even runs of backslashes. Never search beyond a link label's posMax.
  function findClose(src, start, max, closing, group = { depth: 0 }) {
    for (let i = start; i < max; ++i) {
      if (group.depth === 0 && i + closing.length <= max && src.startsWith(closing, i)) return i;
      if (src[i] === "\\") ++i;
      else if (src[i] === "{") ++group.depth;
      else if (src[i] === "}" && group.depth > 0) --group.depth;
    }
    return -1;
  }

  // With a dollar inside braces the plugin might either stop in the middle
  // of the group or reject the opening entirely. In that uncommon case probe
  // its boundary rules with the same outer characters and a neutral interior.
  // Only indices are returned; the actual TeX is always sliced from state.src.
  function dollarEnd(state, dollar) {
    let { src, pos, posMax } = state;
    const next = src.indexOf("$", pos + 1);
    if (next < 0 || next >= posMax) return -1;
    let end = -1;
    if (src.slice(pos + 1, next).includes("{")) {
      end = findClose(src, pos + 1, posMax, "$");
      if (end > next) {
        src = src.slice(Math.max(0, pos - 1), pos + 2) + "x" + src.slice(end - 1, end + 2);
        pos = pos > 0 ? 1 : 0;
        posMax = src.length;
      }
    }
    const candidate = {};
    const probe = { src, pos, posMax, md: state.md, pending: "", push: () => candidate };
    dollar(probe, false);
    if (candidate.content === undefined) return -1;
    return end > next ? end : probe.pos - 1;
  }

  function closesInsideMarkup(state, start, end) {
    if (!/[\x60[]/.test(state.src.slice(start, end))) return false;
    const probe = new state.md.inline.State(state.src, state.md, state.env, []);
    probe.posMax = state.posMax;
    for (let i = start; i < end; ++i) {
      const ch = state.src[i];
      if (ch === "\\") ++i;
      else if (ch === "\x60" || ch === "[") {
        probe.pos = i;
        state.md.inline.skipToken(probe);
        if (probe.pos > end) return true;
        i = probe.pos - 1;
      }
    }
    return false;
  }

  // Use the pinned plugin's ordinary inline matchers, including its dollar
  // boundaries and literal fallback. Probe into a private token so a rejected
  // candidate cannot flush pending Markdown text or affect emphasis delimiters.
  function inlineRule(bracket, dollar) {
    return (state, silent) => {
      const { pos, posMax, src, env } = state;
      if (silent || (src[pos] !== "$" && src[pos] !== "\\")) return false;
      // The image rule tokenizes alt text into a separate array. The renderer
      // emits escaped alt text verbatim, so it cannot contain live formulas.
      if (state.tokens !== env.owner.children) return false;
      const pair = src.slice(pos, Math.min(pos + 2, posMax));
      const display = pair === "$$" || pair === "\\[";
      const single = !display && src[pos] === "$";
      const marker = single ? "$" : pair;
      if (!display && pair !== "\\(" && !(single && dollar)) return false;

      let end = -1;
      if (display) {
        const closing = marker === "$$" ? "$$" : "\\]";
        const group = { depth: 0 };
        end = findClose(src, pos + 2, posMax, closing, group);
        if (end < 0 && env.probe && posMax === src.length) env.probe.open ??= { closing, group };
      } else if (single) {
        end = dollarEnd(state, dollar);
        if (end < 0) return false;
        const body = src.slice(pos + 1, end);
        // A price must not swallow code, an explicit formula or a link. In
        // Chinese prose the following formula often starts right after text,
        // e.g. "$100 美元，公式为$\frac{a}{b}$". Keep the price literal.
        if (/[\n\x60]|\\[([]|\]\(/.test(body)) return false;
        if (/^\d/.test(body) && /[\u3000-\u303f\u3400-\u9fff\uff01-\uff65]/.test(body) &&
            !body.includes("\\") && end + 1 < posMax && !/\s/.test(src[end + 1])) {
          const next = src.indexOf("$", end + 1);
          if (next >= 0 && next < posMax) return false;
        }
      } else {
        const candidate = {};
        const probe = { src, pos, posMax, md: state.md, pending: "", push: () => candidate };
        bracket(probe, false);
        if (candidate.content !== undefined) {
          end = candidate.content.includes("{")
            ? findClose(src, pos + 2, posMax, "\\)") : probe.pos - 2;
        }
      }
      if (!single && end >= 0 && closesInsideMarkup(state, pos + 2, end)) end = -1;
      if (end < 0) {
        if (env.probe) return false;
        env.record(env.owner, pos, null, display);
      }
      const token = state.push(display ? "math_display" : "math_inline", "math", 0);
      token.markup = marker;
      token.content = src.slice(pos + marker.length, end);
      token.literal = src.slice(pos, end + marker.length);
      state.pos = end + marker.length;
      if (env.probe) {
        if (token.content.includes("|")) env.probe.ambiguous?.();
      } else {
        env.record(env.owner, pos, token, display);
      }
      return true;
    };
  }

  // Dry-run the same inline rules to respect backticks, escapes and link
  // boundaries. Discard all probe tokens and keep the real render plan intact.
  function inspectInline(md, text, probe) {
    const owner = { children: [] };
    md.inline.parse(text, md, { owner, probe }, owner.children);
    return probe;
  }

  // A paragraph can end in the middle of a display, e.g. at a blank line,
  // a minus sign mistaken for a list marker, or a standalone closing $$ which
  // the block plugin interprets as the next opener. Extend only to the first
  // actual close within this container. Never join code or another quote.
  function paragraphRule(upstream) {
    return (state, first, limit, silent) => {
      if (!upstream(state, first, limit, silent)) return false;
      if (silent || state.line >= limit) return true;
      const token = state.tokens.at(-2);
      if (!token.content.includes("$$") && !token.content.includes("\\[")) return true;
      const { open } = inspectInline(state.md, token.content, {});
      if (!open) return true;
      for (let line = state.line; line < limit; ++line) {
        if (state.isEmpty(line)) continue;
        const indent = state.sCount[line] - state.blkIndent;
        if (indent < 0 || (indent >= 4 && state.isEmpty(line - 1))) break;
        const row = state.src.slice(state.bMarks[line] + state.tShift[line], state.eMarks[line]);
        if (/^(?:\x60{3,}|~{3,}|>|#{1,6}\s|\d+[.)]\s)/.test(row)) break;
        const end = findClose(row, 0, row.length, open.closing, open.group);
        const other = row.indexOf("\\[");
        if (other >= 0 && (end < 0 || other < end)) break;
        if (end < 0) continue;
        const full = state.getLines(first, line + 1, state.blkIndent, false);
        const start = full.indexOf(token.content);
        if (start < 0) break;
        token.content = full.slice(start).trimEnd();
        state.line = line + 1;
        token.map[1] = state.tokens.at(-3).map[1] = state.line;
        break;
      }
      return true;
    };
  }

  // Keep the plugin's block termination rules and multi-line cache. Recover the
  // real contents before trimming or adding any newline. An earlier closing
  // delimiter means there is trailing prose, handled by the inline rule.
  function blockRule(upstream, closing) {
    return (state, first, limit, silent) => {
      if (state.sCount[first] - state.blkIndent >= 4) return false;
      const previous = state.line;
      if (!upstream(state, first, limit, silent)) return false;
      if (silent) return true;
      const token = state.tokens.at(-1);
      const start = state.bMarks[first] + state.tShift[first];
      let raw = state.src.slice(start + 2, state.eMarks[first]);
      if (state.line > first + 1) {
        raw += "\n" + state.getLines(first + 1, state.line, state.blkIndent, false);
      }
      const end = findClose(raw, 0, raw.length, closing);
      const crossesCode = /\n[ \t]*(?:\x60{3,}|~{3,})|\n[ \t]*\n(?: {4}|\t)/.test(raw);
      if (end < 0 || raw.slice(end + 2).trim() || crossesCode) {
        state.tokens.pop();
        state.line = previous;
        return false;
      }
      token.content = raw.slice(0, end);
      token.literal = state.src.slice(start, start + 2) + raw.slice(0, end + 2);
      token.meta = { column: start - state.src.lastIndexOf("\n", start) - 1 };
      return true;
    };
  }

  // Inspect intact source rows, including the header, before GFM can remove
  // escapes or discard surplus cells. Run the same inline rules for math and
  // code, but without registering any formulas or touching the real tokens.
  function inspectRow(state, line, width) {
    const start = state.bMarks[line] + state.tShift[line];
    const raw = state.src.slice(start, state.eMarks[line]).trimEnd();
    if (/[$\\]/.test(raw) && raw.includes("|")) {
      inspectInline(state.md, raw, { ambiguous: () => state.env.ambiguous(line) });
    }
    const cells = [];
    let left = raw.startsWith("|") ? 1 : 0;
    const column = start - state.src.lastIndexOf("\n", start) - 1;
    for (let i = left; i <= raw.length; ++i) {
      if (i < raw.length && (raw[i] !== "|" || raw[i - 1] === "\\")) continue;
      if (i === raw.length && i === left) break;
      if (cells.length === width) state.env.ambiguous(line);
      const cell = raw.slice(left, i).trimStart();
      cells.push({ raw: cell, column: column + i - cell.length });
      left = i + 1;
    }
    return cells;
  }

  function tableRule(upstream) {
    return (state, first, limit, silent) => {
      if (first + 1 >= limit || state.sCount[first] - state.blkIndent >= 4) return false;
      const valid = upstream(state, first, limit, true);
      if (silent && valid) return true;
      const separator = state.src.slice(state.bMarks[first + 1] + state.tShift[first + 1],
                                        state.eMarks[first + 1]).trim();
      if (!valid && (!separator.includes("|") || !/^[| \t:-]+$/.test(separator))) return false;
      const columns = separator.split("|");
      if (!columns[0]) columns.shift();
      if (!columns.at(-1)) columns.pop();
      if (!valid && (!columns.length || columns.some(c => !/^:?-+:?$/.test(c.trim())))) return false;
      // A pipe inside header math may itself be why the GFM shape probe failed.
      if (!valid) {
        const header = state.src.slice(state.bMarks[first] + state.tShift[first], state.eMarks[first]);
        if (!header.includes("|")) return false;
        if (silent) return true;
      }
      const width = columns.length;
      const rows = [inspectRow(state, first, width)];
      if (!valid) return false;
      const terminators = state.md.block.ruler.getRules("blockquote");
      for (let line = first + 2; line < limit; ++line) {
        const indent = state.sCount[line] - state.blkIndent;
        if (indent < 0 || indent >= 4 || state.isEmpty(line) ||
            terminators.some(rule => rule(state, line, limit, true))) break;
        rows.push(inspectRow(state, line, width));
      }
      const offset = state.tokens.length;
      if (!upstream(state, first, limit, false)) return false;
      let row = -1;
      let col = 0;
      for (let i = offset; i < state.tokens.length; ++i) {
        const token = state.tokens[i];
        if (token.type === "tr_open") {
          ++row;
          col = 0;
        } else if (token.type === "inline") {
          const line = row === 0 ? first : first + row + 1;
          const cell = rows[row]?.[col++];
          const expected = cell ? cell.raw.replace(/\\\|/g, "|").trim() : "";
          if (token.content !== expected) state.env.ambiguous(line);
          token.map = [line, line + 1];
          token.meta = { cell };
        }
      }
      if (row + 1 !== rows.length) state.env.ambiguous(first);
      return true;
    };
  }

  function createParser(singleDollar) {
    const md = globalThis.markdownit({
      html: false, linkify: false, typographer: false, breaks: true, xhtmlOut: true
    }).use(globalThis.mdItPluginTex.tex, {
      delimiters: "all", allowInlineWithSpace: false, mathFence: false,
      render() { throw new Rejection("InvalidStructure"); }
    });
    // Preserve link labels even for destinations markdown-it would normally
    // reject. No destination is kept or passed to an HTML renderer.
    md.normalizeLink = () => "#";

    // Ruler.at does not expose the previous function. Limit access to the
    // pinned Ruler implementation to these named adapters.
    const rules = md.block.ruler;
    const lookup = (ruler, name) => ruler.__rules__.find(rule => rule.name === name);
    for (const [name, wrapper] of [
      ["table", tableRule],
      ["paragraph", paragraphRule],
      ["math_block_dollar", rule => blockRule(rule, "$$")],
      ["math_block_bracket", rule => blockRule(rule, "\\]")]
    ]) {
      const { fn, alt } = lookup(rules, name);
      rules.at(name, wrapper(fn), { alt });
    }
    const inline = md.inline.ruler;
    const bracket = lookup(inline, "math_inline_bracket").fn;
    const dollar = lookup(inline, "math_inline_dollar").fn;
    inline.disable(["math_inline_bracket", "math_inline_dollar"]);
    inline.before("escape", "texhop_math", inlineRule(bracket, singleDollar && dollar));

    // Fail closed instead of silently losing the rest of a deeply nested block.
    const tokenize = md.block.tokenize;
    md.block.tokenize = function (state, start, end) {
      if (state.level >= md.options.maxNesting) throw new Rejection("LimitExceeded");
      tokenize.call(this, state, start, end);
    };

    // Block parsing runs before inline parsing. Record both kinds in document
    // order here so numbering, budgets and ownership agree with final output.
    md.core.ruler.at("inline", ({ tokens, env, src, Token }) => {
      if (env.references) env.referenceBudget = Math.max(100000, src.length);
      for (const token of tokens) {
        if (token.type === "math_block") {
          env.record(token, token.meta.column, token, true);
        } else if (token.type === "inline") {
          env.owner = token;
          // Only single-line prose without any ASCII punctuation can skip
          // inline tokenization. Escape it normally in Writer.inline.
          if (token.content.length >= 64 && !/[\x00-\x1f!-/:-@\x5b-\x60{-~]/.test(token.content)) {
            const plain = new Token("text", "", 0);
            plain.content = token.content;
            token.children.push(plain);
          } else md.inline.parse(token.content, md, env, token.children);
        }
      }
    });
    return md;
  }

  // Delimited text inside an HTML text run is NOT Markdown. Reuse only the
  // formula tokenizer (including dollar/price rules), never list or link rules.
  function scanText(md, src, emitText, emitFormula) {
    if (!/[$\\]/.test(src)) {
      if (src) emitText(src);
      return;
    }
    const owner = { children: [], rich: true };
    const env = { owner, record(_owner, _pos, token) {
      if (!token) throw new Rejection("UnclosedDelimiter");
    } };
    const state = new md.inline.State(src, md, env, owner.children);
    const math = md.inline.ruler.__rules__.find(r => r.name === "texhop_math").fn;
    let start = 0;
    while (state.pos < src.length) {
      const pos = state.pos;
      if (src[pos] === "\\" && (src[pos + 1] === "\\" || src[pos + 1] === "$")) {
        state.pos += 2;
      } else if ((src[pos] === "\\" || src[pos] === "$") && math(state, false)) {
        if (pos > start) emitText(src.slice(start, pos));
        emitFormula(owner.children.at(-1));
        start = state.pos;
      } else ++state.pos;
    }
    if (start < src.length) emitText(src.slice(start));
  }

  globalThis.texHopRules = { bytes, Rejection, Document, createParser, scanText };
})();
