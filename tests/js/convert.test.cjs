// Run after building texhop_contract. No npm install or desktop access.
const { test } = require("node:test");
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const { resolve } = require("node:path");
const vm = require("node:vm");

const read = path => readFileSync(resolve(__dirname, "../..", path), "utf8");
const ctx = vm.createContext({ console: undefined });
vm.runInContext(read("third_party/js/katex.min.js"),ctx);
const {batch,run,request} = require("./native.cjs");
let calls;
const convert = (text, options, fault) => {
  const [row] = batch([{text,options,fault}]);
  calls = row.calls;
  return row.result;
};

function success(source, inline, display, options) {
  const result = convert(source, options);
  assert.equal(result.code, undefined);
  assert.equal(result.inlineCount, inline);
  assert.equal(result.displayCount, display);
  assert.equal(result.html.match(/<math xmlns="http:\/\/www.w3.org\/1998\/Math\/MathML"/g)?.length,
               inline + display);
  assert.equal(result.html.match(/ display="block"/g)?.length || 0, display);
  assert.doesNotMatch(result.html, /<(?:annotation|semantics|span|img|a|script|merror)\b| (?:class|style|href|src)=/i);
  return result.html;
}

function failure(source, code, options, fault) {
  const result = convert(source, options, fault);
  assert.equal(result.code, code);
  assert.ok(Object.keys(result).every(key => ["code", "inputByte", "formulaNumber"].includes(key)));
  return result;
}

test("T01. The benchmark retains text and math structure across line endings and runs", () => {
  const base = read("tests/fixtures/electromagnetism.md");
  const html = success(base, 3, 3);
  assert.equal(html.match(/<mfrac>/g).length, 3);
  assert.equal(html.match(/<msqrt>/g).length, 1);
  assert.equal(html.match(/<menclose notation="box">/g).length, 1);
  assert.equal(html.match(/mathvariant="bold-italic"/g).length, 2);
  assert.match(html, /<mn>2<\/mn><mi>π<\/mi><mi>d<\/mi>/);
  assert.match(html, /<\/mfrac><mo>−<\/mo><mn>1<\/mn>/);
  assert.match(html, /<strong>安培力积分给出的精确解<\/strong>/);
  for (const ending of ["\n", "\r\n", "\r"]) {
    assert.equal(success(base.replaceAll("\n", ending) + ending, 3, 3), html);
  }
  assert.equal(success((base + "\n\n").repeat(10), 30, 30), html.repeat(10));
});

test("T02, T04. Dollar boundaries, overrides, escaped delimiters and brace depth", () => {
  const input = "电流 \\(I_1\\)，电阻 $R$。\n\\[a=b\\]\n$$c=d$$";
  const enabled = success(input, 2, 2);
  assert.match(success(input, 1, 2, { enableSingleDollar: false }), /\$R\$/);
  assert.equal(success(input, 2, 2), enabled);
  const price = "价格 $10 和 $20，US$30，\\$，另有 \\(x\\) 和 $y$。";
  assert.match(success(price, 2, 0), /价格 \$10 和 \$20，US\$30，\$，/);
  for (const expr of ["\\frac{a}{b}", "-x", "(x+1)", "α+β"]) {
    const html = success("价格 $100 美元，公式为$" + expr + "$。", 1, 0);
    assert.ok(html.startsWith("<p>价格 $100 美元，公式为<math "));
  }
  failure("\\\\(a\\\\) \\\\[b\\\\] \\$1 \\$\\$c\\$\\$", "NoMath");
  assert.ok(success("\\\\\\(x\\) 与 \\\\[a\\\\]", 1, 0).startsWith("<p>\\<math "));
  assert.match(success("$\\text{a $x$}$", 1, 0), /<mtext>a/);
  assert.match(success("\\(a\\) \\(b\\) 及 $2+2$", 3, 0), /<mn>2<\/mn>/);
});

test("T03, T16. Fences, indented and inline code suppress recognition and diagnostics", () => {
  const input = [
    "~~~js", "$x$ \\(bad", "~~~", "",
    "\x60\x60\x60math", "\\[a\\]", "\x60\x60\x60", "",
    "    \\(bad", "", "\x60$$no\x60 和 \\(x\\)"
  ].join("\n");
  const html = success(input, 1, 0);
  assert.equal(html.match(/<pre><code>/g).length, 3);
  for (const part of ["$x$ \\(bad\n", "\\[a\\]\n", "<code>$$no</code>"]) {
    assert.ok(html.includes(part));
  }
  failure(input.replace("\\(x\\)", "x"), "NoMath");
  for (const source of [
    "\\(x \x60\\)\x60", "前 $$x \x60$$\x60", "\\[\n\n    \\]",
    "\\[\n\n~~~math\n\\]\n~~~", "$$\n\n\x60\x60\x60math\n$$\n\x60\x60\x60"
  ]) {
    failure(source + "\n\n$y$", "UnclosedDelimiter");
  }
});

test("T03, T05. Nested list scope protects code and preserves table cells", () => {
  const input = [
    "- 父项", "  - 子项 $x$", "", "        \\(bad", "",
    "    ~~~math", "    \\[bad", "    ~~~", "",
    "    | A | B |", "    |---|---|", "    | $\\frac12$ | 末格 |",
    "", "- 结尾 $z$"
  ].join("\n");
  const html = success(input, 3, 0);
  assert.equal(html.match(/<ul>/g).length, 2);
  assert.equal(html.match(/<pre><code>/g).length, 2);
  assert.match(html, /<td><math [^>]*><mrow><mfrac>.*<\/td><td>末格<\/td>/);
  const ambiguous = input.replace("$\\frac12$", "$\\|a\\|$");
  const rowStart = ambiguous.indexOf("    | $");
  assert.equal(failure(ambiguous, "AmbiguousTable").inputByte,
               Buffer.byteLength(ambiguous.slice(0, rowStart)));
});

test("T05, T15. Inspect original table headers and rows, preserve column order", () => {
  const intro = "测试 $y$\n\n";
  const table = intro + "| 列1 | 列2 |\n| :--- | ---: |\n";
  for (const cell of ["$|x|$", "$\\|x\\|$", "$P(A|B)$", "\\(P(A\\|B)\\)", "$x$ | 多余"]) {
    const row = "| " + cell + " | 结论 |";
    const fail = failure(table + row, "AmbiguousTable");
    assert.equal(fail.inputByte, Buffer.byteLength(table));
    const header = failure(intro + row + "\n| --- | --- |", "AmbiguousTable");
    assert.equal(header.inputByte, Buffer.byteLength(intro));
  }
  for (const [tex, char] of [["$\\lvert x\\rvert$", "∣"], ["$\\lVert x\\rVert$", "∥"]]) {
    const html = success(table + "| " + tex + " | 结论 |", 2, 0);
    assert.ok(html.includes("<mi>y</mi>"));
    assert.equal(html.match(/<td>/g).length, 2);
    assert.equal(html.split(char).length, 3);
    assert.match(html, /<\/math><\/td><td>结论<\/td>/);
  }
  assert.match(success(table + "| 普通\\|文字 | 末尾 |", 1, 0), /普通\|文字/);
  assert.match(success("- 甲\n  - 乙 $x$\n- 丙", 1, 0), /<ul>.*<ul>.*<math .*<\/ul>.*丙.*<\/ul>/);
  assert.match(success("3. 甲\n4. 乙 $x$", 1, 0), /^<ol start="3">/);
  assert.match(success("$|x|$ 和 $\\|x\\|$", 2, 0), /∥/);
});

test("T06, T16. Isolate local parse errors; report byte offsets for fatal errors", () => {
  for (const prefix of ["正常 \\(y\\) 🧲 ", "正文 $y$\r\n\r\n> ", "$y$\r\n# 标题 ", "$y$\n- 项 "]) {
    for (const [bad, reason] of [
      ["\\(x", "UnclosedDelimiter"], ["\\[x", "UnclosedDelimiter"], ["$$x", "UnclosedDelimiter"],
      ["\\(\\nonsense{x}\\)", "ParseFailed"], ["\\[\\nonsense\\]", "ParseFailed"],
      ["\\(\\gdef\\a{\\a}\\a\\)", "LimitExceeded"], ["$\\frac{x}{y$", "ParseFailed"]
    ]) {
      const insideHeading = prefix.includes("# ") && bad === "\\[\\nonsense\\]";
      if (reason === "ParseFailed" && !insideHeading) {
        const partial = convert(prefix+bad);
        assert.equal(partial.literal,1);
        assert.equal(partial.inlineCount,1);
        assert.ok(partial.html.includes(bad));
        continue;
      }
      const fail = failure(prefix + bad, insideHeading ? "InvalidStructure" : reason);
      assert.equal(fail.inputByte, Buffer.byteLength(prefix));
      assert.equal(fail.formulaNumber, 2);
      success("\\(y\\)", 1, 0);
    }
  }
  const prefix = "🌌 $y$\r\n\r\n|甲|乙|\r\n|-|-|\r\n|普通\\|文字 $z$| ";
  const cell = failure(prefix + "\\(bad |", "UnclosedDelimiter");
  assert.equal(cell.inputByte, Buffer.byteLength(prefix));
  assert.equal(cell.formulaNumber, 3);
});

