// Размеры стандартных hull'ов GoldSource (см. gHullMins/gHullMaxs в движке и
// pm_shared.c в HLSDK). Движок знает только эти четыре размера — см. nav_types.h.
#pragma once

namespace goldnav
{
    constexpr float kHullPointHalfWidth = 0.0f;
    constexpr float kHullPointHeight = 0.0f;

    constexpr float kHullDuckingHalfWidth = 16.0f;   // 32x32x36 (head_hull)
    constexpr float kHullDuckingHeight = 36.0f;

    constexpr float kHullStandingHalfWidth = 16.0f;  // 32x32x72 (human_hull)
    constexpr float kHullStandingHeight = 72.0f;

    constexpr float kHullLargeHalfWidth = 32.0f;     // 64x64x64 (large_hull)
    constexpr float kHullLargeHeight = 64.0f;

    // Player models pivot at the hull center. Preserve custom foot offsets for other NPCs.
    constexpr float PostureMinZ(float standingMin, bool crouched)
    {
        return crouched && standingMin == -kHullStandingHeight / 2
            ? -kHullDuckingHeight / 2 : standingMin;
    }

    // A cancelled move may have to remain crouched under a low ceiling.
    inline bool WantCrouch(bool crouched, bool moving, bool standingClear, bool duckClear)
    {
        return !standingClear && (crouched || (moving && duckClear));
    }

    constexpr float kDefaultStepHeight = 18.0f;      // sv_stepsize по умолчанию
}
