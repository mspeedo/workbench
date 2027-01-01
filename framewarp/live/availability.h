#pragma once
#include "../s2_camera.h"

// Pure UI decisions. A checked preference can be unavailable for this session.
// Never use these states to rewrite settings or to authorize native hooks.
namespace r2w::features {
enum class Kind { Ready, Needs, Detecting, Unsupported, Fallback, Waiting, Restart };

struct Availability {
    Kind kind = Kind::Ready;
    const char* reason = nullptr;
    bool blocked() const {
        return kind==Kind::Needs || kind==Kind::Unsupported || kind==Kind::Detecting;
    }
    Availability require(bool ok, const char* why) const {
        return blocked() || ok ? *this : Availability{Kind::Needs,why};
    }
    // Children inherit hard failures. A fallback still supports its children.
    Availability child(bool enabled, const char* why) const {
        if (blocked()) return *this;
        if (!enabled) return {Kind::Needs,why};
        if (kind==Kind::Restart) return {Kind::Needs,reason};
        return {};
    }
};

inline Availability native_hook(Availability parent, bool verified, bool checked, bool installed, const char* why) {
    if (parent.blocked()) return parent;
    if (!verified) return {Kind::Unsupported,"No verified native profile for this Cyberpunk build."};
    if (!checked) return {Kind::Detecting,"Checking the native game hooks."};
    if (!installed) return {Kind::Unsupported,why};
    return {};
}

inline Availability stalker_camera(Availability parent, unsigned state, bool requested, bool armed, bool pvr) {
    if (parent.blocked()) return parent;
    switch (state) {
    case s2cam::Absent: return {Kind::Unsupported,"No camera signature matched this game build."};
    case s2cam::Ambiguous: return {Kind::Unsupported,"Multiple camera signatures matched. The hook was skipped."};
    case s2cam::Unsupported: return {Kind::Unsupported,"Camera function validation failed for this game build."};
    case s2cam::Failed: return {Kind::Unsupported,"Could not install the camera hook. Check for conflicting add-ons."};
    case s2cam::Idle:
        // The first enable starts detection. Never disable the switch before that.
        if (!requested) return {};
        if (armed) return {Kind::Detecting,"Checking the game camera."};
        return {Kind::Waiting,"Waiting for FrameWarp and the foreground game."};
    case s2cam::Listening:
        if (!pvr) return {Kind::Fallback,"Using the camera view hook because the earlier rotation hook is unavailable."};
        return {};
    default: return {Kind::Unsupported,"Unknown camera hook state."};
    }
}

inline Availability reticle(Availability parent, bool installed, bool configured, bool requested,
                             bool matched, int shader) {
    if (parent.blocked()) return parent;
    if (!configured) return {Kind::Unsupported,"The active engine has no reticle rules for this game."};
    if (!installed) return {Kind::Restart,"Enable this option and restart the game to register the draw callbacks."};
    if (requested && shader<0) return {Kind::Fallback,"The new shaders were rejected. Using the previous pair or native rendering."};
    if (requested && !matched) return {Kind::Waiting,"No matching pipeline seen yet. Try aiming with a supported sight."};
    return {};
}
} // namespace r2w::features
