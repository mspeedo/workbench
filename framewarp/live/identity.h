#pragma once
#include <stdint.h>

// Borrowed by the DLL for one call. Only fixed-width values cross the boundary.
enum { FW_INDEXED=1, FW_REPORTED=2, FW_REFERENCE=4, FW_MOTION=8,
       FW_AUTO=16, FW_S2_MANUAL=32, FW_S2_DELAY=64 };
enum { FW_GENERIC=0, FW_CYBERPUNK=1, FW_STALKER=2 };
typedef struct FWObservation {
    uint64_t frame, stream;
    uint32_t token, slot, count, flags, profile;
    int64_t marker, previous;
    float input[2], camera[2];
} FWObservation;
typedef struct FWAxis {
    float last, error_now, error_old;
    uint32_t votes, delayed;
} FWAxis;
typedef struct FWHistory {
    uint64_t frame, stream, group;
    uint32_t token, slot, count, flags, profile, motion;
    int64_t marker;
    FWAxis axis[2];
} FWHistory;
typedef struct FWDecision {
    uint64_t group;
    uint32_t source, original, learned, applied;
} FWDecision;