test("T12, T18. Render escaped labels without retaining resources or crossing link boundaries", () => {
  const html = success([
    "<script>bad()</script> [正常](https://example.invalid) [恶意](javascript:bad())",
    "![<img> $x$](https://example.invalid) [\\(a\\)](url)"
  ].join("\n"), 1, 0);
  assert.match(html, /&lt;script&gt;bad\(\)&lt;\/script&gt; 正常 恶意/);
  assert.match(html, /&lt;img&gt; \$x\$/);
  assert.doesNotMatch(html, /javascript:|example.invalid|url/);
  failure("[\\(a](url)\\)", "UnclosedDelimiter");
  failure("\\(a [b\\)](url) $y$", "UnclosedDelimiter");
  failure("bad\0 $x$", "InvalidInput");
  failure("bad\udc00 $x$", "InvalidInput");
});

test("T13. Multi-line TeX, empty matrix cells and vectors retain presentation nodes", () => {
  const aligned = "\\[\n\\begin{aligned}\na&=1\\\\\n\\frac{x}{2}&=y\n\\end{aligned}\n\\]";
  const matrix = "\\[\\begin{pmatrix}1&\\\\3&4\\end{pmatrix}\\]";
  const cases = "\\[\\begin{cases}1&x>0\\\\0&x\\le 0\\end{cases}\\]";
  const html = success([aligned, matrix, cases, "\\(\\int_0^1 x\\,dx\\) 和 $\\vec{F}$"].join("\n"), 2, 3);
  assert.equal(html.match(/<mtable /g).length, 3);
  assert.equal(html.match(/<mtd>/g).length, 8);
  assert.equal(html.match(/<maligngroup \/>/g).length, 4);
  assert.match(html, /<mfrac>/);
  assert.match(html, /<msubsup><mo>∫<\/mo><mn>0<\/mn><mn>1<\/mn>/);
  assert.match(html, /<mover accent="true"><mi>F<\/mi>/);
});

test("T17. Split paragraphs around displays and reject unsafe splits", () => {
  for (const marker of ["\\[a+b\\]", "$$a+b$$"]) {
    const html = success("前 " + marker + " 后，另有 $y$", 1, 1);
    assert.match(html, /^<p>前 <\/p><math [^>]*display="block".*<\/math><p> 后，另有 <math /);
    failure("**前 " + marker + " 后**", "InvalidStructure");
    failure("[前 " + marker + " 后](url)", "InvalidStructure");
  }
  assert.match(success("$$a$$ 后文", 0, 1), /<\/math><p> 后文<\/p>$/);
  for (const source of ["$$a$$\n$$b$$", "$$a$$$$b$$", "\\[a\\]\\[b\\]", "\\[a\\] \\[b\\]"]) {
    assert.match(success(source, 0, 2), /<\/math><math /);
  }
});

test("T17. Multi-line displays can continue across blank lines before trailing prose", () => {
  const html = success("前 $$\na+b\n$$\n后 $$c$$", 0, 2);
  assert.match(html, /<p>前 <\/p>.*<\/math><p>后 <\/p><math /);
  for (const [open, close] of [["\\[", "\\]"], ["$$", "$$"]]) {
    const input = "前 " + open + "\r\na+b\r\n\r\n- c\r\n" + close + " 后文和 $d$";
    assert.match(success(input, 1, 1), /<mo>−<\/mo><mi>c<\/mi>.*<p> 后文和 <math /);
  }
  success("> 前 \\[\n>\n> b\n> \\] 后文", 0, 1);
  failure("- 前 \\[a\n\n- 下一项 \\] 后文", "UnclosedDelimiter");
});

test("T19, T20. Private macros, deliberate color, denied commands and strict diagnostics", () => {
  for (const bad of ["\\[\\]", "\\(\\gdef\\X{x}\\)", "$\\frac{a}{}$", "$\\phantom{a}$"]) {
    failure("$y$ " + bad, "InvalidStructure");
  }
  const macro = "\\(\\gdef\\X{x}\\X\\)";
  success(macro, 1, 0);
  assert.equal(convert(macro + "\\(\\X\\)").literal, 1);
  failure("\\(\\X\\)", "ParseFailed");
  for (const bad of ["\\href{https://example.invalid}{x}", "\\includegraphics{a}", "\\htmlClass{c}{x}"]) {
    failure("$y$ \\(" + bad + "\\)", "ForbiddenCommand");
  }
  assert.equal(convert("$y$ \\(x%+y\\)").literal, 1);
  failure("\\(x%+y\\)", "ParseFailed");
  const html = success("\\(\\text{中文}\\) 和 \\(\\textcolor{red}{x}\\)", 2, 0);
  assert.match(html, /<mtext>中文<\/mtext>/);
  assert.match(html, /mathcolor="red"/);
});

test("T258. Repeated parse failures keep the first offset and still report later fatal errors",()=>{
  const prefix="A".repeat(131072)+"\n\n$y$ ";
  const input=prefix+"$\\bad$ ".repeat(300);
  const r=convert(input);
  assert.equal(r.literal,300);
  assert.equal(r.firstIssue.formulaNumber,2);
  assert.equal(r.firstIssue.inputByte,Buffer.byteLength(prefix));
  const more="🧲中文\r\n\r\n$y$ $\\bad$ $\\bad$ ";
  const e=failure(more+"$\\href{x}{y}$","ForbiddenCommand");
  assert.equal(e.formulaNumber,4);
  assert.equal(e.inputByte,Buffer.byteLength(more));
});

test("T238. Relation labels retain the base and both limits, in either nesting order", () => {
  const top = "\\text{上}", bottom = "\\text{下}", arrow = "\\rightleftharpoons";
  for (const expr of [
    "\\underset{"+bottom+"}{\\overset{"+top+"}{"+arrow+"}}",
    "\\overset{"+top+"}{\\underset{"+bottom+"}{"+arrow+"}}"
  ]) {
    const block = "\\boxed{u"+expr+"v}";
    const text = "$q$ \\[" + block + "\\]";
    const html = success(text, 1, 1);
    assert.match(html, /<menclose notation="box">.*<mi>u<\/mi><munderover><mo>⇌<\/mo><mtext>下<\/mtext><mtext>上<\/mtext><\/munderover><mi>v<\/mi>/);
    const clip = '<p>$q$ </p><span data-math-source="'+block+'" data-math-display="true">\\['+block+'\\]</span>';
    const rich = selected(text, clip);
    assert.equal(rich.html,html);
    assert.equal(rich.literal,0);
  }
  const inline = success("$\\overset{a}{=}$ $\\underset{b}{x}$ $\\stackrel{c}{\\to}$",3,0);
  assert.match(inline, /<mover><mo>=<\/mo><mi>a<\/mi><\/mover>/);
  assert.match(inline, /<munder><mi>x<\/mi><mi>b<\/mi><\/munder>/);
  assert.match(inline, /<mover><mo>→<\/mo><mi>c<\/mi><\/mover>/);
  assert.match(success("$\\overset{k}{x+y}$",1,0), /<mover><mrow><mi>x<\/mi><mo>\+<\/mo><mi>y<\/mi><\/mrow>/);
  assert.match(success("$\\overset{a}{\\vec{x}}$",1,0), /<mover><mover accent="true">/);
  failure("$\\overset{a}{}$", "InvalidStructure");
  failure("$\\overset{a}{\\href{https://example.invalid}{x}}$", "ForbiddenCommand");
  failure("$\\overset{a}{=}+\\mathop{x}\\limits^y$", "InvalidStructure");
  // When verifying a native tree, adapt the locally rendered reference only.
  const tex = "\\underset{b}{\\overset{a}{\\rightleftharpoons}}";
  for (const displayMode of [false,true]) {
    const src = displayMode ? "\\["+tex+"\\]" : "\\("+tex+"\\)";
    const page = ctx.katex.renderToString(tex,{displayMode});
    assert.equal(selected(src,page).code,"UnsupportedRich");
    const tree = "<mrow><munderover><mo>⇌</mo><mi>b</mi><mi>a</mi></munderover></mrow>";
    const verified = page.replace(/<semantics>.*?<annotation /,"<semantics>"+tree+"<annotation ");
    assert.equal(selected(src,verified).preserved,1);
    assert.equal(selected(src,verified.replace("<mi>b</mi>","<mi>c</mi>")).code,"SourceMismatch");
  }
});

test("T264. An operator fragment occupies one argument without losing ApplyFunction", () => {
  const op = name => "<mrow><mi>"+name+"</mi><mo>\u2061</mo></mrow>";
  for (const name of ["max","min","sup","sin"]) {
    const tex = "z_{\\"+name+"}";
    const src = "\\["+tex+"\\]";
    const page = '<span data-math-source="'+tex+'" data-math-display="true">'+src+'</span>';
    const html = success(src,0,1);
    assert.ok(html.includes("<msub><mi>z</mi>"+op(name)+"</msub>"));
    assert.equal(selected(src,page).html,html);
  }
  const both = success("$z^2_{\\max}+z^{\\min}+\\frac{\\max}{\\min}$",1,0);
  assert.ok(both.includes("<msubsup><mi>z</mi>"+op("max")+"<mn>2</mn></msubsup>"));
  assert.ok(both.includes("<msup><mi>z</mi>"+op("min")+"</msup>"));
  assert.ok(both.includes("<mfrac>"+op("max")+op("min")+"</mfrac>"));
  assert.ok(success("$x_{\\operatorname{max}}$",1,0).includes('<mi mathvariant="normal">max</mi>'));
  assert.ok(success("\\[\\max_t z\\]",0,1).includes("<munder>"+op("max")+"<mi>t</mi></munder>"));
  assert.ok(success("$z_{\\max t}$",1,0).includes("<mi>max</mi><mo>\u2061</mo><mi>t</mi>"));
  const tex = "z_{\\max}", src = "\\("+tex+"\\)";
  const page = ctx.katex.renderToString(tex);
  assert.equal(selected(src,page).code,"UnsupportedRich");
  const verified = page.replace("<mi>max</mi><mo>\u2061</mo>",op("max"));
  assert.equal(selected(src,verified).preserved,1);
  assert.equal(selected(src,verified.replace("<mi>max</mi>","<mi>min</mi>")).code,"SourceMismatch");
});

