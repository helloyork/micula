#include <micula/backend/text_indices.h>
#include <string>
#include <cstdio>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL: %s\n",#x);return 1;}}while(0)
int main(){
    micula::detail::Utf16Indices index;
    index.Build(std::u32string(U"A\U0001F600\u4e2d\U00010400Z"));
    CHECK(index.Utf16At(0)==0&&index.Utf16At(2)==3&&index.Utf16At(4)==6);
    CHECK(index.Utf16At(500)==7);
    CHECK(index.WideAt(2)==1&&index.WideAt(3)==2&&index.WideAt(5)==3);
    CHECK(index.WideAt(-1)==0&&index.WideAt(500)==5);
    std::u32string log;
    for(int i=0;i<2000;++i)log+=U"\u4e2d\u6587 \U0001F600 styled log\r\n";
    index.Build(log);
    for(std::size_t i=0;i<=log.size();++i)CHECK(index.WideAt(index.Utf16At(i))==i);
    index.Build(std::u32string(U"\U0001F600"));CHECK(index.Utf16At(2)==2&&index.WideAt(1)==0);
    index.Build(std::u32string());CHECK(index.Utf16At(100)==0&&index.WideAt(100)==0);
    std::puts("PASS: Unicode/emoji boundaries, 2000-row indices and text replacement");
}
