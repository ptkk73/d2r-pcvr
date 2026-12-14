#pragma once
// The boss kill moment ([gameplay] boss_kill_moment, on by default; ini only).
// On the killing blow against an act boss (Andariel, Duriel, Mephisto, Diablo,
// Baal) or an uber, the world goes quiet for about a second and a half: the
// game's sound is turned down and two heartbeats play over it, and the world
// drains of color while the boss keeps its own (TurnWarp::Look, the death
// screen's look in reverse). Then everything snaps back as the loot falls.
// The camera never moves and the game is never slowed.
//
// Pure: which monsters count, and the moment's strengths over time.
// vr/melee.cpp sees the death at the game's mode setter; transport.cpp plays
// the sound, turns the game down and draws the drain.
#include "frame_math.h"
#include "heartbeat.h"
#include "world_coordinates.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace framevr::bosskill {
constexpr float InS=.25f;        // the drain settles in this long after the blow
constexpr float DuckInS=.12f;    // the game's sound goes down this fast
constexpr float HoldS=1.15f;     // held to here, then
constexpr float EndS=1.5f;       // snapped back by here: the loot is on the floor
constexpr float Drain=.85f;      // how gray the world goes (1: no color at all)
constexpr float Duck=.35f;       // the game's sound at the quietest (x its own level)
constexpr float BeatLeadS=.1f;   // the first beat this long after the blow
constexpr float BeatBpm=88;      // the two beats this far apart (60/88 s)
constexpr float PoolM=1.9f,PoolUpM=1.2f;   // the boss's own colors: a soft circle this wide round it, its centre this high
constexpr uint64_t AgainMs=10000;          // the same boss never twice within this

// MonStats rows: the five act bosses carry the primeevil flag (combat::ActBoss).
// The ubers and Diablo Clone do not all carry it, so their rows are named:
// ubermephisto 704, uberdiablo 705, uberizual 706, uberandariel (Lilith) 707,
// uberduriel 708, uberbaal 709, diabloclone 333.
inline bool Uber(uint32_t classId) {return (classId>=704&&classId<=709)||classId==333;}
inline bool Boss(uint32_t classId,bool primeEvil) {return primeEvil||Uber(classId);}

inline float Smooth(float x) {x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);}
// 0 before the blow, up over `in` seconds, 1 until HoldS, down to 0 at EndS.
inline float Envelope(float seconds,float in) {
    if(!std::isfinite(seconds)||seconds<0||seconds>=EndS)return 0;
    const float rise=in>0?Smooth(seconds/in):1.f;
    const float fall=seconds<=HoldS?1.f:1-Smooth((seconds-HoldS)/(EndS-HoldS));
    return std::min(rise,fall);
}
// The world's drain (TurnWarp::Look's amount.x) and the game's volume (its
// own level x this) `seconds` after the blow.
inline float DrainAt(float seconds) {return Drain*Envelope(seconds,InS);}
inline float VolumeAt(float seconds) {return 1-(1-Duck)*Envelope(seconds,DuckInS);}
inline bool Active(float seconds) {return std::isfinite(seconds)&&seconds>=0&&seconds<EndS;}
// The heartbeats play in the turned-down sound: louder by as much, up to the
// heartbeat's own cap (heartbeat::Gain's 4).
inline float BeatVolume(float volume) {
    if(!std::isfinite(volume)||!(volume>0))return 0;
    return std::min(4.f,volume/Duck);
}

// What plays at the blow: a short silence, then two beats of the heartbeat's
// own sound at its loudest step, one period of BeatBpm apart. volume: the
// heartbeat's % x the game's Master x Combat volume; 0 or no source: nothing.
inline std::vector<int16_t> Beats(const heartbeat::Pcm& source,float volume) {
    heartbeat::Tuning t;t.volume=BeatVolume(volume);t.bpmMin=t.bpmMax=BeatBpm;
    if(!(t.volume>0)||source.rate<=0||source.channels<1)return {};
    const auto beat=heartbeat::Beat(source,1,t);
    if(beat.empty())return {};
    std::vector<int16_t> out(size_t(std::lround(BeatLeadS*float(source.rate)))*size_t(source.channels),0);
    out.insert(out.end(),beat.begin(),beat.end());
    out.insert(out.end(),beat.begin(),beat.end());
    return out;
}

