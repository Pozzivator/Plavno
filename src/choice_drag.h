// Pure pointer gesture used by tabs and segmented controls. A hover-only pass cannot consume release.
#pragma once
#include <math.h>
struct ChoiceDrag { bool active, dragging; int start; float x; };
static int choice_drag_update(ChoiceDrag* s,int pressed,bool down,bool released,bool cancelled,float x,int under,bool inside,bool dry=false) {
    if(dry) return -1;
    if(cancelled) { s->active=s->dragging=false; return -1; }
    if(pressed>=0) { s->active=true; s->dragging=false; s->start=pressed; s->x=x; }
    if(!s->active) return -1;
    if((down||released) && fabsf(x-s->x)>6.f) s->dragging=true;
    if(released) {
        int result=inside && (s->dragging || under==s->start)?under:-1;
        s->active=s->dragging=false; return result;
    }
    if(!down) s->active=s->dragging=false;
    return -1;
}
