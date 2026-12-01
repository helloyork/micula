// Included inside namespace micula by theme.h. No native graphics headers.
namespace platform {
struct TextServices {
    float (*measure)(const TextFormat &, const std::wstring &, float, bool) = nullptr;
    bool (*hasGlyph)(const Glyph &) = nullptr;
};
inline TextServices &TextBackend() { static TextServices s; return s; }
}

struct Fonts {
    TextFormat formats[10];
    TextFormat *title = &formats[0], *subtitle = &formats[1], *bodyStrong = &formats[2],
        *body = &formats[3], *caption = &formats[4], *mono = &formats[5],
        *icon = &formats[6], *iconLarge = &formats[7], *iconSmall = &formats[8],
        *iconTiny = &formats[9];
    Fonts() { Create(); }
    Fonts(const Fonts &) = delete;
    Fonts &operator=(const Fonts &) = delete;
    bool Create() {
        const float sizes[] = {28, 20, 14, 14, 12, 12, 16, 28, 10, 8};
        for (int i = 0; i < 10; ++i) {
            formats[i].size = sizes[i];
            formats[i].family = i == 5 ? L"monospace" : (i >= 6 ? L"micula-icons" : L"sans-serif");
            formats[i].weight = i < 3 ? 600 : 400;
        }
        return true;
    }
    void Release() {}
    float Measure(TextFormat *fmt, const std::wstring &s) const {
        auto fn = platform::TextBackend().measure;
        return fmt && fn && !s.empty() ? fn(*fmt, s, 0, false) : 0;
    }
    float WrappedHeight(TextFormat *fmt, const std::wstring &s, float w) const {
        auto fn = platform::TextBackend().measure;
        return fmt && fn && !s.empty() && w > 0 ? fn(*fmt, s, w, true) : 0;
    }
    bool HasGlyph(const Glyph &g) const {
        auto fn = platform::TextBackend().hasGlyph;
        return fn && !g.empty() && fn(g);
    }
};
inline Fonts &CurrentFonts() { static Fonts fonts; return fonts; }
inline bool HasFluentIcons() { return false; }
inline bool HasGlyph(Glyph g) { return CurrentFonts().HasGlyph(g); }

struct Font {
    std::shared_ptr<micula::TextFormat> format;
    Font() = default;
    explicit Font(micula::TextFormat *value){if(value)format=std::make_shared<micula::TextFormat>(*value);}
    bool Empty() const { return !format; }
    micula::TextFormat *Get() const { return format.get(); }
    micula::TextFormat *TextFormat(const Fonts &fonts) const { return format ? format.get() : fonts.body; }
    static Font Make(const wchar_t *family, float size, int weight = 400, bool italic = false) {
        Font f;
        f.format = std::make_shared<micula::TextFormat>();
        f.format->family = family ? family : L"sans-serif";
        f.format->size = size;
        f.format->weight = weight;
        f.format->italic = italic;
        return f;
    }
    static Font FromFile(const std::wstring &path, float size, int weight = 400, bool italic = false) {
        Font f = Make(L"sans-serif", size, weight, italic);
        f.format->file = path;
        return f;
    }
};
