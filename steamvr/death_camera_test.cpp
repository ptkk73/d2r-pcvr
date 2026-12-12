#include "death_camera.h"
#include <cassert>
#include <cstdio>
using namespace framevr;using namespace deathcam;
int main(){
 Camera c;Target t{1,1000,42,{10,0,-10}};const math::Quat head{0,0,0,1};
 c.Step(1,1000,{0,0,0},head,0,1.7f,1,2.1f,t);
 assert(c.active&&c.height==1.7f);
 for(uint64_t at=1010;at<5000;at+=10){t.at=at;c.Step(1,at,{99,0,99},head,0,1.7f,1,2.1f,t);assert(c.height<=2.1f);}
 assert(c.anchor==math::Vec{});assert(c.height>2);assert(c.yaw<-.7f&&c.pitch<0);
 const float prior=c.yaw;t.position={-10,0,-10};t.at=5010;
 c.Step(1,5010,{},head,0,1.7f,1,2.1f,t);assert(std::abs(c.yaw-prior)<=.101f);
 // An abrupt lower ceiling is obeyed immediately, not eased through.
 c.Step(1,5020,{},head,0,1.7f,1,1.4f,t);assert(c.height<=1.4f);
 assert(!Fresh(t,2,5020)&&!Fresh(t,1,6000)&&!Fresh(t,1,4900));
 const auto yaw=c.yaw;c.Step(1,6000,{},head,0,1.7f,1,1.4f,{});assert(c.yaw==yaw);
 c.Reset();assert(!c.active);
 c.Step(2,7000,{5,3,7},head,1,1.7f,1,10,{});
 assert(c.session==2&&c.anchor==math::Vec( {5,3,7})&&c.yaw==1);
 for(uint64_t at=7010;at<12000;at+=10)c.Step(2,at,{5,3,7},head,1,1.7f,1,10,{});
 assert(c.height<=3&&c.height>2.9f);
 // The viewer may freely turn their head relative to the captured neutral pose.
 Camera d;const auto initial=math::Yaw(.6f);
 const auto base=d.Step(1,1000,{},initial,.6f,1.7f,1,3,{});
 assert(std::fabs(math::Heading(math::Multiply(base,math::Yaw(.8f)))-.8f)<.001f);
 std::puts("Death camera: rise, ceiling clamps, tracking rate, stale targets, reset and head freedom passed");
}
