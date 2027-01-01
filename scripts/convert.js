// Task-local access to vendor token identities and locations. C++ consumes
// the selected plan once. No HTML assembly or formula caching in this layer.
globalThis.parseDocument = (source, options) => {
  "use strict";
  const {bytes,Rejection,Document,createParser}=globalThis.texHopRules;
  try {
    const doc=new Document(source,options);
    const md=createParser(options.enableSingleDollar);
    doc.escape=md.utils.escapeHtml;
    const tokens=options.html===undefined ? md.parse(source,doc) :
      globalThis.readRich(md,doc,source,options);
    return {
      tokens, formulas:doc.formulas, route:doc.route || 0, dual:!!doc.dual,
      hasObjects:!!doc.hasObjects, unverified:!!doc.unverified,
      listStart: token => token.attrGet("start"),
      range: entry => doc.range(entry),
      offset: number => bytes(source,doc.position(doc.formulas[number-1].location)),
      verify(number,markup,expected,visual) {
        const {token,location}=doc.formulas[number-1];
        try {
          globalThis.verifyRichFormula(token,markup,location,()=>({markup:expected,visual}));
        } catch (error) {
          if (error instanceof Rejection) return error.reason;
          throw error;
        }
      }
    };
  } catch (error) {
    if (error instanceof Rejection) return error.reason;
    throw error;
  }
};