test("T265. Group signed components inside each coordinate pair only", () => {
  const text = "\\[(p,q,r),\\quad(p,-q,-r),\\quad(-p,q,-r),\\quad(-p,-q,r)\\]";
  const result = convert(text,{wps:true});
  const signed = /<mrow><mo>−<\/mo><mi>([pqr])<\/mi><\/mrow>/g;
  assert.deepEqual(Array.from(result.html.matchAll(signed),m=>m[1]),["q","r","p","r","p","q"]);
  assert.equal(result.html.replace(signed,"<mo>−</mo><mi>$1</mi>"),result.wpsHtml);
  assert.equal(result.html,success(text,0,1));
  assert.equal(result.html,success(text.replace(/-[pqr]/g,"{$&}"),0,1));
  assert.equal(success("$(-1,-2.5,-z^2)$",1,0),success("$({-1},{-2.5},{-z^2})$",1,0));
  assert.equal(success("$f(p,(-q,-r),-s)$",1,0),success("$f(p,({-q},{-r}),{-s})$",1,0));
  assert.equal(success("$\\left(p,-q\\right)$",1,0),success("$\\left(p,{-q}\\right)$",1,0));
  for (const plain of ["(-x)","x,-y","(a-b,c-d)","(x,-y]","(x,,-y)","(x,-y+1)","(x,{-y})"]) {
    assert.equal(convert("$"+plain+"$",{wps:true}).wpsHtml,undefined,plain);
  }
  failure(text,"LimitExceeded",{maxOutputBytes:Buffer.byteLength(result.html)-1});
});

test("T266. An integral consumes both parentheses, leaving the differential outside", () => {
  const body = "(\\underbrace{r^2+s^2}_{\\text{不含 }u})";
  for (const op of ["\\int","\\int_0^1"]) {
    const tex = op+body+"\\,\\mathrm dt";
    const text = "\\["+tex+"\\]";
    const expected = success("\\["+op+"{"+body+"}\\,\\mathrm dt\\]",0,1);
    const result = convert(text,{wps:true});
    assert.equal(result.html,expected);
    assert.ok(result.wpsHtml.includes('<mo stretchy="false">(</mo><munder>'));
    assert.ok(!result.wpsHtml.includes('<mrow><mo stretchy="false">(</mo>'));
    assert.equal(selected(text,'<span data-math-source="'+tex+'" data-math-display="true">'+text+'</span>').html,expected);
  }
  assert.equal(success("$\\int(p,-q)dt$",1,0),success("$\\int{(p,{-q})}dt$",1,0));
  const nested = "(\\overbrace{\\left(z\\right)}^k)";
  assert.equal(success("$\\int"+nested+"dt$",1,0),success("$\\int{"+nested+"}dt$",1,0));
  for (const plain of ["\\int(x","\\int x(y)","\\int{(x)}","\\int\\left(x\\right)","f(x+y)"]) {
    assert.equal(convert("$"+plain+"$",{wps:true}).wpsHtml,undefined,plain);
  }
});

test("T239. Literal Han subscripts survive alongside numbers and explicit text", () => {
  const input = "\\[\\begin{aligned}v_{a入口}&=v_甲+v_{乙2}^3\\\\&=\\text{值}\\end{aligned}\\]";
  const explicit = input.replace("入口","\\text{入口}").replace("_甲","_{\\text{甲}}").replace("乙2","\\text{乙}2");
  const html = success(input,0,1);
  assert.equal(html,success(explicit,0,1));
  assert.match(html, /<msub><mi>v<\/mi><mrow><mi>a<\/mi><mtext>入口<\/mtext><\/mrow><\/msub>/);
  assert.match(html, /<msubsup>.*<mtext>乙<\/mtext><mn>2<\/mn>.*<mn>3<\/mn><\/msubsup>/);
  assert.match(success("$v_{\\alpha左}$",1,0), /<mi>α<\/mi><mtext>左<\/mtext>/);
  assert.match(success("$v_{\\mathrm{入口}}$",1,0), /<mtext>入口<\/mtext>/);
  for (const expr of ["甲","x^甲","x_甲+甲","x_{\\text{甲}}+甲","x_{甲}%+y","x_{é}","x_{y^甲}","x\\_甲"])
    failure("$"+expr+"$", "ParseFailed");
});

test("T240. Circled numbers are text labels, not a general exemption for unknown symbols", () => {
  const cases = "\\begin{cases}a=1\\quad\\text{①}\\\\[4pt]b=2\\quad\\text{②}\\end{cases}";
  const text = "$z$ \\["+cases+"\\] $\\text{①}\\times u+\\text{②}\\times v$";
  const html = success(text,2,1);
  assert.equal(html.match(/<mtext>①<\/mtext>/g).length,2);
  assert.equal(html.match(/<mtext>②<\/mtext>/g).length,2);
  assert.match(success("$\\text{步骤⑳}$",1,0), /<mtext>步骤⑳<\/mtext>/);
  for (const expr of ["①","\\text{①}+②","\\text{①☃}","\\text{①}%+x","\\text{①}+\\unknown"])
    failure("$"+expr+"$", "ParseFailed");
  const partial = convert("$\\text{①}$ $\\text{☃}$ $v_{入口}$");
  assert.deepEqual([partial.inlineCount,partial.literal,partial.firstIssue.formulaNumber],[2,1,2]);
  failure("$\\text{①}\\htmlClass{a}{b}$","ForbiddenCommand");
  // Drop a repeated circled number, replace a Han label, swap sub/sup.
  for (const fault of [1,2,3])
    failure("$x_入+\\text{①①}$","InvalidStructure",{},fault);
});

test("T21. Reject damaged renderer output and propagate runtime faults to the host", () => {
  // Duplicate root, namespace, missing token, merror, nesting, leaked
  // command, event attribute, short fraction, extra root child, comment.
  for (let fault=4;fault<=13;++fault) {
    const fail = failure("$a$ $x$","InvalidStructure",{},fault);
    assert.equal(fail.formulaNumber,2);
    assert.equal(fail.inputByte,4);
  }
  const [bad,next] = batch([{text:"$x$",fault:14},{text:"$x$"}]);
  assert.deepEqual(bad.result,{code:"EngineError"});
  assert.equal(next.result.inlineCount,1);
  assert.equal(next.result.html,success("$x$",1,0));
});

test("T22. Inclusive counts, UTF-8 formula and final HTML budgets", () => {
  success("$x$ ".repeat(500), 500, 0);
  assert.equal(failure("$x$ ".repeat(501), "LimitExceeded").formulaNumber, 501);
  const tex = "\\text{" + "中".repeat(9997) + "xx}";
  assert.equal(Buffer.byteLength(tex), 30000);
  success("\\(" + tex + "\\)", 1, 0);
  failure("\\(" + tex + " \\)", "LimitExceeded");
  for (const body of [" x ", "\nx\n", "\r\nx\r\n", "\rx\r"]) {
    const limit = Buffer.byteLength(body);
    success("$$" + body + "$$", 0, 1, { maxFormulaBytes: limit });
    failure("$$" + body + "$$", "LimitExceeded", { maxFormulaBytes: limit - 1 });
  }
  const source = "磁场🧲 $x$ <hi>";
  const size = Buffer.byteLength(success(source, 1, 0));
  success(source, 1, 0, { maxOutputBytes: size });
  failure(source, "LimitExceeded", { maxOutputBytes: size - 1 });
});

function selected(text, html, selection=html) {
  const begin = html.indexOf(selection);
  assert.ok(begin>=0);
  return convert(text,{html,begin,end:begin+selection.length,maxInputBytes:1<<20});
}

test("T233. Markdown retries parse each original HTML selection only once", () => {
  const inputs = [];
  function check(...args) {
    const result = selected(...args);
    inputs.push(...calls.source);
    return result;
  }
  const clip = "$x$ <b>标题 🧲</b><img hidden> " + ctx.katex.renderToString("y^2");
  const page = "<html><body>左 " + clip + " 右</body></html>";
  const marked = "$x$ **标题 🧲** $y^2$";
  const result = check(marked,page,clip);
  assert.deepEqual(inputs,["parse"]);
  assert.equal(result.total,2);
  assert.equal(result.preserved,1);
  assert.equal(result.hasObjects,1);
  assert.equal(result.html,check("$x$ 标题 🧲 $y^2$",clip).html);
  assert.equal(check(marked,clip.replace("标题","不同")).code,"SourceMismatch");
  assert.equal(check(marked,page,clip).html,result.html);
  assert.deepEqual(inputs,["parse","parseFragment","parseFragment","parse"]);
});

