#pragma once
#include "core/render_model.hpp"

namespace texhop::math {
// OneNote drops this marker if the space before the slash is omitted.
inline constexpr std::string_view alignment_marker="<maligngroup />";
std::wstring prepare(std::wstring_view tex,bool display);
// Only accepts markup from a validated equation. No change returns nullopt.
// Keep the original cells until WPS and the evidence checks have consumed them.
std::optional<std::string> for_word(std::wstring_view tex,std::string_view markup,
                                    const RenderControl& control);
std::optional<std::string> group_for_word(std::string_view markup,const RenderControl& control);
} // namespace texhop::math
