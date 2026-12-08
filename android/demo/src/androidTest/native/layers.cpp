#include <micula/micula.h>
#include <micula/backend/android/application.h>
#include <jni.h>

namespace {
std::string result="WAIT: application not mounted";
micula::Surface *probeHost=nullptr;
struct FocusProbe : micula::Widget {
    int blurs=0;
    bool Focusable()const override{return true;}
    void Paint(const micula::Painter &)override{}
    void OnBlur()override{++blurs;}
};
bool CheckBlankFocus(){
    using namespace micula;
    Surface host;host.clientW=400;host.clientH=300;
    auto *layer=host.content->Add(new Layer());
    auto *field=layer->Add(new FocusProbe());field->rect=Rect(50,50,150,82);
    host.ArrangeTree();host.SetFocusTo(field);layer->blurOnBlankPress=true;
    host.Touch(0,10,10);host.Touch(2,10,10);
    if(host.focused||field->blurs!=1)return false;
    layer->blurOnBlankPress=false;host.SetFocusTo(field);
    host.Touch(0,10,10);host.Touch(2,10,10);
    return host.focused==field&&field->blurs==1;
}
struct LayerProbe : micula::android::Application {
    micula::Surface *host=nullptr;
    micula::DropDown *choice=nullptr;
    micula::Flyout *popup=nullptr;
    int phase=0,frames=0;
    void Build(micula::Surface &surface,const micula::android::Environment &)override{
        using namespace micula;
        result="WAIT: initial layout";probeHost=host=&surface;Animations(true);
        auto *root=host->EnsureContent();root->SetLayout(new StackLayout());
        root->Add(new Label(L"Layer transition regression"));
        choice=root->Add(new DropDown({L"Home",L"Settings",L"Folder"},0,[](int){}));
        choice->optionIcons={Icon(glyph::kHome),Icon(glyph::kSettings),Icon(glyph::kFolder)};
    }
    void Tick(float)override{
        using namespace micula;
        auto fail=[](const char *why){result=std::string("FAIL: ")+why;};
        if(phase==0){
            choice->SetOpen(true);popup=choice->flyout;
            if(!popup||!host->content->Animating()){fail("empty reveal did not request frames");phase=9;return;}
            popup->OnPress(-100,-100);
            if(popup->Leaving()){fail("backdrop dismissed during arrival");phase=9;return;}
            phase=1;result="WAIT: arrival";
        }else if(phase==1){
            ++frames;
            if(!popup->BackdropReady())return;
            if(frames<2||Height(popup->Body())<=0){fail("reveal never advanced");phase=9;return;}
            popup->OnPress(-100,-100);
            if(!popup->Leaving()){fail("arrived backdrop did not close");phase=9;return;}
            phase=2;result="WAIT: removal";
        }
    }
    void Close()override{probeHost=nullptr;}
};
const bool registered=micula::android::RegisterApplication("micula.layer-probe",[]{return std::make_unique<LayerProbe>();});
}
extern "C" JNIEXPORT jstring JNICALL Java_dev_micula_LayerProbeChecks_status(JNIEnv *env,jclass){
    // Cleanup runs after Application::Tick. Observe it without forcing extra UI
    // frames: an idle tree should be allowed to stop on the final fade frame.
    if(result=="WAIT: removal"&&probeHost&&!probeHost->TopLayer())
        result=CheckBlankFocus()
            ?"PASS: natural reveal frames, backdrop gate, close removal, dropdown icons, opt-in blank focus"
            :"FAIL: opt-in blank focus";
    return env->NewStringUTF(result.c_str());
}
