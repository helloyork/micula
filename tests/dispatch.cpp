#include <micula/dispatch.h>
#include <atomic>
#include <cstdio>
#include <thread>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL: %s\n",#x);return 1;}}while(0)
int main(){
    micula::DispatchQueue q;
    auto target=q.Destination();
    std::atomic<int> wakes{0};int calls=0;
    q.SetWake([&]{++wakes;});
    std::thread worker([&]{for(int i=0;i<100;i++)target.Post([&]{++calls;});});worker.join();
    CHECK(calls==0&&wakes==100);q.Drain();CHECK(calls==100);
    target.Post([&]{++calls;target.Post([&]{++calls;});});
    q.Drain();CHECK(calls==101);q.Drain();CHECK(calls==102);
    target.Post([&]{q.Close();});target.Post([&]{++calls;});q.Drain();
    CHECK(calls==102&&!target.Post([&]{++calls;}));
    q.Reset();target=q.Destination();
    target.Post([&]{q.Reset();});target.Post([&]{++calls;});q.Drain();
    CHECK(calls==102&&!target.Post([]{}));
    CHECK(q.Destination().Post([&]{++calls;}));q.Drain();CHECK(calls==103);
    micula::DispatchQueue::Target stale;
    {micula::DispatchQueue other;stale=other.Destination();}
    CHECK(!stale.Post([]{}));
    std::puts("PASS: cross-thread wake/dispatch, deferred reentrancy, closed and expired targets");
}
