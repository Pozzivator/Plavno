#include "../src/room_sync_logic.h"
#include <assert.h>
#include <stdio.h>
int main() {
 auto a=room_sync_action(30,100,102,false,32,200,false,0);
 assert(fabs(a.position-32)<.001 && !a.seek && !a.change_pause);
 a=room_sync_action(30,100,102,false,10,200,false,0); assert(a.seek && a.position==32);
 a=room_sync_action(30,100,102,true,30,200,false,0); assert(!a.seek && a.change_pause && a.paused && a.position==30);
 a=room_sync_action(30,100,102,false,32,200,true,0); assert(a.change_pause && !a.paused);
 a=room_sync_action(150,100,102,false,1,200,false,101.5); assert(!a.seek);
 a=room_sync_action(199,100,103,false,199,200,false,0); assert(a.position<200);
 a=room_sync_action(20,100,105,true,25,200,true,0); assert(a.seek && a.position==20);
 puts("PASS: clock advance, drift correction, pause, resume, seek cooldown, duration clamp, backward seek");
}