// Where the boss stands, in the eye's world: the server's grid place (world
// units, unsheared) on the hero's floor, its centre PoolUpM over its feet.
inline math::Vec PoolCentre(float gridX,float gridZ,float floorY,float upm) {
    return coordinates::RenderGround({gridX,0,gridZ},floorY)+math::Vec{0,PoolUpM*upm,0};
}
// A world point in an eye's picture: uv (down from the top) and its distance
// along the view. False behind the eye or with no field of view.
inline bool EyeUv(math::Vec eyeAt,math::Quat eyeTurn,math::Fov fov,math::Vec world,float& u,float& v,float& depth) {
    const auto d=math::Rotate(math::Conjugate(eyeTurn),world-eyeAt);
    const float l=std::tan(fov.left),r=std::tan(fov.right),down=std::tan(fov.down),up=std::tan(fov.up);
    if(!(r>l&&up>down)||!(d.z<-1e-3f))return false;
    depth=-d.z;u=(d.x/depth-l)/(r-l);v=(up-d.y/depth)/(up-down);
    return std::isfinite(u)&&std::isfinite(v);
}

// The shockwave at the blow (TurnWarp::Shock): a ring of light spreading from
// the boss's body over ShockS, fast at first and slowing, fading as it goes,
// the picture bent a little across its crest. Faint and quick: nothing in the
// view moves for long, and the camera never does.
constexpr float ShockS=.55f;                  // the whole wave
constexpr float ShockFromM=.4f,ShockToM=7.f;  // its radius round the boss, first and last
constexpr float ShockWidthM=.35f,ShockWidthToM=.9f;   // its half width, first and last
constexpr float ShockLight=.6f;               // the ring's light at its brightest (added to the picture)
constexpr float ShockBend=.012f;              // the bend at its crest at first (view tangent: about 0.7 degrees)
constexpr float ShockTint[3]={1.f,.9f,.72f};  // a warm white
constexpr float RumbleStrength=1.f;           // one heavy rumble in both hands at the blow
constexpr int RumbleMs=220;
constexpr float RumbleHz=50;                  // a low thud where the controller honours frequency
struct Wave {float radiusM=0,widthM=0,light=0,bend=0;};
inline Wave ShockAt(float seconds) {
    Wave w;
    if(!std::isfinite(seconds)||seconds<0||seconds>=ShockS)return w;
    const float u=seconds/ShockS,out=1-(1-u)*(1-u)*(1-u),fade=(1-u)*(1-u);
    w.radiusM=ShockFromM+(ShockToM-ShockFromM)*out;
    w.widthM=ShockWidthM+(ShockWidthToM-ShockWidthM)*out;
    w.light=ShockLight*Smooth(seconds/.05f)*fade;   // a 50 ms rise: no flash
    w.bend=ShockBend*fade;
    return w;
}

enum class Tier {Champion,Unique,SuperUnique,Boss};
struct Profile {float duration,radius,width,light,bend;};
inline Profile Style(Tier tier) {
    switch(tier) {
    case Tier::Champion:    return {.20f,.24f,.32f,.11f,0.f};
    case Tier::Unique:      return {.28f,.38f,.46f,.32f,.12f};
    case Tier::SuperUnique: return {.38f,.60f,.68f,.60f,.35f};
    default:                return {EndS,1,1,1,1};
    }
}
inline Wave EliteShockAt(float seconds,Tier tier) {
    const auto style=Style(tier);
    auto wave=ShockAt(seconds*(ShockS/style.duration));
    wave.radiusM*=style.radius;
    wave.widthM*=style.width;
    wave.light*=style.light;
    wave.bend*=style.bend;
    return wave;
}

// One moment per boss: its death is seen once (mode Death), but a hosted
// game's client copy or a replayed mode must never start a second.
class Moments {
    uint32_t last=0;uint64_t at=0;bool any=false;
public:
    bool Start(uint32_t unitId,uint64_t now) {
        if(any&&unitId==last&&now>=at&&now-at<AgainMs)return false;
        last=unitId;at=now;any=true;return true;
    }
};
}
