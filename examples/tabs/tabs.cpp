#include <micula/micula.h>

using namespace micula;

namespace {
// An inset page exposes all four edges. Leave the top stroke open under the active tab.
struct ReviewSheet : PageHost {
    TabStrip &strip;
    explicit ReviewSheet(TabStrip &tabs) : strip(tabs) {}

    void Paint(const Painter &p) override {
        strip.PaintPagePanel(p,rect,strip.rect.left);
        PageHost::Paint(p);
    }
};

struct DetachedDraft : Window {
    std::wstring title;
    const wchar_t *ClassName() const override { return L"Micula.DetachedDraft"; }
    const wchar_t *Title() const override { return title.c_str(); }
};

struct TabsDemo : Window {
    const wchar_t *ClassName() const override { return L"Micula.TabsDemo"; }
    const wchar_t *Title() const override { return L"Micula - 标签页"; }
    void MinSize(int *w, int *h) const override { *w = 670; *h = 550; }
    TabStrip *tabs = nullptr;
    NavigationView *nav = nullptr;
    PageHost *pages = nullptr;
    struct Entry {
        View *page;
        TextBox *editor;
        TextBox *memo;
    };
    std::vector<Entry> views;
    std::vector<std::unique_ptr<DetachedDraft>> drafts;
    int serial = 0;

    void Detach(int i, POINT point) {
        if (!app || !tabs->At(i).closable) return;
        drafts.erase(std::remove_if(drafts.begin(),drafts.end(),
            [](const auto &draft) { return !draft->alive; }),drafts.end());
        auto draft = std::make_unique<DetachedDraft>();
        draft->set_main_window(false);
        draft->title = tabs->At(i).title;
        draft->SetLayout(new StackLayout);
        draft->Add(new Heading(draft->title));
        auto *editor = draft->Add(new TextBox);
        editor->SetText(views[i].editor->text);
        draft->Add(new Heading(L"备注"));
        draft->Add(new TextBox)->SetText(views[i].memo->text);
        draft->showCommand = SW_HIDE;
        if (!draft->Create(520,240,true,nullptr)) return;
        app->Add(*draft);
        RECT area{};
        GetWindowRect(draft->hwnd,&area);
        const int width = area.right-area.left, height = area.bottom-area.top;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&info);
        const auto &work = info.rcWork;
        const LONG x = std::clamp(point.x-width/2,work.left,(std::max)(work.left,work.right-width));
        const LONG y = std::clamp(point.y-16,work.top,(std::max)(work.top,work.bottom-height));
        SetWindowPos(draft->hwnd,nullptr,x,y,0,0,SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW);
        drafts.push_back(std::move(draft));
        tabs->onCloseRequested(i);
    }

