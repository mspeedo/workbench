#pragma once
#include "src/cp_native.h"
#include <cassert>
namespace sight_tests {
inline void test(){
    assert(!r2w::cp_native::solve({},r2w::cp_fit::baseline).ok);
    assert(r2w::cp_fit::half(0x3c00)==1.f);
}
}
