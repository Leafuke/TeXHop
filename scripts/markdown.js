// Pinned markdown-it 15.2.1 and @mdit/plugin-tex 1.3.0. Only this file knows
// the Ruler internals and mutates vendor tokens. Input is always a call argument.
globalThis.markdownAdapter = (source,native) => {
  "use strict";
  const md=globalThis.markdownit({
    html:false, linkify:false, typographer:false, breaks:true, xhtmlOut:true
  }).use(globalThis.mdItPluginTex.tex,{
    delimiters:"all", allowInlineWithSpace:false, mathFence:false,
    render() { native.invalid(); }
  });
  // Keep labels, never forward the destination to an HTML renderer.
  md.normalizeLink=()=>"#";
  const lookup=(ruler,name)=>ruler.__rules__.find(rule=>rule.name===name);
  const inline=md.inline.ruler;
  const bracket=lookup(inline,"math_inline_bracket").fn;
  const dollar=lookup(inline,"math_inline_dollar").fn;
  inline.disable(["math_inline_bracket","math_inline_dollar"]);

  // Action numbers match markdown::Plugin::Action. A private probe cannot
  // flush pending text or disturb the real emphasis delimiter stack.
  function probe(state,action,pos,sample) {
    if (action===2) {
      const cursor=sample ?? new md.inline.State(state.src,md,state.env,[]);
      cursor.pos=pos;
      cursor.posMax=state.posMax;
      md.inline.skipToken(cursor);
      return cursor;
    }
    const candidate={};
    const cursor={src:sample ?? state.src, pos, posMax:sample?.length ?? state.posMax,
                  md, pending:"", push:()=>candidate};
    (action===0 ? dollar : bracket)(cursor,false);
    if (candidate.content!==undefined) return cursor.pos;
  }

  function record(env,owner,pos,token,display) {
    native.record(owner,pos,token,display);
    env.formulas.push({token,owner,display});
  }
  inline.before("escape","texhop_math",(state,silent)=>{
    const {src,pos,env}=state;
    if (silent || (src[pos]!=="$" && src[pos]!=="\\")) return false;
    // The image rule tokenizes alt text independently. It stays literal.
    if (state.tokens!==env.owner.children) return false;
    const match=native.find(state,probe);
    if (!match) return false;
    const {end,width,display,depth}=match;
    if (end===undefined) {
      if (!env.probe) native.record(env.owner,pos,null,display);
      if (depth!==undefined) env.probe.open ??= {closing:src[pos]==="$"?"$$":"\\]",depth};
      return false;
    }
    const token=state.push(display?"math_display":"math_inline","math",0);
    token.markup=src.slice(pos,pos+width);
    token.content=src.slice(pos+width,end);
    token.literal=src.slice(pos,end+width);
    state.pos=end+width;
    if (env.probe) {
      if (env.probe.row!==undefined && token.content.includes("|")) native.ambiguous(env.probe.row);
    } else record(env,env.owner,pos,token,display);
    return true;
  });
  function inspectInline(text,row) {
    const owner={children:[]}, probe={row};
    md.inline.parse(text,md,{owner,probe},owner.children);
    return probe;
  }

  // Reuse the vendor's line maps, list indentation and block quote boundaries.
  const start=(state,line)=>state.bMarks[line]+state.tShift[line];
  const rowText=(state,line)=>state.src.slice(start(state,line),state.eMarks[line]);
  const indent=(state,line)=>state.sCount[line]-state.blkIndent;
  const column=(state,at)=>at-state.src.lastIndexOf("\n",at)-1;
  function paragraph(upstream) {
    return (state,first,limit,silent)=>{
      if (!upstream(state,first,limit,silent)) return false;
      if (silent || state.line>=limit) return true;
      const token=state.tokens.at(-2);
      if (!token.content.includes("$$") && !token.content.includes("\\[")) return true;
      const {open}=inspectInline(token.content);
      if (!open) return true;
      for (let line=state.line;line<limit;++line) {
        if (state.isEmpty(line)) continue;
        const level=indent(state,line);
        if (level<0 || (level>=4 && state.isEmpty(line-1))) break;
        const step=native.extend(rowText(state,line),open.closing,open.depth);
        if (step.stop) break;
        open.depth=step.depth;
        if (!step.complete) continue;
        const full=state.getLines(first,line+1,state.blkIndent,false);
        const at=full.indexOf(token.content);
        if (at<0) break;
        token.content=full.slice(at).trimEnd();
        state.line=token.map[1]=state.tokens.at(-3).map[1]=line+1;
        break;
      }
      return true;
    };
  }
  function block(upstream,closing) {
    return (state,first,limit,silent)=>{
      if (indent(state,first)>=4) return false;
      const previous=state.line;
      if (!upstream(state,first,limit,silent)) return false;
      if (silent) return true;
      const token=state.tokens.at(-1), at=start(state,first);
      let raw=state.src.slice(at+2,state.eMarks[first]);
      if (state.line>first+1) raw+="\n"+state.getLines(first+1,state.line,state.blkIndent,false);
      const end=native.blockEnd(raw,closing);
      if (end===undefined) {
        state.tokens.pop();
        state.line=previous;
        return false;
      }
      token.content=raw.slice(0,end);
      token.literal=state.src.slice(at,at+2)+raw.slice(0,end+2);
      token.meta={column:column(state,at)};
      return true;
    };
  }

  // Inspect intact rows before GFM removes escapes or discards excess cells.
  function inspectRow(state,line,width) {
    const raw=rowText(state,line).trimEnd();
    if (/[$\\]/.test(raw) && raw.includes("|")) inspectInline(raw,line);
    return native.cells(raw,column(state,start(state,line)),width,line);
  }
  function table(upstream) {
    return (state,first,limit,silent)=>{
      if (first+1>=limit || indent(state,first)>=4) return false;
      const valid=upstream(state,first,limit,true);
      if (silent && valid) return true;
      const width=native.columns(rowText(state,first+1),!!valid);
      if (width===undefined) return false;
      if (!valid) {
        if (!rowText(state,first).includes("|")) return false;
        if (silent) return true;
      }
      const rows=[inspectRow(state,first,width)];
      if (!valid) return false;
      const terminators=md.block.ruler.getRules("blockquote");
      for (let line=first+2;line<limit;++line) {
        const level=indent(state,line);
        if (level<0 || level>=4 || state.isEmpty(line) ||
            terminators.some(rule=>rule(state,line,limit,true))) break;
        rows.push(inspectRow(state,line,width));
      }
      const offset=state.tokens.length;
      if (!upstream(state,first,limit,false)) return false;
      let row=-1,col=0;
      for (let i=offset;i<state.tokens.length;++i) {
        const token=state.tokens[i];
        if (token.type==="tr_open") { ++row; col=0; }
        else if (token.type==="inline") {
          const line=row===0?first:first+row+1;
          const cell=rows[row]?.[col++];
          if (token.content!==(cell?.expected ?? "")) native.ambiguous(line);
          token.map=[line,line+1];
          token.meta={cell};
        }
      }
      if (row+1!==rows.length) native.ambiguous(first);
      return true;
    };
  }

  const rules=md.block.ruler;
  for (const [name,wrap] of [
    ["table",table],["paragraph",paragraph],
    ["math_block_dollar",rule=>block(rule,"$$")],
    ["math_block_bracket",rule=>block(rule,"\\]")]
  ]) {
    const {fn,alt}=lookup(rules,name);
    rules.at(name,wrap(fn),{alt});
  }
  const tokenize=md.block.tokenize;
  md.block.tokenize=function(state,start,end) {
    if (state.level>=md.options.maxNesting) native.limit();
    tokenize.call(this,state,start,end);
  };

  // Register block and inline equations in reading order, after block parsing.
  md.core.ruler.at("inline",({tokens,env,src,Token})=>{
    if (env.references) env.referenceBudget=Math.max(100000,src.length);
    for (const token of tokens) {
      if (token.type==="math_block") record(env,token,token.meta.column,token,true);
      else if (token.type==="inline") {
        env.owner=token;
        if (token.content.length>=64 && !/[\x00-\x1f!-/:-@\x5b-\x60{-~]/.test(token.content)) {
          const plain=new Token("text","",0);
          plain.content=token.content;
          token.children.push(plain);
        } else md.inline.parse(token.content,md,env,token.children);
      }
    }
  });
  return {
    parse() {
      const env={formulas:[]};
      return {tokens:md.parse(source,env),formulas:env.formulas,listStart:token=>token.attrGet("start")};
    },
    probe,
    state:run=>new md.inline.State(run,md,{owner:{children:[]}},[])
  };
};