test("T234. Rechecking Markdown never skips a boundary, budget or occurrence", () => {
  const html = "<strong>标题</strong> $x$ $y$";
  const source = "**标题** $x$ $y$";
  assert.equal(selected(source,html).total,2);
  for (const conflict of ["**标题** $y$ $x$", "**标题** $x$", "**标题** $x$ $$y$$"])
    assert.equal(selected(conflict,html).html,undefined);
  assert.equal(convert(source,{html,begin:0,end:html.length,maxFormulas:1}).code,"LimitExceeded");
  const a=ctx.katex.renderToString("x^2");
  const bad=a.replace("<mn>2</mn>","<mn>3</mn>");
  assert.notEqual(bad,a);
  const mismatch=selected("**标题** $x^2$ $x^2$","<b>标题</b> "+a+" "+bad);
  assert.equal(mismatch.code,"SourceMismatch");
  assert.equal(mismatch.formulaNumber,2);
  assert.equal(mismatch.conflict,"Exponent");
  assert.equal(selected("**标题** $x^2$","<b>标题</b> "+a,"<b>标题</b> "+a.slice(0,-1)).code,
               "UnsupportedRich");
  // Hidden and out-of-selection descendants are still subject to depth limits.
  const hidden="<div hidden>".repeat(97)+"</div>".repeat(97);
  assert.equal(selected(source,hidden+html,html).code,"LimitExceeded");
});

test("T244. Markdown and HTML tables agree cell by cell, retaining the selected rich content", () => {
  const md = "| 项目 | 甲 | 乙 |\r\n|:---|:---:|---:|\r\n| 值 | \\(v\\) | \\(v_k\\) |";
  const tsv = "项目\t甲\t乙\r\n值\t\\(v\\)\t\\(v_k\\)";
  const table = '<table><thead><tr><th>项目</th>\t<th>甲</th>\t<th>乙</th></tr></thead>\n' +
    '<tbody><tr><td><b>值</b></td>\t<td><span data-math-source="v">\\(v\\)</span></td>' +
    '\t<td><span data-math-source="v_k" data-math-display="false">\\(v_k\\)</span></td></tr></tbody></table>';
  const page = "<html><body>外 $u$" + table + "尾 $w$</body></html>";
  const direct = selected(tsv,page,table);
  const r = selected(md,page,table);
  assert.deepEqual(calls.source,["parse"]);
  assert.equal(r.route,1);
  assert.equal(r.inlineCount,2);
  assert.equal(r.literal,0);
  assert.equal(r.html,direct.html);
  assert.match(r.html,/<td><strong>值<\/strong><\/td><td><math .*<\/math><\/td><td><math .*<msub>/);
  assert.doesNotMatch(r.html,/外|尾/);
  const second = "列名 | **符号**\n---|---\na\\|b | $z$\n空 | |";
  const other = "<table><tr><th>列名</th><th><b>符号</b></th></tr>" +
    "<tr><td>a|b</td><td>$z$</td></tr><tr><td>空</td><td></td></tr></table>";
  const mixed = selected("# 🧲 $u$\n\n"+md+"\n\n"+second+"\n\n尾 $w$",
    "<h1>🧲 $u$</h1>"+table+other+"<p>尾 $w$</p>");
  assert.equal(mixed.inlineCount,5);
  assert.equal(mixed.html.match(/<table>/g).length,2);
  assert.match(mixed.html,/<td>a\|b<\/td><td><math .*<td>空<\/td><td><\/td>/);
  assert.equal(convert(md,{html:table,begin:0,end:table.length,maxFormulas:1}).code,"LimitExceeded");
});

test("T245. Markdown retries reject shifted or ambiguous cells even with identical flattened text", () => {
  const md = "| A | B |\n|---|---|\n| 甲 | \\(x\\) |\n| 乙 | \\(x\\) |";
  const header = "<tr><th>A</th><th>B</th></tr>";
  const row = "<tr><td>甲</td><td>\\(x\\)</td></tr>";
  const table = "<table>"+header+row+row.replace("甲","乙")+"</table>";
  assert.equal(selected(md,table).inlineCount,2);
  for (const bad of [
    table.replace("甲</td><td>","甲"),
    table.replace("甲</td><td>\\(x\\)","甲\\(x\\)</td><td>"),
    table.replace("甲</td><td>","</td><td>甲"),
    table.replace("</tr><tr><td>乙","<td>乙"),
    table.replace("</table>","<tr><td></td><td></td></tr></table>"),
    table.replace("A</th><th>B","AB</th><th>"),
    table.replace("<td>甲","<td rowspan='2'>甲"),
    table.replace("<th>A","<th colspan='2'>A"),
    table.replace("乙","丙"), table.replace("\\(x\\)","\\(y\\)"),
    "<p>AB甲\\(x\\)乙\\(x\\)</p>",
  ]) assert.equal(selected(md,bad).code,"SourceMismatch");
  assert.equal(selected(md,table,table.slice(7)).html,undefined);
  assert.equal(selected(md,table,table.slice(0,-8)).html,undefined);
  assert.equal(selected(md.replace("甲 | \\(x\\)","甲 | $P(A|B)$"),table).code,"AmbiguousTable");
  assert.equal(selected(md.replace("甲 | \\(x\\)","甲 | \\(x\\) | extra"),table).code,"AmbiguousTable");
  assert.equal(selected(md.replace("甲 | \\(x\\)","甲"),table.replace("\\(x\\)","")).html,undefined);
  assert.equal(selected(md.replace("\\(x\\)","`\\(x\\)`"),table).html,undefined);
  // An HTML code span and Markdown character references both spell a literal $x$.
  const literals = "| A | B |\n|---|---|\n| $x$ | &#36;x&#36; |";
  const swapped = "<table>"+header+"<tr><td><code>$x$</code></td><td>$x$</td></tr></table>";
  assert.equal(selected(literals,swapped).code,"SourceMismatch");
  const sameCell = "| A | B |\n|---|---|\n| $x$ &#36;x&#36; | |";
  const moved = "<table>"+header+"<tr><td><code>$x$</code> $x$</td><td></td></tr></table>";
  assert.equal(selected(sameCell,moved).code,"SourceMismatch");
  assert.equal(selected(sameCell,moved.replace("<code>$x$</code> $x$","$x$ <code>$x$</code>")).inlineCount,1);
});

test("T246. Celsius and Chinese punctuation survive as text with all other strict checks intact", () => {
  const plain = "\\(0℃\\) 与 \\(100℃\\)，\\(A、B、C\\)";
  const html = success(plain,3,0);
  assert.match(html,/<mn>0<\/mn><mtext>℃<\/mtext>/);
  assert.match(html,/<mn>100<\/mn><mtext>℃<\/mtext>/);
  assert.equal(html.match(/<mtext>、<\/mtext>/g).length,2);
  assert.equal(html,success(plain.replaceAll("、","\\text{、}"),3,0));
  assert.match(success("$1℃，2℃。$",1,0),/<mtext>℃，<\/mtext><mn>2<\/mn><mtext>℃。<\/mtext>/);
  assert.match(success("\\[-3.5\\,℃\\quad T=10\\text{℃}\\]",0,1),/<mn>3\.5<\/mn>.*℃.*℃/);
  for (const mark of "、，。；：！？") {
    const expr = "x_甲"+mark+"y";
    const rich = selected("$"+expr+"$","<span data-math-source='"+expr+"'>$"+expr+"$</span>");
    assert.equal(rich.html,success("$x_甲\\text{"+mark+"}y$",1,0));
    assert.ok(rich.html.includes("<mtext>"+mark+"</mtext>"));
  }
  for (const expr of ["甲、乙","x^甲、y","25℉","A＋B","x（y）","A“B”","1℃☃","A、B%+x","1℃+\\unknown"])
    failure("$"+expr+"$","ParseFailed");
  failure("$y$ $A、B\\htmlClass{bad}{x}$","ForbiddenCommand");
  const partial = convert("$1℃$ $☃$ $A、B$ $1℃$");
  assert.deepEqual([partial.inlineCount,partial.literal,partial.firstIssue.formulaNumber],[3,1,2]);
  assert.equal(selected("$1℃$","<span data-math-source='2℃'>$1℃$</span>").code,"SourceMismatch");
  // Alter the node type of ℃ and change one punctuation mark.
  for (const fault of [15,16])
    failure("$1℃+A、B、C$","InvalidStructure",{},fault);
});

test("T45–T48. Only the selected UTF-16 range is used, with its ancestor style", () => {
  const r=selected(read("tests/fixtures/lecture.txt"),read("tests/fixtures/lecture.html"));
  assert.equal(r.total,3);
  assert.match(r.html,/<\/ul><p>因此，<strong>只有与边界 <math /);
  assert.match(r.html,/<\/math> 存在净连环.*<\/strong><\/p><h3>2\./);
  const h="<html><body>外🧲<strong>未选&amp;选中 $x$ &amp;lt; 结尾</strong>外</body></html>";
  const clip=selected("选中 $x$ &lt;", h,"选中 $x$ &amp;lt;");
  assert.match(clip.html,/^<p><strong>选中 .*&amp;lt;<\/strong><\/p>$/);
  assert.doesNotMatch(clip.html,/未选|结尾|🧲/);
  assert.equal(selected("$a$ $b$", "<p>$b$ $a$</p>").code,"SourceMismatch");
  assert.equal(selected("$a$", "<code>ABC $a$ DEF</code>", "$a$").code,"NoMath");
  assert.equal(selected("abc", "<script>abc</script>").code,"SourceMismatch");
});

test("T109. Office paragraph markers and HTML line wrapping retain the Unicode TeX", () => {
  const text = String.raw`示例 \[ \int_0^1 x\,\mathrm d x=1/2 \]`;
  const page = gap => '<p class=MsoNormal>示例 <span lang=EN-US>\\[ \\int_0^1 x\\,\\mathrm' +
    gap + 'd x=1/2 \\]</span><o:p>&nbsp;</o:p></p>';
  const expected=selected(text,page(" "));
  assert.equal(expected.displayCount,1);
  for (const gap of ["\r\n","&nbsp;","<span style='mso-spacerun:yes'>&nbsp;</span>"]) {
    const result=selected(text,page(gap));
    assert.equal(result.html,expected.html);
    assert.equal(result.hasObjects,0);
  }
  assert.equal(selected(text,page("")).code,"SourceMismatch");
  assert.equal(selected(text,page(" ").replace("1/2","1/3")).code,"SourceMismatch");
  for (const extra of ["<o:p>omitted</o:p>","<m:oMath>x</m:oMath>","<v:shape></v:shape>",
                       "<span hidden><m:oMath>x</m:oMath></span>"])
    assert.equal(selected(text,page(" ")+extra).html,undefined);
});

