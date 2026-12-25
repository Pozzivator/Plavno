// Pure follower clock/drift logic, shared with the standalone tests.
#pragma once
#include <math.h>
struct RoomSyncAction { double position; bool seek, change_pause, paused; };
static RoomSyncAction room_sync_action(double base,double received,double now,bool host_paused,double current,double duration,bool paused,double last_seek) {
    double target=base+(host_paused?0.0:fmax(0.0,now-received));
    if(duration>0) target=fmin(target,fmax(0.0,duration-.3));
    target=fmax(0.0,target);
    return {target,fabs(current-target)>.65 && now-last_seek>1.1,paused!=host_paused,host_paused};
}
