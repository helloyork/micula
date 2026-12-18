#pragma once

#include "theme.h"

namespace micula {

// A range of UTF-16 code units in the widget's text. An empty Font inherits
// the widget's font. Font owns a reference to any supplied format.
struct Run {
    size_t at = 0;
    size_t len = 0;
    Font font;
    bool hasColor = false;
    D2D1_COLOR_F color = {};
    bool underline = false;
};

namespace detail {

inline void ApplyRunFormat(IDWriteTextLayout *layout, const Run &run, DWRITE_TEXT_RANGE range) {
    if (!run.font.Empty()) {
        IDWriteTextFormat *typeface = run.font.Get();
        layout->SetFontSize(typeface->GetFontSize(), range);
        layout->SetFontWeight(typeface->GetFontWeight(), range);
        layout->SetFontStyle(typeface->GetFontStyle(), range);
        const UINT32 length = typeface->GetFontFamilyNameLength();
        if (length) {
            std::wstring family(static_cast<size_t>(length) + 1, L'\0');
            if (SUCCEEDED(typeface->GetFontFamilyName(family.data(), length + 1)))
                layout->SetFontFamilyName(family.c_str(), range);
        }
    }
    layout->SetUnderline(run.underline ? TRUE : FALSE, range);
}

} // namespace detail
} // namespace micula
