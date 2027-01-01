#pragma once
#include "core/math/render.hpp"
#include "core/evidence.hpp"

namespace texhop {
// All parser objects stay in their own task. Formulas have stable one-based
// identifiers in reading order, including failed and preserved equations.
struct Formula {
    std::wstring tex;
    std::string literal;
    std::string native;
    std::optional<Utf16Range> range;
    bool display{},rich{},confirmed{};
    std::optional<FormulaEvidence> evidence;
};
struct Inline {
    enum class Kind {
        Text, Image, Code, LinkOpen, LinkClose, MarkOpen, MarkClose, SoftBreak, HardBreak, Equation, Display
    };
    Kind kind;
    std::string value; // Plain text or the name of a mark. Never markup.
    std::size_t number{};
};
struct Block {
    enum class Kind { Open, Close, Line, Display, Code, Rule, RichMarkup, RichEquation };
    Kind kind;
    std::string value;
    std::vector<Inline> children;
    std::string ordinal; // Ordered list start or the original item number
    char marker{};
    bool cell{};
    std::size_t number{};
};
struct Document {
    InputPath path{};
    bool has_objects{},dual{};
    SourceProof proof{};
    std::size_t text_bytes{}; // Known UTF-8 bytes before escaping or rendering equations.
    std::vector<Block> blocks;
    std::vector<Formula> formulas;
};

// Rendering and independent source verification belong to this conversion
// only. Positions are requested lazily, once per reported error.
class FormulaBackend {
public:
    virtual math::Equation typeset(const Formula& formula,bool dual) const=0;
    virtual void verify(std::size_t number,const Formula& formula,std::string_view markup,
                        const math::FormulaResult* expected) const=0;
    virtual std::optional<std::size_t> input_byte(std::size_t number) const=0;
protected:
    ~FormulaBackend()=default;
};

RenderOutput write_document(const Document& doc,const Limits& limits,const RenderControl& control,
                            const FormulaBackend& backend);
} // namespace texhop
