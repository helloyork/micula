#pragma once
#include "painter.h"
#include "../../view.h"
#include "../../dispatch.h"
#include <functional>
#include <memory>
#include <vector>

namespace micula {
inline double MonotonicSeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

#include "../layer.inc"

struct Timer {
    struct State { bool active=false; std::uint64_t due=0; std::function<void()> fn; };
    std::shared_ptr<State> state = std::make_shared<State>();
    Timer()=default;
    Timer(const Timer &)=delete;
    Timer &operator=(const Timer &)=delete;
    ~Timer() { Stop(); }
    void Start(Surface *, unsigned ms, std::function<void()> fn);
    void Stop() { state->active=false; state->fn={}; }
};

struct Surface {
    std::unique_ptr<View> content;
    Fonts fonts;
    Palette pal=MakePalette(DarkTheme());
    bool layoutDirty=true, showFocusRing=false, tearingDown=false;
    bool layerCleanupPending=false;
    int dispatchDepth=0;
    std::vector<std::unique_ptr<Widget>> retired;
    Widget *focused=nullptr, *capture=nullptr, *hovered=nullptr;
    Widget *pan=nullptr;
    float pointerX=0, pointerY=0, downX=0, downY=0, lastX=0,lastY=0;
    float clientW=0,clientH=0,slop=8;
    bool panning=false, dirty=true, hoverActive=false;
    std::vector<std::weak_ptr<Timer::State>> timers;
    DispatchQueue dispatch;
    bool resumed=true;
    Surface() { EnsureContent(); }
    virtual ~Surface() { dispatch.Close();tearingDown=true; content.reset(); }
    bool Ready() const { return true; }
    bool Active() const { return resumed; }
    bool Visible() const { return resumed; }
    bool CaretVisible() const { return true; }
    void Invalidate() { dirty=true; }
    void TipChanged() {}
    View *EnsureContent() { if (!content) { content=std::make_unique<View>(); content->host=this; } return content.get(); }
    void ReloadTheme() { pal=MakePalette(DarkTheme()); Invalidate(); }
    bool Animating() const { return content && content->Animating(); }
    virtual bool AnimationWanted() const { return false; }
    virtual void OnTick(float) {}
    PointF OriginOf(const Widget *) const;
    Widget *HitTest(float,float);
    Widget *HitTestIn(Widget *,float,float,bool for_hover = false);
    Layer *LeavingLayer();
    Layer *TopLayer() const {
        std::function<Layer *(Widget *)> find=[&](Widget *w)->Layer *{
            if(!w||!w->visible)return nullptr;
            for(auto it=w->children.rbegin();it!=w->children.rend();++it)
                if(auto *layer=find(it->get()))return layer;
            return w->AsLayer();
        };
        return find(content.get());
    }
    Layer *LeavingIn(Widget *);
    void DropGoneLayers();
    void DropGoneIn(Widget *);
    void DismissIn(Widget *);
    void CollectTab(Widget *, std::vector<Widget *> &);
    bool SetHover(Widget *, Widget *);
    bool SendMove(Widget *, float, float, Widget *);
    void RefreshHover() {
        Widget *over=hoverActive && !capture && !panning ? HitTest(pointerX,pointerY) : nullptr;
        hovered=over;
        if(content)SetHover(content.get(),over);
    }
    void Hover(bool active,float x,float y) {
        ++dispatchDepth;
        hoverActive=active && !capture && !panning;
        if(hoverActive){pointerX=x;pointerY=y;}
        RefreshHover();
        if(hoverActive && content)SendMove(content.get(),x,y,hovered);
        --dispatchDepth;retired.clear();Invalidate();
    }
    void SetFocusTo(Widget *w) {
        if (w==focused) return;
        if (focused) { focused->focus=false; focused->OnBlur(); }
        focused=w;
        if (focused) { focused->focus=true; focused->OnFocus(); }
    }
    bool Wheel(float x,float y,float notches) {
        if(!std::isfinite(notches) || notches==0 || capture || panning)return false;
        ++dispatchDepth;
        pointerX=x;pointerY=y;
        bool handled=false;
        // Start at the visual hit (including popup layers), then bubble to the
        // nearest ancestor which accepts the wheel, just as the Windows host does.
        for(Widget *w=HitTest(x,y);w;w=w->parent) {
            const auto at=Local(w,x,y);
            if(w->OnWheel(at.x,at.y,notches)){handled=true;break;}
        }
        --dispatchDepth;retired.clear();RefreshHover();Invalidate();return handled;
    }
    void CancelCapture() {
        Widget *old=capture; capture=nullptr;
        if (old) { old->pressed=false; old->OnRelease(); }
    }
    void ArrangeTree() {
        content->rect=Rect(0,0,clientW,clientH);
        ArrangeSubtree(content.get(),fonts);
        if (!content->placed) PlaceSubtree(content.get());
        layoutDirty=false;
    }
    PointF Local(Widget *w,float x,float y) const {
        const auto o=OriginOf(w);
        const auto r=w->placed?w->drawn:w->rect;
        return Point(x-o.x-(r.left-w->rect.left),y-o.y-(r.top-w->rect.top));
    }
    void Touch(int action,float x,float y,float vx=0,float vy=0) {
        ++dispatchDepth;
        pointerX=x; pointerY=y;
        if (action==0) {
            CancelCapture();
            hoverActive=false;RefreshHover();
            downX=lastX=x; downY=lastY=y; panning=false; pan=nullptr;
            capture=HitTest(x,y);
            if (capture) {
                for (Widget *at=capture;at;at=at->parent) if (at->Pans()) { pan=at; break; }
                if (capture->Focusable()) SetFocusTo(capture);
                else {
                    auto *top=TopLayer();
                    if(!top||!top->Holds(capture)||(top->blurOnBlankPress&&top->Holds(focused)))
                        SetFocusTo(nullptr);
                }
                capture->pressed=true;
                const auto p=Local(capture,x,y); capture->OnPress(p.x,p.y);
            }
        } else if (action==1) {
            if (!panning && pan && (!capture || !capture->Dragging()) &&
                std::hypot(x-downX,y-downY)>slop) { CancelCapture(); panning=true; }
            if (panning) pan->PanMove(x-lastX,y-lastY);
            else if (capture) {
                const auto p=Local(capture,x,y);
                capture->pressed=capture->Covers(p.x,p.y);
                capture->OnDrag(p.x,p.y);
            }
            lastX=x; lastY=y;
        } else {
            if (panning && pan) pan->PanRelease(action==3?0:vx,action==3?0:vy);
            Widget *old=capture; capture=nullptr;
            if (old) {
                const auto p=Local(old,x,y);
                const bool click=action==2 && old->enabled && old->Covers(p.x,p.y);
                old->pressed=false;
                old->OnRelease();
                if (click) old->OnClick();
            }
            pan=nullptr; panning=false;
        }
        --dispatchDepth;
        retired.clear(); Invalidate();
    }
    int Frame(float dt) {
        ++dispatchDepth;
        dispatch.Drain();
        const auto now=TickMilliseconds();
        // A timer may replace itself while firing, and callbacks may add timers.
        const auto pending=timers;
        for (const auto &weak:pending) if (auto s=weak.lock()) {
            if (s->active && s->due<=now) { auto fn=s->fn; s->active=false; if (fn) fn(); }
        }
        if (layoutDirty) ArrangeTree();
        RefreshHover();
        content->Tick((std::min)(dt,.05f)); OnTick(dt);
        DropGoneLayers();
        // Layout glides and layer transitions can change the hit under a still pen.
        RefreshHover();
        --dispatchDepth; retired.clear();
        int delay=Animating()||AnimationWanted()||layoutDirty||layerCleanupPending?16:-1;
        timers.erase(std::remove_if(timers.begin(),timers.end(),[](auto &t){return t.expired();}),timers.end());
        for (const auto &weak:timers) if (auto s=weak.lock()) if (s->active) {
            const int left=static_cast<int>((std::min)(std::uint64_t(60000),s->due>now?s->due-now:1));
            delay=delay<0?left:(std::min)(delay,left);
        }
        return delay;
    }
};

inline void Timer::Start(Surface *s,unsigned ms,std::function<void()> fn) {
    Stop();
    if (!s) return;
    state->due=TickMilliseconds()+ms; state->fn=std::move(fn); state->active=true;
    bool found=false;
    for (auto &weak:s->timers) if (weak.lock()==state) {found=true;break;}
    if (!found) s->timers.emplace_back(state);
    s->Invalidate();
}

#include "../pointer_tree.inc"
#include "../tree_host.inc"

inline void StartAnimation(Surface *s) { if (s) s->Invalidate(); }

inline void PaintTree(const Painter &p,Widget *w,float ox,float oy) {
    if (!w->visible) return;
    const auto r=w->placed?w->drawn:w->rect;
    const int saved=p.Save();
    p.Origin(ox+r.left-w->rect.left,oy+r.top-w->rect.top);
    const float opacity=w->opacity*(w->AsLayer()?w->AsLayer()->Arrival():1);
    if (opacity<1) p.PushOpacity(opacity);
    w->Paint(p);
    if (w->Clips()) p.PushClip(w->ClipBox(),w->ClipCorners());
    for (auto &c:w->children) PaintTree(p,c.get(),ox+r.left,oy+r.top);
    if (w->Clips()) p.PopClip();
    if (opacity<1) p.PopClip();
    p.Restore(saved);
}
} // namespace micula
