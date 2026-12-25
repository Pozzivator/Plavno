#include "../src/player_bar_layout.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(){
 const float widths[]={880,900,1024,1100,1280,1440,1920,2560,3840};
 const float heights[]={580,720,820,1080,2160};
 for(float w:widths)for(float h:heights){auto a=player_bar_layout(w,h);assert(a.button_x==20);assert(a.button_size==52);assert(a.x>=a.button_x+a.button_size+12);assert(a.x+a.w<=w-19.9f);assert(a.w<=1060);assert(fabs((a.y+a.h*.5f)-(a.button_y+a.button_size*.5f))<.001f);assert(fabs(h-(a.y+a.h)-16)<.001f);}
 puts("PASS: 45 window sizes; left corner, common centerline, 12+ px gap, player within window");
}
