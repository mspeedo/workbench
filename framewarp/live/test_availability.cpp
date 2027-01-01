#include "availability.h"
#include <cassert>

int main() {
    using namespace r2w;
    using namespace r2w::features;
    const Availability ready{};
    const auto off=ready.child(false,"Enable enhancements.");
    assert(off.blocked() && off.kind==Kind::Needs);
    assert(!ready.require(true,"OK").blocked());
    assert(ready.require(false,"Missing prerequisite").blocked());
    assert(native_hook(off,true,false,false,"look").kind==Kind::Needs);
    assert(native_hook(ready,false,false,false,"look").kind==Kind::Unsupported);
    assert(native_hook(ready,true,false,false,"look").kind==Kind::Detecting);
    const auto draw=native_hook(ready,true,true,true,"camera");
    const auto look=native_hook(ready,true,true,false,"look");
    assert(look.blocked() && !draw.blocked());
    assert(!draw.child(true,"Draw Ahead").blocked());
    assert(draw.child(false,"Draw Ahead").blocked());
    assert(native_hook(draw.child(true,"Draw Ahead"),true,true,false,"planes").blocked());

    // Idle must permit the initial click. Losing focus must not lock it out.
    assert(!stalker_camera(ready,s2cam::Idle,false,false,false).blocked());
    assert(stalker_camera(ready,s2cam::Idle,true,false,false).kind==Kind::Waiting);
    assert(stalker_camera(ready,s2cam::Idle,true,true,false).blocked());
    for (unsigned i=s2cam::Absent; i<=s2cam::Failed; ++i) {
        const auto failed=stalker_camera(ready,i,true,true,false);
        assert(failed.kind==Kind::Unsupported && failed.child(true,"Draw Ahead").blocked());
        assert(stalker_camera(off,i,true,true,false).kind==Kind::Needs);
        assert(reticle(ready,true,true,true,true,1).kind==Kind::Ready);
    }
    const auto fallback=stalker_camera(ready,s2cam::Listening,true,true,false);
    assert(fallback.kind==Kind::Fallback && !fallback.child(true,"Draw Ahead").blocked());
    assert(stalker_camera(ready,s2cam::Listening,true,true,true).kind==Kind::Ready);

    // Registration at startup, shader failure and hot reload are separate states.
    auto restart=reticle(ready,false,true,false,false,0);
    assert(!restart.blocked() && restart.child(true,"Reticle").blocked());
    assert(reticle(ready,true,true,true,false,0).kind==Kind::Waiting);
    assert(reticle(ready,true,true,true,true,-1).kind==Kind::Fallback);
    assert(reticle(ready,true,false,true,true,1).blocked());
    assert(!reticle(ready,true,true,true,true,1).blocked());
}
