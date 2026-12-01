#pragma once
#include <jni.h>
#include <algorithm>
#include "../../platform.h"
#include <vector>

namespace micula::android {
inline JavaVM *vm = nullptr;
struct ThreadEnv {
    JNIEnv *env=nullptr;bool attached=false;
    ThreadEnv(){
        if(vm&&vm->GetEnv(reinterpret_cast<void **>(&env),JNI_VERSION_1_6)==JNI_EDETACHED)
            attached=vm->AttachCurrentThread(&env,nullptr)==JNI_OK;
    }
    ~ThreadEnv(){if(attached)vm->DetachCurrentThread();}
};
struct WakeView {
    jweak view=nullptr;jmethodID wake=nullptr;
    WakeView(JNIEnv *e,jobject owner){
        view=e->NewWeakGlobalRef(owner);
        auto cls=e->GetObjectClass(owner);wake=e->GetMethodID(cls,"postInvalidate","()V");e->DeleteLocalRef(cls);
    }
    ~WakeView(){ThreadEnv e;if(e.env&&view)e.env->DeleteWeakGlobalRef(view);}
    void operator()()const{
        ThreadEnv e;if(!e.env)return;
        jobject owner=e.env->NewLocalRef(view);
        if(owner){e.env->CallVoidMethod(owner,wake);e.env->DeleteLocalRef(owner);}
    }
};
inline jclass canvasClass = nullptr;
inline JNIEnv *Env() {
    JNIEnv *env = nullptr;
    return vm && vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) == JNI_OK ? env : nullptr;
}
// wchar_t is UTF-16 on Windows and UTF-32 on Android/Linux. JNI always uses
// UTF-16; never reinterpret a wstring as jchar storage.
inline jstring String(JNIEnv *env, const std::wstring &s) {
    std::vector<jchar> out;
    for (std::uint32_t cp : s) {
        if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
        if (cp > 0xffff) {
            cp -= 0x10000;
            out.push_back(static_cast<jchar>(0xd800 + (cp >> 10)));
            out.push_back(static_cast<jchar>(0xdc00 + (cp & 1023)));
        } else out.push_back(static_cast<jchar>(cp));
    }
    return env->NewString(out.data(), static_cast<jsize>(out.size()));
}
inline std::wstring String(JNIEnv *env, jstring s) {
    if (!s) return {};
    const jchar *p = env->GetStringChars(s, nullptr);
    if (!p) return {};
    const jsize n = env->GetStringLength(s);
    std::wstring out;
    for (jsize i = 0; i < n; ++i) {
        std::uint32_t cp = p[i];
        if (cp >= 0xd800 && cp <= 0xdbff && i + 1 < n && p[i+1] >= 0xdc00 && p[i+1] <= 0xdfff)
            cp = 0x10000 + ((cp - 0xd800) << 10) + (p[++i] - 0xdc00);
        else if (cp >= 0xd800 && cp <= 0xdfff) cp = 0xfffd;
        out.push_back(static_cast<wchar_t>(cp));
    }
    env->ReleaseStringChars(s, p);
    return out;
}
inline jint Color(const ColorF &c) {
    auto byte = [](float x) { return static_cast<std::uint32_t>(std::clamp(x, 0.0f, 1.0f) * 255 + .5f); };
    return static_cast<jint>((byte(c.a) << 24) | (byte(c.r) << 16) | (byte(c.g) << 8) | byte(c.b));
}
struct Methods {
    jmethodID save, restore, origin, rotate, scale, clip, pop, opacity;
    jmethodID fill, round, ellipse, line, arc, panel, text, measure, nativeView,nativeText;
    bool Init(JNIEnv *e, jclass cls) {
        canvasClass = static_cast<jclass>(e->NewGlobalRef(cls));
        save = e->GetMethodID(cls, "save", "()I");
        restore = e->GetMethodID(cls, "restore", "(I)V");
        origin = e->GetMethodID(cls, "origin", "(FF)V");
        rotate = e->GetMethodID(cls, "rotate", "(FFF)V");
        scale = e->GetMethodID(cls, "scale", "(FFFF)V");
        clip = e->GetMethodID(cls, "clip", "(FFFFFFFF)V");
        pop = e->GetMethodID(cls, "pop", "()V");
        opacity = e->GetMethodID(cls, "opacity", "(F)V");
        fill = e->GetMethodID(cls, "fill", "(FFFFI)V");
        round = e->GetMethodID(cls, "round", "(FFFFFIF)V");
        ellipse = e->GetMethodID(cls, "ellipse", "(FFFFIF)V");
        line = e->GetMethodID(cls, "line", "(FFFFIF)V");
        arc = e->GetMethodID(cls, "arc", "(FFFFFIF)V");
        panel = e->GetMethodID(cls, "panel", "(FFFFFFFFIIIF)V");
        text = e->GetMethodID(cls, "text", "(Ljava/lang/String;FFFFFIZLjava/lang/String;Ljava/lang/String;II)F");
        measure = e->GetStaticMethodID(cls, "measure", "(Ljava/lang/String;FIZLjava/lang/String;Ljava/lang/String;FZ)F");
        nativeView = e->GetMethodID(cls, "nativeView", "(I)V");
        nativeText = e->GetMethodID(cls,"nativeText","(IJLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[I[F)V");
        return !e->ExceptionCheck();
    }
};
inline Methods methods;
inline float Measure(const TextFormat &fmt, const std::wstring &s, float width, bool wrap) {
    auto *e = Env();
    if (!e || !canvasClass) return 0;
    jstring text = String(e, s), family = String(e, fmt.family), file = String(e, fmt.file);
    const float result = e->CallStaticFloatMethod(canvasClass, methods.measure, text, fmt.size,
        fmt.weight, static_cast<jboolean>(fmt.italic), family, file, width, static_cast<jboolean>(wrap));
    e->DeleteLocalRef(text); e->DeleteLocalRef(family); e->DeleteLocalRef(file);
    return result;
}
} // namespace micula::android
