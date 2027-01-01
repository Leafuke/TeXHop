#include "engine/markdown.hpp"
#include "core/text.hpp"
#include "core/markdown/blocks.hpp"

namespace texhop::engine {
namespace {
enum Operation { Record,Ambiguous,InlineMatch,BlockEnd,Extend,Columns,Cells,Invalid,Limit };
JSValue integer(JSContext* ctx,std::size_t value) {
    if (value>UINT32_MAX) throw JsFailure{ConvertCode::LimitExceeded};
    return JS_NewUint32(ctx,static_cast<std::uint32_t>(value));
}
JSValue row_cells(JSContext* ctx,markdown::Text raw,std::size_t column,std::size_t width,
                  std::size_t line,markdown::SourceMap& positions,const RenderControl& control) {
    const auto cells=markdown::cells(raw,column,width,control);
    if (!cells) positions.ambiguous(line);
    const Value result(ctx,JS_NewArray(ctx));
    std::uint32_t i{};
    for (const auto& cell:*cells) {
        if (i%256==0) control.check();
        const Value item(ctx,JS_NewObjectProto(ctx,JS_NULL));
        const auto source=Value::from(ctx,cell.raw);
        item.set("raw",source.dup());
        item.set("column",integer(ctx,cell.column));
        item.set("expected",cell.raw==cell.expected?source.dup():Value::from(ctx,cell.expected).dup());
        result.set(i++,item.dup());
    }
    return result.dup();
}
}
void MarkdownRules::record(const Value& current,std::size_t index,const Value& token,bool display) {
    if (!owner || !JS_IsStrictEqual(ctx,owner->get(),current.get())) {
        owner.emplace(ctx,current.dup());
        markdown::Owner block;
        block.line=current.property("map").item(0).size();
        if (current.property("type").string(32)=="math_block") block.kind=markdown::Owner::Kind::Block;
        else {
            const auto meta=current.property("meta");
            if (!meta.missing() && !meta.property("cell").missing()) {
                const auto cell=meta.property("cell");
                block.kind=markdown::Owner::Kind::Cell;
                block.content=cell.property("raw").wide(budget::input_bytes);
                block.column=cell.property("column").size();
            } else block.content=current.property("content").wide(budget::output_bytes);
        }
        positions.enter(std::move(block));
    }
    if (token.missing()) return positions.record(index,std::nullopt,{},display);
    const auto tex=token.property("content").wide(budget::input_bytes);
    const auto literal=token.property("literal").wide(budget::input_bytes);
    positions.record(index,tex,literal,display);
}

JSValue MarkdownRules::dispatch(JSContext* context,JSValueConst,int argc,JSValueConst* args,int op) noexcept {
    auto* self=static_cast<MarkdownRules*>(JS_GetContextOpaque(context));
    if (!self) return JS_ThrowTypeError(context,"Missing conversion");
    try {
        self->control.check();
        const auto arg=[&](int n) {
            if (n>=argc) throw JsFailure{ConvertCode::EngineError};
            return Value::borrow(context,args[n]);
        };
        switch (op) {
        case InlineMatch: return self->inline_match(arg(0),arg(1));
        case BlockEnd: {
            const auto end=markdown::block_end(arg(0).wide(budget::output_bytes),arg(1).wide(2),self->control);
            return end?integer(context,*end):JS_UNDEFINED;
        }
        case Extend: {
            auto depth=arg(2).size();
            const auto step=markdown::extend(arg(0).wide(budget::output_bytes),arg(1).wide(2),depth,self->control);
            const Value result(context,JS_NewObjectProto(context,JS_NULL));
            result.set("stop",JS_NewBool(context,step==markdown::Continuation::Stop));
            result.set("complete",JS_NewBool(context,step==markdown::Continuation::Complete));
            result.set("depth",integer(context,depth));
            return result.dup();
        }
        case Columns: {
            const auto width=markdown::columns(arg(0).wide(budget::output_bytes),arg(1).boolean());
            return width?integer(context,*width):JS_UNDEFINED;
        }
        case Cells:
            return row_cells(context,arg(0).wide(budget::output_bytes),arg(1).size(),arg(2).size(),
                             arg(3).size(),self->positions,self->control);
        case Invalid: text::reject(ConvertCode::InvalidStructure);
        case Limit: text::reject(ConvertCode::LimitExceeded);
        case Record:
            self->record(arg(0),arg(1).size(),arg(2),arg(3).boolean());
            return JS_UNDEFINED;
        case Ambiguous: self->positions.ambiguous(arg(0).size());
        default: throw JsFailure{ConvertCode::EngineError};
        }
    } catch (const ConvertReason& why) { self->failure=why; }
      catch (const JsFailure& why) { self->failure=ConvertReason{why.code}; }
      catch (const std::bad_alloc&) { self->failure=ConvertReason{ConvertCode::LimitExceeded}; }
      catch (...) { self->failure=ConvertReason{ConvertCode::EngineError}; }
    return JS_ThrowTypeError(context,"Conversion stopped");
}

Value MarkdownRules::api() const {
    const Value bridge(ctx,JS_NewObjectProto(ctx,JS_NULL));
    const auto add=[&](const char* key,int arity,Operation op) {
        bridge.set(key,JS_NewCFunctionMagic(ctx,dispatch,key,arity,JS_CFUNC_generic_magic,op));
    };
    add("find",2,InlineMatch);
    add("blockEnd",2,BlockEnd);
    add("extend",3,Extend);
    add("columns",2,Columns);
    add("cells",4,Cells);
    add("invalid",0,Invalid);
    add("limit",0,Limit);
    add("record",4,Record);
    add("ambiguous",1,Ambiguous);
    return Value::borrow(ctx,bridge.get());
}
Value MarkdownRules::parse(const Value& adapter,bool ranges) {
    positions.reset(ranges);
    owner.reset();
    failure.reset();
    ContextData data(ctx,this);
    try {
        auto result=adapter.property("parse").call();
        positions.release_owner();
        owner.reset();
        inline_owner.reset();
        inline_text.reset();
        if (failure) throw *failure;
        return result;
    } catch (const JsFailure&) {
        if (failure) throw *failure;
        throw;
    }
}
} // namespace texhop::engine
