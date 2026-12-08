#include <micula/platform.h>
#include <micula/flyout.h>
#include <micula/view.h>
#include <type_traits>
#include <cstdio>
#include <cstdlib>
using namespace micula;
static void Check(bool ok,const char *message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}}
static_assert(std::is_same_v<RectF,D2D1_RECT_F> && std::is_same_v<PointF,D2D1_POINT_2F>);
static_assert(std::is_same_v<SizeF,D2D1_SIZE_F> && std::is_same_v<ColorF,D2D1_COLOR_F>);
static_assert(std::is_same_v<TextFormat,IDWriteTextFormat> && std::is_same_v<KeyCode,WPARAM>);
static_assert(std::is_same_v<decltype(std::declval<const Painter>().Save()),D2D1::Matrix3x2F>);
struct Panel:Widget {
    micula::Want Measure(const Room &)const override{return {Axis::Fixed(100),Axis::Fixed(100)};}
    void Paint(const Painter &)override{}
};
int main(){
    const RectF box=Rect(1,2,3,4);const PointF point=Point(5,6);
    const SizeF size=Size(7,8);const ColorF color=Rgba(.1f,.2f,.3f);
    Check(box.right==4&&box.bottom==6&&point.x==5&&size.height==8&&color.a==1,"public value helpers");
    // Compile the public drawing sequence without changing the native Painter fields.
    auto paint=[](const Painter &p){auto state=p.Save();p.PushClip(Rect(0,0,8,8));p.PopClip();p.Restore(state);};
    (void)paint;
    Animations(true);
    Surface host;host.content=std::make_unique<View>();auto *root=host.content.get();
    root->host=&host;root->rect=Rect(0,0,400,300);
    auto *layer=root->Add(new Flyout(Rect(30,30,100,32)));layer->Add(new Panel());
    ArrangeSubtree(root,host.fonts);PlaceSubtree(root);
    Check(!layer->Seen()&&layer->Seen(false),"empty reveal must hide children but not the layer transition");
    Check(root->Animating(),"empty reveal must keep the frame loop active");
    layer->OnPress(-10,-10);Check(!layer->Leaving(),"backdrop must wait for arrival");
    int frames=0;
    while(root->Animating()&&frames++<200)root->Tick(.016f);
    Check(layer->BackdropReady()&&frames>1&&frames<200,"entrance must settle through requested frames");
    layer->OnPress(-10,-10);Check(layer->Leaving(),"arrived backdrop must dismiss");
    frames=0;while(root->Animating()&&frames++<200)root->Tick(.016f);
    Check(layer->HasLeft()&&frames<200,"exit must settle");
    host.hovered=layer;host.DropGoneLayers();Check(root->children.empty()&&!host.hovered,"removed layer must clear hover");
    Animations(false);layer=root->Add(new Flyout(Rect(30,30,100,32)));layer->Add(new Panel());
    layer->Close();Check(host.layerCleanupPending,"closing without animation must request cleanup");
    host.DropGoneLayers();Check(root->children.empty()&&!host.layerCleanupPending,"cleanup must clear pending state");
    std::puts("PASS: public drawing interfaces, reveal scheduling, backdrop gate and layer cleanup");
}
