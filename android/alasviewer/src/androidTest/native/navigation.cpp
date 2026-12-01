#include <micula/backend/android/application.h>
#include "logview.hpp"
namespace {
struct NavigationProbe:micula::android::Application {
    micula::NavigationView *nav=nullptr;avail::LogView *log=nullptr;
    std::deque<av::AlasLogLine> rows;long long sequence=0;float elapsed=0;bool updating=true;
    void Append(){av::AlasLogLine line;line.number=++sequence;
        line.text=L"[INFO] 12:34:56 \u4e2d\u6587 \U0001F600 styled log line with details";
        line.runs.push_back({0,line.text.size(),true,sequence%2?0x368be6u:0x5eaa6au,sequence%3==0});
        rows.push_back(std::move(line));if(rows.size()>2000)rows.pop_front();}
    void Build(micula::Surface &host,const micula::android::Environment &)override{
        auto *root=host.EnsureContent();auto *stack=new micula::StackLayout();stack->padX=0;root->SetLayout(stack);
        nav=root->Add(new micula::NavigationView());nav->pane->openW=184;nav->pane->SetOpen(false);
        auto *page=nav->AddPage({micula::glyph::kHome,L"Logs"},new micula::View());
        page->SetLayout(new micula::StackLayout());
        page->Add(new micula::Button(L"Toggle pane",micula::ButtonStyle::Standard,[this]{nav->pane->Toggle();}));
        page->Add(new micula::Button(L"Pause updates",micula::ButtonStyle::Standard,[this]{updating=false;}));
        page->Add(new micula::Button(L"Resume updates",micula::ButtonStyle::Standard,[this]{elapsed=0;updating=true;}));
        page->Add(new micula::Button(L"Final update",micula::ButtonStyle::Standard,[this]{
            updating=false;Append();rows.back().text=L"Final log update \u4e2d\u6587 \U0001F600";log->Fill(rows);
        }));
        log=page->Add(new avail::LogView());log->fillHeight=true;
        for(int i=0;i<2000;++i)Append();log->Fill(rows);
    }
    void Tick(float dt)override{elapsed+=dt;if(updating&&elapsed>=.25f){elapsed=0;Append();log->Fill(rows);}}
};
const bool registered=micula::android::RegisterApplication("AlasViewer.nav-perf",[]{return std::make_unique<NavigationProbe>();});
}
