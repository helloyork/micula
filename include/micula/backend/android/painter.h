#pragma once
#include "../../theme.h"
#include <algorithm>
#include "jni.h"

namespace micula {
struct Painter {
    jobject canvas = nullptr; // borrowed for this JNI call, UI thread only
    const Fonts *font = nullptr;
    const Palette *pal = nullptr;
    void NativeView(int id) const { android::Env()->CallVoidMethod(canvas,android::methods.nativeView,id); }
    int Save() const { return android::Env()->CallIntMethod(canvas, android::methods.save); }
    void Restore(int state) const { android::Env()->CallVoidMethod(canvas, android::methods.restore, state); }
    void Origin(float x, float y) const { android::Env()->CallVoidMethod(canvas, android::methods.origin, x, y); }
    void Rotate(float degrees, float x, float y) const { android::Env()->CallVoidMethod(canvas, android::methods.rotate, degrees, x, y); }
    void Scale(float x, float y, float cx, float cy) const { android::Env()->CallVoidMethod(canvas, android::methods.scale, x, y, cx, cy); }
    void PushClip(const RectF &r, Corners c = {}) const {
        android::Env()->CallVoidMethod(canvas, android::methods.clip, r.left,r.top,r.right,r.bottom,
            c.r[0],c.r[1],c.r[2],c.r[3]);
    }
    void PopClip() const { android::Env()->CallVoidMethod(canvas, android::methods.pop); }
    void PushOpacity(float opacity) const { android::Env()->CallVoidMethod(canvas, android::methods.opacity, opacity); }
    void Fill(const RectF &r, const ColorF &c) const {
        android::Env()->CallVoidMethod(canvas, android::methods.fill, r.left,r.top,r.right,r.bottom,android::Color(c));
    }
    void FillRound(const RectF &r, float radius, const ColorF &c) const {
        android::Env()->CallVoidMethod(canvas, android::methods.round, r.left,r.top,r.right,r.bottom,radius,android::Color(c),0.0f);
    }
    void StrokeRound(const RectF &r, float radius, const ColorF &c, float w = 1) const {
        android::Env()->CallVoidMethod(canvas, android::methods.round, r.left+w/2,r.top+w/2,r.right-w/2,r.bottom-w/2,
            (std::max)(0.0f,radius-w/2),android::Color(c),w);
    }
    void FillEllipse(float x,float y,float rx,float ry,const ColorF &c) const {
        android::Env()->CallVoidMethod(canvas,android::methods.ellipse,x,y,rx,ry,android::Color(c),0.0f);
    }
    void StrokeEllipse(float x,float y,float rx,float ry,const ColorF &c,float w=1) const {
        android::Env()->CallVoidMethod(canvas,android::methods.ellipse,x,y,rx,ry,android::Color(c),w);
    }
    void Line(float x,float y,float x1,float y1,const ColorF &c,float w=1) const {
        android::Env()->CallVoidMethod(canvas,android::methods.line,x,y,x1,y1,android::Color(c),w);
    }
    void Arc(float x,float y,float r,float start,float sweep,const ColorF &c,float w) const {
        android::Env()->CallVoidMethod(canvas,android::methods.arc,x,y,r,start,sweep,android::Color(c),w);
    }
    void Panel(const RectF &r,const Corners &k,const ColorF &fill,const ColorF &border=Rgba(0,0,0,0),
               unsigned edges=edge::kAll,float w=1) const {
        android::Env()->CallVoidMethod(canvas,android::methods.panel,r.left,r.top,r.right,r.bottom,
            k.r[0],k.r[1],k.r[2],k.r[3],android::Color(fill),android::Color(border),static_cast<int>(edges),w);
    }
    void Shadow(const RectF &r,float radius,float opacity=1,float reach=14,float drop=4,int layers=12,float strength=.11f) const {
        for (int i=layers;i>=1;--i) {
            float e=reach*i/layers, a=float(layers-i+1)/layers;
            FillRound({r.left-e,r.top-e+drop,r.right+e,r.bottom+e+drop},radius+e,Rgb(0,strength*opacity*a*a*3/layers));
        }
    }
    float DrawText(const std::wstring &s,const RectF &r,TextFormat *fmt,const ColorF &c,int mode) const {
        if (!fmt || s.empty()) return 0;
        auto *e=android::Env();
        jstring str=android::String(e,s), family=android::String(e,fmt->family), file=android::String(e,fmt->file);
        float h=e->CallFloatMethod(canvas,android::methods.text,str,r.left,r.top,r.right,r.bottom,
            fmt->size,fmt->weight,static_cast<jboolean>(fmt->italic),family,file,android::Color(c),mode);
        e->DeleteLocalRef(str); e->DeleteLocalRef(family); e->DeleteLocalRef(file);
        return h;
    }
    void Text(const std::wstring &s,const RectF &r,TextFormat *fmt,const ColorF &c) const { DrawText(s,r,fmt,c,0); }
    void Text(const Glyph &g,const RectF &r,TextFormat *fmt,const ColorF &c) const {
        if (!g.empty()) Text(std::wstring(g.Code()),r,fmt,c);
    }
    float TextWrapped(const std::wstring &s,const RectF &r,TextFormat *fmt,const ColorF &c,bool measureOnly=false,bool clip=false) const {
        if (measureOnly) return font->WrappedHeight(fmt,s,r.right-r.left);
        if (clip) PushClip(r);
        float h=DrawText(s,r,fmt,c,1);
        if (clip) PopClip();
        return h;
    }
    float TextWrappedCentred(const std::wstring &s,const RectF &r,TextFormat *fmt,const ColorF &c) const {
        PushClip(r); float h=DrawText(s,r,fmt,c,2); PopClip(); return h;
    }
    float MeasureWidth(const std::wstring &s,TextFormat *fmt) const { return font->Measure(fmt,s); }
    float MeasureWidth(const Glyph &g,TextFormat *fmt) const { return g.empty()?0:font->Measure(fmt,std::wstring(g.Code())); }
};
} // namespace micula
