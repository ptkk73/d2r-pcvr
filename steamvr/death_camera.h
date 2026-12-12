#pragma once
#include "frame_math.h"
#include <cstdint>

namespace framevr::deathcam {
using namespace math;
struct Target {uint64_t session=0,at=0;uint32_t id=UINT32_MAX;Vec position{};};
inline bool Fresh(const Target& t,uint64_t session,uint64_t now) {
    return session&&t.session==session&&t.id!=UINT32_MAX&&now>=t.at&&now-t.at<=500&&
        std::isfinite(t.position.x+t.position.y+t.position.z);
}
inline float Approach(float from,float to,float rate,float dt) {
    return from+std::clamp(to-from,-rate*dt,rate*dt);
}
// All distances in render units. The anchor follows the settling corpse: tracking
// turns toward the killer, never chases it through walls or into another room.
struct Camera {
    uint64_t session=0,at=0,corpseAt=0;Vec anchor{};Quat neutral{0,0,0,1};
    float height=0,yaw=0,pitch=0;bool active=false,following=false;
    void Reset(){*this={};}
    Quat Step(uint64_t s,uint64_t now,Vec corpse,Quat head,float heading,
              float standing,float upm,float ceiling,const Target& target) {
        if(!active||session!=s) {
            Reset();active=true;session=s;at=now;anchor=corpse;neutral=head;
            height=std::min(standing,ceiling-corpse.y);yaw=heading;
            pitch=std::asin(std::clamp(Rotate(head,{0,0,-1}).y,-1.f,1.f));
        }
        const float dt=float(std::min<uint64_t>(now>=at?now-at:0,100))*.001f;at=now;
        // Follow the current body anchor as the death animation settles instead
        // of retaining the position from the first death frame.
        const float settle=1.f-std::exp(-5.f*dt);
        anchor=anchor+(corpse-anchor)*settle;
        const float limit=ceiling-anchor.y;
        height=std::min(limit,Approach(height,std::min(4.5f*upm,limit),2.f*upm,dt));
        const Vec eye=anchor+Vec{0,height,0};
        // Rise and look straight down at the corpse, hold briefly, then track.
        if(!following&&std::abs(height-std::min(4.5f*upm,limit))<.05f*upm&&
           std::abs(pitch+1.55f)<.05f) {
            if(!corpseAt)corpseAt=now;
            following=now>=corpseAt&&now-corpseAt>=450;
        }
        float wantYaw=yaw,wantPitch=-1.55f;
        if(following&&Fresh(target,s,now)) {
            const Vec d=target.position+Vec{0,.8f*upm,0}-eye;
            const float horizontal=std::hypot(d.x,d.z);
            if(horizontal>.1f*upm)wantYaw=std::atan2(-d.x,-d.z);
            wantPitch=std::clamp(std::atan2(d.y,std::max(horizontal,.1f*upm)),-1.05f,.25f);
        }
        const float ease=1.f-std::exp(-1.5f*dt);
        yaw+=std::clamp(std::remainder(wantYaw-yaw,6.2831853f)*ease,-.7f*dt,.7f*dt);
        if(following) pitch+=std::clamp((wantPitch-pitch)*ease,-.6f*dt,.6f*dt);
        else pitch=Approach(pitch,wantPitch,2.f,dt);
        const Quat tilt{std::sin(pitch*.5f),0,0,std::cos(pitch*.5f)};
        return Multiply(Multiply(Yaw(yaw),tilt),Conjugate(neutral));
    }
};
}
