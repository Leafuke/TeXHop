// Test-only RCDATA. Deliberately corrupt the actual vendored renderer at a
// fixed point, before any TeXHop validation. No script is supplied over stdin.
function observe(fault) {
  const render = katex.renderToString;
  const parse = globalThis.TeXHopHTML;
  const calls = {source:[], render:0, changed:0};
  const alter = [
    null,
    s => s.replace("①①","①"),
    s => s.replace("入","出"),
    s => s.replaceAll("msub","msup"),
    s => s + s,
    s => s.replace("xmlns","bad"),
    s => s.replace("<mi>x</mi>",""),
    s => s.replace("<mi>x</mi>","<merror>x</merror>"),
    s => s.replace("<mi>x</mi>","<mo><mover><mo>x</mo><mi>y</mi></mover></mo>"),
    s => s.replace("<mi>x</mi>","<mtext>\\href</mtext>"),
    s => s.replace("<mi>",'<mi onclick="bad">'),
    s => s.replace("<mi>x</mi>","<mfrac><mi>x</mi></mfrac>"),
    s => s.replace("</mrow>","</mrow><mrow><mi>x</mi></mrow>"),
    s => s.replace("</mrow>","</mrow><!--marker-->"),
    null, // 14 interrupts the renderer itself.
    s => s.replace("<mtext>℃</mtext>","<mi>℃</mi>"),
    s => s.replace("<mtext>、</mtext>","<mtext>，</mtext>")
  ];
  katex.renderToString = function(tex, opts) {
    ++calls.render;
    if (fault === 14) {
      ++calls.changed;
      throw new Error("interrupted");
    }
    const raw = render(tex,opts);
    if (!fault || (fault>=4 && fault<=13 && tex!=="x")) return raw;
    const damaged = alter[fault](raw);
    if (damaged!==raw) ++calls.changed;
    return damaged;
  };
  // Exclude secondary fragment parsing of MathML/SVG evidence.
  const track = method => (html, options) => {
    if (method==="parse" || options?.sourceCodeLocationInfo) calls.source.push(method);
    return parse[method](html,options);
  };
  if (parse) globalThis.TeXHopHTML = {...parse,parse:track("parse"),parseFragment:track("parseFragment")};
  return calls;
}
