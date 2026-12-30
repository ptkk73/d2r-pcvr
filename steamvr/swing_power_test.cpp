// Swing power: the damage a hand speed gives, the limits of its settings, and the melee engine's measure of that speed.
#include "swing_power.h"
#include "melee_contact.h"
#include <cstdio>
#include <cstdlib>
using namespace framevr;using namespace framevr::melee;
static void Check(bool ok,const char* why){if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
static bool Near(float a,float b,float e=.001f){return std::fabs(a-b)<e;}
// A blade held in the hand, its tip .7 m out along the hand's yaw.
struct Swing {
    Engine engine;Sample sample;Sweep sweep;float yaw=0;double dt=.02;
    Swing(){sample.minWeaponSpeed=1.5f;sample.active=true;sample.epoch=1;sample.equipment=1;sample.unitsPerMetre=4;
        sample.hand.p={-.4f,1,-.4f};Pose();Rest();}
    void Pose(){sample.hand.q=math::Yaw(yaw);sample.blade={sample.hand.p,sample.hand.p+math::Rotate(sample.hand.q,{0,0,-.7f}),.04f};
        sample.thrustAxis=math::Rotate(sample.hand.q,{0,0,-1});}
    bool Step(Vec move,float turn=0){sample.time+=dt;sample.hand.p=sample.hand.p+move;yaw+=turn;Pose();return engine.Step(sample,sweep);}
    void Rest(){for(int i=0;i<20;++i)Step({});}
};
int main(){
    using namespace framevr::swingpower;
    const Curve c=Normalize({});
    {   // The curve.
        Check(Factor(0,false,c)==.5f&&Factor(2,false,c)==.5f,"2 m/s or slower lands half");
        Check(Near(Factor(3,false,c),.75f)&&Near(Factor(4,false,c),1),"half way up at 3, whole at 4");
        Check(Near(Factor(5,false,c),1.075f)&&Near(Factor(6,false,c),1.15f)&&Near(Factor(15,false,c),1.15f),"15% more at 6, never above");
        Check(Near(Factor(1.5f,true,c),.5f)&&Near(Factor(3,true,c),1)&&Near(Factor(4.5f,true,c),1.15f),"a stab needs three quarters of the speed");
        for(bool stab:{false,true}){float last=0;for(float v=0;v<8;v+=.05f){const float f=Factor(v,stab,c);Check(f>=last,"faster never lands lighter");last=f;}}
        Check(Factor(NAN,false,c)==1&&Factor(-1,false,c)==1,"an unreadable speed is whole");
    }
    {   // Whatever the ini holds.
        const Curve crossed=Normalize({9,3,1,.5f,1.15f});
        Check(crossed.slow<crossed.full&&crossed.full<crossed.hard,"the speeds always rise");
        const Curve bad=Normalize({NAN,NAN,NAN,NAN,NAN});
        Check(bad.slow==2&&bad.full==4&&bad.hard==6&&bad.weak==.5f&&bad.strong==1.15f,"unreadable values: the defaults");
        const Curve wild=Normalize({2,4,6,-3,40});Check(wild.weak==Lowest&&wild.strong==Highest,"the damage stays in its range");
        Check(Bounded(90)==Highest&&Bounded(-1)==Lowest&&Bounded(NAN)==1&&Bounded(1)==1,"another player's power too");
        Check(Sweep{}.power==1&&!Sample{}.swingPower,"off unless set: every swing is whole");
    }
    for(const double rate:{50.,72.,90.,120.,144.}) {   // the hand's speed, at each headset rate
        for(const float speed:{2.f,4.f,6.f}) {
            Swing s;s.dt=1/rate;s.Rest();bool hit=false;
            for(int i=0;i<int(rate*.2);++i)hit=s.Step({float(speed*s.dt),0,0})||hit;
            Check(hit&&Near(s.sweep.handSpeed,speed,.05f),"a steady swing reads its hand's speed");
        }
        {   // a turn of the wrist: the blade is fast, the hand is not
            Swing s;s.dt=1/rate;s.Rest();bool hit=false;
            for(int i=0;i<int(rate*.15);++i)hit=s.Step({},float(10*s.dt))||hit;
            Check(hit&&s.sweep.speed>5&&s.sweep.handSpeed<.1f,"a wrist flick is a fast blade and a still hand");
        }
    }
    {   // Tracking jitter: 3 mm to and fro at 120 Hz adds .36 m/s frame to frame, a third of that over 20 ms.
        Swing s;s.dt=1/120.;s.Rest();
        for(int i=0;i<24;++i)s.Step({float(2*s.dt)+(i%2?.003f:-.003f),0,0});
        Check(s.sweep.handSpeed<2.2f,"jitter does not make a slow swing hard");
    }
    {   // The follow-through: a hard swing the hand is already slowing in counts by its best speed; an old one does not.
        Swing s;for(int i=0;i<5;++i)s.Step({.1f,0,0});
        Check(s.Step({.04f,0,0})&&Near(s.sweep.handSpeed,5,.05f),"5 m/s a moment ago");
        for(int i=0;i<10;++i)s.Step({.04f,0,0});
        Check(Near(s.sweep.handSpeed,2,.05f),"0.2 s later only the slow hand counts");
    }
    std::puts("swing power: the curve, stabs, limits, and the hand's speed at 50-144 Hz, wrist flicks, jitter and follow-through passed");
}
