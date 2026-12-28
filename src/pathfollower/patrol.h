#pragma once
#include "core/gn_math.h"
#include <vector>

namespace goldnav {
struct Patrol
{
    struct Stop { Vec3 feet; float wait; };
    std::vector<Stop> stops;
    int index = 0, direction = 1, mode = 0;
    bool paused = false, waiting = false;
    float remaining = 0;

    enum Step { Hold, Move, Done };
    void Arrive()
    {
        waiting = true;
        remaining = stops[index].wait;
    }
    Step Tick(float dt)
    {
        if (paused) return Hold;
        if (!waiting) return Move;
        remaining -= dt;
        if (remaining > 0) return Hold;
        waiting = false;
        const int count = static_cast<int>(stops.size());
        int next = index + direction;
        if (next < 0 || next >= count)
        {
            if (!mode) return Done;
            if (mode == 1 || count == 1) next = 0;
            else { direction = -direction; next = index + direction; }
        }
        index = next;
        return Move;
    }
};
}
