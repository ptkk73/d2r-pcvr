#pragma once
#include <algorithm>
#include <cmath>

// Swing power (experimental; ptkk73, 2026-12-30: "weak slice is half the dmg but hard slice even +15%"): the
// speed of the hand decides how hard a landed swing hits, on top of the attack cycle, so light left-right wiping no
// longer earns full hits. The hand and not the blade's tip: a long weapon's tip is fast from a turn of the wrist alone,
// a dagger's never is. The speed is the fastest the hand moved in the swing just before the contact
// (melee_contact.h Sweep::handSpeed). A damage share like weapon heft's, multiplied into the same scaling; life and
// mana steal follow it. [gameplay] swing_power (VR Settings > Controls > Experimental), off by default: then every
// swing's power is 1 and nothing changes.
namespace framevr::swingpower {
// The least and the most a swing's power may be, whatever the ini or another player's game says.
inline constexpr float Lowest=.1f,Highest=1.5f;
// A stab's hand is slower than a slash's: its speeds are this share of the ones below.
inline constexpr float StabSpeeds=.75f;
// Hand speeds (m/s) and the damage at each: weak at slow or less, whole at full, strong at hard or more, sliding evenly
// in between. [gameplay] swing_power_slow, _full, _hard (m/s), _weak_pct and _strong_pct.
struct Curve {float slow=2,full=4,hard=6,weak=.5f,strong=1.15f;};
// A curve that always rises, from whatever the ini holds.
inline Curve Normalize(Curve c) {
    const Curve d;
    const auto known=[](float v,float fallback){return std::isfinite(v)?v:fallback;};
    c.slow=std::clamp(known(c.slow,d.slow),0.f,15.f);
    c.full=std::clamp(known(c.full,d.full),c.slow+.1f,16.f);
    c.hard=std::clamp(known(c.hard,d.hard),c.full+.1f,20.f);
    c.weak=std::clamp(known(c.weak,d.weak),Lowest,1.f);
    c.strong=std::clamp(known(c.strong,d.strong),1.f,Highest);
    return c;
}
// A swing's damage multiplier. c: normalized. An unreadable speed is whole.
inline float Factor(float handSpeed,bool stab,const Curve& c) {
    if(!std::isfinite(handSpeed)||handSpeed<0)return 1;
    const float k=stab?StabSpeeds:1.f,slow=c.slow*k,full=c.full*k,hard=c.hard*k;
    if(handSpeed<=slow)return c.weak;
    if(handSpeed>=hard)return c.strong;
    if(handSpeed<full)return c.weak+(1-c.weak)*(handSpeed-slow)/(full-slow);
    return 1+(c.strong-1)*(handSpeed-full)/(hard-full);
}
// A power that came from outside this function (another player's game): never outside the range, whole when unreadable.
inline float Bounded(float power) {return std::isfinite(power)?std::clamp(power,Lowest,Highest):1.f;}
}
