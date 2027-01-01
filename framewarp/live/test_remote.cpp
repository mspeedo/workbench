#include "remote.h"
#include <cassert>
using namespace fw_live;
int main(int argc,char** argv) {
    assert(argc==2);
    HANDLE mapping=OpenFileMappingA(FILE_MAP_ALL_ACCESS,FALSE,argv[1]);
    assert(mapping);
    auto b=static_cast<remote::Bus*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(remote::Bus)));
    assert(b && b->command==1);
    HMODULE host=GetModuleHandleW(nullptr);
    generation=7;
    remote::consume(host,*b,6);
    assert(!b->success && !active.module);
    b->digest[0]^=1;
    b->command=1;
    remote::consume(host,*b,7);
    assert(!b->success && status.load()==Result::verification && !active.module);
    b->digest[0]^=1;
    b->expected[0]^=1;
    b->command=1;
    remote::consume(host,*b,7);
    assert(!b->success && status.load()==Result::verification && !active.module);
    b->expected[0]^=1;
    b->command=1;
    remote::consume(host,*b,7);
    assert(b->success && active.module && !strcmp(active.api.commit,b->expected));
    b->command=2;
    remote::consume(host,*b,7);
    assert(b->success && !active.module && previous.module);
    discard(previous);
    UnmapViewOfFile(b);
    CloseHandle(mapping);
    puts("Remote handoff, integrity, authorization and rollback passed");
}