// OneNote separates the hard lines into paragraphs and wraps long HTML
// text nodes independently. The two folds below replace spaces, not TeX \\.
const derivation = ["\\[", "\\begin{aligned}", "v_{入口}", "&=\\alpha x+1\\\\",
                    "&=\\beta y+2\\\\", "&=\\boxed{z}", "\\end{aligned}", "\\]"];
function paragraphs(rows) {
  return rows.map(row => "<p style='margin:0in'>" + row.replaceAll("&","&amp;") + "</p>").join("\r\n\r\n");
}
const wrapped = paragraphs(derivation).replace("alpha x","alpha\r\nx").replace("beta y","beta\ny");

test("T241. Reconstruct only the selected aligned display, retaining source, position and formatting", () => {
  const body = wrapped.replace("v_{入口}",'<span lang="zh">v_{入</span>口}');
  const page = "<html><body><p>外 $w$</p><div>" + body + "</div><p>尾</p></body></html>";
  for (const eol of ["\r\n","\n","\r"]) {
    const src = derivation.join(eol);
    const plain = convert(src, {wps:true});
    const begin = page.indexOf(body);
    const r = convert(src, {html:page,begin,end:begin+body.length,wps:true});
    assert.equal(r.html,plain.html);
    assert.equal(r.wpsHtml,plain.wpsHtml);
    assert.equal(r.sources[0].source,src);
    assert.deepEqual([r.route,r.displayCount,r.literal,r.hasObjects],[1,1,0,0]);
    assert.equal(r.html.match(/<maligngroup \/>/g).length,3);
    assert.match(r.html, /<menclose notation="box">/);
  }
  const tex = derivation.join("\n");
  const gap = tex.replace("1\\\\","1\\\\[6pt]");
  const split = body.replace("1\\\\","1\\\\[6pt]").replace("\\[","<span>\\</span>[");
  assert.equal(selected(gap,split).html,success(gap,0,1));
  const withBreak = body.replace("</p>\r\n\r\n<p style='margin:0in'>&amp;=\\beta","<br>&amp;=\\beta");
  assert.notEqual(withBreak,body);
  assert.equal(selected(tex,withBreak).html,success(tex,0,1));
  const text = "开头 $q$\n"+tex+"\n"+tex+"\n结束";
  const html = "<p><b>开头</b> $q$</p>"+body+body+"<p>结束</p>";
  const r = selected(text,html);
  assert.deepEqual([r.inlineCount,r.displayCount,r.route],[1,2,1]);
  assert.match(r.html,/^<p><strong>开头<\/strong> .*<\/math><p>结束<\/p>$/);
  const different = html.replace(body+body,body+body.replace("+2","-2"));
  assert.equal(selected(text,different).code,"SourceMismatch");
  const opts = {html,begin:0,end:html.length};
  assert.equal(convert(text,{...opts,maxFormulas:2}).code,"LimitExceeded");
  assert.equal(convert(text,{...opts,maxFormulaBytes:32}).code,"LimitExceeded");
  assert.equal(convert(text,{...opts,maxOutputBytes:50}).code,"LimitExceeded");
});

test("T242. Check each literal wrap independently without removing a mandatory break", () => {
  const src = "\\[\r\n\\alpha x\r\n+ \\beta y\r\n\\]";
  const mixed = "<p>\\[<br>\\alpha\r\nx<br>+ \\beta&nbsp;y<br>\\]</p>";
  assert.equal(selected(src,mixed).html,success(src,0,1));
  assert.equal(selected(src,mixed.replace("x<br>","x\n")).html,success(src,0,1));
  assert.equal(selected(src,mixed.replace("alpha\r\n","alpha<br>")).code,"SourceMismatch");
  assert.equal(selected(src,mixed.replace("alpha\r\n","alpha")).code,"SourceMismatch");
  assert.equal(selected(src.replace("alpha x","alphax"),mixed).code,"SourceMismatch");
  assert.equal(selected(src.replace("x\r\n+","x +"),mixed).code,"SourceMismatch");
  assert.equal(selected(src,mixed.replace("+","-")).code,"SourceMismatch");
  const after = "<p>🧲 $q$<br>\\[x\n+ y<br>+ z\\]</p>";
  assert.equal(selected("🧲 $q$\n\\[x + y\n+ z\\]",after).displayCount,1);
  assert.equal(selected("🧲 $q$\n\\[x + y + z\\]",after).code,"SourceMismatch");
  assert.equal(selected("\\[a % b\n+c\\]","<p>\\[a %\nb<br>+c\\]</p>").code,"SourceMismatch");
  assert.equal(selected("\\[\\text{a b}\\]","<p>\\[\\text{ab}\\]</p>").code,"SourceMismatch");
  const attr = '<span data-math-source="x\n+ y" data-math-display="true">\\[x + y\\]</span>';
  assert.equal(selected("\\[x + y\\]",attr).code,"SourceMismatch");
});

test("T243. Truncation, non-text content and ambiguous paragraphs cannot join a display", () => {
  const src = derivation.join("\n");
  for (const node of ['<a href="https://example.invalid">x</a>',"<code>x</code>","<sup>x</sup>",
    "<span style='vertical-align:sub'>x</span>","<span hidden></span>x","<img>x","<object></object>x",
    "<span style='display:none'></span>x","<span data-math-source='x'>x</span>",
    "<math><mi>x</mi></math>","<span style='background:url(x)'>x</span>"]) {
    assert.equal(selected(src,wrapped.replace("x+1",node+"+1")).html,undefined,node);
  }
  for (const page of [
    "<ol><li>"+wrapped+"</li></ol>", "<table><tr><td>"+wrapped+"</td></tr></table>",
    wrapped.replace("</p>","</p><p></p>"), wrapped.replace("</p>","</p><hr>"),
    "<div>"+wrapped.replace("</p>","</p></div><div>")+"</div>",
    wrapped.replace("\\end{aligned}","\\end{cases}"), wrapped.replace("\\]",""),
    wrapped.replace("x+1","x+3"), wrapped.replace("\\[","前\\[")
  ]) assert.equal(selected(src,page).html,undefined);
  assert.equal(selected(src,wrapped,wrapped.slice(wrapped.indexOf("\\["))).html,undefined);
  assert.equal(selected(src,wrapped,wrapped.slice(0,-4)).html,undefined);
  for (const rows of [
    ["\\[","see note","\\]"], ["\\[","v_甲","\\]"], ["\\(","x","\\)"],
    ["\\[","\\begin{aligned}","x","\\end{cases}","\\]"],
    ["\\[","\\begin{aligned}","a","\\end{aligned}","note","\\begin{aligned}","b","\\end{aligned}","\\]"]
  ]) assert.equal(selected(rows.join("\n"),paragraphs(rows)).html,undefined);
  assert.equal(selected(src.replace("\n"," "),wrapped).html,undefined);
  assert.equal(selected(src.replace("1\\\\\n","1\\\\ "),wrapped).html,undefined);
  assert.equal(selected("前文"+src,"<p>前文</p>"+wrapped).code,"SourceMismatch");
  assert.equal(selected(src+"结论",wrapped+"<p>结论</p>").code,"SourceMismatch");
  assert.equal(selected(src.replace("x+1","x%+1"),wrapped.replace("x+1","x%+1")).html,undefined);
  const unsafe = src.replace("v_{入口}","\\htmlClass{x}{a}");
  assert.equal(selected(unsafe,wrapped.replace("v_{入口}","\\htmlClass{x}{a}")).code,"ForbiddenCommand");
});

