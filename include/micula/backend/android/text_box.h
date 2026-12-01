#pragma once
#include "window.h"
#include "field_frame.h"
#include "../text_indices.h"
#include <functional>
#include <vector>
#include <cwctype>

namespace micula {
enum class Validation { Acceptable,Intermediate,Invalid };
enum class Refusal { Character,Length,Lines,Invalid };
enum class TextMode { SingleLine,Multiline,RichText };
struct Run {size_t at=0,len=0;Font font;bool hasColor=false;ColorF color{};bool underline=false;};

// C++ owns text/runs/selection/scroll. Android supplies shaping, native selection,
// clipboard and IME; no parallel set of app-side Kotlin controls is required.
struct TextBox : Widget {
    std::wstring text,placeholder,clearLabel=L"Clear";
    size_t caret=0,anchor=0,lines=3,maxLength=0,maxLines=0;
    float scroll=0,scrollY=0,lineSpacing=1,preferredX=-1;
    bool readOnly=false,showAccentUnderline=true,pathField=false,showClearButton=false;
    // Independent of multiline: explicit newlines remain when word wrapping is off.
    bool wordWrap=true;
    TextMode mode=TextMode::SingleLine;
    Font font;
    std::vector<Run> runs;
    std::function<bool(wchar_t)> filter;
    std::function<Validation(const std::wstring&)> validate;
    std::function<void(const std::wstring&)> onChange,onCommit;
    std::function<void(Refusal)> onRefused;
    std::function<std::vector<Run>(const std::wstring&)> formatRuns;
    int nativeId=0;
    std::uint64_t revision=1;
    mutable std::uint64_t sentRevision=0;
    mutable std::uint64_t indexRevision=0;
    mutable detail::Utf16Indices indices;
    mutable std::uint64_t estimateRevision=0;
    mutable float estimateWidth=0,estimatedExtent=0;
    const detail::Utf16Indices &Indices()const{
        if(indexRevision!=revision){indices.Build(text);indexRevision=revision;}
        return indices;
    }
    float nativeLine=0,nativeExtent=0;
    bool nativeMetrics=false;
    bool scrollToBottom=false;
    TextBox()=default;
    explicit TextBox(std::wstring value){SetTextRaw(value);}
    bool Focusable()const override{return true;}
    int AccessibleType()const override{return UIA_EditControlTypeId;}
    bool AccessibleWritable()const override{return !readOnly;}
    const wchar_t *AccessibleName()const override{return placeholder.empty()?nullptr:placeholder.c_str();}
    TextFormat *TextFont(const Fonts &f)const{return font.TextFormat(f);}
    void Dirty(){++revision;nativeMetrics=false;Invalidate();}
    float LineH()const{
        if(nativeLine>0)return nativeLine;
        return (font.Empty()?14.f:font.Get()->size)*1.3f*lineSpacing;
    }
    float MaxScrollY()const {
        if(mode==TextMode::SingleLine)return 0;
        float extent=nativeExtent;
        if(!nativeMetrics&&(!wordWrap||(surface()&&Width(rect)>24))){
            const auto width=wordWrap?Width(rect)-24:-1.f;
            if(estimateRevision!=revision||estimateWidth!=width){
                estimatedExtent=wordWrap?surface()->fonts.WrappedHeight(TextFont(surface()->fonts),text,width)*lineSpacing:
                    float(1+std::count(text.begin(),text.end(),L'\n'))*LineH();
                estimateRevision=revision;estimateWidth=width;
            }
            extent=estimatedExtent;
        }
        return std::max(0.f,extent-std::max(0.f,Height(rect)-8));
    }
    void ScrollTo(float y){const float end=MaxScrollY();scrollToBottom=y>=end-.5f;scrollY=std::clamp(y,0.f,end);Invalidate();}
    void BarNumbers(){scrollY=std::clamp(scrollY,0.f,MaxScrollY());}
    void SetMode(TextMode value){mode=value;Dirty();InvalidateLayout();}
    void SetLines(size_t value){lines=value;InvalidateLayout();}
    void SetLineSpacing(float value){lineSpacing=value;Dirty();InvalidateLayout();}
    void SetFont(const Font &value){font=value;Dirty();InvalidateLayout();}
    void SetReadOnly(bool value){readOnly=value;Dirty();}
    void SetWordWrap(bool value){if(wordWrap!=value){wordWrap=value;Dirty();InvalidateLayout();}}
    void SetRuns(std::vector<Run> value){runs=std::move(value);++revision;Invalidate();}
    bool HasSelection()const{return caret!=anchor;}
    void SetTextRaw(const std::wstring &value){
        text=value;caret=anchor=text.size();
        if(formatRuns)runs=formatRuns(text);
        Dirty();
    }
    std::wstring Admitted(const std::wstring &value)const {
        std::wstring result;size_t line=1;
        for(auto c:value){
            if(filter&&!filter(c))continue;
            if(mode==TextMode::SingleLine&&(c==L'\r'||c==L'\n'))continue;
            if(maxLength&&result.size()>=maxLength)break;
            if(c==L'\n'&&maxLines&&++line>maxLines)break;
            result+=c;
        }
        return result;
    }
    void SetText(const std::wstring &value){
        auto accepted=Admitted(value);
        if(accepted==text)return;
        SetTextRaw(accepted);if(onChange)onChange(text);
    }
    void Clear(){SetText(L"");}
    void Commit(){if(onCommit)onCommit(text);}
    micula::Want Measure(const Room &room)const override {
        return {Axis::Fill(),Axis::Fixed(mode==TextMode::SingleLine?room.spec->controlH:LineH()*float(lines)+8)};
    }
    static int Utf16At(const std::wstring &value,size_t at){
        int out=0;for(size_t i=0;i<std::min(at,value.size());++i)out+=unsigned(value[i])>0xffff?2:1;return out;
    }
    static size_t WideAt(const std::wstring &value,int at){
        size_t i=0;int units=0;
        while(i<value.size()){int n=unsigned(value[i])>0xffff?2:1;if(units+n>at)break;units+=n;++i;}return i;
    }
    void Paint(const Painter &p)override {
        if(!nativeId)return;
        android::PaintTextFieldFrame(p,*this,showAccentUnderline);
        auto *e=android::Env();if(!e)return;
        const auto *f=TextFont(*p.font);
        const auto &positions=Indices();
        const bool changed=sentRevision!=revision;
        auto body=changed?android::String(e,text):nullptr;
        auto hint=android::String(e,placeholder),family=android::String(e,f->family),file=android::String(e,f->file);
        std::vector<jint> styles;
        if(changed)for(const auto &r:runs){
            if(r.at>=text.size())continue;
            const auto end=r.at+std::min(r.len,text.size()-r.at);
            styles.insert(styles.end(),{positions.Utf16At(r.at),positions.Utf16At(end),r.hasColor?1:0,
                android::Color(r.color),r.font.Empty()?0:r.font.Get()->weight,r.underline?1:0});
        }
        auto ranges=e->NewIntArray(styles.size());
        if(!styles.empty())e->SetIntArrayRegion(ranges,0,styles.size(),styles.data());
        const jfloat values[]={f->size,lineSpacing,scroll,scrollY,float(positions.Utf16At(anchor)),float(positions.Utf16At(caret)),
            float(mode==TextMode::SingleLine?0:1),float(readOnly),float(enabled),float(p.pal->dark),float(f->weight),float(showAccentUnderline),float(scrollToBottom),float(wordWrap)};
        auto state=e->NewFloatArray(14);e->SetFloatArrayRegion(state,0,14,values);
        e->CallVoidMethod(p.canvas,android::methods.nativeText,nativeId,jlong(revision),body,hint,family,file,ranges,state);
        sentRevision=revision;
        scrollToBottom=false;
        if(body)e->DeleteLocalRef(body);e->DeleteLocalRef(hint);e->DeleteLocalRef(family);e->DeleteLocalRef(file);
        e->DeleteLocalRef(ranges);e->DeleteLocalRef(state);
    }
};
} // namespace micula
