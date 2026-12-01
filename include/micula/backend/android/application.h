#pragma once
#include "window.h"
#include <map>
#include <string>

namespace micula::android {
struct Environment {
    std::string filesDir,cacheDir,resourceDir,locale;
};
// A C++ application supplies a tree and lifecycle; Android keeps its UI loop.
struct Application {
    virtual ~Application()=default;
    virtual void Build(Surface &,const Environment &)=0;
    virtual void Tick(float){}
    virtual bool WantsFrame()const{return false;}
    virtual void Resume(){}
    virtual void Pause(){}
    virtual void Close(){}
};
using ApplicationFactory=std::function<std::unique_ptr<Application>()>;
inline auto &Applications(){static std::map<std::string,ApplicationFactory> factories;return factories;}
inline bool RegisterApplication(std::string name,ApplicationFactory factory) {
    return Applications().emplace(std::move(name),std::move(factory)).second;
}
} // namespace micula::android