test("T109. Image evidence is scoped to the selection and never copied into its output", () => {
  const line="<p>$x$</p>";
  const image='<img src="https://example.invalid/hidden" hidden>';
  assert.equal(selected("$x$",image+line,line).hasObjects,0);
  for (const extra of [image,'<img>','<span style="background:url(hidden)"> </span>']) {
    const r=selected("$x$",line+extra);
    assert.equal(r.hasObjects,1);
    assert.doesNotMatch(r.html,/img|hidden|url\(/);
  }
  assert.equal(selected("$x$\ufffc",line+"<img alt='picture'>").hasObjects,1);
  assert.equal(selected("$x$one",line+"<img alt='two'>").code,"SourceMismatch");
});

test("T49–T51. Weight reset, local color, HTML links, code, table and ordered heading", () => {
  const p=selected("前中后 $x$",
    '<b style="font-weight:normal"><strong>前<span style="font-weight:400">中</span>后</strong> $x$</b>');
  assert.match(p.html,/<strong>前<\/strong>中<strong>后<\/strong>/);
  const s=selected("正文 重点 结束 $x$",
    '<p style="background:#000;color:white">正文 <span style="color:red;background-color:#FF0" onclick="f()">重点</span> 结束 $x$</p>');
  assert.match(s.html,/style="color:#ff0000;background-color:#ffff00"/);
  assert.doesNotMatch(s.html,/onclick|white|000000/);
  const t=selected("链接 文本 $x$",
    '<a href="https://example.org/path?a=1&amp;b=2" target="_blank">链接</a> <a href="javascript:alert(1)">文本</a> $x$');
  assert.match(t.html,/<a href="https:\/\/example.org\/path\?a=1&amp;b=2">链接<\/a>/);
  assert.doesNotMatch(t.html,/target=|javascript/);
  const mixed=selected("**标题** \\(x\\)","<p><b>标题</b> \\(x\\)</p>");
  assert.match(mixed.html,/<strong>标题<\/strong>/);
  const split=selected("a \\(x+1\\) b","<p>a \\(<b>x</b>+1\\) <i>b</i></p>");
  assert.match(split.html,/<math .*<\/math> <em>b<\/em>/);
  const block=selected("A $x$ $y$","<table><tr><td>A</td><td>$x$</td></tr></table><pre>$y$</pre>");
  assert.equal(block.total,1);
  assert.match(block.html,/<\/table><pre><code>\$y\$<\/code><\/pre>/);
});

test("T52–T56. Exact HTML-only source, duplicate visuals and isolated native math", () => {
  const input = '<span data-math-source="E=mc^2">E=mc²</span>';
  assert.equal(selected("E=mc²",input).inlineCount,1);
  assert.equal(selected("E=mc²",input,"E=mc²").code,"UnsupportedRich");
  assert.equal(selected("\\[x\\]",'<span data-math-source="x"></span>').displayCount,1);
  assert.equal(selected("x",'<span data-math-source="y">x</span>').code,"SourceMismatch");
  const two=ctx.katex.renderToString("x");
  const single=selected("x",two);
  assert.equal(single.preserved,1);
  assert.doesNotMatch(single.html,/katex|annotation|semantics/);
  const mixed=selected("xx E=mc²",two+two+" "+input);
  assert.equal(mixed.preserved,2);
  assert.equal(mixed.total,3);
  assert.equal(mixed.html.match(/<math /g).length,3);
  const foreign=selected("x $y$",'<math xmlns="urn:bad"><mi>x</mi></math> $y$');
  assert.equal(foreign.code,"UnsupportedRich");
  assert.equal(selected("x $y$","<math><merror>x</merror></math> $y$").code,"UnsupportedRich");
  assert.equal(selected("x $y$","<math><mi>x</mi></math> $y$").preserved,1);
  assert.equal(selected("x",'<math><mi>x</mi></math>').code,"AlreadyStructured");
});

test("T57–T60. Exact literals and counts, no fallback through a security check", () => {
  const bad="\\(\\nonsense & <hi>\\)";
  const partial=convert("$a$ "+bad+" $b$");
  assert.equal(partial.literal,1);
  assert.equal(partial.total,3);
  assert.match(partial.html,/\\\(\\nonsense &amp; &lt;hi&gt;\\\)/);
  assert.equal(convert("$x$ \\[\\bad\\] $y$").literal,1);
  assert.equal(convert("$x$ \\[\\bad\\] $y$").displayCount,0);
  assert.equal(convert("$x$ \\(\\bad\\) \\(\\href{a}{b}\\)").code,"ForbiddenCommand");
  assert.equal(convert("$x$ ".repeat(500)+"\\(\\bad\\)").code,"LimitExceeded");
  const input="<unsupported>段 $a$</unsupported>";
  assert.equal(selected("段 $a$",input).route,2);
  assert.equal(selected("段 $b$",input).code,"SourceMismatch");
  assert.equal(selected("$x$ $a$","<unsupported><code>$x$</code> $a$</unsupported>").code,"UnsupportedRich");
  assert.equal(selected("x $a$","<unsupported><math><mi>x</mi></math> $a$</unsupported>").code,"UnsupportedRich");
});

test("T61–T65. Preserve alignment point, matrix holes and cases semantics", () => {
  const r=convert(read("tests/fixtures/complex.md"));
  assert.equal(r.displayCount,6);
  const parts=r.html.split('<math xmlns=').slice(1);
  assert.equal(parts[0].match(/<maligngroup \/>/g).length,3);
  assert.equal(parts[1].match(/<mtd>/g).length,9);
  assert.equal(parts[1].match(/<mrow><\/mrow>/g).length,3);
  assert.match(parts[2],/stretchy="true">{<\/mo>.*<maligngroup \/>.*否则/);
  assert.match(parts[3],/msubsup.*mover/);
  assert.equal(parts[4].match(/<mtr>/g).length,2);
  assert.equal(parts[5].match(/<mtable /g).length,2);
});

test("OneNote needs a space before the slash on every alignment marker", () => {
  const source = "\\[\\begin{aligned}I&=\\int_0^1 x\\,dx\\\\&=\\frac{1}{2}\\\\&=\\boxed{0.5}\\end{aligned}\\]";
  const rows = success(source, 0, 1).match(/<mtr>.*?<\/mtr>/g);
  assert.equal(rows.length, 3);
  for (const row of rows) {
    assert.match(row, /<maligngroup \/>.*<mo>=<\/mo>/);
  }
  const native = "<math><mtable><mtr><mtd><mrow><mi>x</mi><maligngroup/><mo>=</mo><mn>1</mn>" +
                 "</mrow></mtd></mtr></mtable></math> $y$";
  assert.match(selected("x=1 $y$", native).html, /<mi>x<\/mi><maligngroup \/><mo>=<\/mo>/);
});

test("T69. Visible symbols, script positions and occurrence-specific conflicts", () => {
  const atom=(v,t)=>'<span data-math-source="'+t+'">'+v+'</span>';
  for(const [v,t] of [["E=mc²","E=mc^2"],["E=mc²","E=mc^{2}"],["−x","-x"],
                      ["πr²","\\pi r^2"],["x₁","x_1"],["a⁻¹","a^{-1}"]]) {
    assert.equal(selected(v,atom(v,t)).inlineCount,1,v);
  }
  for(const [v,t,kind] of [["E=mc²","E=mc^3","Exponent"],["x₁","x_2","Subscript"],
      ["−x","x","Sign"],["πr²","\\pi r^3","Exponent"],["x2","x^2","Exponent"],
      ["a+b","a-b","Sign"],["x²","x_2","Subscript"]]) {
    const r=selected("$a$ "+v,"<p>$a$ "+atom(v,t)+"</p>");
    assert.equal(r.code,"SourceMismatch",v);
    assert.equal(r.formulaNumber,2);
    assert.equal(r.conflict,kind);
  }
  const cached=selected("x² x³",atom("x²","x^2")+atom("x³","x^2"));
  assert.equal(cached.formulaNumber,2);
  const bad=selected("x2 $y$",'<math><semantics><msup><mi>x</mi><mn>2</mn></msup><annotation encoding="application/x-tex">x^3</annotation></semantics></math> $y$');
  assert.equal(bad.code,"SourceMismatch");
  assert.equal(selected("示意",atom("示意","\\frac{a}{b}")).code,"UnsupportedRich");
});
test("T70. Diagnostics count preserved and failed expressions",()=>{
  const r=selected("x $y$ $\\bad$ $\\oops$","<math><mi>x</mi></math> $y$ $\\bad$ $\\oops$");
  assert.equal(r.firstIssue.code,"ParseFailed");
  assert.equal(r.firstIssue.formulaNumber,3);
  assert.equal(r.literal,2);
});

test("T72. KaTeX selection with Unicode script and independently converted text",()=>{
  for (const [tex,plain] of [["x^2","x²"],["x_1","x₁"],["\\pi r^2","πr²"],["E=mc^2","E=mc²"]]) {
    const h=ctx.katex.renderToString(tex);
    for (const text of [plain,"\\("+tex+"\\)"]) {
      const result=selected(text+" $z$",h+" $z$");
      assert.equal(result.total,2,tex);
      assert.equal(result.preserved,1);
    }
    assert.equal(selected(plain+"3 $z$",h+" $z$").code,"SourceMismatch");
  }
  const m="<math><msup><mi>x</mi><mn>2</mn></msup></math> $y$";
  assert.equal(selected("x² $y$",m).total,2);
  assert.equal(selected("x³ $y$",m).code,"SourceMismatch");
});

test("T79. Partial lists retain their actual start and nested counters",()=>{
  const clip="<li>乙 $b$</li><li>丙 $c$</li>";
  const list="<ol><li>甲 $a$</li>"+clip+"</ol>";
  assert.match(selected("2. 乙 $b$ 3. 丙 $c$",list,clip).html,/^<ol start="2">/);
  assert.match(selected("乙 $b$ 丙 $c$",list,"乙 $b$</li><li>丙 $c$").html,/^<ol start="2">/);
  const sub="<li>乙 $b$<ol start='8'><li>小项 $z$</li></ol></li><li>丙</li>";
  const html="<ol start='4'><li>甲</li>"+sub+"</ol>";
  const out=selected("5.乙 $b$ 8.小项 $z$ 6.丙",html,sub);
  assert.match(out.html,/^<ol start="5">.*<ol start="8">/);
  assert.equal(out.total,2);
});
test("T248. A list marker accounts for exactly one indent on every display continuation", () => {
  const tex = "x=\\alpha y\n  +\\text{a b}";
  const block = "\\[\n"+tex+"\n\\]";
  const atom = '<span data-math-source="'+tex+'" data-math-display="true">'+block+'</span>';
  for (const [tag,marker] of [["ol","5. "],["ol","12) "],["ul","- "]]) {
    const prefix = marker === "12) " ? "  " : "";
    const pad = " ".repeat(prefix.length + marker.length);
    const display = block.replaceAll("\n","\n"+pad);
    const item = "<li><b>求</b>"+atom+"<span>结果</span></li>";
    const start = tag==="ol" ? ' start="'+parseInt(marker,10)+'"' : "";
    const body = "<p>先 $u$</p><"+tag+start+">"+item+"</"+tag+"><p>尾 $v$</p>";
    const html = "<div>外 $w$"+body+"外 $w$</div>";
    const source = "先 $u$\n"+prefix+marker+"求"+display+"\n"+pad+"结果\n尾 $v$";
    const exact = selected(source.replace(display,block),html,body);
    assert.equal(exact.total,3);
    for (const eol of ["\n","\r\n","\r"]) {
      const text = source.replaceAll("\n",eol);
      const result = convert(text,{html,begin:html.indexOf(body),end:html.indexOf(body)+body.length,wps:true});
      assert.equal(result.html,exact.html);
      assert.equal(result.route,1);
      assert.equal(result.literal,0);
      assert.equal(result.sources[1].source,display.replaceAll("\n",eol));
      assert.match(result.html,/<li><p><strong>求<\/strong><\/p><math [^>]*display="block"/);
    }
    assert.equal(selected(source,body.replace(atom,block)).html,exact.html);
  }
});

test("T250. An invalid attribute never supplies a literal or overrides the visible formula",()=>{
  const node = '<span data-math-source="x+1\\oops">x-1</span>';
  for (const original of ["x-1","$x+1\\oops$"]) {
    const r=selected(original+" $y$",node+" $y$");
    assert.equal(r.code,"SourceMismatch");
    assert.equal(r.formulaNumber,1);
  }
  assert.equal(selected("**题** $x$ &#36;x&#36;","<b>题</b> <code>$x$</code> $x$").code,"SourceMismatch");
  const safe=selected("**题** $x$ &#36;x&#36;","<b>题</b> $x$ <code>$x$</code>");
  assert.equal(safe.inlineCount,1);
  const exact=selected("$\\bad$ $x$",'<span data-math-source="\\bad">$\\bad$</span> $x$');
  assert.equal(exact.literal,1);
  assert.match(exact.html,/\$\\bad\$/);
});
test("T251. Tabs prove cell and row edges before and after projecting emphasis",()=>{
  const tabular="<table><tr><td>A</td><td>B</td></tr><tr><td>$x$</td><td></td></tr></table>";
  for(const header of ["A\tB","A\t**B**"]) {
    assert.equal(selected(header+"\r\n$x$\t\r\n",tabular).inlineCount,1);
    for (const row of ["\t$x$","\t\n$x$\t","$x$","\t$x$\t"])
      assert.equal(selected(header+"\n"+row,tabular).code,"SourceMismatch");
  }
  assert.equal(selected("12\t3\t$x$","<table><tr><td>1</td><td>23</td><td>$x$</td></tr></table>").code,
               "SourceMismatch");
  assert.equal(selected("序\t$x$\nA B\nC D","<p>序 $x$</p><table><tr><td>A</td><td>B</td></tr>"+
    "<tr><td>C</td><td>D</td></tr></table>").inlineCount,1);
});
test("T252. List markers preserve signs, decimal points, kind and the actual ordinal",()=>{
  for(const [raw,tag,body] of [["-5","ul","5"],["1.25","ol","25"],["1 . 25","ol","25"],
    ["- **甲**","ol","甲"],["2. **甲**","ol","甲"],["1. **甲**","ul","甲"]])
    assert.equal(selected(raw+" $x$","<"+tag+"><li>"+body+" $x$</li></"+tag+">").code,"SourceMismatch");
  for(const [raw,tag,body] of [["- -5","ul","-5"],["1. 1.25","ol","1.25"],["•甲","ul","甲"]])
    assert.equal(selected(raw+" $x$","<"+tag+"><li>"+body+" $x$</li></"+tag+">").inlineCount,1);
  const list="<ol start='4'><li>甲 $x$</li><li value='7'>乙</li><li>丙</li></ol>";
  assert.equal(selected("4. 甲 $x$ 7. 乙 8. 丙",list).inlineCount,1);
  assert.equal(selected("4. 甲 $x$ 7. 乙 6. 丙",list).code,"SourceMismatch");
});

test("T249. List indentation never masks a source conflict or spills into other formulas", () => {
  const tex = "x=\\alpha y\n+\\text{a b}";
  const display = "\\[\n"+tex+"\n\\]";
  const indented = display.replaceAll("\n","\n   ");
  const item = '<li>求<span data-math-source="'+tex+'" data-math-display="true">'+display+"</span></li>";
  const html = "<ol>"+item+"</ol>";
  const source = "1. 求"+indented;
  assert.equal(selected(source,html).displayCount,1);
  for (const bad of [
    source.replace("   +","  +"), source.replace("   +","    +"), source.replace("   \\]","\\]"),
    source.replace("   +","\t+"), source.replace("alpha y","alphay"), source.replace("a b","ab"),
    source.replace("\n   +"," +"), source.replace("+","-"),source.replace("1. ","")
  ]) assert.equal(selected(bad,html).code,"SourceMismatch");
  assert.equal(selected("求"+indented,"<p>"+item.slice(4,-5)+"</p>").code,"SourceMismatch");
  assert.equal(selected("1. 求\\(x\n   +2\\)","<ol><li>求\\(x\n+2\\)</li></ol>").code,"SourceMismatch");
  assert.equal(selected("1. 求\n2. "+indented,"<ol><li>求</li><li>2. "+display+"</li></ol>").code,
               "SourceMismatch");
  assert.equal(selected(source,html.replace("a b","ab")).code,"SourceMismatch");
  const repeat = selected(source+"\n2. 求"+indented.replace("+","-"),"<ol>"+item+item+"</ol>");
  assert.equal(repeat.formulaNumber,2);
  assert.equal(repeat.conflict,"Value");
  assert.equal(selected(source.replace("x=","x%="),html.replaceAll("x=","x%=")).code,"SourceMismatch");
  assert.equal(selected(source.replace("x=","\\htmlClass{a}{x}="),
    html.replaceAll("x=","\\htmlClass{a}{x}=")).code,"ForbiddenCommand");
  assert.equal(convert(source,{html,begin:0,end:html.length,maxFormulaBytes:tex.length}).code,"LimitExceeded");
});

test("T80. Paragraph boundaries, safe spacing and merged cells",()=>{
  const s=selected("标题 前 $a$，后。 引用 $b$ C D",'<h2 style="margin-top:14px">标题</h2><p style="margin-bottom:6pt; background:url(x)">前 $a$，后。</p><blockquote>引用 $b$</blockquote><hr><table><colgroup><col></colgroup><tr><td colspan="2"><p>C</p><p>D</p></td></tr></table>');
  assert.match(s.html,/<h2 style="margin-top:8pt">标题/);
  assert.match(s.html,/<p style="margin-bottom:4pt">前 <math .*<\/math>，后。/);
  assert.match(s.html,/<\/blockquote><hr \/><table>.*<td colspan="2">C<br \/>D<\/td>/);
  assert.doesNotMatch(s.html,/url/);
});

test("T84. Structured scripts survive flat text, including cached and CSS sources", () => {
  for (const [kind, tag, css, op, digit] of [
    ["Exponent","sup","super","^","²"], ["Subscript","sub","sub","_","₂"]]) {
    for (const styled of ["<"+tag+">2</"+tag+">",
                          '<span style="vertical-align:'+css+'"><i>2</i></span>']) {
      const atom = t => '<span data-math-source="'+t+'">x'+styled+'</span>';
      const bad=selected("$x2$ x2","$x2$ "+atom("x2"));
      assert.equal(bad.code,"SourceMismatch");
      assert.equal(bad.conflict,kind);
      assert.equal(bad.formulaNumber,2);
      for (const label of ["x2","x"+digit]) {
        assert.ok(selected(label,atom("x"+op+"2")).html.includes("<m"+tag+">"));
      }
      assert.equal(selected("x2",atom("x"+op+"3")).conflict,kind);
      assert.equal(selected("$x2$","$x"+styled+"$").conflict,kind);
    }
  }
  assert.match(selected("$x2$", "<b>$x</b>2$").html, /<mi>x<\/mi><mn>2/);
  assert.match(selected("$x^2$", "$<i>x</i>^2$").html, /<msup>/);
  assert.equal(selected("x2", '<span data-math-source="x2">x2</span>').total,1);
  assert.equal(selected("x2 $a$", '<unknown><span data-math-source="x2">x<sup>2</sup></span> $a$</unknown>').html,undefined);
});

test("T86. Check source trees before aligning arrays, authenticate each drawing", () => {
  const src=read("tests/fixtures/complex.md");
  const page=src.trimEnd().split(/\r?\n/).map(line=>line.startsWith("\\[") ?
    ctx.katex.renderToString(line.slice(2,-2),{displayMode:true}) :
    "<p>"+line.replace(/\*\*(.*)\*\*/g,"<strong>$1</strong>")+"</p>").join("\n")+"\n";
  assert.equal(page,read("tests/fixtures/complex-katex.html"));
  const out=selected(src,page);
  assert.equal(out.preserved,6);
  assert.equal(out.html.match(/<maligngroup \/>/g).length,6);
  assert.doesNotMatch(out.html,/svg|katex|annotation/);
  for (const [,tex] of src.matchAll(/\\\[(.+?)\\\]/g)) {
    const input="\\["+tex+"\\]";
    const el=ctx.katex.renderToString(tex,{displayMode:true});
    const r=selected(input,el);
    assert.equal(r.preserved,1);
    assert.equal(r.html,convert(input).html);
  }
  for (const tex of ["\\sqrt{x}","\\vec{F}"]) {
    const el=ctx.katex.renderToString(tex), input="\\("+tex+"\\)";
    assert.equal(selected("1. "+input,"<ol><li>"+el+"</li></ol>").preserved,1);
    const stripped=el.replace(/<svg.*?<\/svg>/gs,"");
    assert.equal(selected(input,stripped).preserved,1);
    assert.equal(selected(input,stripped.replace('class="katex-base"','class="other"')).html,undefined);
    assert.equal(selected(tex==="\\vec{F}"?"F":"x",stripped).html,undefined);
    for(const bad of [el.replace("<svg ","<svg onload='bad' "),
        el.replace("<path ","<path href='https://example.invalid/' "),
        el.replace("<path ","<script>bad</script><path "),
        el.replace('d="M','d="M99 '),el.replace(/<annotation.*?<\/annotation>/,""),
        el.replace(/<svg.*?<\/svg>/s,"<svg><path d='M1 2'/></svg>")]) {
      assert.notEqual(bad,el);
      assert.equal(selected(input,bad).html,undefined);
    }
  }
});

test("T93. Compare all six Office structures across four representations",()=>{
  const escape = s => s.replaceAll("&","&amp;").replaceAll("<","&lt;").replaceAll(">","&gt;");
  let checked=0;
  for (const [formula,tex] of read("tests/fixtures/complex.md").matchAll(/\\\[(.+?)\\\]/g)) {
    const katex=ctx.katex.renderToString(tex,{displayMode:true});
    const native=katex.match(/<math .*?<\/math>/s)[0];
    const attr='<div data-math-source="'+escape(formula)+'">'+escape(formula)+'</div>';
    // A single native tree requires no write. Add one new expression to
    // exercise the preserved tree in the actual output validator.
    assert.equal(selected(formula,native).code,"AlreadyStructured");
    const expected=convert(formula).html;
    for (const [markup,preserved] of [[katex,1],[native,1],[attr,0]]) {
      const r=selected(formula+" $z$",markup+" $z$");
      assert.equal(r.preserved,preserved,tex);
      assert.equal(r.total,2);
      assert.equal(r.html.slice(0,r.html.indexOf("</math>")+7),expected);
      assert.doesNotMatch(r.html,/<svg|<annotation|class=/);
    }
    ++checked;
  }
  assert.equal(checked,6);
});

test("T94. A partial response retains context without copying surrounding formulas",()=>{
  const item='<li>中文🧲 <b>磁场 $B$ 与 </b>'+ctx.katex.renderToString("x^2")+'</li>';
  const full='<ol><li>上文 $m$</li>'+item+'<li>下文 $n$</li></ol>';
  const middle=selected('2. 中文🧲 磁场 $B$ 与 x²',full,item);
  assert.equal(middle.total,2);
  assert.equal(middle.preserved,1);
  assert.match(middle.html,/^<ol start="2"><li><p>中文🧲 <strong>磁场 <math /);
  assert.doesNotMatch(middle.html,/上文|下文/);
  assert.equal(selected("上文 $m$ 中文🧲 磁场 $B$ 与 x² 下文 $n$",full).total,4);
  assert.equal(selected("中文🧲 磁场 $B$ 与 x²",full,item.slice(4,-25)).code,"UnsupportedRich");
  const answer=convert("2. 中文🧲 **磁场 $B$ 与** $x^2$");
  assert.equal(answer.total,2);
  assert.match(answer.html,/<msup>/);
});

test("T96. Recognize marked TeX fields and dual output inside a source wrapper",()=>{
  for (const field of ["data-latex","data-tex"]) {
    const tag='<span role="math" '+field+'="x^2">x²</span>';
    assert.match(selected("x²",tag).html,/<msup>/);
    assert.equal(selected("x²",tag.replace('role="math"','')).code,"NoMath");
    assert.equal(selected("x²",tag.replace("x^2","x^3")).conflict,"Exponent");
    assert.equal(selected("x²",tag.replace("<span",'<span data-math-source="x^3"')).code,"SourceMismatch");
    assert.equal(selected("x²",tag,"x²").code,"UnsupportedRich");
  }
  const inline=ctx.katex.renderToString("x^2");
  for (const text of ["x²","x^2","x2x^2x2"]) {
    const r=selected(text+" "+text,inline+" "+inline);
    assert.equal(r.preserved,2);
    assert.equal(r.html.match(/<msup>/g).length,2);
  }
  assert.equal(selected("x2x^3x2",inline).code,"SourceMismatch");
  assert.equal(selected("x2x^2x2",inline.replace(">2</mn>",">3</mn>")).code,"SourceMismatch");
  for(const displayMode of [false,true]) {
    const tex="\\sqrt{x}";
    const html=ctx.katex.renderToString(tex,{displayMode});
    const text=displayMode?"\\["+tex+"\\]":"\\("+tex+"\\)";
    const wrapped='<span data-math-source="'+tex+'">'+html+'</span>';
    assert.match(selected(text,wrapped).html,/<msqrt>/);
    assert.equal(selected(text,wrapped.replace("sqrt{x}","sqrt{y}")).code,"SourceMismatch");
    assert.equal(selected(text,wrapped.replace("<svg","<svg onclick='bad'")).html,undefined);
    assert.equal(selected(text,wrapped.replace('class="katex-mathml"','class="other"')).html,undefined);
    assert.equal(selected(text,wrapped.replace('><span','>extra<span')).html,undefined);
  }
});

test("T100. Fast prose retains punctuation boundaries, Unicode and exact output budget", () => {
  const plain = "中文与 123 🧲，".repeat(60);
  const source = plain + "\n\n" + plain + " **x** &amp; $y$\n\n" + plain;
  const output = success(source,1,0);
  assert.ok(output.startsWith("<p>" + plain + "</p>"));
  assert.ok(output.includes("<strong>x</strong> &amp; <math"));
  const maxOutputBytes = Buffer.byteLength(output);
  assert.equal(success(source,1,0,{maxOutputBytes}),output);
  failure(source,"LimitExceeded",{maxOutputBytes:maxOutputBytes-1});
});

test("Quick start converts plain examples but skips a formatted code selection", () => {
  for (const locale of ["", ".en"]) {
    const guide = "README" + locale + ".md";
    const example = path => read(path).match(/\x60{3}text\r?\n([\s\S]+?)\r?\n\x60{3}/)[1];
    const sample = example(guide);
    assert.equal(example("docs/user/" + guide), sample);
    const html = success(sample, 1, 1);
    assert.match(html, /<mfrac>/);
    assert.match(html, /<mn>2<\/mn><mi>π<\/mi><mi>d<\/mi>/);
    assert.equal(selected(sample, "<pre><code>" + sample + "</code></pre>", sample).code, "NoMath");
  }
});

test("WPS keeps source positions and original alignment cells without changing Word output", () => {
  const text = read("tests/fixtures/complex.md");
  const html = read("tests/fixtures/complex-katex.html");
  const options = {html,begin:0,end:html.length,maxInputBytes:1<<20};
  const word = convert(text,options);
  const both = convert(text,{...options,wps:true});
  assert.equal(both.html,word.html);
  assert.equal(word.sources,undefined);
  assert.equal(word.wpsHtml,undefined);
  assert.deepEqual(Array.from(both.sources,s=>s.number),[1,2,3,4,5,6]);
  assert.ok(both.sources.every(s=>s.source.length>0));
  assert.match(both.html,/<maligngroup \/>/);
  assert.doesNotMatch(both.wpsHtml,/<maligngroup\b|<annotation|<svg/);
  assert.match(both.wpsHtml,/<\/mtd><mtd>/);
});

test("WPS does not invent TeX from visible native text or renumber across literal failures", () => {
  const html = "<math><mi>x</mi></math> $\\bad$ $x$";
  const r = convert("x $\\bad$ $x$",{html,begin:0,end:html.length,maxInputBytes:1<<20,wps:true});
  assert.equal(r.preserved,1);
  assert.equal(r.literal,1);
  assert.deepEqual(Array.from(r.sources,s=>[s.number,s.source]),[[1,""],[3,"$x$"]]);
  assert.equal(convert("x $\\bad$ $y$",{html,begin:0,end:html.length,maxInputBytes:1<<20,wps:true}).code,
               "SourceMismatch");
});

test("T262. Prefix blank consumes no part of a delimited equation", () => {
  const result=selected("\u200b$x$","<p>$x$<img></p>");
  assert.deepEqual(result.occurrences,[{begin:1,end:4,display:0,literal:0,tex:"x"}]);
  assert.equal(selected("\\ (x\\ ) $z$","<p>\\(x\\) $z$</p>").code,"SourceMismatch");
});

test("Reject truncated test frames, invalid lengths, flags and fault numbers", () => {
  const frame = request(1,{text:"$x$"});
  const source="🧲 $x$";
  const size=Buffer.byteLength(source);
  success(source,1,0,{maxInputBytes:size});
  failure(source,"LimitExceeded",{maxInputBytes:size-1});
  failure("$x$","LimitExceeded",{maxInputBytes:2});
  for (const input of [frame.subarray(0,23),frame.subarray(0,-1),request(7,{text:"$x$"}),
                       Buffer.concat([frame,frame]),Buffer.concat([frame,request(3,{text:"$y$"})])])
    assert.equal(run(input).status,2);
  for (const [field,value] of [[0,0],[2,8],[4,501],[8,1],[9,1],[10,0xffffffff],[11,17]]) {
    const invalid = Buffer.from(frame);
    invalid.writeUInt32LE(value,4*field);
    assert.equal(run(invalid).status,2);
  }
});
