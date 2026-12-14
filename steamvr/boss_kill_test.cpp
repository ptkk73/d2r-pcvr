#include "boss_kill.h"
#include <cstdio>
#include <cstdlib>
using namespace framevr;
static void Check(bool b,const char* label){if(!b){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
static bool Near(float a,float b,float e=1e-4f){return std::fabs(a-b)<=e;}
int main() {
    using namespace bosskill;
    {   // Who counts: the act bosses by their flag, the ubers and Diablo Clone by row.
        Check(Boss(156,true)&&Boss(243,true)&&Boss(544,true),"act bosses (primeevil)");
        for(uint32_t id=704;id<=709;++id)Check(Boss(id,false),"every uber");
        Check(Boss(333,false),"Diablo Clone");
        Check(!Boss(0,false)&&!Boss(250,false)&&!Boss(703,false)&&!Boss(710,false),"anything else is not a boss");
    }
    {   // The grade: a boss's, none before the blow, up within InS, held, gone by EndS.
        const auto B=Tier::Boss;
        Check(GradeAt(-.1f,B)==0&&GradeAt(0,B)==0,"nothing before the blow");
        Check(GradeAt(InS*.5f,B)>0&&GradeAt(InS*.5f,B)<Saturate,"rising");
        Check(Near(GradeAt(InS,B),Saturate)&&Near(GradeAt(HoldS,B),Saturate),"held at its strength");
        Check(GradeAt((HoldS+EndS)/2,B)>0&&GradeAt((HoldS+EndS)/2,B)<Saturate,"snapping back");
        Check(GradeAt(EndS,B)==0&&GradeAt(5,B)==0,"gone as the loot falls");
        Check(GradeAt(NAN,B)==0&&!Active(NAN)&&!Active(EndS)&&Active(0)&&Active(1),"active only in the moment");
        Check(EndS<=1.6f,"short: never slows a run");
        Check(Saturate>0&&Saturate<=.5f,"a little more color, never garish");
        float was=0;for(float t=0;t<=HoldS;t+=.01f){Check(GradeAt(t,B)>=was-1e-6f,"never dips while it rises");was=GradeAt(t,B);}
    }
    {   // Tiers: bosses 100 %, super uniques 60 %, uniques 40 %, champions nothing.
        Check(Style(Tier::Boss).strength==1&&Near(Style(Tier::SuperUnique).strength,.6f)&&Near(Style(Tier::Unique).strength,.4f),"100 / 60 / 40");
        Check(!Counts(Tier::Champion)&&Counts(Tier::Unique)&&Counts(Tier::SuperUnique)&&Counts(Tier::Boss),"champions excluded");
        float peak[4]{};
        for(int k=0;k<4;++k)for(float t=0;t<2;t+=.01f)peak[k]=std::max(peak[k],GradeAt(t,Tier(k)));
        Check(peak[0]==0&&Near(peak[1],Saturate*.4f,1e-3f)&&Near(peak[2],Saturate*.6f,1e-3f)&&Near(peak[3],Saturate,1e-3f),"the grade scales with the tier");
        Check(TierShockAt(.1f,Tier::Champion).light==0&&TierShockAt(.1f,Tier::Unique).light<TierShockAt(.1f,Tier::SuperUnique).light&&
              TierShockAt(.1f,Tier::SuperUnique).light<TierShockAt(.1f,Tier::Boss).light,"the ripple too");
        Check(Near(TierShockAt(.1f,Tier::Boss).light,ShockAt(.1f).light)&&Near(TierShockAt(.1f,Tier::Boss).radiusM,ShockAt(.1f).radiusM),"a boss's ripple is the full one");
        Check(TierShockAt(.2f,Tier::Unique).radiusM<ShockAt(.2f).radiusM,"a smaller ripple for a unique");
        Check(GradeAt(Style(Tier::Unique).duration,Tier::Unique)==0&&LengthS(Tier::Unique)<LengthS(Tier::Boss)&&LengthS(Tier::Champion)==0,"shorter for lesser kills");
    }
    {   // The game's sound: down fast, back by EndS, never louder than its own.
        Check(VolumeAt(-1)==1&&VolumeAt(EndS)==1,"its own level outside the moment");
        Check(Near(VolumeAt(DuckInS),Duck)&&Near(VolumeAt(HoldS),Duck),"turned down while held");
        for(float t=0;t<2;t+=.01f)Check(VolumeAt(t)>=Duck-1e-6f&&VolumeAt(t)<=1,"within its own level and the duck");
    }
    {   // The beats: louder for the turned-down sound, capped as the heartbeat is.
        Check(Near(BeatVolume(1),1/Duck)&&BeatVolume(10)==4&&BeatVolume(0)==0&&BeatVolume(NAN)==0,"beat volume");
        const auto source=heartbeat::BuiltIn();
        const auto pcm=Beats(source,1);
        const size_t lead=size_t(std::lround(BeatLeadS*heartbeat::Rate)),period=size_t(std::lround(heartbeat::Rate*60.0/BeatBpm));
        Check(pcm.size()==lead+2*period,"a lead, then two beat periods");
        bool quiet=true;for(size_t i=0;i<lead;++i)quiet=quiet&&pcm[i]==0;
        Check(quiet,"silent until the first beat");
        int first=0,second=0;
        for(size_t i=lead;i<lead+period;++i)first=std::max(first,std::abs(int(pcm[i])));
        for(size_t i=lead+period;i<pcm.size();++i)second=std::max(second,std::abs(int(pcm[i])));
        Check(first>20000&&first==second,"two equal, loud beats");
        Check(Beats(source,0).empty()&&Beats(heartbeat::Pcm{},1).empty(),"off or no sound: nothing");
        heartbeat::Pcm stereo{22050,2,std::vector<int16_t>(4000,1000)};
        Check(Beats(stereo,1).size()%2==0&&Beats(stereo,1).size()>=size_t(std::lround(BeatLeadS*22050))*2,"stereo stays in frames");
    }
    {   // Where the boss is in an eye: straight ahead is the middle.
        const math::Fov fov{-.8f,.8f,-.8f,.8f};
        float u=0,v=0,depth=0;
        Check(EyeUv({0,0,0},{0,0,0,1},fov,{0,0,-5},u,v,depth)&&Near(u,.5f)&&Near(v,.5f)&&Near(depth,5),"ahead: the middle");
        Check(EyeUv({0,0,0},{0,0,0,1},fov,{1,1,-5},u,v,depth)&&u>.5f&&v<.5f,"right and up: right and above");
        Check(!EyeUv({0,0,0},{0,0,0,1},fov,{0,0,5},u,v,depth),"behind: nowhere");
        Check(!EyeUv({0,0,0},{0,0,0,1},{0,0,0,0},{0,0,-5},u,v,depth),"no field of view: nowhere");
        const auto c=PoolCentre(100,200,0,4);
        Check(Near(c.x,100)&&Near(c.z,200)&&Near(c.y,PoolUpM*4),"on flat ground: the grid place, raised");
        const auto h=PoolCentre(100,200,10,4);
        Check(Near(h.x,100+10*coordinates::GroundShear)&&Near(h.y,10+PoolUpM*4),"on raised ground: sheared as the renderer does");
    }
    {   // The shockwave: spreads out from the boss, fades, and is over well inside the moment.
        Check(ShockAt(-.01f).light==0&&ShockAt(ShockS).light==0&&ShockAt(NAN).light==0,"only after the blow, briefly");
        Check(ShockS<EndS*.5f,"over well before the moment ends");
        float was=-1;
        for(float t=0;t<ShockS;t+=.01f){const auto w=ShockAt(t);Check(w.radiusM>was,"always spreading outward");was=w.radiusM;
            Check(w.light<=ShockLight&&w.bend<=ShockBend&&w.widthM>=ShockWidthM&&w.widthM<=ShockWidthToM,"within its limits");}
        Check(Near(ShockAt(0).radiusM,ShockFromM)&&ShockAt(ShockS*.99f).radiusM>ShockToM*.95f,"from the body out to its reach");
        Check(ShockAt(0).light==0&&ShockAt(.05f).light>ShockAt(.4f).light,"no flash at the start, then fading");
        Check(ShockAt(.1f).bend>ShockAt(.4f).bend&&ShockBend<=.02f,"the bend is faint and fades");
        Check(RumbleMs>0&&RumbleMs<=300&&RumbleStrength<=1,"one short heavy rumble");
    }
    {   // One moment per boss.
        Moments m;
        Check(m.Start(7,1000),"the first");
        Check(!m.Start(7,1000+AgainMs-1),"the same boss again: no");
        Check(m.Start(8,1500),"another boss (Uber Tristram): yes");
        Check(m.Start(7,1500+AgainMs),"long after: yes");
    }
    std::puts("boss kill moment: ok");
}
