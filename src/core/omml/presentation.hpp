#pragma once
#include "core/omml/tree.hpp"
#include "core/zip.hpp"
#include <optional>

namespace texhop::omml {
struct Style {
    bool bold{}, italic{}, strike{}, underline{}, code{};
    std::string_view script{},color{},fill{};
    int size{};
    unsigned link{};
};

std::string checked_zip(std::span<const ZipPart> parts,std::string_view main_part,
                        std::size_t count,const engine::Context& control,std::size_t limit);

// Art::Text ClipFormat contains one text body. It supports text at the
// insertion point, unlike a GVML shape which creates a separate box.
class Presentation : private Buffer {
    bool in_row{}, new_line{};
    unsigned columns{};
public:
    Presentation();
    void start_paragraph(unsigned indent,bool rule,bool item,std::optional<unsigned> ordinal);
    void finish_paragraph();
    void run(std::string_view value,const Style& style);
    void formula(std::string_view math);
    void line_break();
    void begin_row();
    void cell(unsigned width);
    void end_row();
    std::string build(std::string_view links,std::size_t count,const engine::Context& control,std::size_t limit);
};
}
