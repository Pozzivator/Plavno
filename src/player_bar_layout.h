// Shared, platform-independent geometry. The social button never covers the player.
#pragma once
struct PlayerBarLayout { float x,y,w,h,button_x,button_y,button_size; };
static PlayerBarLayout player_bar_layout(float width,float height,float appear=1.f){
    const float left=84.f,right=20.f,h=76.f,margin=16.f,size=52.f;
    float available=width-left-right,w=available<1060.f?available:1060.f;
    if(w<1.f)w=1.f;
    float x=(width-w)*.5f;if(x<left)x=left;
    float y=height-margin-h;
    return {x,y+(1.f-appear)*(h+40.f),w,h,20.f,y+(h-size)*.5f,size};
}
