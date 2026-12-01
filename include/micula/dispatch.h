#pragma once
#include <deque>
#include <functional>
#include <memory>
#include <mutex>

namespace micula {
// A weak destination may cross threads; the queue and its callbacks stay owned
// by the UI lifetime. The wake hook must be thread-safe and must not run Drain.
class DispatchQueue {
    struct State {
        std::mutex mutex;
        bool open=true;
        std::deque<std::function<void()>> tasks;
        std::function<void()> wake;
    };
    std::shared_ptr<State> state=std::make_shared<State>();
public:
    class Target {
        friend class DispatchQueue;
        std::weak_ptr<State> state;
        explicit Target(const std::shared_ptr<State>& s):state(s){}
    public:
        Target()=default;
        bool Post(std::function<void()> fn) const {
            auto s=state.lock();if(!s)return false;
            std::function<void()> wake;
            {std::lock_guard<std::mutex> lock(s->mutex);
             if(!s->open)return false;
             s->tasks.push_back(std::move(fn));wake=s->wake;}
            if(wake)wake();return true;
        }
    };
    DispatchQueue()=default;
    DispatchQueue(const DispatchQueue&)=delete;
    DispatchQueue& operator=(const DispatchQueue&)=delete;
    ~DispatchQueue(){Close();}
    void Reset(){Close();state=std::make_shared<State>();}
    Target Destination()const{return Target(state);}
    void SetWake(std::function<void()> wake) {
        bool pending=false;
        {std::lock_guard<std::mutex> lock(state->mutex);
         if(!state->open)return;
         state->wake=wake;pending=!state->tasks.empty();}
        if(pending&&wake)wake();
    }
    void Drain() {
        const auto draining=state;
        std::deque<std::function<void()>> tasks;
        {std::lock_guard<std::mutex> lock(draining->mutex);tasks.swap(draining->tasks);}
        for(auto &fn:tasks) {
            {std::lock_guard<std::mutex> lock(draining->mutex);if(!draining->open)break;}
            if(fn)fn();
        }
    }
    void Close() {
        std::deque<std::function<void()>> discarded;
        {std::lock_guard<std::mutex> lock(state->mutex);
         state->open=false;state->wake={};discarded.swap(state->tasks);}
    }
};
inline bool Post(const DispatchQueue::Target &target,std::function<void()> fn) {
    return target.Post(std::move(fn));
}
} // namespace micula