    View *Open(std::wstring title, Glyph icon, bool closable = true) {
        auto *page = pages->AddPage(new View);
        page->SetLayout(new StackLayout);
        const int index = tabs->AddTab(title, icon, closable);
        TextBox *memo = nullptr;
        TextBox *editor = nullptr;
        page->Add(new Heading(title));
        if (closable) {
            page->Add(new Card(L"页面草稿", L"切换标签后再回来，输入的文字会保留。"));
            editor = page->Add(new TextBox);
            page->Add(new Heading(L"备注"));
            memo = page->Add(new TextBox);
        }
        views.insert(views.begin()+index,Entry{page,editor,memo});
        tabs->Select(index);
        pages->Show(page, PageTransition::None);
        return page;
    }
    void Build() {
        set_main_window(false);
        tabs = new TabStrip;
        SetCaptionContent(tabs);
        auto *column = new StackLayout;
        column->padX = 0;
        SetLayout(column);
        nav = Add(new NavigationView);
        nav->pane->openW = 196;
        nav->pane->open = false;
        nav->pane->style = PaneStyle::Peek;
        nav->pane->useWindowBackdrop = true;
        pages = nav->AddPage({glyph::kHome,L"主页"},new PageHost);
        auto *edit = nav->AddPage({glyph::kEdit,L"编辑"},new View);
        edit->SetLayout(new StackLayout);
        edit->Add(new Heading(L"编辑"));
        auto *editor = edit->Add(new TextBox);
        editor->mode = TextMode::Multiline;
        editor->lines = 10;
        editor->placeholder = L"在这里输入文字";
        nav->BindCaptionTabs(*tabs,pages);
        nav->SetTabLayout(CaptionTabLayout::Fixed,38);
        tabs->onSelectionChanged = [this](int i) {
            pages->Show(i < 0 ? nullptr : views[i].page, PageTransition::None);
        };
        tabs->onAddRequested = [this] {
            Open(L"新标签 " + std::to_wstring(++serial), glyph::kDocument);
        };
        tabs->onCloseRequested = [this](int i) {
            const auto entry = views[i];
            views.erase(views.begin()+i);
            tabs->RemoveTab(i);
            pages->Remove(entry.page);
        };
        tabs->fixedPrefix = 1;
        tabs->onReordered = [this](int from, int to) {
            auto page = views[from];
            views.erase(views.begin()+from);
            views.insert(views.begin()+to,page);
        };
        auto *home = Open(L"概览", glyph::kView, false);
        home->Add(new Card(L"标签栏布局", L"切换到编辑页时，侧栏保持原位。"))
            ->Set(new DropDown({L"固定 · 32 DIP",L"固定 · 38 DIP",L"固定 · 48 DIP",
                                L"动态 · 38 ↔ 32 DIP",L"动态 · 48 ↔ 32 DIP",L"内容区 · 标题下方"},1,
                [this](int mode) {
                using Mode = CaptionTabLayout;
                constexpr float heights[] = {32,38,48,38,48,32};
                nav->SetTabLayout(mode < 3 ? Mode::Fixed : mode < 5 ? Mode::Dynamic : Mode::Page,
                                  heights[mode]);
            }));
        home->Add(new Card(L"自动收窄标签", L"关闭时保持固定宽度，空间不足时滚动。"))
            ->Set(new ToggleSwitch(L"",false,[this](bool shrink) {
                tabs->shrinkToFit = shrink;
                tabs->Select(tabs->Selected());
            }));
        auto *filter = new TabStrip;
        filter->flushLeft = true;
        home->Add(new Card(L"标签标题对齐"))
            ->Set(new Segmented({L"靠左",L"居中",L"靠右"},0,[this,filter](int index) {
                tabs->titleAlign = filter->titleAlign = static_cast<TextAlign>(index);
                Invalidate();
            }));
        home->Add(new Card(L"首个标签与页面齐边", L"同时切换标题栏和下方审核区的圆角衔接。"))
            ->Set(new ToggleSwitch(L"",true,[this,filter](bool flush) {
                tabs->flushLeft = filter->flushLeft = flush;
                filter->InvalidateLayout();
                filter->Invalidate();
            }));
        auto *group = home->Add(new View);
        group->Add(filter);
        filter->tabWidth = 110;
        auto *review = group->Add(new ReviewSheet(*filter));
        group->SetLayout(new CustomLayout([filter,review](Widget *, const Room &room, const RectF &box) {
            const float join = box.top + filter->Measure(room).h.size;
            // Leave room for the page corner before the first tab's curved foot.
            const float inset = filter->flushLeft ? 0.f : metric::kRadiusCard;
            filter->drawn = filter->rect = {box.left + inset,box.top,box.right,join};
            review->rect = {box.left,join,box.right,box.bottom};
        }));
        for (const auto *name : {L"未审核", L"已审核"}) {
            filter->AddTab(name);
            auto *pane = review->AddPage(new View);
            pane->SetLayout(new StackLayout);
            pane->Add(new Heading(name));
            pane->Add(new TextBox);
        }
        filter->onSelectionChanged = [review](int i) {
            review->Show(review->children[i].get(), PageTransition::None);
        };
        filter->onSelectionChanged(0);
        Open(L"下载", glyph::kDownload);
        Open(L"文档", glyph::kDocument);
        auto *settings = pages->AddPage(new ScrollView);
        settings->Add(new Heading(L"标签设置"));
        const int settingsIndex = tabs->AddTab(L"标签设置",glyph::kSettings,false);
        views.insert(views.begin()+settingsIndex,Entry{settings,nullptr,nullptr});
        tabs->fixedSuffix = 1;
        tabs->fixedIconOnly = true;
        tabs->keepFixedVisible = true;
        settings->Add(new Card(L"固定标签宽度",L"概览和设置固定在两端。"))
            ->Set(new Segmented({L"仅图标",L"紧凑",L"标准"},0,[this](int mode) {
                tabs->fixedIconOnly = mode == 0;
                tabs->fixedTabWidth = mode == 1 ? 116.f : 0.f;
                tabs->Select(tabs->Selected());
            }));
        settings->Add(new Card(L"固定标签常驻",L"关闭后，固定标签也会随标签栏滚动。"))
            ->Set(new ToggleSwitch(L"",true,[this](bool stay) {
                tabs->keepFixedVisible = stay;
                tabs->Select(tabs->Selected());
            }));
        settings->Add(new Card(L"拖出到新窗口",L"把普通标签拖离标签栏，松开后在独立窗口编辑草稿。"))
            ->Set(new ToggleSwitch(L"",false,[this](bool allow) {
                if (allow) tabs->onDetachRequested = [this](int i, POINT pt) { Detach(i,pt); };
                else tabs->onDetachRequested = {};
            }));
        settings->Add(new Card(L"侧栏模式",L"悬停展开时覆盖页面，点击展开时推开页面。"))
            ->Set(new Segmented({L"推开",L"悬停展开"},1,[this](int mode) {
                nav->pane->style = mode ? PaneStyle::Peek : PaneStyle::Toggle;
                nav->InvalidateLayout();
                Invalidate();
            }));
        settings->Add(new Card(L"侧栏沿用窗口背景",L"收起侧栏后悬停展开，比较窗口材质和纯色背景。"))
            ->Set(new ToggleSwitch(L"",true,[this](bool enabled) {
                nav->pane->useWindowBackdrop = enabled;
                Invalidate();
            }));
        settings->Add(new Card(L"压暗页面",L"侧栏悬停展开时压暗右侧页面。"))
            ->Set(new ToggleSwitch(L"",false,[this](bool dim) {
                nav->pane->scrim = dim;
                Invalidate();
            }));
        tabs->Select(0);
    }
};
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,wchar_t *,int) {
    TabsDemo window;
    window.Build();
    return window.Create(1020,590,true,nullptr) ? window.Run() : 1;
}
