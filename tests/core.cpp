#include <micula/core.h>
#include <cmath>
#include <cstdio>
#include <type_traits>

static bool closeTo(float a,float b) { return std::fabs(a-b)<.0001f; }
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"Failed: %s:%d: %s\n",__FILE__,__LINE__,#x);return 1; } } while(0)

int main() {
#ifdef _WIN32
    static_assert(std::is_same<micula::RectF,D2D1_RECT_F>::value,"Windows overrides remain compatible");
    static_assert(std::is_same<micula::TextFormat,IDWriteTextFormat>::value,"Windows font signatures remain compatible");
#else
    static_assert(sizeof(wchar_t)==4,"This check exercises the UTF-32 platform build");
#endif
    auto blue=micula::Rgb(0x0078d4,.5f);
    CHECK(closeTo(blue.r,0)&&closeTo(blue.g,120.f/255)&&closeTo(blue.b,212.f/255)&&closeTo(blue.a,.5f));
    for(bool dark:{false,true}) {
        auto p=micula::MakePalette(dark);
        CHECK(p.dark==dark && p.windowBg.a==1 && p.textPrimary.a>0);
    }
    // Disabled animations must settle every existing track on its target.
    micula::Animations(true);
    micula::motion::Track track(0);
    track.To(1);track.Step(.03f,.2f);
    CHECK(track.value>0 && track.value<1);
    micula::Animations(false);track.Step(.001f,.2f);
    CHECK(closeTo(track.value,1));
    // Alpha interpolation is premultiplied; transparent red must not tint blue.
    auto over=micula::MixOver(micula::Rgba(1,0,0,0),micula::Rgba(0,0,1,1),.5f);
    CHECK(closeTo(over.r,0)&&closeTo(over.b,1)&&closeTo(over.a,.5f));
    CHECK(micula::Want(micula::Sizing::Fill,micula::Sizing::Content).w.how==micula::Sizing::Fill);
    std::puts("Micula portable core passed");return 0;
}
