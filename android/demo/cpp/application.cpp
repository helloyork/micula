#include <micula/micula.h>
#include <micula/backend/android/application.h>
#include <atomic>
#include <thread>

namespace {
struct CppDemo : micula::android::Application {
    micula::Label *status=nullptr;
    micula::TextBox *log=nullptr;
    std::thread worker;
    std::atomic<bool> stop{false};
    void Build(micula::Surface &host,const micula::android::Environment &)override {
        using namespace micula;
        auto *root=host.EnsureContent();
        auto *scroll=root->Add(new ScrollView());
        scroll->Add(new PageTitle(L"C++ application"));
        status=scroll->Add(new Label(L"Waiting for worker post"));
        auto *card=scroll->Add(new Card(L"Shared C++ controls"));
        card->Set(new ToggleSwitch(L"",true,[](bool){}));
        log=scroll->Add(new TextBox());
        log->readOnly=true;log->mode=TextMode::Multiline;log->wordWrap=false;log->lines=14;
        log->font=Font::Make(L"monospace",14);
        std::wstring body;
        std::vector<Run> runs;
        for(int i=0;i<2000;++i){
            size_t at=body.size();body+=L"["+std::to_wstring(i+1)+L"] C++ log \u4e2d\u6587 \U0001F600\n";
            Run r;r.at=at;r.len=body.size()-at;r.hasColor=true;r.color=Rgb(i%2?0x5eaa6a:0x368be6);
            if(i%3==0)r.font=Font::Make(L"monospace",14,700);runs.push_back(r);
        }
        log->SetTextRaw(body);log->SetRuns(std::move(runs));
        auto target=host.dispatch.Destination();
        worker=std::thread([this,target]{
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if(!stop)Post(target,[this]{status->SetText(L"Worker delivered safely on UI thread");});
        });
    }
    void Close()override {stop=true;if(worker.joinable())worker.join();}
    ~CppDemo()override{Close();}
};
const bool registered=micula::android::RegisterApplication("micula.cpp-demo",[]{return std::make_unique<CppDemo>();});
}
