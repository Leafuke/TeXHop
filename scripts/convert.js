// A task-local adapter for markdown-it. Parse5, layout and rich comparison
// are independent of the Markdown token graph.
globalThis.markdownAdapter = (source, options) => {
  "use strict";
  const {bytes,Rejection,Document,createParser,scanText}=globalThis.texHopRules;
  const md=createParser(options.enableSingleDollar);
  return {
    parse() {
      try {
        const doc=new Document(source,options);
        return {
          tokens:md.parse(source,doc), formulas:doc.formulas,
          listStart:token => token.attrGet("start"),
          range:entry => doc.range(entry),
          offset:number => bytes(source,doc.position(doc.formulas[number-1].location))
        };
      } catch (error) {
        if (error instanceof Rejection) return error.reason;
        throw error;
      }
    },
    delimiters(run) {
      const spans=[];
      let offset=0;
      try {
        scanText(md,run,text => offset+=text.length,token => {
          const end=offset+token.literal.length;
          spans.push(offset,end,token.markup.length,token.type==="math_display");
          offset=end;
          if (spans.length>4*options.maxFormulas) throw new Rejection("LimitExceeded");
        });
        return {spans};
      } catch (error) {
        if (error instanceof Rejection) return {spans,code:error.reason.code};
        throw error;
      }
    }
  };
};
