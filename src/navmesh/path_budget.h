#pragma once
#include <algorithm>

namespace goldnav {
// Pending agent records are queue entries. A new goal replaces its predecessor.
struct PathBudget
{
    double limit=2, spent=0, peak=0, total=0, wait=0, longest=0, start=0;
    unsigned jobs=0, deferred=0, maximum=0, paths=0;
    void Begin(double ms)
    {
        limit=ms;
        spent=0;
        deferred=0;
    }
    static double Priority(int base, bool pursuit, double queued, double now)
    {
        // 100 ms of waiting offsets ten priority levels.
        return base+(pursuit ? 20 : 0)+(queued>=0 ? std::max(0.,now-queued)*0.1 : 0);
    }
    bool Admit(double& queued,double now)
    {
        if (limit>0 && spent>=limit)
        {
            if (queued<0) queued=now;
            maximum=std::max(maximum,++deferred);
            return false;
        }
        const double delay=queued>=0 ? now-queued : 0;
        wait+=delay;
        longest=std::max(longest,delay);
        queued=-1;
        ++jobs;
        return true;
    }
    void Charge(double ms,unsigned count)
    {
        spent+=ms;
        total+=ms;
        peak=std::max(peak,spent);
        paths+=count;
    }
};
}
