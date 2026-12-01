#include <micula/micula.h>
#include <micula/backend/android/application.h>
#include <unordered_map>
#include <map>
#include <limits>

using namespace micula;
namespace {
struct Field : Widget {
    int id;
    explicit Field(int id):id(id) {}
    micula::Want Measure(const Room &r) const override { return {Axis::Fill(),Axis::Fixed(r.spec->controlH)}; }
    void Paint(const Painter &p) override { android::PaintTextFieldFrame(p,*this);p.NativeView(id); }
    int AccessibleType() const override { return UIA_EditControlTypeId; }
};
struct Host : Surface {
    std::unique_ptr<android::Application> application;
    std::function<void()> wake;
    std::unordered_map<Widget *,int> appIds;
    bool painting=false;
    ~Host()override {dispatch.Close();CancelCapture();SetFocusTo(nullptr);if(application)application->Close();}
    void OnTick(float dt)override {if(application)application->Tick(dt);}
    bool AnimationWanted()const override{return application&&application->WantsFrame();}
    void IndexApplication(){
        if(!application||painting)return;
        std::unordered_map<Widget *,int> current;
        nodes.clear();nodes[1]=content.get();
        std::function<void(Widget *)> visit=[&](Widget *w){
            auto it=appIds.find(w);int id=it==appIds.end()?next++:it->second;
            current[w]=id;nodes[id]=w;
            if(auto *field=dynamic_cast<TextBox *>(w))field->nativeId=id;
            for(auto &child:w->children)visit(child.get());
        };
        visit(content.get());appIds=std::move(current);
    }
    float fontScale=1;
    int next=2;
    std::unordered_map<int,Widget *> nodes;
    std::vector<double> events;
    struct NavAction { NavigationView *nav;int index;std::wstring label; };
    std::map<int,NavAction> navActions;
    bool navigationRoot=false;
    void Reset() {
        dispatch.Reset();dispatch.SetWake(wake);
        CancelCapture(); SetFocusTo(nullptr); hovered=pan=nullptr;
        if(application)application->Close();application.reset();appIds.clear();
        // A DropDown destructor may detach its flyout. The host is tearing down
        // the entire old tree, so its children must not erase their siblings.
        tearingDown=true; content.reset(); tearingDown=false;
        timers.clear(); retired.clear(); nodes.clear(); events.clear();navActions.clear();navigationRoot=false;
        auto *scroll=EnsureContent()->Add(new ScrollView());
        content->SetLayout(new StackLayout());
        auto *rootLayout=static_cast<StackLayout *>(content->layout.get());
        rootLayout->padX=rootLayout->padY=0;
        scroll->content->SetLayout(new StackLayout());
        nodes[1]=scroll;
        layoutDirty=true;
    }
    void Event(int id,int kind,double value) { events.insert(events.end(),{double(id),double(kind),value}); }
    Widget *Node(int id) { auto it=nodes.find(id); return it==nodes.end()?nullptr:it->second; }
    void Attach(Widget *parent, Widget *w) {
        if (auto *p=dynamic_cast<ScrollView *>(parent)) p->Add(w);
        else if (auto *p=dynamic_cast<CardGroup *>(parent)) p->Add(static_cast<Card *>(w));
        else if (auto *p=dynamic_cast<CardExpander *>(parent)) p->Add(static_cast<Card *>(w));
        else if (auto *p=dynamic_cast<Card *>(parent)) p->Set(w);
        else parent->Add(w);
    }
};
// Opaque monotonically increasing tokens, never exposed native pointers. Stale
// Kotlin nodes and closed views are rejected before native memory is touched.
std::unordered_map<jlong,std::unique_ptr<Host>> hosts;
jlong nextHost=1;
Host *Get(JNIEnv *e,jlong token) {
    auto it=hosts.find(token);
    if (it!=hosts.end()) return it->second.get();
    e->ThrowNew(e->FindClass("java/lang/IllegalStateException"),"MiculaView is closed");
    return nullptr;
}
Widget *Node(JNIEnv *e,Host *h,jint id) {
    auto *w=h->Node(id);
    if (!w) e->ThrowNew(e->FindClass("java/lang/IllegalStateException"),"Micula node belongs to an earlier content tree");
    return w;
}
bool SeenInTree(const Widget *w) {
    for (auto *p=w;p;p=p->parent) if (!p->visible || p->opacity<=0) return false;
    return true;
}
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm,void *) { android::vm=vm; return JNI_VERSION_1_6; }
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_init(JNIEnv *e,jclass,jclass cls) {
    if (!android::canvasClass) android::methods.Init(e,cls);
    platform::TextBackend().measure=android::Measure;
}
extern "C" JNIEXPORT jlong JNICALL Java_dev_micula_Native_create(JNIEnv *,jclass,jboolean dark,jboolean animations) {
    platform::SystemSettings().dark=dark;
    platform::SystemSettings().animations=animations;
    RefreshAnimations();
    auto h=std::make_unique<Host>(); h->Reset();
    const auto token=nextHost++; hosts.emplace(token,std::move(h)); return token;
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_destroy(JNIEnv *,jclass,jlong id) { hosts.erase(id); }
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_clear(JNIEnv *e,jclass,jlong id) { if(auto *h=Get(e,id)) h->Reset(); }
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_bind(JNIEnv *e,jclass,jlong id,jobject view) {
    if(auto *h=Get(e,id)){
        auto wake=std::make_shared<android::WakeView>(e,view);
        h->wake=[wake]{(*wake)();};h->dispatch.SetWake(h->wake);
    }
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_mount(JNIEnv *e,jclass,jlong token,jstring name,jobjectArray paths) {
    auto *h=Get(e,token);if(!h)return;
    auto narrow=[](const std::wstring &s){
        std::string out;for(unsigned c:s){
            if(c<128)out+=char(c);
            else if(c<2048){out+=char(192|(c>>6));out+=char(128|(c&63));}
            else if(c<65536){out+=char(224|(c>>12));out+=char(128|((c>>6)&63));out+=char(128|(c&63));}
            else{out+=char(240|(c>>18));out+=char(128|((c>>12)&63));out+=char(128|((c>>6)&63));out+=char(128|(c&63));}
        }return out;
    };
    auto key=narrow(android::String(e,name));auto it=android::Applications().find(key);
    if(it==android::Applications().end()){
        e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"C++ application is not linked into this native library");return;
    }
    android::Environment env;
    std::string *values[]={&env.filesDir,&env.cacheDir,&env.resourceDir,&env.locale};
    if(!paths||e->GetArrayLength(paths)!=4){e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"Expected four environment strings");return;}
    for(int i=0;i<4;i++){auto p=static_cast<jstring>(e->GetObjectArrayElement(paths,i));*values[i]=narrow(android::String(e,p));e->DeleteLocalRef(p);}
    h->Reset();h->content->children.clear();h->nodes.clear();h->nodes[1]=h->content.get();
    h->application=it->second();
    try{h->application->Build(*h,env);if(h->resumed)h->application->Resume();h->IndexApplication();}
    catch(const std::exception &ex){h->Reset();e->ThrowNew(e->FindClass("java/lang/IllegalStateException"),ex.what());}
    h->layoutDirty=true;h->Invalidate();
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_resume(JNIEnv *e,jclass,jlong token,jboolean resumed) {
    auto *h=Get(e,token);if(!h||h->resumed==bool(resumed))return;
    h->resumed=resumed;
    if(h->application){if(resumed)h->application->Resume();else h->application->Pause();}
    if(!resumed){h->CancelCapture();h->Hover(false,0,0);}h->Invalidate();
}
extern "C" JNIEXPORT jint JNICALL Java_dev_micula_Native_add(JNIEnv *e,jclass,jlong token,jint parentId,jint type,
    jstring text,jstring detail,jobjectArray options,jfloat value,jfloat min,jfloat max,jfloat step) {
    auto *h=Get(e,token); if(!h) return 0;
    if(h->application){e->ThrowNew(e->FindClass("java/lang/IllegalStateException"),"C++ application owns this tree");return 0;}
    auto *parent=Node(e,h,parentId); if(!parent) return 0;
    if ((type==18 && (parentId!=1 || !static_cast<ScrollView *>(parent)->content->children.empty())) ||
        (parentId==1 && h->navigationRoot)) {
        e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"NavigationView must be the only top-level node");return 0;
    }
    if ((type==19)!=bool(dynamic_cast<NavigationView *>(parent))) {
        e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"A NavigationView accepts pages only");return 0;
    }
    if ((dynamic_cast<CardGroup *>(parent)||dynamic_cast<CardExpander *>(parent)) && type!=11) {
        e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"A card group accepts cards only"); return 0;
    }
    if (auto *card=dynamic_cast<Card *>(parent); card && card->content) {
        e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"A card accepts one content widget; use a row or column for several controls"); return 0;
    }
    const int id=h->next++;
    auto s=android::String(e,text), under=android::String(e,detail);
    if (type==19) {
        auto *nav=static_cast<NavigationView *>(parent);
        // Footer indices remain stable when normal pages are built before footers.
        if(min==0 && !nav->pane->footer.empty()) {
            e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"Add normal pages before footer pages");return 0;
        }
        auto *page=new ScrollView();
        auto *layout=static_cast<StackLayout *>(page->content->layout.get());
        layout->maxWidth=1000;
        Icon icon;
        if(under==L"Home")icon=glyph::kHome;
        else if(under==L"Settings")icon=glyph::kSettings;
        else if(under==L"Calendar")icon=glyph::kCalendar;
        else if(under==L"Folder")icon=glyph::kFolder;
        else if(under==L"Info")icon=glyph::kInfo;
        if(min!=0)nav->AddFooter({icon,s},page);else nav->AddPage({icon,s},page);
        h->navActions.emplace(h->next++,Host::NavAction{nav,nav->pane->Selectable()-1,s});
        h->nodes[id]=page;h->layoutDirty=true;h->Invalidate();return id;
    }
    std::vector<std::wstring> opts;
    if(options) for(jsize i=0;i<e->GetArrayLength(options);++i) {
        auto str=static_cast<jstring>(e->GetObjectArrayElement(options,i));
        opts.push_back(android::String(e,str)); e->DeleteLocalRef(str);
    }
    Widget *w=nullptr;
    switch(type) {
    case 1: { auto *v=new View(); v->SetLayout(new StackLayout()); auto *l=static_cast<StackLayout *>(v->layout.get());l->padX=0;w=v;break; }
    case 2: { auto *v=new View();v->SetLayout(new RowLayout());w=v;break; }
    case 3: { auto *v=new Label(s);v->wrap=true;w=v;break; }
    case 4: w=new Heading(s);break;
    case 5: w=new Button(s,static_cast<ButtonStyle>(int(value)),[h,id]{h->Event(id,0,0);});break;
    case 6: w=new ToggleSwitch(s,value!=0,[h,id](bool v){h->Event(id,1,v);});break;
    case 7: w=new CheckBox(s,value!=0,[h,id](bool v){h->Event(id,1,v);});break;
    case 8: {auto *v=new Slider(value,min,max,step,[h,id](float v){h->Event(id,2,v);});v->onCommit=[h,id](float v){h->Event(id,4,v);};w=v;break;}
    case 9: {auto *v=new ProgressBar();v->value=value;v->indeterminate=min!=0;w=v;break;}
    case 10:{auto *v=new ProgressRing();v->value=value;v->indeterminate=min!=0;w=v;break;}
    case 11:w=new Card(s,under);break;
    case 12:w=new CardGroup();break;
    case 13:{auto *v=new CardExpander(s,under,value!=0);v->onExpanded=[h,id](bool v){h->Event(id,1,v);};w=v;break;}
    case 14:w=new DropDown(opts,int(value),[h,id](int v){h->Event(id,3,v);});break;
    case 15:w=new Segmented(opts,int(value),[h,id](int v){h->Event(id,3,v);});break;
    case 16:w=new Field(id);break;
    case 17:w=new PageTitle(s);break;
    case 18:{
        auto *nav=new NavigationView();
        nav->onSelect=[h,id](int index){h->Event(id,5,index);};
        nav->pane->onToggle=[h,id](bool open){h->Event(id,6,open);};
        h->navActions.emplace(h->next++,Host::NavAction{nav,-1,L"Navigation"});
        auto *layout=static_cast<StackLayout *>(static_cast<ScrollView *>(parent)->content->layout.get());
        layout->padX=layout->padY=0;layout->spec.gap=0;h->navigationRoot=true;
        w=nav;break;
    }
    default:e->ThrowNew(e->FindClass("java/lang/IllegalArgumentException"),"Unknown Micula widget type");return 0;
    }
    h->Attach(parent,w);h->nodes[id]=w;h->Invalidate();return id;
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_update(JNIEnv *e,jclass,jlong token,jint id,jint property,jstring text,jfloat value) {
    auto *h=Get(e,token);if(!h)return;auto *w=Node(e,h,id);if(!w)return;
    switch(property) {
    case 0:w->enabled=value!=0;break;
    case 1:w->visible=value!=0;break;
    case 2:
        if(auto *v=dynamic_cast<Label *>(w))v->SetText(android::String(e,text));
        else if(auto *v=dynamic_cast<Button *>(w))v->label=android::String(e,text);
        else if(auto *v=dynamic_cast<Heading *>(w))v->text=android::String(e,text);
        else if(auto *v=dynamic_cast<PageTitle *>(w))v->text=android::String(e,text);
        break;
    case 3:
        if(auto *v=dynamic_cast<ToggleSwitch *>(w))v->on=value!=0;
        else if(auto *v=dynamic_cast<CheckBox *>(w))v->checked=value!=0;
        else if(auto *v=dynamic_cast<Slider *>(w))v->value=std::clamp(value,v->lo,v->hi);
        else if(auto *v=dynamic_cast<ProgressBar *>(w))v->value=value;
        else if(auto *v=dynamic_cast<ProgressRing *>(w))v->value=value;
        else if(auto *v=dynamic_cast<CardExpander *>(w))v->SetExpanded(value!=0);
        break;
    case 10:if(auto *l=dynamic_cast<StackLayout *>(w->layout.get()))l->padX=value;break;
    case 11:if(w->layout)w->layout->spec.gap=value;break;
    case 12:if(auto *l=dynamic_cast<StackLayout *>(w->layout.get()))l->maxWidth=value;break;
    case 13:if(auto *l=dynamic_cast<RowLayout *>(w->layout.get()))l->align=static_cast<RowLayout::Align>(int(value));break;
    case 14:if(w->layout)w->layout->spec.rowGap=value;break;
    case 20:h->pal=MakePalette(value!=0);break;
    case 21:{
        const auto file=android::String(e,text);
        for(auto &fmt:h->fonts.formats) if(fmt.family==L"micula-icons")fmt.file=file;
        break;
    }
    case 30:if(auto *nav=dynamic_cast<NavigationView *>(w))nav->pane->style=static_cast<PaneStyle>(int(value));break;
    case 31:if(auto *nav=dynamic_cast<NavigationView *>(w)) {
        // Property setters do not echo user callbacks.
        auto changed=std::move(nav->pane->onToggle);nav->pane->SetOpen(value!=0);nav->pane->onToggle=std::move(changed);
        break;
    }break;
    case 32:if(auto *nav=dynamic_cast<NavigationView *>(w))nav->pane->openW=(std::max)(nav->pane->compactW,value);break;
    case 34:if(auto *nav=dynamic_cast<NavigationView *>(w)) {
        nav->pane->selected=int(value);nav->Show(int(value));
        if(h->focused&&!SeenInTree(h->focused))h->SetFocusTo(nullptr);
    }break;
    }
    h->layoutDirty=true;h->Invalidate();
}
extern "C" JNIEXPORT jint JNICALL Java_dev_micula_Native_draw(JNIEnv *e,jclass,jlong token,jobject canvas,jfloat width,jfloat height,jfloat dt,jfloat scale) {
    auto *h=Get(e,token);if(!h)return -1;
    if(h->clientW!=width||h->clientH!=height){h->clientW=width;h->clientH=height;h->layoutDirty=true;}
    if(std::isfinite(scale) && scale>0 && h->fontScale!=scale) {
        for(auto &fmt:h->fonts.formats) if(fmt.family!=L"micula-icons") fmt.size*=scale/h->fontScale;
        h->fontScale=scale;h->layoutDirty=true;
    }
    const int delay=h->Frame(std::clamp(dt,0.0f,.05f));
    h->IndexApplication();
    Painter p{canvas,&h->fonts,&h->pal};
    p.Fill(Rect(0,0,width,height),h->pal.windowBg);
    struct PaintScope {Host *host;PaintScope(Host *h):host(h){host->painting=true;}~PaintScope(){host->painting=false;}} scope(h);
    PaintTree(p,h->content.get(),0,0);
    return delay;
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_touch(JNIEnv *e,jclass,jlong token,jint action,jfloat x,jfloat y,jfloat vx,jfloat vy) {
    if(auto *h=Get(e,token))h->Touch(action,x,y,vx,vy);
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_hover(JNIEnv *e,jclass,jlong token,jboolean active,jfloat x,jfloat y) {
    if(auto *h=Get(e,token))h->Hover(active,x,y);
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_fieldFocus(JNIEnv *e,jclass,jlong token,jint id,jboolean focused) {
    auto *h=Get(e,token);if(!h)return;h->IndexApplication();
    auto *w=h->Node(id);
    if(!w||(!dynamic_cast<Field *>(w)&&!dynamic_cast<TextBox *>(w)))return;
    ++h->dispatchDepth;
    if(focused)h->SetFocusTo(w);else if(h->focused==w)h->SetFocusTo(nullptr);
    --h->dispatchDepth;h->retired.clear();h->Invalidate();
}
extern "C" JNIEXPORT jboolean JNICALL Java_dev_micula_Native_wheel(JNIEnv *e,jclass,jlong token,jfloat x,jfloat y,jfloat notches,jboolean shift) {
    if(auto *h=Get(e,token)) {
        const bool previous=platform::InputShift();
        platform::InputShift()=shift;
        const bool handled=h->Wheel(x,y,notches);
        platform::InputShift()=previous;
        return handled;
    }
    return false;
}
extern "C" JNIEXPORT jlong JNICALL Java_dev_micula_Native_edit(JNIEnv *e,jclass,jlong token,jint id,jlong revision,jstring body,jint anchor,jint caret,jfloat x,jfloat y,jfloat extent,jfloat line,jboolean commit) {
    auto *h=Get(e,token);if(!h)return revision;
    auto *field=dynamic_cast<TextBox *>(h->Node(id));if(!field)return revision;
    // A layout/selection callback may arrive after C++ rebuilt the text but
    // before Android received it. It must not overwrite the new logical place.
    if(jlong(field->revision)!=revision)return revision;
    ++h->dispatchDepth;
    if(body&&!field->readOnly)field->SetText(android::String(e,body));
    const auto &positions=field->Indices();
    field->anchor=positions.WideAt(anchor);field->caret=positions.WideAt(caret);
    if(std::isfinite(x)&&std::isfinite(y)){field->scroll=x;field->scrollY=y;}
    if(std::isfinite(extent)&&extent>0&&std::isfinite(line)&&line>0){
        field->nativeExtent=extent;field->nativeLine=line;field->nativeMetrics=true;
    }
    if(commit)field->Commit();
    const auto acceptedRevision=jlong(field->revision);
    --h->dispatchDepth;h->retired.clear();
    return acceptedRevision;
}
extern "C" JNIEXPORT jboolean JNICALL Java_dev_micula_Native_key(JNIEnv *e,jclass,jlong token,jint key) {
    auto *h=Get(e,token);if(!h)return false;
    bool handled=false;++h->dispatchDepth;
    if(key==int(VK_ESCAPE)) {
        std::function<Layer *(Widget *)> top=[&](Widget *w)->Layer *{for(auto it=w->children.rbegin();it!=w->children.rend();++it)if((*it)->visible)if(auto *l=top(it->get()))return l;return w->AsLayer();};
        if(auto *l=top(h->content.get()))handled=l->Escape();
        if(!handled)for(auto &[id,w]:h->nodes)if(auto *nav=dynamic_cast<NavigationView *>(w)) {
            if(SeenInTree(nav)&&nav->pane->open&&nav->pane->style!=PaneStyle::Fixed&&nav->pane->style!=PaneStyle::Minimal) {
                nav->pane->SetOpen(false);handled=true;break;
            }
        }
    } else if(h->focused) {
        handled=h->focused->OnKey(key);
        if(!handled&&(key==int(VK_RETURN)||key==int(VK_SPACE))) {h->focused->OnActivate();handled=true;}
    }
    --h->dispatchDepth;h->retired.clear();h->Invalidate();return handled;
}
extern "C" JNIEXPORT jdoubleArray JNICALL Java_dev_micula_Native_events(JNIEnv *e,jclass,jlong token) {
    auto *h=Get(e,token);if(!h)return nullptr;
    auto out=e->NewDoubleArray(static_cast<jsize>(h->events.size()));
    if(out)e->SetDoubleArrayRegion(out,0,static_cast<jsize>(h->events.size()),h->events.data());
    h->events.clear();return out;
}
extern "C" JNIEXPORT jfloatArray JNICALL Java_dev_micula_Native_bounds(JNIEnv *e,jclass,jlong token,jint id) {
    auto *h=Get(e,token);if(!h)return nullptr;h->IndexApplication();
    auto *w=h->Node(id);
    if(!w&&h->application){auto out=e->NewFloatArray(9);return out;}
    if(!w){Node(e,h,id);return nullptr;}
    auto r=w->placed?w->drawn:w->rect;const auto o=h->OriginOf(w);auto clip=w->VisibleArea();
    const bool seen=SeenInTree(w);
    float values[]={r.left+o.x,r.top+o.y,r.right+o.x,r.bottom+o.y,
        clip.left+o.x,clip.top+o.y,clip.right+o.x,clip.bottom+o.y,seen?1.0f:0.0f};
    auto out=e->NewFloatArray(9);if(out)e->SetFloatArrayRegion(out,0,9,values);return out;
}
extern "C" JNIEXPORT jdoubleArray JNICALL Java_dev_micula_Native_semantics(JNIEnv *e,jclass,jlong token) {
    auto *h=Get(e,token);if(!h)return nullptr;std::vector<double> values;
    // SideNav rows are semantic items, not child Widgets. Export them explicitly.
    for(auto &[id,action]:h->navActions) {
        auto *pane=action.nav->pane;
        if(!SeenInTree(pane))continue;
        RectF box;bool selected=false;
        if(action.index<0) {if(!pane->ShowsToggle())continue;box=pane->ToggleBox();}
        else {
            Widget::Item item;
            if(!pane->AccessibleItem(action.index,item)||!item.onscreen)continue;
            box=item.box;selected=item.selected;
        }
        const auto clip=pane->VisibleArea();const auto origin=h->OriginOf(pane);
        box={std::max(box.left,clip.left),std::max(box.top,clip.top),std::min(box.right,clip.right),std::min(box.bottom,clip.bottom)};
        if(box.right<=box.left||box.bottom<=box.top)continue;
        values.insert(values.end(),{double(id),double(action.index<0?UIA_ButtonControlTypeId:UIA_ListItemControlTypeId),
            box.left+origin.x,box.top+origin.y,box.right+origin.x,box.bottom+origin.y,
            action.nav->enabled&&pane->enabled?1.0:0.0,1.0,-1.0,selected?1.0:0.0});
    }
    std::vector<int> ids;
    for(auto &[id,w]:h->nodes) ids.push_back(id);
    std::sort(ids.begin(),ids.end());
    for(auto id:ids) { auto *w=h->nodes.at(id);
        if(!SeenInTree(w)||dynamic_cast<Field *>(w)||dynamic_cast<TextBox *>(w)||!w->AccessibleControlElement())continue;
        if(!w->AccessibleLabel()&&!w->Focusable())continue;
        auto r=w->placed?w->drawn:w->rect;auto o=h->OriginOf(w);auto clip=w->VisibleArea();
        r={std::max(r.left,clip.left),std::max(r.top,clip.top),std::min(r.right,clip.right),std::min(r.bottom,clip.bottom)};
        if(r.right<=r.left||r.bottom<=r.top)continue;
        double value=0;float v=0,min=0,max=0,step=0;
        if(w->AccessibleRange(v,min,max,step))value=v;
        values.insert(values.end(),{double(id),double(w->AccessibleType()),r.left+o.x,r.top+o.y,r.right+o.x,r.bottom+o.y,
            w->enabled?1.0:0.0,w->AccessibleActionable()?1.0:0.0,double(w->AccessibleToggle()),value});
    }
    auto out=e->NewDoubleArray(static_cast<jsize>(values.size()));if(out)e->SetDoubleArrayRegion(out,0,static_cast<jsize>(values.size()),values.data());return out;
}
extern "C" JNIEXPORT jstring JNICALL Java_dev_micula_Native_label(JNIEnv *e,jclass,jlong token,jint id) {
    auto *h=Get(e,token);if(!h)return nullptr;
    if(auto it=h->navActions.find(id);it!=h->navActions.end())return android::String(e,it->second.label);
    auto *w=Node(e,h,id);if(!w)return nullptr;
    return android::String(e,w->AccessibleLabel()?w->AccessibleLabel():L"");
}
extern "C" JNIEXPORT void JNICALL Java_dev_micula_Native_activate(JNIEnv *e,jclass,jlong token,jint id) {
    auto *h=Get(e,token);if(!h)return;
    if(auto it=h->navActions.find(id);it!=h->navActions.end()) {
        auto *nav=it->second.nav;auto *pane=nav->pane;
        if(!nav->enabled||!pane->enabled||!SeenInTree(pane))return;
        ++h->dispatchDepth;h->SetFocusTo(pane);
        if(it->second.index<0)pane->Toggle();else pane->AccessibleSelect(it->second.index);
        --h->dispatchDepth;h->retired.clear();h->Invalidate();return;
    }
    auto *w=Node(e,h,id);if(!w||!w->enabled)return;
    ++h->dispatchDepth;h->SetFocusTo(w);w->OnActivate();--h->dispatchDepth;h->retired.clear();h->Invalidate();
}
extern "C" JNIEXPORT jint JNICALL Java_dev_micula_Native_hitField(JNIEnv *e,jclass,jlong token,jfloat x,jfloat y) {
    auto *h=Get(e,token);if(!h)return 0;
    auto *hit=h->HitTest(x,y);
    if(auto *field=dynamic_cast<Field *>(hit))return field->id;
    if(auto *field=dynamic_cast<TextBox *>(hit))return field->nativeId;
    return 0;
}
