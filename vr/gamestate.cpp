// gamestate.cpp - what the hero holds and whether a menu is open, read through
// D2RLoader's services and published for BodyWalk's D2R Bridge
// (shared/d2r_vr_state.h), which switches the mapping category from it.
//
// Items: the local player and his equipped items may only be read on the UI
// thread, so Tick() (vrcam's timer, 5 times a second) queues a read there.
// Body locations 4 and 5 are the right and left hand of the active set.
//
// Menus: D2R's UI sends messages ("target", "command", "text"). PanelManager's
// OpenPanel / OpenExclusivePanel / ClosePanel / UnloadPanel carry the panel's
// name in the text and UnloadAll clears them; the set of open panels is kept,
// and a menu is open while one of them is a menu (inventory, trade, stash,
// dialogue...) - not the HUD, the automap or the chat, which are open all game.
// The first guess (any "open" in a command) stuck at "menu" for the whole game:
// the HUD's own panels open that way and never close.

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>
#include "multiplayer_fields.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>

#include <D2RLPlugin/api.h>

#include "d2r_vr_state.h"
#include "collection_tab.h"
#include "interactionstate.h"
#include "target_lock.h"
#include "journal_ui.h"
#ifdef D2RVR_NATIVE_OPENXR
#include "native_ui.h"
#include "mp_frame_art.h"
#include "../steamvr/desktop_mode.h"
#endif
#include "../steamvr/native_panels.h"
#include "../steamvr/npc_menu_clearance.h"
#include "../steamvr/leather_menu.h"
#include "../steamvr/stats_button.h"
#include "../steamvr/stats_scroll.h"
#include "../steamvr/respec_button.h"
#include "../steamvr/merc_stance_button.h"
#include "../steamvr/stash_buttons.h"
#include "../steamvr/vr_keyboard.h"
#include "respec.h"
#include "companion_ai.h"
#include "../steamvr/notice_card.h"
#include "../steamvr/weapon_skills.h"
#include "../steamvr/callback_ticket.h"
#include "../steamvr/native_hud.h"
#include "../steamvr/wrist_full_map.h"
#include "../steamvr/attack_speed.h"
#include "../steamvr/dual_wield.h"
#include "../steamvr/weapon_blood.h"
#include "../steamvr/weapon_reach.h"
#include "../steamvr/quest_smash.h"
#include "../steamvr/cinema_screen.h"
#include <mutex>
#ifdef D2RVR_NATIVE_OPENXR
#include "logging.h"
#include "panel_input.h"
#include "rune_guide.h"
#include "stash_slots.h"
#include "stash_nav.h"
#include <climits>
#include <D2RLPlugin/game_rules.h>
#include "collection_store.h"
#include "runeword_rolls.h"
#include "rune_stock.h"
#include <charconv>
#include "melee.h"
#include "unit_stats.h"
#include "rune_guide_lang.h"
#include <filesystem>
#include "client_unit_table.h"
#include "native_ui_signatures.h"
#include "../steamvr/collection_view.h"
#include <sstream>
#include "loot_beams.h"
#include "render_resolution.h"
#include "active_effects.h"
#include "settings_menu.h"
#include "sigscan.h"
#include "memory.h"
#endif

using namespace D2RL;

namespace gamestate {
void __cdecl FinishMenuOpen(const PluginContext*,void*) noexcept;
void __cdecl DispatchAutoMap(const PluginContext*,void*) noexcept;
uint64_t LocalPlayer();
namespace {

const PluginContext* g_ctx = nullptr;
const ThreadService* g_threads = nullptr;
// The map: the game's "AutoMap" panel, open or closed as PanelManager says
// (OpenPanel / ClosePanel 'AutoMap', the same messages its own key sends), and
// set by sending those messages ourselves (SetAutoMap) - no key, no button.
const WidgetService* g_widgets = nullptr;
framevr::nativehud::VisibilityOverride g_toolbarVisibility;
#ifdef D2RVR_NATIVE_OPENXR
// Map view = Full map (steamvr/wrist_full_map.h): the full map's zoom for the wrist's capture.
// Two hooks, each installed only when its entry bytes match D2R 3.3.93787 and only once the
// setting is first on. Both call the original with the same arguments, except that the scale
// function's zoom is replaced for the wrist's full map; nothing in the game's memory is written.
//  - the map panel's draw method (RVA 0x14E3480, slot 3 of the panel's vtable 0x1FDC8A8)
//    records its `this`;
//  - the scale function (RVA 0xD1940: out, rect, extra, float zoom) gets the wrist's zoom when
//    every gate holds on that call: the setting on, the wrist capturing, the layout full (the
//    small flag 0), and the last panel `this` still has the map panel's vtable.
namespace fullmapzoom {
constexpr uint64_t PanelMethodRva=0x14E3480,ScaleRva=0xD1940,PanelVtableRva=0x1FDC8A8,SmallRva=0x2a2add0;
using PanelMethod=uint64_t(*)(void*);
using ScaleFn=void*(*)(void*,void*,void*,float);
PanelMethod originalPanel=nullptr;ScaleFn originalScale=nullptr;
std::atomic<uint64_t> panelSelf{0};
std::atomic<bool> ready{false};
uint64_t OnPanelMethod(void* self) {
    panelSelf.store(reinterpret_cast<uint64_t>(self),std::memory_order_relaxed);
    return originalPanel(self);
}
bool Gates() {
    namespace fm=framevr::fullmap;
    const uint64_t self=panelSelf.load(std::memory_order_relaxed);
    if(!self||!fm::g_on.load(std::memory_order_relaxed)||!fm::g_capture.load(std::memory_order_relaxed))return false;
    uint32_t small=1;uint64_t vt=0;
    return framevr::ReadMemory(&small,reinterpret_cast<const void*>(d2rsig::Addr(SmallRva)),4)&&small==0&&
           framevr::ReadMemory(&vt,reinterpret_cast<const void*>(self),8)&&vt==d2rsig::Addr(PanelVtableRva);
}
void* OnScale(void* out,void* rect,void* extra,float zoom) {
    namespace fm=framevr::fullmap;
    const float wanted=fm::g_wanted.load(std::memory_order_relaxed);
    if(wanted>0&&ready.load(std::memory_order_relaxed)&&Gates()) {
        const float use=fm::ZoomArg(zoom,wanted,true);
        fm::g_applied.store(fm::GameRounded(use),std::memory_order_relaxed);   // what this draw really shows (hud tags the share)
        return originalScale(out,rect,extra,use);
    }
    return originalScale(out,rect,extra,zoom);
}
// UI thread, while the setting is on: once a process.
void Install() {
    static bool tried=false;if(tried)return;tried=true;
    constexpr uint8_t panelEntry[]={0x4c,0x8b,0xdc,0x55,0x53,0x56,0x57,0x41,0x54,0x49,0x8d,0x6b,0xa1};
    constexpr uint8_t scaleEntry[]={0x4c,0x89,0x44,0x24,0x18,0x53,0x55,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57};
    const bool a=d2rsig::Hook(PanelMethodRva,panelEntry,sizeof panelEntry,reinterpret_cast<void*>(&OnPanelMethod),reinterpret_cast<void**>(&originalPanel));
    const bool b=a&&d2rsig::Hook(ScaleRva,scaleEntry,sizeof scaleEntry,reinterpret_cast<void*>(&OnScale),reinterpret_cast<void**>(&originalScale));
    ready.store(a&&b);
    char line[220];
    // patterns (game_sigs.h MapPanelDraw / AutomapScale): an address 0 = not found in this build
    const bool foundA=d2rsig::Addr(PanelMethodRva)!=0,foundB=d2rsig::Addr(ScaleRva)!=0;
    std::snprintf(line,sizeof line,"Frame full map: zoom hooks %s (map panel 0x14E3480 %s, scale 0xD1940 %s); %s",a&&b?"installed":"NOT installed",
                  a?"ok":foundA?"bytes differ":"not found",b?"ok":!a?"not tried":foundB?"bytes differ":"not found",a&&b?"the wrist's full map opens at game zoom 0.125":"the wrist shows the full map at the game's own zoom");
    framevr::logging::Write(line);
}
}
void MaintainMapLayout(bool capture) {
    // D2R 3.3.93787 native automap mode setter: 0 full, 1 left, 2 right.
    // This updates transient map geometry only, not the saved options file.
    constexpr uint64_t modeRva=0xd3d80;
    constexpr uint8_t modeSig[]={0x48,0x83,0xec,0x28,0x83,0xf9,0x01,0x0f,0x94,0x05,0x47,0x70,0x95,0x02,
        0x3b,0x0d,0x3c,0x70,0x95,0x02,0x74,0x1d,0x33,0xc0,0x85,0xc9,0x0f,0x95,0xc0,
        0x89,0x05,0x2d,0x70,0x95,0x02};
    static bool checked=false;
    static framevr::wrist::MapLayoutLease layout;
    if(!checked){if(!d2rsig::Check(modeRva,modeSig,sizeof modeSig))return;checked=true;}
    int small=0;uint8_t left=0;
    // the small flag found by pattern (game_sigs.h AutomapSmall; 0 when not found: the read fails);
    // the left flag is the byte 5 past it (the setter writes both)
    const uintptr_t smallAt=d2rsig::Addr(0x2a2add0);
    if(!smallAt||!framevr::ReadMemory(&small,reinterpret_cast<void*>(smallAt),sizeof small)||
       !framevr::ReadMemory(&left,reinterpret_cast<void*>(smallAt+5),sizeof left)||small<0||small>1){
        framevr::fullmap::g_layout.store(-1);return;
    }
    // Map view = Full map: the wrist borrows the full map (0) instead of the left corner (1)
    const bool full=framevr::fullmap::g_on.load(std::memory_order_relaxed);
    if(full)fullmapzoom::Install();
    const int current=small?(left?1:2):0;
    const int action=layout.Step(capture,current,full?0:1);
    if(action>=0)reinterpret_cast<void(*)(int)>(d2rsig::Addr(modeRva))(action);
    framevr::fullmap::g_layout.store(action>=0?action:current);
    framevr::fullmap::g_capture.store(capture);
    if(action>=0&&full) {   // the full map's lease, both ways: at most 40 lines a session
        static int told=0;
        if(told<40){++told;char line[160];std::snprintf(line,sizeof line,"Frame full map: automap layout %d -> %d (wrist capture %s)",current,action,capture?"on":"off");framevr::logging::Write(line);}
    }
}
using ToolbarUpdate=void(*)(void*);
ToolbarUpdate g_originalToolbarUpdate=nullptr;
void OnToolbarUpdate(void* panel) {
    if(hud::NativeToolbarHidden()) {
        uintptr_t widgets[2]{};
        const bool readable=panel&&framevr::ReadMemory(widgets,
            reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(panel)+0x170),sizeof widgets);
        if(framevr::nativehud::DeferUpdate(true,readable,widgets[0],widgets[1])) {
            static ULONGLONG told=0;const auto now=GetTickCount64();
            if(!told||now-told>=5000) {
                told=now;framevr::logging::Write("Frame HUD: deferred hidden toolbar update; notification widgets not ready");
            }
            return;
        }
    }
    g_originalToolbarUpdate(panel);
}
bool ProtectToolbarUpdate() {
    if(g_originalToolbarUpdate)return true;
    // 3.3.93787: HUDPanel update. Validate its entry AND both unconditional
    // widget reads; another build must match before we hide its native HUD.
    constexpr uint8_t entry[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20};
    constexpr uint8_t reads[]={0x49,0x8b,0x87,0x70,0x01,0x00,0x00,0x44,0x38,0xb0,0x45,0x01,0x00,0x00,0x75,0x2e,
        0x49,0x8b,0x87,0x78,0x01,0x00,0x00,0x44,0x38,0xb0,0x45,0x01,0x00,0x00,0x75,0x1e};
    if(!d2rsig::Check(0x150177b,reads,sizeof reads))return false;
    if(!d2rsig::Hook(0x1500fe0,entry,sizeof entry,reinterpret_cast<void*>(&OnToolbarUpdate),
        reinterpret_cast<void**>(&g_originalToolbarUpdate)))return false;
    framevr::logging::Write("Frame HUD: hidden toolbar notification guard installed");
    return true;
}
// The quest / level-up NotificationPanel would hang at the eyes in XR. It stays
// open but hidden, so its timers and Start action keep working; the transport
// shows its message on a card in the room (notice_card.h).
framevr::nativehud::VisibilityOverride g_noticeVisibility;
void MaintainNotice(const PluginContext* ctx) {
    const bool hide=hud::NativeToolbarHidden();
    if(!hide&&!g_noticeVisibility.hidden)return;
    Widgets::WidgetHandle panel=0;
    const bool found=g_widgets->findPanel(ctx,"NotificationPanel",&panel)==Widgets::Result::Success&&panel;
    const bool previous=g_noticeVisibility.hidden;
    g_noticeVisibility.Update(hide,found,[&](bool visible){
        return g_widgets->setWidgetVisible(ctx,panel,visible)==Widgets::Result::Success;
    });
    if(!previous&&g_noticeVisibility.hidden)framevr::logging::Write("Frame notices: native NotificationPanel hidden; its message goes to the room card");
}
// The aura icon at the top left (native_hud.h AuraIconHider): active auras
// show on the wrist, so it is hidden in every VR session, menus included,
// while VR Settings > Interface > Wrist > Buffs and companions is On.
framevr::nativehud::AuraIconHider g_auraIcon;
framevr::nativehud::AuraIconLog g_auraLog;
void AuraLine(const char* line){if(g_auraLog.Allow())framevr::logging::Write(line);}   // detail lines, capped
// Interface > Wrist > Buffs and companions, re-read at most every 250 ms (an Apply takes
// effect within that); UI steps in between take no settings lock.
bool WristEffectsOn(uint64_t now) {
    static uint64_t readAt=0;static bool on=true;
    if(!readAt||now-readAt>250){readAt=now;on=vrsettings::Read().values[framevr::settings::CompanionCounts]>.5f;}
    return on;
}
void MaintainAuraIcon(const PluginContext* ctx) {
    namespace nh=framevr::nativehud;
    using Act=nh::AuraIconHider::Act;
    static int toldFound=-1,toldHidden=-1,toldEffects=-1;static unsigned toldFailure=0;static bool toldWait=false,toldReentry=false,wasSession=false;
    const bool session=hud::NativeToolbarHidden();
    if(!session&&!g_auraIcon.Hidden()){wasSession=false;return;}   // the flat screen: nothing of ours to undo
    if(g_auraIcon.busy) {                       // a message raised by our own call: never loop
        if(!toldReentry){toldReentry=true;AuraLine("Frame aura icon: re-entered from inside our own visibility call; skipped");}
        return;
    }
    if(session&&!wasSession){g_auraLog.Restart();toldFound=-1;toldEffects=-1;}   // a new VR session: fresh detail lines
    wasSession=session;
    const auto now=GetTickCount64();
    const bool effects=session&&WristEffectsOn(now);
    const bool want=nh::AuraIconHider::Want(session,effects);
    if(session&&int(effects)!=toldEffects) {    // on change, outside the cap
        toldEffects=effects;
        if(effects)framevr::logging::Write("Frame aura icon: wrist effects on, hiding");
        else if(!g_auraIcon.Hidden())framevr::logging::Write("Frame aura icon: wrist effects off, released: not hidden by us, left to the game");
        // else the release line below, prefixed "wrist effects off, "
    }
    if(!want&&!g_auraIcon.Hidden())return;     // wrist effects Off: nothing of ours to undo
    Widgets::WidgetHandle panel=0;
    const bool found=g_widgets->findPanel(ctx,nh::AuraPanel,&panel)==Widgets::Result::Success&&panel;
    if(int(found)!=toldFound) {
        toldFound=found;
        AuraLine(found?"Frame aura icon: found=1":"Frame aura icon: found=0");
    }
    // On release only: does the local player run an aura now (effectstate's last sample)?
    const int aura=want?0:effectstate::AuraState(LocalPlayer());
    auto result=Widgets::Result::Success;bool asked=false,visible=false;
    const Act act=g_auraIcon.Step(want,found,aura,now,[&](bool show){
        asked=true;visible=show;result=g_widgets->setWidgetVisible(ctx,panel,show);return result==Widgets::Result::Success;
    });
    if(asked&&result!=Widgets::Result::Success&&unsigned(result)!=toldFailure) {
        toldFailure=unsigned(result);
        char line[120];std::snprintf(line,sizeof line,"Frame aura icon: setWidgetVisible(%s) refused (result %u), retrying",visible?"true":"false",unsigned(result));
        AuraLine(line);
    }
    if(asked&&result==Widgets::Result::Success)toldFailure=0;
    if(act==Act::Wait&&!toldWait){toldWait=true;AuraLine("Frame aura icon: release waits for an aura sample");}
    if(act!=Act::Wait)toldWait=false;
    // The release's branch, outside the cap; in VR it was the wrist effects row turned Off.
    const char* why=session?"wrist effects off, ":"";
    char line[160];line[0]=0;
    if(act==Act::Show)std::snprintf(line,sizeof line,"Frame aura icon: %sreleased, an aura runs: PaladinAuraPanel shown",why);
    else if(act==Act::Leave)std::snprintf(line,sizeof line,"Frame aura icon: %sreleased, no aura runs: left hidden for the game to show",why);
    else if(act==Act::LeaveUnknown)std::snprintf(line,sizeof line,"Frame aura icon: %sreleased, no aura sample for 2 s: left hidden for the game to show",why);
    if(line[0])framevr::logging::Write(line);
    if(int(g_auraIcon.Hidden())!=toldHidden) {
        toldHidden=g_auraIcon.Hidden();
        if(toldHidden)AuraLine("Frame aura icon: PaladinAuraPanel hidden");
        else if(!found)AuraLine("Frame aura icon: PaladinAuraPanel unloaded; a new one starts shown");
    }
}
// UI-thread-only refreshes; native menu handlers may rebuild/show HUDPanel.
framevr::CallbackTicket g_toolbarTicket;
bool g_toolbarUpdating=false;
void MaintainToolbar(const PluginContext* ctx) {
    if(g_toolbarUpdating||!g_widgets||!g_widgets->findPanel||!g_widgets->setWidgetVisible)return;
    MaintainNotice(ctx);
    MaintainAuraIcon(ctx);
    const bool hide=hud::NativeToolbarHidden()&&ProtectToolbarUpdate();
    if(!hide&&!g_toolbarVisibility.hidden)return;
    g_toolbarUpdating=true;
    Widgets::WidgetHandle toolbar=0;
    const bool found=g_widgets->findPanel(ctx,"HUDPanel",&toolbar)==Widgets::Result::Success&&toolbar;
    const bool previous=g_toolbarVisibility.hidden;
    g_toolbarVisibility.Update(hide,found,[&](bool visible){
        return g_widgets->setWidgetVisible(ctx,toolbar,visible)==Widgets::Result::Success;
    });
    if(previous!=g_toolbarVisibility.hidden)framevr::logging::Write(g_toolbarVisibility.hidden?
        "Frame HUD: native HUDPanel hidden for VR session":"Frame HUD: native HUDPanel visibility released");
    g_toolbarUpdating=false;
}
void __cdecl RefreshToolbar(const PluginContext* ctx,void* token) noexcept {
    if(g_toolbarTicket.Claim(reinterpret_cast<uintptr_t>(token))){MaintainToolbar(ctx);ReadNpcChoicesRect();}
}
void RefreshToolbarAfterMessage(const PluginContext* ctx) {
    if(g_toolbarUpdating)return;
    MaintainToolbar(ctx);
    if(!hud::NativeToolbarHidden()||!g_threads||!g_threads->runOnUiThread)return;
    // Also run after the native message handler, not only before it. Coalesce
    // bursts of panel messages; retry if the loader discards queued work.
    const auto now=GetTickCount64();
    if(g_toolbarTicket.Expired(now,1000))g_toolbarTicket.Cancel();
    const auto token=g_toolbarTicket.Start(now);
    if(token&&g_threads->runOnUiThread(ctx,&RefreshToolbar,reinterpret_cast<void*>(token))!=Threads::Result::Success)
        g_toolbarTicket.Claim(token);
}
#endif
std::atomic<int> g_autoMap{0};
std::atomic<uint64_t> g_menuMapAt{0};
framevr::wrist::MapLease g_menuMapLease;
const InventoryService* g_inventory = nullptr;
const ItemService* g_items = nullptr;
const SharedEventService* g_events = nullptr;
SharedEvents::ListenerHandle g_uiListener = 0, g_uiFirstListener = 0;

HANDLE g_map = nullptr;
D2RVR_State* g_state = nullptr;
std::mutex g_readMutex;
framevr::CallbackTicket g_readTicket;
std::atomic<uint32_t> g_weapon{D2RVR_WEAPON_UNKNOWN};
std::atomic<uint32_t> g_menu{0};
std::atomic<uint32_t> g_menuEpoch{0};
std::atomic<bool> g_journalOnly{false};
std::atomic<bool> g_opaqueMenu{false};
std::atomic<bool> g_upperBandMenu{false},g_deathMenu{false};
std::atomic<bool> g_leatherMenu{false};
std::atomic<bool> g_pauseOpen{false};
std::atomic<bool> g_stashButtons{false};
std::atomic<bool> g_statsButton{false};   // the tabbed menu alone: its Advanced Stats button (stats_button.h)
// An item on the game's cursor (the laser picked it up in a menu), read with the hands
// every 200 ms; when it was read (CursorItemHeld wants it recent).
std::atomic<bool> g_cursorItem{false};
std::atomic<uint64_t> g_cursorItemAt{0};
std::atomic<bool> g_mercStanceButton{false};   // its Mercenary page alone: the merc stance plaque (merc_stance_button.h)
std::atomic<bool> g_respecButton{false};  // its Character page alone: Reset Skills & Stats (respec_button.h)
// Character creation with a hero picked: the name box is up, so the VR keyboard (vr_keyboard.h)
// shows; the epoch changes each time it comes up anew. The box is read on the UI message thread.
// D2RLoader's multiplayer panel open (and no character creation over it): its boxes want the
// keyboard with digits (g_keyboardText); the name box goes first. Both read on that thread.
framevr::keyboard::NameBox g_nameBox;
framevr::keyboard::MultiplayerPanel g_multiplayer;
std::atomic<bool> g_keyboard{false}, g_keyboardText{false};
std::atomic<bool> g_goldBox{false};   // the game's box for an amount of gold (DropGoldModal and its kin): the gold pad
// The main menu (owner 2026-11-14): what Right B may close over it. The cog's panel is D2RLoader's own
// (D2RLoaderSettingsPanel) - Escape does not close it, the game asked whether to quit instead; it gets a
// ClosePanel. So does D2RLoader's multiplayer panel (D2RLoaderMultiplayerPanel: Right B's Escape asked to
// quit, owner's 2026-11-17 log) when nothing is over it. Anything else not of the menu itself (a dialog,
// the game's options, character creation) gets Escape; with nothing over the menu B does nothing.
std::atomic<bool> g_stoneMenu{false}, g_optionsBack{false};
std::atomic<bool> g_frontSettings{false}, g_frontOver{false}, g_frontMultiplayer{false};
std::atomic<uint32_t> g_keyboardEpoch{0},g_fieldEpoch{0};
std::atomic<int> g_field{-1}; std::atomic<bool> g_scanPending{false};
std::atomic<uint32_t> g_panelChanges{0};   // every panel opened or closed (leather::Back)
std::atomic<bool> g_npcChoices{false};
std::atomic<bool> g_vendorPrompt{false};   // a prompt over a merchant's window (VendorPromptOpen)
std::atomic<DWORD> g_uiThread{0};   // the thread the loader runs UI work on (ReadItems): widget calls only there
std::mutex g_tabAlertsMutex;
framevr::menualerts::View g_tabAlertView;
std::mutex g_statsRectMutex;
framevr::statsscroll::Rect g_statsRect;
uint64_t g_statsRectAt=0;
std::atomic<bool> g_advancedStatsOpen{false};
std::atomic<bool> g_titleScreenOpen{false};
void ReadAdvancedStats();
std::atomic<bool> g_menuBadgeArtReady{false};
framevr::menualerts::State g_tabAlerts; // UI-thread only, separate from transient notice cards
std::atomic<uint32_t> g_questNotices{0};   // quest updates while the notification panel is hidden
std::atomic<bool> g_noticePanel{false};     // the native NotificationPanel is open (hidden or not)
std::mutex noticeMutex;
char noticeTexts[framevr::notice::Kinds][256]{};
uint64_t noticeTextsAt=0;   // UI thread only
std::mutex npcChoicesMutex;
int32_t npcChoicesRect[4]{};
uint64_t npcChoicesAt=0;
std::atomic<uint32_t> g_talkOpens{0};   // NPC conversations opened (vrcam stops the hero, talk_stop.h)
uint64_t g_menuOpenUntil=0; // UI thread only: wait for native layout transition
std::mutex journalMutex;
int32_t journalRect[4]{};
uint64_t journalAt=0;
std::atomic<uint32_t> g_set{0};      // 1 / 2: the active weapon set
std::atomic<uint32_t> g_view{0};     // vrcam's view: 0 off, 1 first person, 2 third person, 3 F1 in perspective, 4 the game on the floor

void Log(const char* msg) { if(g_ctx){
#ifdef D2RVR_NATIVE_OPENXR
    framevr::logging::Write(msg);
#else
    g_ctx->LogInfo(msg);
#endif
} }

std::string CodeText(uint32_t code) {
    char c[5] = {(char)(code & 0xFF), (char)((code >> 8) & 0xFF), (char)((code >> 16) & 0xFF), (char)((code >> 24) & 0xFF), 0};
    for (char& ch : c) if (ch && (ch < 32 || ch > 126)) ch = '?';
    return c;
}

// Weapons.txt codes: bows (normal, exceptional, elite, Amazon) and crossbows.
bool IsBow(const std::string& c) {
    static const std::set<std::string> k = {"sbw ", "hbw ", "lbw ", "cbw ", "sbb ", "lbb ", "swb ", "lwb ",
                                            "8sb ", "8hb ", "8lb ", "8cb ", "8s8 ", "8l8 ", "8sw ", "8lw ",
                                            "6sb ", "6hb ", "6lb ", "6cb ", "6s7 ", "6l7 ", "6sw ", "6lw ",
                                            "am1 ", "am2 ", "am6 ", "am7 ", "amb ", "amc "};
    return k.count(c) != 0;
}
bool IsCrossbow(const std::string& c) {
    static const std::set<std::string> k = {"lxb ", "mxb ", "hxb ", "rxb ", "8lx ", "8mx ", "8hx ", "8rx ", "6lx ", "6mx ", "6hx ", "6rx "};
    return k.count(c) != 0;
}

// The weapon's kind, from the game's tables: an Items row holds the index of
// its ItemTypes row, at an offset the SDK does not name. It is found once, on
// the UI thread (the tables answer only there): the u16 that holds the right
// type index for a short bow, a light crossbow, a short sword and a hand axe
// at once. Each kind's ItemTypes index then maps to a BodyWalk tab.
const DataTableService* g_tables = nullptr;
const LocalizationService* g_strings = nullptr;
std::atomic<uint32_t> g_type{D2RVR_TYPE_UNKNOWN};
std::atomic<uint32_t> g_held{0};   // bit 0: something in the right hand's slot (body location 4), bit 1: the left's (5)
int g_typeOffset = -2;                       // -2 not tried yet, -1 failed
DataTables::Bank g_bank = DataTables::Bank::Lod;
std::vector<std::pair<uint32_t, uint32_t>> g_typeIndex;   // ItemTypes row index -> D2RVR_WeaponType
// Weapons.txt "2handed" in an Items row: a byte at an offset the SDK does not
// name either, found the same way - the one byte that reads 1 for a set of
// two-handed weapons and 0 for a set of one-handed ones (CalibrateTwoHanded).
int g_twoOffset = -2;                        // -2 not tried yet, -1 failed
std::atomic<uint32_t> g_two{0};
std::atomic<uint32_t> g_from{0};
std::atomic<uint32_t> g_shieldCode{0},g_shieldVariant{0},g_surfaceCode[2]{},g_etherealId[2]{};
std::atomic<uint32_t> g_flails{0};   // bit 0: body location 4 holds a flail, bit 1: 5; bit 2: the hand the kind came from (g_from) does
std::atomic<bool> g_leftShield{false};
std::mutex g_meleeEquipmentMutex;framevr::dualwield::Equipment g_meleeEquipment;
std::vector<uint32_t> g_shieldTypes;
std::vector<uint32_t> g_potionTypes;            // ItemTypes tpot: the throwing potions (PotionHands)
std::atomic<uint32_t> g_potionHeld{0};        // weaponskills::Held of the main arm (bits 0-7) and the off arm (8-15)
std::atomic<uint32_t> g_potionCode[2];        // a potion's item code, for the bottle that flies (#292); 0 = none
std::atomic<uint32_t> g_handsKey{0};          // what is in the two hands, as one number (HandsKey)             // the hand slot the weapon kind came from: 0 right, 1 left              // D2RVR_TWO_HANDED* bits of what is held

constexpr uint32_t Four(const char* s) { return DataTables::MakeFourCC(s[0], s[1], s[2], s[3]); }

bool TypeRow(uint32_t code, uint32_t* index) {
    DataTables::RowView v{};
    v.structSize = DataTables::RowViewSize;
    if (g_tables->findRowByCode(g_ctx, g_bank, DataTables::TableId::ItemTypes, code, &v) != DataTables::Result::Success) return false;
    *index = v.rowIndex;
    return true;
}

const uint8_t* ItemRow(uint32_t code, uint32_t* size) {
    DataTables::RowView v{};
    v.structSize = DataTables::RowViewSize;
    if (g_tables->findRowByCode(g_ctx, g_bank, DataTables::TableId::Items, code, &v) != DataTables::Result::Success || !v.row) return nullptr;
    *size = v.rowSize;
    return (const uint8_t*)v.row;
}

void CalibrateTypes() {
    g_typeOffset = -1;
    if (!g_tables) { Log("gamestate: no data table service - weapon kinds unknown, tabs by bow/crossbow only"); return; }
    for (DataTables::Bank bank : {DataTables::Bank::Lod, DataTables::Bank::Rotw, DataTables::Bank::Classic}) {
        g_bank = bank;
        const char* probe[4][2] = {{"sbw ", "bow "}, {"lxb ", "xbow"}, {"ssd ", "swor"}, {"hax ", "axe "}};
        const uint8_t* rows[4]; uint32_t sizes[4], want[4];
        bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) ok = (rows[i] = ItemRow(Four(probe[i][0]), &sizes[i])) && TypeRow(Four(probe[i][1]), &want[i]);
        if (!ok) continue;
        const uint32_t size = std::min({sizes[0], sizes[1], sizes[2], sizes[3]});
        for (uint32_t o = 0; o + 2 <= size; o += 2) {
            bool all = true;
            for (int i = 0; i < 4 && all; ++i) { uint16_t t; memcpy(&t, rows[i] + o, 2); all = t == want[i]; }
            if (all) { g_typeOffset = (int)o; break; }
        }
        if (g_typeOffset >= 0) break;
    }
    if (g_typeOffset < 0) { Log("gamestate: the item type field was not found - weapon kinds unknown, tabs by bow/crossbow only"); return; }
    static const struct { const char* code; uint32_t type; } kKinds[] = {
        {"bow ", D2RVR_TYPE_BOW}, {"abow", D2RVR_TYPE_BOW}, {"xbow", D2RVR_TYPE_CROSSBOW},
        {"swor", D2RVR_TYPE_SWORD}, {"axe ", D2RVR_TYPE_AXE},
        {"club", D2RVR_TYPE_MACE}, {"mace", D2RVR_TYPE_MACE}, {"hamm", D2RVR_TYPE_MACE},
        {"scep", D2RVR_TYPE_SCEPTER}, {"wand", D2RVR_TYPE_WAND}, {"staf", D2RVR_TYPE_STAFF},
        {"pole", D2RVR_TYPE_POLEARM}, {"spea", D2RVR_TYPE_SPEAR}, {"aspe", D2RVR_TYPE_SPEAR},
        {"knif", D2RVR_TYPE_DAGGER}, {"tkni", D2RVR_TYPE_THROWING}, {"taxe", D2RVR_TYPE_THROWING},
        {"jave", D2RVR_TYPE_JAVELIN}, {"ajav", D2RVR_TYPE_JAVELIN},
        {"h2h ", D2RVR_TYPE_CLAW}, {"h2h2", D2RVR_TYPE_CLAW}, {"orb ", D2RVR_TYPE_ORB}};
    std::string found;
    for(const char* code:{"shie","ashd","head"}) {
        uint32_t index=0;
        if(TypeRow(Four(code),&index))g_shieldTypes.push_back(index);
    }
    if(uint32_t index=0;TypeRow(Four("tpot"),&index))g_potionTypes.push_back(index);
    for (const auto& k : kKinds) {
        uint32_t idx;
        if (TypeRow(Four(k.code), &idx)) g_typeIndex.push_back({idx, k.type});
        else found += std::string(" -") + k.code;
    }
    char b[200];
    snprintf(b, sizeof b, "gamestate: item type at row offset 0x%X (bank %u), %d weapon kinds%s", g_typeOffset, (unsigned)g_bank,
             (int)g_typeIndex.size(), found.empty() ? "" : (", not in ItemTypes:" + found).c_str());
    Log(b);
}

// Weapons.txt "2handed" in the Items row (bank as CalibrateTypes found it): the
// byte - or failing that, the bit - that is 1 for every weapon of the first
// list and 0 for every one of the second. Swords stay out of the first try (a
// barbarian's sword is "1or2handed" as well, should a build keep that apart);
// they only narrow it down when more than one place fits.
void CalibrateTwoHanded() {
    g_twoOffset = -1;
    if (!g_tables || g_typeOffset < 0) return;
    // spear, bardiche, short staff, short bow, light crossbow, large axe, great axe, maul
    static const char* const kTwo[] = {"spr ", "bar ", "sst ", "sbw ", "lxb ", "lax ", "gax ", "mau "};
    // short sword, long sword, broad sword, scimitar, hand axe, axe, wand, club, dagger
    static const char* const kOne[] = {"ssd ", "lsd ", "bsd ", "scm ", "hax ", "axe ", "wnd ", "clb ", "dgr "};
    // two-handed sword, claymore, great sword
    static const char* const kSwords[] = {"2hs ", "clm ", "gsd "};
    struct Probe { const uint8_t* row; uint32_t size; uint8_t want; };
    std::vector<Probe> probes;
    auto add = [&](const char* const* codes, size_t count, uint8_t want) {
        for (size_t i = 0; i < count; ++i) {
            uint32_t size = 0;
            if (const uint8_t* r = ItemRow(Four(codes[i]), &size)) probes.push_back({r, size, want});
        }
    };
    add(kTwo, std::size(kTwo), 1);
    add(kOne, std::size(kOne), 0);
    if (probes.size() < 10) {
        char b[120]; snprintf(b, sizeof b, "gamestate: two-handed field not looked for - only %d probe weapons in the tables", (int)probes.size()); Log(b);
        return;
    }
    // candidates: (offset << 4) | bit, bit 8 = the whole byte
    auto find = [&](std::vector<uint32_t>& out) {
        out.clear();
        uint32_t size = UINT32_MAX;
        for (const Probe& p : probes) size = std::min(size, p.size);
        for (int bit = 8; bit >= 0 && out.empty(); --bit)   // whole bytes first
            for (uint32_t o = 0; o < size; ++o) {
                bool all = true;
                for (const Probe& p : probes) {
                    const uint8_t v = bit == 8 ? p.row[o] : (uint8_t)((p.row[o] >> bit) & 1u);
                    if (v != p.want) { all = false; break; }
                }
                if (all) out.push_back((o << 4) | (uint32_t)bit);
            }
    };
    std::vector<uint32_t> found;
    find(found);
    if (found.size() > 1) { add(kSwords, std::size(kSwords), 1); find(found); }
    std::string list;
    for (size_t i = 0; i < found.size() && i < 8; ++i) {
        char c[24]; snprintf(c, sizeof c, " 0x%X%s", found[i] >> 4, (found[i] & 15u) == 8 ? "" : (":" + std::to_string(found[i] & 15u)).c_str());
        list += c;
    }
    if (found.size() == 1) g_twoOffset = (int)found[0];
    char b[300];
    snprintf(b, sizeof b, "gamestate: two-handed field %s (%d place(s) fit:%s)", g_twoOffset >= 0 ? "found" : "NOT found - by kind only (spear, polearm, staff)",
             (int)found.size(), list.empty() ? " none" : list.c_str());
    Log(b);
    if (g_twoOffset >= 0) {   // what the swords read there: a barbarian's two-handed sword must be 1
        std::string swords;
        for (const char* s : kSwords) {
            uint32_t size = 0;
            const uint8_t* r = ItemRow(Four(s), &size);
            const uint32_t o = (uint32_t)g_twoOffset >> 4, bit = (uint32_t)g_twoOffset & 15u;
            swords += std::string(" ") + std::string(s, 3) + "=" + (r && o < size ? std::to_string(bit == 8 ? r[o] : (r[o] >> bit) & 1u) : "?");
        }
        snprintf(b, sizeof b, "gamestate: two-handed swords read:%s", swords.c_str());
        Log(b);
    }
}

// The item's "2handed"; -1 not known (no field found, or no such row).
int TwoHandedOf(const std::string& code) {
    if (code.size() != 4 || g_twoOffset < 0) return -1;
    uint32_t size = 0;
    const uint8_t* row = ItemRow(Four(code.c_str()), &size);
    const uint32_t o = (uint32_t)g_twoOffset >> 4, bit = (uint32_t)g_twoOffset & 15u;
    if (!row || o >= size) return -1;
    return bit == 8 ? row[o] != 0 : (int)((row[o] >> bit) & 1u);
}

// D2RVR_TYPE_* of one hand's item; 0 for nothing, or a quiver/shield (not a weapon).
uint32_t KindOf(const std::string& code) {
    if (code.size() != 4 || g_typeOffset < 0) return 0;
    uint32_t size = 0;
    const uint8_t* row = ItemRow(Four(code.c_str()), &size);
    if (!row || (uint32_t)g_typeOffset + 2 > size) return 0;
    uint16_t t; memcpy(&t, row + g_typeOffset, 2);
    for (const auto& [idx, type] : g_typeIndex) if (idx == t) return type;
    return 0;
}

bool IsShield(const std::string& code) {
    if(code.size()!=4||g_typeOffset<0)return false;
    uint32_t size=0;const auto* row=ItemRow(Four(code.c_str()),&size);uint16_t type=0;
    if(!row||uint32_t(g_typeOffset)+sizeof type>size)return false;
    memcpy(&type,row+g_typeOffset,sizeof type);
    return std::find(g_shieldTypes.begin(),g_shieldTypes.end(),type)!=g_shieldTypes.end();
}
// A throwing potion by its item type (tpot); by its code when the types are unknown.
bool IsThrowingPotion(const std::string& code) {
    if(code.size()!=4||g_typeOffset<0||g_potionTypes.empty())return framevr::weaponskills::ThrowingPotion(code);
    uint32_t size=0;const auto* row=ItemRow(Four(code.c_str()),&size);uint16_t type=0;
    if(!row||uint32_t(g_typeOffset)+sizeof type>size)return false;
    memcpy(&type,row+g_typeOffset,sizeof type);
    return std::find(g_potionTypes.begin(),g_potionTypes.end(),type)!=g_potionTypes.end();
}

// Weapons.txt "speed" (WSM) and "wclass"/"2handedwclass" in an Items row, for
// the melee attack cycle (attack_speed.h). Found like the two-handed flag: the
// one place every probe weapon reads its known value. WSM values are normal-
// tier bases from the Amazon Basin wiki ("Weapon speed"). A failed search
// leaves the cycle unknown, and an unknown cycle never gates melee.
int g_wsmOffset = -2, g_wsmWidth = 0;        // -2 not tried yet, -1 failed
int g_wclassOffset = -1, g_wclass2Offset = -1;
std::atomic<int> g_attackWeapon{-1}, g_attackWsm{0},g_offAttackWeapon{-1},g_offAttackWsm{0};
int SignedAt(const uint8_t* p, int width) {
    if (width == 4) { int32_t v; memcpy(&v, p, 4); return (int)v; }
    if (width == 2) { int16_t v; memcpy(&v, p, 2); return (int)v; }
    return (int)(int8_t)*p;
}
void CalibrateAttack() {
    g_wsmOffset = -1;
    if (!g_tables || g_typeOffset < 0) return;
    static const struct { const char* code; int wsm; } kSpeed[] = {
        {"ssd ", 0}, {"scm ", -20}, {"sbr ", -10}, {"flc ", 20}, {"lsd ", -10}, {"axe ", 10}, {"lax ", -10}, {"clb ", -10},
        {"mst ", 10}, {"whm ", 20}, {"gma ", 20}, {"dgr ", -20}, {"bld ", -10}, {"spr ", -10}, {"clm ", 10}, {"bar ", 10}};
    std::vector<std::pair<const uint8_t*, int>> speed;
    uint32_t speedSize = UINT32_MAX;
    for (const auto& k : kSpeed) {
        uint32_t size = 0;
        if (const uint8_t* r = ItemRow(Four(k.code), &size)) { speed.push_back({r, k.wsm}); speedSize = std::min(speedSize, size); }
    }
    std::vector<int> found;
    int width = 0;
    if (speed.size() >= 12)
        for (int w : {4, 2, 1}) {   // whole ints first
            for (uint32_t o = 0; o + w <= speedSize; o += w) {
                bool all = true;
                for (const auto& [row, wsm] : speed) if (SignedAt(row + o, w) != wsm) { all = false; break; }
                if (all) found.push_back((int)o);
            }
            if (!found.empty()) { width = w; break; }
        }
    if (found.size() == 1) { g_wsmOffset = found[0]; g_wsmWidth = width; }
    static const struct { const char* code; const char* wclass; } kClass[] = {
        {"ssd ", "1hs"}, {"dgr ", "1ht"}, {"jav ", "1ht"}, {"spr ", "2ht"}, {"sst ", "stf"}, {"sbw ", "bow"}, {"lxb ", "xbw"}};
    std::vector<std::pair<const uint8_t*, const char*>> classes;
    uint32_t classSize = UINT32_MAX;
    for (const auto& k : kClass) {
        uint32_t size = 0;
        if (const uint8_t* r = ItemRow(Four(k.code), &size)) { classes.push_back({r, k.wclass}); classSize = std::min(classSize, size); }
    }
    std::vector<int> places;
    if (classes.size() == std::size(kClass))
        for (uint32_t o = 0; o + 3 <= classSize; ++o) {
            bool all = true;
            for (const auto& [row, wclass] : classes) if (memcmp(row + o, wclass, 3) != 0) { all = false; break; }
            if (all) places.push_back((int)o);
        }
    // "wclass" and "2handedwclass" sit side by side and agree for these probes.
    if (places.size() == 1 || (places.size() == 2 && places[1] == places[0] + 4)) {
        g_wclassOffset = places[0];
        g_wclass2Offset = places.size() == 2 ? places[1] : -1;
    }
    char b[260];
    snprintf(b, sizeof b, "gamestate: attack speed fields - WSM %s at 0x%X/%d (%d place(s) fit, %d probes); weapon class %s at 0x%X (%d place(s) fit)",
             g_wsmOffset >= 0 ? "found" : "NOT found - WSM 0", g_wsmOffset >= 0 ? g_wsmOffset : 0, width, (int)found.size(), (int)speed.size(),
             g_wclassOffset < 0 ? "NOT found - melee cycle unknown" : g_wclass2Offset >= 0 ? "found with its two-handed column" : "found",
             g_wclassOffset >= 0 ? g_wclassOffset : 0, (int)places.size());
    Log(b);
}
// The attack cycle's inputs for one hand's item: weapon class (-1 unknown) and
// WSM (0 when the field is unknown). twoHands: a two-handed weapon in both.
void AttackInputs(const std::string& code, bool twoHands, int& weapon, int& wsm) {
    weapon = -1; wsm = 0;
    uint32_t size = 0;
    const uint8_t* row = code.size() == 4 ? ItemRow(Four(code.c_str()), &size) : nullptr;
    if (!row) return;
    const int column = twoHands && g_wclass2Offset >= 0 ? g_wclass2Offset : g_wclassOffset;
    framevr::attackspeed::Weapon w{};
    if (column >= 0 && (uint32_t)column + 3 <= size && framevr::attackspeed::FromCode(reinterpret_cast<const char*>(row + column), w))
        weapon = (int)w;
    if (g_wsmOffset >= 0 && (uint32_t)(g_wsmOffset + g_wsmWidth) <= size) wsm = SignedAt(row + g_wsmOffset, g_wsmWidth);
}

void Publish() {
    if (!g_state) return;
    g_state->weaponClass = g_weapon.load();
    g_state->menuOpen = g_menu.load();
    g_state->weaponSet = g_set.load();
    g_state->weaponType = g_type.load();
    g_state->viewMode = g_view.load();
    g_state->twoHanded = g_two.load();
    g_state->version = D2RVR_STATE_VERSION;
    g_state->counter++;
}

std::atomic<int32_t> g_leftDurability{-1}; // active-set left hand; -1 none/indestructible (UI thread)
std::atomic<uint64_t> g_player{0};   // the local player's handle, as the SDK gives it (vrcam tries it as the hero unit)
void CalibrateObjectLights();   // the Objects table's light fields, below
extern int g_objLitOffset;

// On the UI thread: the notification texts in the game's language, for the
// room card. Re-read now and then, so a language change follows.
void ReadNoticeTexts() {
    const auto now=GetTickCount64();
    if(!g_strings||!g_strings->getStringByKey||(noticeTextsAt&&now-noticeTextsAt<5000))return;
    noticeTextsAt=now;
    char texts[framevr::notice::Kinds][256]{};
    for(int k=0;k<framevr::notice::Kinds;++k) {
        if(g_strings->getStringByKey(g_ctx,framevr::notice::Keys[k],texts[k],sizeof texts[k],nullptr)!=Localization::Result::Success)texts[k][0]=0;
        framevr::notice::StartGlyph(texts[k]);
    }
    std::lock_guard lock(noticeMutex);std::memcpy(noticeTexts,texts,sizeof texts);
}

// On the UI thread: the runeword guide's language, the game's own (rune_guide_lang.h; owner
// 2026-12-14: "make it current language dependent"). Its text, rune_guide_text.tsv beside the
// plugin, is read once; then a few item-runes strings in the game's language, re-read now and
// then so a language change follows, pick the language whose texts they equal.
void ReadGuideLanguage() {
    namespace lang=framevr::runeguide::lang;
    static uint64_t at=0;
    static bool tried=false;
    static int told=-2;
    const auto now=GetTickCount64();
    if(at&&now-at<5000)return;
    at=now;
    if(!tried){
        tried=true;
        HMODULE module=nullptr;
        wchar_t path[MAX_PATH*4]{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ReadGuideLanguage),&module);
        GetModuleFileNameW(module,path,DWORD(std::size(path)));
        const auto* text=lang::Load(std::filesystem::path(path).parent_path()/L"rune_guide_text.tsv");
        char line[200];
        std::snprintf(line,sizeof line,text?"Rune guide: game text loaded (%zu lines, %zu language probes)":
                      "Rune guide: rune_guide_text.tsv not beside the plugin; the guide stays in English (run Setup)",
                      text?text->lines:size_t(0),text?text->probes.size():size_t(0));
        framevr::logging::Write(line);
    }
    const auto* text=lang::loaded.load();
    if(!text||text->probes.empty()||!g_strings||!g_strings->getStringByKey)return;
    std::vector<std::string> values;
    for(const auto& key:text->probes){
        char value[512]{};
        if(g_strings->getStringByKey(g_ctx,("d2r:"+key).c_str(),value,sizeof value,nullptr)!=Localization::Result::Success)return;
        values.emplace_back(value);
    }
    const int found=text->Detect(values);
    if(found>=0)lang::current.store(found);
    if(found!=told){
        told=found;
        char line[160];
        std::snprintf(line,sizeof line,"Rune guide: language %s",found>=0?lang::Codes[found]:"not recognised; keeping the last one");
        framevr::logging::Write(line);
    }
}

// On the UI thread, diagnostic: which of the stash's own widgets this loader reports, and their
// rects, while the stash is open - logged when they change. The Collection needs to know which
// native tab is chosen (Gems / Materials / Runes have no grid) and the shared page; the loader
// has no call for either, so this shows whether a hidden container reads differently.
void ProbeStashWidgets(const PluginContext* ctx) {
    static ULONGLONG at = 0;
    const ULONGLONG now = GetTickCount64();
    if (!g_stashButtons.load() || now - at < 500 || !g_widgets || !g_widgets->findPanel || !g_widgets->findWidget || !g_widgets->getWidgetRect) return;
    at = now;
    Widgets::WidgetHandle panel = 0;
    if (g_widgets->findPanel(ctx, "BankExpansionLayout", &panel) != Widgets::Result::Success || !panel) return;
    static const char* const names[] = {"grid", "basicstash_container", "advancedstash_gems", "advancedstash_materials",
                                        "advancedstash_runes", "SharedStashTabContainer", "StashNavigation",
                                        "StashLeftArrow", "StashRightArrow", "CurrentSharedStashText", "gold_amount"};
    std::string line = "gamestate: stash widgets";
    for (const char* name : names) {
        Widgets::WidgetHandle widget = 0;
        Widgets::Rect r {};
        const auto found = g_widgets->findWidget(ctx, panel, name, &widget);
        const auto read = found == Widgets::Result::Success && widget ? g_widgets->getWidgetRect(ctx, widget, &r) : found;
        char part[96];
        if (read == Widgets::Result::Success) std::snprintf(part, sizeof part, " | %s %d,%d %dx%d", name, int(r.x), int(r.y), int(r.width), int(r.height));
        else std::snprintf(part, sizeof part, " | %s r%u", name, unsigned(read));
        line += part;
    }
    static std::string last;
    if (line != last) { last = line; Log(line.c_str()); }
}

#ifdef D2RVR_NATIVE_OPENXR
// Rune and gem counts take loose stones only (owner 2026-12-13: "only runes in
// cube/inv/stash apply"). A stone counts only when it lies in a cell of its own
// on one of the four storage pages; a socketed stone fails that (it shares its
// parent's cell, is off the grid, or has a body location). The walk does not
// hand back the stones inside a stored runeword at all (owner's 2026-12-14 log
// against his save: his Stealth's Tal and Eth were never listed), so nothing is
// taken off for stored runewords: that once cost him a real Tal.
struct RuneTally {
    std::vector<Items::ItemInfo> items;
};
Inventory::IterationAction __cdecl CountRunes(const PluginContext*,const Items::ItemInfo* item,void* data) noexcept {
    if(item)static_cast<RuneTally*>(data)->items.push_back(*item);
    return Inventory::IterationAction::Continue;
}
bool LooseStorage(Items::ItemContainer c){
    using C=Items::ItemContainer;
    return c==C::Inventory||c==C::Cube||c==C::PersonalStash||c==C::SharedStash;
}
bool SamePage(const Items::ItemInfo& a,const Items::ItemInfo& b){
    return a.container==b.container&&a.inventoryPage==b.inventoryPage&&
        (a.container!=Items::ItemContainer::SharedStash||a.sharedStashPage==b.sharedStashPage);
}
// The game's own tooltip, one line, for the log only.
std::string GuideTooltip(const PluginContext* ctx,ItemHandle item){
    if(!g_items||!HasItemServiceField(g_items,ItemServiceTooltipFieldEnd)||!g_items->getItemTooltip)return "-";
    static char text[4096];uint32_t needed=0;
    if(g_items->getItemTooltip(ctx,item,text,sizeof text,&needed)!=Items::Result::Success)return "-";
    std::string out(text);
    for(char& c:out)if(c=='\n'||c=='\r')c='|';
    return out.substr(0,120);
}
// Advanced tab units belong to the shared stash, not the hero's linked
// inventory. Resolve them on the owning game thread by runtime ID and class.
// Never carry a unit pointer across callbacks.
struct TabCounts {
    std::array<int,34> labels{};
    TabCounts(){labels.fill(-1);}
    void ReadLabels(const PluginContext* ctx){
        if(!g_stashButtons.load()||!g_widgets||!g_widgets->findPanel||!g_widgets->findWidget||
           !HasWidgetServiceField(g_widgets,WidgetServiceGetWidgetStateFieldEnd)||
           !HasWidgetServiceField(g_widgets,WidgetServiceGetTextFieldEnd)||!g_widgets->getText||
           !g_widgets->getWidgetState)return;
        using W=Widgets::WidgetHandle;
        constexpr auto ok=Widgets::Result::Success;
        W panel=0,tab=0;
        Widgets::State state{};
        if(g_widgets->findPanel(ctx,"BankExpansionLayout",&panel)!=ok||!panel||
           g_widgets->findWidget(ctx,panel,"advancedstash_runes",&tab)!=ok||!tab||
           g_widgets->getWidgetState(ctx,tab,&state)!=ok||!state.visible)return;
        for(int n=1;n<=33;++n){
            char code[8],text[64]{};uint32_t needed=0;
            std::snprintf(code,sizeof code,"r%02d",n);
            labels[n]=-1;
            W slot=0,label=0;
            if(g_widgets->findWidget(ctx,tab,code,&slot)!=ok||!slot||
               g_widgets->findWidget(ctx,slot,"countText",&label)!=ok||!label||
               g_widgets->getText(ctx,label,text,sizeof text,&needed)!=ok)continue;
            int value=0;
            text[sizeof text-1]=0;
            const auto end=text+std::strlen(text);
            const auto parsed=std::from_chars(text,end,value);
            if(parsed.ec==std::errc{}&&parsed.ptr==end&&value>=0)labels[n]=value;
        }
    }
};
TabCounts tabCounts;
struct TabStack {
    ItemHandle handle;
    uint32_t id,cls;
    int quantity=-1;
};
std::mutex g_tabStackMutex;
uint64_t g_tabGeneration=0,g_tabReadAt=0,g_tabStackQueuedAt=0;
std::vector<TabStack> g_tabStacks,g_tabStackAsk;

// How the game keeps a stash slot's count (owner 2026-12-14: "please find out how
// to reliably tell which runes my character has"). The Advanced Stash's Gems /
// Materials / Runes pages (Reign of the Warlock) hold one item unit per kind of
// stone, and keep it there at count 0 once emptied. Runes are not stackable items
// (misc.txt: stackable=0, AdvancedStashStackable=1), so the slot has no quantity
// stat - 70 read 0 on his four Tal - and the SDK calls every slot quantity 1. The
// count is one byte of the slot unit's item data: the game's own slot-count
// getter is "mov rax,[rcx+10h]; movzx eax,byte ptr [rax+9Ch]; ret" (also read by
// MadMike616's d2rl-rune-gem-quick-upgrade plugin, which withdraws from these
// slots). The save writes the same number in the item's x field (his save: Tal 4,
// Tir 0, Hel 0). It is read live from memory, never from the save. The getter's
// bytes are checked first (at its 3.4 RVA, else anywhere in the game's code); on a
// build without them the count is unknown, never guessed.
constexpr uint64_t SlotCountRva=0x46D9A8;
constexpr uint8_t SlotCountSig[]={0x48,0x8B,0x41,0x10,0x0F,0xB6,0x80,0x9C,0x00,0x00,0x00,0xC3};
constexpr uintptr_t SlotItemData=0x10,SlotCountOffset=0x9C;
const char* g_slotCountHow="unchecked";
bool FindInGameCode(const uint8_t* bytes,size_t size){
    const auto base=reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    if(!base)return false;
    const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE)return false;
    auto section=IMAGE_FIRST_SECTION(nt);
    int found=0;
    for(unsigned s=0;s<nt->FileHeader.NumberOfSections;++s,++section){
        if(!(section->Characteristics&IMAGE_SCN_MEM_EXECUTE)||section->Misc.VirtualSize<size)continue;
        const auto start=base+section->VirtualAddress;
        const auto end=start+section->Misc.VirtualSize-size;
        for(auto p=start;p<=end&&found<2;++p)if(*p==bytes[0]&&std::memcmp(p,bytes,size)==0)++found;
    }
    return found==1;
}
bool FindSlotCountGetter(){
    __try{return FindInGameCode(SlotCountSig,sizeof SlotCountSig);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool CheckSlotCount(){
    if(d2rsig::Check(SlotCountRva,SlotCountSig,sizeof SlotCountSig)){g_slotCountHow="game getter at its RVA";return true;}
    if(FindSlotCountGetter()){g_slotCountHow="game getter found in the game's code";return true;}
    g_slotCountHow="game getter NOT found: tab counts unknown";
    return false;
}
bool SlotCountKnown(){
    static const bool known=CheckSlotCount();
    return known;
}
void __cdecl ReadNativeStack(const PluginContext*,void* native,void* out) noexcept{
    auto& slot=*static_cast<TabStack*>(out);
    uint32_t header[4]{};
    if(!SlotCountKnown()||!native||!framevr::ReadMemory(header,native,sizeof header)||
       header[0]!=4||header[1]!=slot.cls||header[2]!=slot.id||header[3]!=0)return;
    uintptr_t data=0;uint8_t count=0;
    if(!framevr::ReadMemory(&data,reinterpret_cast<const uint8_t*>(native)+SlotItemData,sizeof data)||data<0x10000||
       !framevr::ReadMemory(&count,reinterpret_cast<const void*>(data+SlotCountOffset),sizeof count))return;
    slot.quantity=count;
}
// A remote client has no local game thread. The item row of the global
// client table includes shared stash units omitted from the hero's inventory.
void ReadClientStacks(const PluginContext* ctx,std::vector<TabStack>& slots){
    if(slots.empty())return;
    const auto read=[](uintptr_t addr,void* out,size_t bytes){
        return addr>=0x10000&&addr<=UINTPTR_MAX-bytes&&
            framevr::ReadMemory(out,reinterpret_cast<const void*>(addr),bytes);
    };
    const auto table=clientunits::ClientTable(read);
    uintptr_t heads[128]{};
    if(!table||!read(table+4*0x400,heads,sizeof heads))return;
    size_t remaining=slots.size();
    unsigned visited=0;
    for(auto unit:heads)for(unsigned depth=0;unit&&depth<256&&visited++<4096;++depth){
        uint32_t header[4]{};uintptr_t next=0;
        if(unit>UINTPTR_MAX-0x160||!read(unit,header,sizeof header)||header[0]!=4||
           !read(unit+0x158,&next,sizeof next))break;
        if(header[3]==0)for(auto& slot:slots){
            if(slot.quantity>=0||slot.id!=header[2]||slot.cls!=header[1])continue;
            ReadNativeStack(ctx,reinterpret_cast<void*>(unit),&slot);
            if(slot.quantity>=0&&!--remaining)return;
            break;
        }
        unit=next;
    }
}
void __cdecl ReadTabStacks(const PluginContext* ctx,void*) noexcept{
    uint64_t generation;
    std::vector<TabStack> ask;
    {
        std::lock_guard lock(g_tabStackMutex);
        generation=g_tabGeneration;
        ask.swap(g_tabStackAsk);
        g_tabStackQueuedAt=0;
    }
    if(ask.empty())return;
    uintptr_t game=0,self=0;
    const bool local=melee::LocalServer(game,self);
    for(auto& slot:ask){
        if(local){
            const auto unit=melee::ServerUnit(game,4,slot.id);
            ReadNativeStack(ctx,reinterpret_cast<void*>(unit),&slot);
        }
        if(slot.quantity<0&&g_items&&g_items->editNativeItem)
            g_items->editNativeItem(ctx,slot.handle,&ReadNativeStack,&slot);
    }
    std::lock_guard lock(g_tabStackMutex);
    if(generation==g_tabGeneration){g_tabStacks.swap(ask);g_tabReadAt=GetTickCount64();}
}
void AskTabStacks(const PluginContext* ctx,std::vector<TabStack> slots){
    if(!g_threads||!g_threads->runOnGameThread||slots.empty())return;
    const ULONGLONG now=GetTickCount64();
    {
        std::lock_guard lock(g_tabStackMutex);
        g_tabStackAsk=std::move(slots);
        if(g_tabStackQueuedAt&&now-g_tabStackQueuedAt<2000)return;
        g_tabStackQueuedAt=now;
    }
    if(g_threads->runOnGameThread(ctx,&ReadTabStacks,nullptr)!=Threads::Result::Success){
        std::lock_guard lock(g_tabStackMutex);
        if(g_tabStackQueuedAt==now)g_tabStackQueuedAt=0;
    }
}
void TallyStones(const PluginContext* ctx,const RuneTally& tally,framevr::runeguide::Snapshot& stock){
    namespace catalog=framevr::collection;
    namespace rs=framevr::runeguide::stock;
    const auto& items=tally.items;
    std::vector<rs::Stone> stones(items.size());
    std::vector<bool> stone(items.size(),false),shares(items.size(),false),fromGame(items.size(),false);
    std::vector<const char*> origin(items.size(),nullptr);
    std::vector<int> labelMismatch(items.size(),-1);
    std::vector<TabStack> tabHandles,answer;
    {
        std::lock_guard lock(g_tabStackMutex);
        if(GetTickCount64()-g_tabReadAt<=2000)answer=g_tabStacks;
    }
    int seen=0;
    for(size_t i=0;i<items.size();++i){
        const auto& s=items[i];
        const int rune=framevr::lootbeams::RuneNumber(s.code),gem=framevr::runeguide::GemIndex(s.code);
        if(!rune&&!gem)continue;
        stone[i]=true;++seen;
        // The stash's Gems / Materials / Runes tabs (owner 2026-12-13 log: shared
        // stash, no tab number, one row, one unit per kind of stone in the order
        // they arrived, its x only that order): each is its own slot.
        const bool tab=s.container==Items::ItemContainer::SharedStash&&s.sharedStashPage==UINT32_MAX;
        // The stone held on the cursor (taken from a page, not yet put down) is still his.
        const bool cursor=s.container==Items::ItemContainer::Cursor;
        bool ok=cursor?s.socketCount==0:LooseStorage(s.container)&&s.bodyLocation==0&&s.socketCount==0&&
            s.x>=0&&s.y>=0&&(tab?(s.y==0&&s.x<256):(s.x<16&&s.y<16));
        for(size_t j=0;ok&&!cursor&&j<items.size();++j){
            if(j==i||!SamePage(items[j],s))continue;
            if(tab?(items[j].x==s.x&&items[j].y==s.y):catalog::CoversCell(items[j],s.x,s.y)){ok=false;shares[i]=true;}
        }
        auto& st=stones[i];
        st.loose=ok;st.advancedTab=tab;st.sdkQuantity=int(s.quantity);
        if(tab&&ok)tabHandles.push_back({s.handle,s.runtimeId,s.classId});
    }
    ReadClientStacks(ctx,tabHandles);
    bool needServer=false;
    size_t slotIndex=0;
    for(size_t i=0;i<items.size();++i){
        auto& st=stones[i];
        if(!st.advancedTab||!st.loose)continue;
        auto& slot=tabHandles[slotIndex++];
        const int rune=framevr::lootbeams::RuneNumber(items[i].code);
        // The slot's count byte (SlotCountOffset), read just now from the
        // client's own unit; 0 is a real, emptied slot. Only when the client
        // unit was not found does the game thread's last answer stand in.
        int quantity=slot.quantity;
        if(quantity>=0)origin[i]="slot/";
        else for(const auto& cached:answer){
            if(cached.id!=slot.id||cached.cls!=slot.cls||cached.handle!=slot.handle)continue;
            if(cached.quantity>=0){quantity=cached.quantity;fromGame[i]=true;origin[i]="slot(game)/";}
            break;
        }
        if(quantity<0)needServer=true;
        // The Runes page's own count label, when it is up: a cross-check only.
        if(rune&&tabCounts.labels[rune]>=0){
            if(quantity<0){quantity=tabCounts.labels[rune];origin[i]="label/";}
            else if(quantity!=tabCounts.labels[rune])labelMismatch[i]=tabCounts.labels[rune];
        }
        if(quantity<0)stock.known=false;
        else {st.unitRead=true;st.quantityStat=quantity;}
        // Always request a fresh answer, never recycle the previous quantity.
        slot.quantity=-1;
    }
    if(needServer)AskTabStacks(ctx,std::move(tabHandles));
    const bool readable=rs::StacksReadable(stones);
    int counted=0;
    std::vector<int> taken(items.size(),0);
    for(size_t i=0;i<items.size();++i){
        if(!stone[i])continue;
        const int n=rs::Count(stones[i],readable);
        taken[i]=n;
        if(!n)continue;
        ++counted;
        const int rune=framevr::lootbeams::RuneNumber(items[i].code);
        auto& count=rune?stock.counts[rune]:stock.gems[framevr::runeguide::GemIndex(items[i].code)];
        count+=std::min(INT_MAX-count,n);
    }
    // Whenever the picture changes: every stone, how it was read and what it gave,
    // then the totals, so a count can be checked against the stash by eye.
    static uint64_t lastSignature=0;
    uint64_t signature=uint64_t(seen)*1000003u+uint64_t(counted)*7919u+uint64_t(stock.known)*31u+uint64_t(readable);
    for(size_t i=0;i<items.size();++i)
        if(stone[i])signature=signature*31+uint64_t(items[i].runtimeId)*1009u+uint64_t(taken[i]);
    if(signature==lastSignature)return;
    lastSignature=signature;
    char line[400];
    std::snprintf(line,sizeof line,"Frame runewords: %d stones seen, %d places counted; %zu Runes/Gems page slots (slot counts: %s), counts %s",
        seen,counted,slotIndex,g_slotCountHow,stock.known?"complete":"pending");
    Log(line);
    static constexpr const char* names[]={"","El","Eld","Tir","Nef","Eth","Ith","Tal","Ral","Ort","Thul","Amn",
        "Sol","Shael","Dol","Hel","Io","Lum","Ko","Fal","Lem","Pul","Um","Mal","Ist","Gul","Vex","Ohm","Lo","Sur","Ber","Jah","Cham","Zod"};
    // Where each stone lies, in the words he sees in the game.
    const auto place=[&](const Items::ItemInfo& s,bool tab){
        using C=Items::ItemContainer;
        if(tab)return std::string("rune/gem page");
        switch(s.container){
            case C::Inventory:return std::string("inventory");
            case C::Cube:return std::string("cube");
            case C::PersonalStash:return std::string("personal stash");
            case C::SharedStash:return "shared stash tab "+std::to_string(int(s.sharedStashPage)+1);
            case C::Cursor:return std::string("cursor");
            default:return "container "+std::to_string(unsigned(s.container));
        }
    };
    for(size_t i=0;i<items.size();++i){
        if(!stone[i])continue;
        const auto& s=items[i];
        const int rune=framevr::lootbeams::RuneNumber(s.code);
        char code[5]{};std::memcpy(code,&s.code,4);
        char label[32]="";
        if(labelMismatch[i]>=0)std::snprintf(label,sizeof label," (page label says %d)",labelMismatch[i]);
        std::snprintf(line,sizeof line,"Frame runewords:   %-5s %-4s in %s x=%d y=%d: counts %d%s [%s sdk qty=%d, read %s%d] id=%u%s",
            rune?names[rune]:"gem",code,place(s,stones[i].advancedTab).c_str(),int(s.x),int(s.y),taken[i],
            stones[i].loose?"":" (left out: socketed or not on a page)",stones[i].advancedTab?"slot":"item",int(s.quantity),
            origin[i]?origin[i]:"",stones[i].advancedTab?stones[i].quantityStat:int(s.quantity),unsigned(s.runtimeId),label);
        Log(line);
    }
    // Per place, then the totals: one line each to hold against the stash by eye.
    std::map<std::string,std::array<int,34>> byPlace;
    for(size_t i=0;i<items.size();++i){
        const int rune=stone[i]?framevr::lootbeams::RuneNumber(items[i].code):0;
        if(!rune||!taken[i])continue;
        auto& row=byPlace.try_emplace(place(items[i],stones[i].advancedTab)).first->second;
        row[rune]+=taken[i];
    }
    for(const auto& [where,row]:byPlace){
        std::string text="Frame runewords: runes in "+where+":";
        for(int n=1;n<=33;++n)if(row[n]){text+=' ';text+=names[n];text+=' '+std::to_string(row[n]);}
        Log(text.c_str());
    }
    std::string totals="Frame runewords: runes owned:";
    for(int n=1;n<=33;++n)if(stock.counts[n]){totals+=' ';totals+=names[n];totals+=' '+std::to_string(stock.counts[n]);}
    Log(totals.c_str());
}
uint32_t GuideBaseCode(uint32_t id) {
    // Resolve through the same public table lookup as the wishlist. The
    // packed item row does not guarantee a readable FourCC field.
    static auto bank=g_bank;
    static std::map<uint32_t,uint32_t> codes;
    if(bank!=g_bank){bank=g_bank;codes.clear();}
    if(codes.empty())for(auto code:framevr::collection::BaseCodes()){
        DataTables::RowView row{};row.structSize=DataTables::RowViewSize;
        if(g_tables->findRowByCode(g_ctx,g_bank,DataTables::TableId::Items,code,&row)==DataTables::Result::Success)
            codes.emplace(row.rowIndex,code);
    }
    const auto it=codes.find(id);
    return it==codes.end()?0:it->second;
}

const GameRuleService* guideRules=nullptr;
struct GuideLookup {
    uint32_t runtimeId,classId;
    Items::ItemInfo info{};
};
Inventory::IterationAction __cdecl FindBase(const PluginContext*,const Items::ItemInfo* item,void* data) noexcept {
    auto& lookup=*static_cast<GuideLookup*>(data);
    if(!item||item->runtimeId!=lookup.runtimeId||item->classId!=lookup.classId)
        return Inventory::IterationAction::Continue;
    lookup.info=*item;
    return Inventory::IterationAction::Stop;
}
Items::ItemInfo GuideItem(const PluginContext* ctx,PlayerHandle player,uint32_t id,uint32_t runtimeId,bool ground){
    GuideLookup lookup{runtimeId,id};
    using C=Items::ItemContainer;
    for(auto container:{C::Inventory,C::PersonalStash,C::SharedStash,C::Equipment,C::Cube,C::Trade,C::Ground}){
        if(ground!=(container==C::Ground))continue;
        Inventory::ItemFilter filter{};filter.structSize=Inventory::ItemFilterSize;
        filter.containerMask=Items::ContainerBit(container);
        g_inventory->forEachInventoryItem(ctx,player,&filter,&FindBase,&lookup);
        if(lookup.info.handle)break;
    }
    return lookup.info;
}
struct GuideCell {
    Items::ItemContainer container=Items::ItemContainer::Inventory;
    int x=0,y=0,page=-1,body=0,rune=0;
    Items::ItemInfo item{};
};
Inventory::IterationAction __cdecl FindGuideCell(const PluginContext*,const Items::ItemInfo* item,void* data) noexcept {
    auto& cell=*static_cast<GuideCell*>(data);
    if(!item||item->container!=cell.container||
       (cell.page>=0&&item->sharedStashPage!=uint32_t(cell.page)))return Inventory::IterationAction::Continue;
    if(cell.body?item->bodyLocation!=cell.body:!framevr::collection::CoversCell(*item,cell.x,cell.y))
        return Inventory::IterationAction::Continue;
    cell.item=*item;
    return Inventory::IterationAction::Stop;
}
// The image-strip reader only handles the original 2244-wide stash.
// Resolve other render sizes through the controller panel instead.
void GuideStashPage(const PluginContext* ctx,int& tab,int& page){
    namespace nav=framevr::stashnav;
    if(!g_widgets||!g_widgets->findPanel||!g_widgets->findWidget||
       !HasWidgetServiceField(g_widgets,WidgetServiceGetWidgetStateFieldEnd)||!g_widgets->getWidgetState)return;
    Widgets::WidgetHandle panel=0;
    if(g_widgets->findPanel(ctx,"BankExpansionLayout",&panel)!=Widgets::Result::Success||!panel)return;
    auto visible=[&](const char* name){
        Widgets::WidgetHandle w=0;
        Widgets::State state{};
        return g_widgets->findWidget(ctx,panel,name,&w)==Widgets::Result::Success&&w&&
            g_widgets->getWidgetState(ctx,w,&state)==Widgets::Result::Success&&state.visible;
    };
    if(visible("advancedstash_runes")){tab=nav::Runes;return;}
    if(!visible("basicstash_container"))return;
    if(!visible("SharedStashTabContainer")){tab=nav::Personal;return;}
    tab=nav::Shared;
    if(!HasWidgetServiceField(g_widgets,WidgetServiceGetTextFieldEnd)||!g_widgets->getText)return;
    Widgets::WidgetHandle w=0;
    char text[128]{};uint32_t needed=0;
    if(g_widgets->findWidget(ctx,panel,"CurrentSharedStashText",&w)!=Widgets::Result::Success||!w||
       g_widgets->getText(ctx,w,text,sizeof text,&needed)!=Widgets::Result::Success)return;
    int number=0;
    for(char c:text){
        if(!c)break;
        if(c>='0'&&c<='9'){number=number*10+c-'0';if(number>nav::PlayerPages)return;}
        else if(number)break;
    }
    if(number)page=number;
}
GuideCell GuideUnderLaser(const PluginContext* ctx,PlayerHandle player,framevr::runeguide::Pointer& p){
    using C=Items::ItemContainer;
    namespace nav=framevr::stashnav;
    GuideCell cell;
    auto grid=[&](float x,float y,float step,int rows){
        const float u=(p.x-x)/step,v=(p.y-y)/step;
        if(!(u>=0&&u<10&&v>=0&&v<rows))return false;
        cell.x=int(u);cell.y=int(v);return true;
    };
    const bool stash=g_stashButtons.load();
    constexpr float scale=3840.f/2244.f;
    if(stash&&p.x<1920){
        if(p.tab<0||(p.tab==nav::Shared&&p.page==nav::PageUnknown))GuideStashPage(ctx,p.tab,p.page);
        if(p.tab==nav::Runes){
            for(const auto& slot:framevr::stashslots::Slots)
                if(slot.tab==nav::Runes&&std::abs(p.x-slot.x*scale)<28*scale&&std::abs(p.y-slot.y*scale)<28*scale){
                    cell.rune=(slot.code[1]-'0')*10+slot.code[2]-'0';break;
                }
            return cell;
        }
        if(p.tab==nav::Shared&&p.page>=1&&p.page<=nav::PlayerPages){
            cell.container=C::SharedStash;cell.page=p.page-1;
        }else if(p.tab==nav::Personal)cell.container=C::PersonalStash;
        else return cell;
        if(!grid(414*scale,242*scale,57.2f*scale,10))return cell;
    }else{
        if(!stash&&!framevr::runeguide::inventoryOpen.load())return cell;
        Widgets::WidgetHandle panel=0;
        Widgets::Rect bounds{};
        const bool available=g_widgets&&g_widgets->findPanel&&g_widgets->findWidget&&g_widgets->getWidgetRect&&
            g_widgets->findPanel(ctx,"PlayerInventoryExpansionLayout",&panel)==Widgets::Result::Success&&panel&&
            g_widgets->getWidgetRect(ctx,panel,&bounds)==Widgets::Result::Success;
        auto rect=[&](const char* name,Widgets::Rect& r){
            Widgets::WidgetHandle w=0;
            if(!available||g_widgets->findWidget(ctx,panel,name,&w)!=Widgets::Result::Success||!w||
               g_widgets->getWidgetRect(ctx,w,&r)!=Widgets::Result::Success||r.width<=0||r.height<=0)return false;
            // The controller panel anchors at 39.7% of the 2160-high band.
            r.x+=1920+bounds.x;r.y+=858+bounds.y;return true;
        };
        Widgets::Rect r{};
        const bool inGrid=rect("grid",r)?grid(r.x,r.y,r.width/10.f,4):
            grid(1244*scale,668*scale,57.2f*scale,4);
        if(!inGrid){
            static constexpr const char* names[]={"slot_head","slot_torso","slot_right_arm","slot_left_arm"};
            constexpr int bodies[]={1,3,4,5};
            for(int i=0;i<4;++i)if(rect(names[i],r)&&p.x>=r.x&&p.x<r.x+r.width&&p.y>=r.y&&p.y<r.y+r.height){
                cell.body=bodies[i];break;
            }
            if(!cell.body)return cell;
            cell.container=C::Equipment;
            ItemHandle held=InvalidItemHandle;
            if(g_inventory->getEquippedItem&&g_items&&g_items->getItemInfo&&
               g_inventory->getEquippedItem(ctx,player,cell.body,&held)==Inventory::Result::Success&&held){
                Items::ItemInfo info{};info.structSize=sizeof info;
                if(g_items->getItemInfo(ctx,held,&info)==Items::Result::Success){
                    cell.item=info;return cell;
                }
            }
        }
    }
    Inventory::ItemFilter filter{};filter.structSize=Inventory::ItemFilterSize;
    filter.containerMask=Items::ContainerBit(cell.container);
    g_inventory->forEachInventoryItem(ctx,player,&filter,&FindGuideCell,&cell);
    return cell;
}
void ReadPotential(const PluginContext* ctx,PlayerHandle player,uint32_t code,bool ground,
                   framevr::runeguide::Snapshot& stock,const Items::ItemInfo& direct){
    const auto limits=framevr::collection::SocketLimits(code);
    if(!limits[0]&&!limits[2]&&!limits[4])return;
    stock.limits=limits;
    stock.quality=int((stock.target>>29)&3);
    stock.types=framevr::collection::ItemTypeChain(code);
    const auto item=direct.handle?direct:GuideItem(ctx,player,stock.itemClass,uint32_t(stock.target>>32),ground);
    if(item.handle){
        if(item.socketCount||int(item.quality)!=stock.quality){stock.types.clear();return;}
        stock.itemLevel=int(item.itemLevel);
        uint32_t maximum=0;
        if(guideRules&&guideRules->getMaxSockets&&
           guideRules->getMaxSockets(ctx,item.handle,&maximum)==GameRules::Result::Success&&maximum<=6){
            stock.maximum=int(maximum);
            if(!maximum)stock.types.clear();
            return;
        }
    }
    if(stock.itemLevel>0){
        stock.maximum=limits[stock.itemLevel<=limits[1]?0:stock.itemLevel<=limits[3]?2:4];
        if(!stock.maximum)stock.types.clear();
    }
    else if(limits[0]==limits[2]&&limits[2]==limits[4])stock.maximum=limits[0];
}
// Contribute to the native item text before D2R measures and places it.
// Never build another tooltip from inside this callback.
void __cdecl GuideDescription(const PluginContext* ctx,SharedEvents::ItemTooltipEvent* e,void*) noexcept {
    namespace guide=framevr::runeguide;
    if(!guide::enabled.load()||g_pauseOpen.load()||!g_items||!g_items->getItemInfo||
       !e||e->structSize<SharedEvents::ItemTooltipEventRequiredSize||!e->text||!e->item)return;
    Items::ItemInfo info{};info.structSize=sizeof info;
    if(g_items->getItemInfo(ctx,e->item,&info)!=Items::Result::Success||!LooseStorage(info.container))return;
    if(!framevr::lootbeams::RuneNumber(info.code)){
        if(info.quality<Items::Quality::Inferior||info.quality>Items::Quality::Superior)return;
        if(!info.socketCount&&!(info.stateFlags&0x04000000u)){
            const auto limits=framevr::collection::SocketLimits(info.code);
            if(!limits[0]&&!limits[2]&&!limits[4])return;
            uint32_t maximum=0;
            if(guideRules&&guideRules->getMaxSockets&&
               guideRules->getMaxSockets(ctx,e->item,&maximum)==GameRules::Result::Success){
                if(!maximum)return;
            }else if(info.itemLevel&&!limits[info.itemLevel<=limits[1]?0:info.itemLevel<=limits[3]?2:4])return;
        }
    }
    constexpr char gold[]="\xEE\x81\xBE" "4";
    const char* hint=guide::lang::Tr("Hold Y for Runeword Guide");
    const size_t n=std::strlen(hint);
    if(sizeof gold+n>e->capacity)return;
    std::memcpy(e->text,gold,sizeof gold-1);
    std::memcpy(e->text+sizeof gold-1,hint,n+1);
    e->length=uint32_t(sizeof gold-1+n);
}
void UpdateWishlist(const framevr::runeguide::Snapshot& stock,const framevr::runeguide::Pins& pins){
    namespace guide=framevr::runeguide;
    namespace catalog=framevr::collection;
    static guide::Pins previous;
    static std::array<int,34> counts{};
    static bool known=false;
    static auto bank=g_bank;
    static std::map<uint32_t,std::string> types;
    static std::array<int,34> required{};
    static guide::Wishlist result;
    const auto& library=catalog::TabLibrary();
    constexpr auto category=catalog::Category::Runewords;
    if(!library.Size(category))return;
    if(previous!=pins||bank!=g_bank||stock.session!=result.session||!guide::Wishes()){
        if(bank!=g_bank){types.clear();bank=g_bank;}
        previous=pins;required={};result={};result.session=stock.session;
        // Resolve base IDs once per bank, only after the first pin.
        if(types.empty())for(auto code:catalog::BaseCodes()){
            const auto chain=catalog::ItemTypeChain(code);
            if(!catalog::RunewordFits(chain,"weap tors helm shld"))continue;
            DataTables::RowView row{};row.structSize=DataTables::RowViewSize;
            if(g_tables->findRowByCode(g_ctx,g_bank,DataTables::TableId::Items,code,&row)==DataTables::Result::Success)
                types.emplace(row.rowIndex,chain);
        }
        for(uint32_t i=0;i<library.Size(category);++i){
            const auto* entry=library.At(category,i);
            if(!entry||!pins.ids.count(entry->recordId))continue;
            std::istringstream input(entry->extra);
            std::string code;int sockets=0;
            std::array<int,34> need{};
            while(input>>code){
                const int n=framevr::lootbeams::RuneNumber(catalog::Library::CodeOf(code));
                if(n){++need[n];++sockets;}
            }
            if(sockets<2||sockets>6)continue;
            for(int n=1;n<=33;++n)required[n]=std::max(required[n],need[n]);
            for(const auto& [id,chain]:types)
                if(catalog::RunewordFits(chain,entry->base))result.bases[id]|=1u<<sockets;
        }
    }else if(counts==stock.counts&&known==stock.known)return;
    counts=stock.counts;known=stock.known;
    for(int n=1;n<=33;++n)result.missing[n]=known&&counts[n]<required[n];
    guide::PublishWishes(std::make_shared<const guide::Wishlist>(result));
}
void ReadRuneGuide(const PluginContext* ctx,PlayerHandle player,uint64_t now) {
    namespace guide=framevr::runeguide;
    static PlayerHandle session=InvalidPlayerHandle;
    static uint64_t next=0;
    static auto runeBank=g_bank;
    static std::array<uint32_t,34> classes{};
    static guide::Snapshot stock;
    if(player!=session) {
        {std::lock_guard lock(g_tabStackMutex);++g_tabGeneration;g_tabStacks.clear();g_tabStackAsk.clear();g_tabStackQueuedAt=0;}
        tabCounts=TabCounts{};
        session=player;classes={};stock={};next=0;guide::Publish({});guide::PublishWishes(nullptr);
    }
    if(player==InvalidPlayerHandle||!g_inventory||!g_inventory->forEachInventoryItem)return;
    if(!guide::enabled.load()){   // [collection] rune_guide=0: nothing sampled, shown or beamed
        if(stock.target||stock.known){stock={};guide::Publish({});guide::PublishWishes(nullptr);}
        guide::hoveredAt.store(0);guide::groundAt.store(0);
        return;
    }
    if(g_pauseOpen.load()){
        guide::hoveredAt.store(0);guide::groundAt.store(0);
        if(stock.target){stock.target=0;guide::Publish({});}
        return;
    }
    if(g_stashButtons.load())tabCounts.ReadLabels(ctx);
    auto pointer=guide::Laser();
    const bool laser=(g_stashButtons.load()||guide::inventoryOpen.load())&&pointer.at&&(pointer.at>now||now-pointer.at<350);
    const bool ground=!laser&&!g_menu.load()&&!g_stashButtons.load()&&!guide::inventoryOpen.load();
    const auto cell=laser?GuideUnderLaser(ctx,player,pointer):GuideCell{};
    const auto& direct=cell.item;
    const int directRune=cell.rune?cell.rune:framevr::lootbeams::RuneNumber(direct.code);
    uint64_t target=guide::Hover(now,ground);
    if(directRune)target=0x10000000u|uint32_t(directRune);
    else if(direct.handle){
        const auto quality=uint32_t(direct.quality);
        target=0;
        if(quality>=1&&quality<=3){
            const auto key=(uint64_t(direct.runtimeId)<<32)|direct.classId;
            if((direct.stateFlags&0x04000000u)||
               ((direct.socketedItemCount||direct.prefixIds[0])&&framevr::collection::RunewordRecordOf(direct)!=UINT32_MAX))
                target=key|0x40000000u;
            else if(direct.socketCount)target=direct.classId|(uint64_t(direct.socketCount)<<32);
            else target=key|0x80000000u|(quality<<29);
        }
    }
    const bool candidate=(target&0x80000000u)!=0;
    const auto id=uint32_t(target)&0x1fffffffu;
    const bool completed=!candidate&&(target&0x40000000u);
    const bool lookupSockets=!candidate&&!completed&&(target&0x20000000u);
    const int sockets=candidate||completed||lookupSockets?0:int(target>>32);
    const bool browsing=guide::browsing.load();
    const auto pins=guide::Pinned();
    const bool tracking=!pins.ids.empty();
    if(!tracking&&guide::Wishes())guide::PublishWishes(nullptr);
    if(laser||target){
        static uint64_t reportAt=0;
        if(now>=reportAt){
            reportAt=now+3000;
            char line[192];
            std::snprintf(line,sizeof line,"Frame runewords: %s xy=%.0f,%.0f tab=%d page=%d direct=%d rune=%d target=%llx",
                ground?"ground":laser?"laser":"tooltip",pointer.x,pointer.y,pointer.tab,pointer.page,
                int(direct.handle!=0),directRune,(unsigned long long)target);
            Log(line);
        }
    }
    if(!target&&!browsing&&!tracking){
        if(stock.target){stock.target=0;guide::Publish({});}
        return;
    }
    if(runeBank!=g_bank){classes={};runeBank=g_bank;}
    if(!classes[1]&&g_tables&&g_tables->findRowByCode) {
        for(int i=1;i<=33;++i) {
            DataTables::RowView row{};row.structSize=DataTables::RowViewSize;
            const auto code=DataTables::MakeFourCC('r',char('0'+i/10),char('0'+i%10),' ');
            if(g_tables->findRowByCode(ctx,g_bank,DataTables::TableId::Items,code,&row)==DataTables::Result::Success)
                classes[i]=row.rowIndex;
        }
    }
    const auto found=std::find(classes.begin()+1,classes.end(),id);
    const int rune=directRune?directRune:(id&&found!=classes.end()?int(found-classes.begin()):0);
    static bool wasGround=false;
    static uint64_t retry=0;
    const bool incomplete=(!rune&&(candidate||sockets||lookupSockets)&&stock.types.empty())||(completed&&stock.evaluation.name=="Runeword")||(stock.quality&&!stock.itemLevel);
    if(stock.target!=target||ground!=wasGround||(incomplete&&now>=retry)){
        stock.target=target;stock.itemClass=id;wasGround=ground;retry=now+1000;
        stock.evaluation={};stock.rune=stock.sockets=0;
        stock.types.clear();stock.quality=stock.itemLevel=stock.maximum=0;stock.limits={};
        if(completed){
            const auto item=direct.handle?direct:GuideItem(ctx,player,id,uint32_t(target>>32),ground);
            if(item.handle)stock.evaluation=guide::rolls::Evaluate(ctx,g_items,item);
            if(stock.evaluation.name.empty())stock.evaluation={"Runeword","Item rolls unavailable",{}};
        }else if(!rune&&lookupSockets){
            const auto item=direct.handle?direct:GuideItem(ctx,player,id,uint32_t(target>>32),ground);
            if(item.handle&&item.socketCount&&item.socketCount<=6){
                stock.sockets=int(item.socketCount);
                stock.types=framevr::collection::ItemTypeChain(item.code);
            }
        }else if(!rune&&(sockets||candidate)){
            const auto code=direct.handle?direct.code:(g_tables&&g_tables->findRowByCode?GuideBaseCode(id):0);
            if(sockets)stock.types=framevr::collection::ItemTypeChain(code);
            else if(code)ReadPotential(ctx,player,code,ground,stock,direct);
        }
    }

    if(!completed&&!rune&&stock.types.empty()&&!browsing&&!tracking){
        guide::Publish({});
        return;
    }
    if(now>=next||g_stashButtons.load()||guide::inventoryOpen.load()) {
        next=now+(g_stashButtons.load()||guide::inventoryOpen.load()?0:tracking&&!target&&!browsing?1000:500);
        stock.counts={};stock.gems={};stock.session=player;
        Inventory::ItemFilter filter{};filter.structSize=Inventory::ItemFilterSize;
        using C=Items::ItemContainer;
        stock.known=true;
        RuneTally tally;
        for(auto container:{C::Inventory,C::Cube,C::PersonalStash,C::SharedStash}) {
            filter.containerMask=Items::ContainerBit(container);
            if(g_inventory->forEachInventoryItem(ctx,player,&filter,&CountRunes,&tally)!=Inventory::Result::Success)
                stock.known=false;
        }
        // A stone on the cursor, mid-move between pages, still counts.
        ItemHandle held=InvalidItemHandle;
        if(g_inventory->getCursorItem&&g_inventory->getCursorItem(ctx,player,&held)==Inventory::Result::Success&&held!=InvalidItemHandle){
            Items::ItemInfo info{};info.structSize=sizeof info;
            if(g_items->getItemInfo(ctx,held,&info)==Items::Result::Success){info.container=C::Cursor;tally.items.push_back(info);}
        }
        TallyStones(ctx,tally,stock);
        if(!stock.known&&next>now)next=now+200;
    }
    stock.itemClass=id;
    if(!lookupSockets)stock.sockets=sockets;
    stock.rune=rune;stock.pinned=pins;
    if(tracking&&g_tables&&g_tables->findRowByCode)UpdateWishlist(stock,pins);
    guide::Publish(stock,now,ground);
}
#endif

// On the UI thread: the two hands of the active set.
void QueueMenuSurvey(const char* panel);   // below: the menu survey
void RunMenuSurvey();
void __cdecl ReadItems(const PluginContext* ctx, void* token) noexcept {
    g_uiThread.store(GetCurrentThreadId(),std::memory_order_relaxed);
    {std::lock_guard lock(g_readMutex);if(!g_readTicket.Claim(reinterpret_cast<uintptr_t>(token)))return;}
    PlayerHandle player = InvalidPlayerHandle;
    const bool havePlayer = g_inventory && g_inventory->getLocalPlayer(ctx, &player) == Inventory::Result::Success && player != InvalidPlayerHandle;
    g_player.store(havePlayer ? player : 0);
    g_tabAlerts.Session(havePlayer?player:0);
#ifdef D2RVR_NATIVE_OPENXR
    if(pcvrdesktop::Enabled())nativeui::CaptureDesktopPoseUnit(havePlayer?player:0);
#endif
    {   // the item on the cursor, for a drop outside the menu (transport MenuPointer)
        ItemHandle onCursor=InvalidItemHandle;
        g_cursorItem.store(havePlayer&&g_inventory&&g_inventory->getCursorItem&&
            g_inventory->getCursorItem(ctx,player,&onCursor)==Inventory::Result::Success&&onCursor!=InvalidItemHandle);
        g_cursorItemAt.store(GetTickCount64());
    }
    ProbeStashWidgets(ctx);
    RunMenuSurvey();
#ifdef D2RVR_NATIVE_OPENXR
    ReadRuneGuide(ctx,havePlayer?player:InvalidPlayerHandle,GetTickCount64());
    respec::Poll();   // Reset Skills & Stats: the minted token's native use (respec.cpp)
    panelinput::MaintainWorldController(havePlayer,g_menu.load()!=0);
    MaintainToolbar(ctx);
    ReadAdvancedStats();
    ReadNoticeTexts();
    ReadGuideLanguage();
    const auto now=GetTickCount64(),mapAt=g_menuMapAt.load();
    const bool mapWanted=mapAt&&now>=mapAt&&now-mapAt<400;
    // Every menu stops the map, the held tabbed menu too: no game map is ever open under a menu
    // (2026-10-30: the leather's map, held open under it, crashed Save and Exit; dropped).
    const int mapAction=g_menuMapLease.Step(havePlayer?player:0,now,mapWanted,g_menu.load()!=0,g_autoMap.load()!=0);
    // Keep native widget calls on this UI callback, never on the XR thread.
    const bool capture=g_menuMapLease.Active(now,g_menu.load()!=0);
    MaintainMapLayout(capture);
    if(mapAction>=0)DispatchAutoMap(ctx,mapAction?(void*)1:nullptr);
    hud::MenuMapCapture(capture);
#endif
    if(!havePlayer)g_menuOpenUntil=0;
    else if(g_menuOpenUntil)FinishMenuOpen(ctx,nullptr);
    if (!g_inventory || !g_items || !havePlayer) {
        g_weapon.store(D2RVR_WEAPON_UNKNOWN);
        g_type.store(D2RVR_TYPE_UNKNOWN);
        g_held.store(0);
        g_leftShield=false;g_shieldCode.store(0);
        g_potionHeld=0;g_potionCode[0]=0;g_potionCode[1]=0;
        {std::lock_guard lock(g_meleeEquipmentMutex);g_meleeEquipment={};}
        g_flails.store(0);
        g_two.store(0);
        g_set.store(0);
#ifdef D2RVR_NATIVE_OPENXR
        interactionstate::Capture();
#endif
        Publish();
        return;
    }
    // Body locations 4/5 are the hands as the game asks for them; 11/12 the
    // other set's. Which set is active - I or II - the SDK does not say, so:
    // the item's own body location, if it reads 11/12 while it sits in the
    // hands, says set II; failing that, every swap (the two pairs trading
    // places) flips the count, starting from set I.
    std::string code[2];          // [0] right (body location 4), [1] left (5)
    int32_t ownLoc[2] = {-1, -1}; // the items' own body location
    uint32_t id[4] = {};          // runtime ids at 4, 5, 11, 12
    std::string other[2];
    uint32_t shieldVariant[2]{};
    int32_t leftDurability = -1;
    for (int i = 0; i < 4; ++i) {
        const int loc = i < 2 ? 4 + i : 9 + i;
        ItemHandle item = InvalidItemHandle;
        if (g_inventory->getEquippedItem(ctx, player, loc, &item) != Inventory::Result::Success || item == InvalidItemHandle) continue;
        Items::ItemInfo info{};
        info.structSize = sizeof info;
        if (g_items->getItemInfo(ctx, item, &info) != Items::Result::Success) continue;
        id[i] = info.runtimeId ? info.runtimeId : info.code;
        // Match prepare_potions.shield_variants without replacing the base fallback.
        if(i<2&&info.qualityRecordId>=0&&info.qualityRecordId<676){
            const auto row=uint32_t(info.qualityRecordId);
            const char prefix=info.quality==Items::Quality::Unique?'@':info.quality==Items::Quality::Set?'!':0;
            if(prefix)shieldVariant[i]=uint32_t(prefix)|(('A'+row/26)<<8)|(('A'+row%26)<<16);
        }
        // Observe both weapon sets, including repairs made while swapped.
        // Some items expose no saved seed. Never persist their runtime ID:
        // it is reassigned at load. Scope the fallback to the character and
        // the item's own equipment slot, excluding wear and stack quantity.
        const auto seed=info.itemSeed?info.itemSeed:info.generationSeed;
        uint64_t fingerprint=0;
        if(!seed){
            fingerprint=14695981039346656037ull;
            auto mix=[&](uint32_t value){fingerprint=(fingerprint^value)*1099511628211ull;};
            mix(info.code);mix(uint32_t(info.quality));mix(info.qualityRecordId);
            mix(info.itemLevel);mix(info.bodyLocation);mix(info.socketCount);
            for(auto affix:info.prefixIds)mix(affix);
            for(auto affix:info.suffixIds)mix(affix);
        }
        framevr::weaponblood::Condition(player,id[i],info.durability,info.maximumDurability,
            seed ? (uint64_t(seed)<<32)|info.code : 0,fingerprint);
        if(i<2)g_etherealId[i].store((info.stateFlags&Items::ItemStateEthereal)?id[i]:0);
        if (i < 2) { code[i] = CodeText(info.code); ownLoc[i] = info.bodyLocation; }
        else other[i - 2] = CodeText(info.code);
        if (i == 1) leftDurability = info.maximumDurability > 0 ? info.durability : -1;
    }
    g_leftDurability.store(leftDurability);
    static uint32_t lastHands[2] = {}, lastOther[2] = {};
    static bool seen = false;
    static PlayerHandle lastPlayer=InvalidPlayerHandle;
    if(lastPlayer!=player){seen=false;g_set.store(0);lastPlayer=player;}
    uint32_t set = g_set.load();
    if (ownLoc[0] == 11 || ownLoc[1] == 12) set = 2;                    // the game's own word for it
    else if (ownLoc[0] == 4 || ownLoc[1] == 5 || (seen&&!id[0]&&!id[1])) {
        // no word: a swap shows as the hands holding what the other set held
        const bool swapped = seen && (id[0] != lastHands[0] || id[1] != lastHands[1]) &&
                             id[0] == lastOther[0] && id[1] == lastOther[1] &&
                             id[2] == lastHands[0] && id[3] == lastHands[1];
        if (set == 0) set = 1;
        else if (swapped) set = set == 1 ? 2 : 1;
    }
    if (id[0] || id[1] || id[2] || id[3]) {
        seen = true;
        lastHands[0] = id[0]; lastHands[1] = id[1]; lastOther[0] = id[2]; lastOther[1] = id[3];
    }
    if (set != g_set.load()) {
        g_set.store(set);
        char b[200];
        snprintf(b, sizeof b, "gamestate: weapon set %u (hands '%s' '%s' own locations %d %d, other set '%s' '%s')", set,
                 code[0].c_str(), code[1].c_str(), ownLoc[0], ownLoc[1], other[0].c_str(), other[1].c_str());
        Log(b);
    }
    uint32_t cls = D2RVR_WEAPON_NONE;
    for (const std::string& c : code) {
        if (IsBow(c)) cls = D2RVR_WEAPON_BOW;
        else if (IsCrossbow(c) && cls != D2RVR_WEAPON_BOW) cls = D2RVR_WEAPON_CROSSBOW;
    }
    if (cls == D2RVR_WEAPON_NONE && (!code[0].empty() || !code[1].empty())) cls = D2RVR_WEAPON_MELEE;
    // The kind, whichever set: the right hand's weapon, else the left's (a bow
    // sits in the left with the quiver in the right); a hand holding no weapon
    // kind we know (a shield) is skipped. Unknown kinds fall back to the class.
    if (g_typeOffset == -2) CalibrateTypes();
    // Native inventory body locations do not identify the drawn VR wrist.
    // The tracked shield is on the left wrist even when the SDK reports it
    // in body location 4 (observed with the development Paladin).
    g_leftShield=IsShield(code[0])||IsShield(code[1]);
    const int shieldSlot=IsShield(code[0])?0:1;
    const auto& shieldCode=code[shieldSlot];
    g_shieldVariant.store(g_leftShield.load()?shieldVariant[shieldSlot]:0);
    g_shieldCode.store(g_leftShield.load()&&shieldCode.size()>=3?uint32_t(uint8_t(shieldCode[0]))|
        (uint32_t(uint8_t(shieldCode[1]))<<8)|(uint32_t(uint8_t(shieldCode[2]))<<16):0);
    // Throwing potions, thrown by hand to a spot (transport: weaponskills::RoutePotions): what each arm holds,
    // body location 4 the main hand's and 5 the off hand's, and the potion's code for the bottle that flies.
    {
        uint32_t held=0,changed=0;
        for(int i=0;i<2;++i) {
            using framevr::weaponskills::Held;
            const bool potion=IsThrowingPotion(code[i]);
            const Held kind=code[i].empty()?Held::None:potion?Held::Potion:IsShield(code[i])?Held::Shield:Held::Weapon;
            held|=uint32_t(kind)<<(i*8);
            const uint32_t potionCode=potion&&code[i].size()>=3?uint32_t(uint8_t(code[i][0]))|uint32_t(uint8_t(code[i][1]))<<8|uint32_t(uint8_t(code[i][2]))<<16|uint32_t(' ')<<24:0u;
            changed|=g_potionCode[i].exchange(potionCode)!=potionCode;
        }
        if(g_potionHeld.exchange(held)!=held||changed) {
            static const char* const names[]={"nothing","a shield","a weapon","a throwing potion"};
            char b[200];
            snprintf(b,sizeof b,"gamestate: throwing potions - the main arm (body location 4) holds %s '%s', the off arm (5) %s '%s'",
                names[held&3u],code[0].c_str(),names[(held>>8)&3u],code[1].c_str());
            if((held&0xffu)==uint32_t(framevr::weaponskills::Held::Potion)||(held>>8)==uint32_t(framevr::weaponskills::Held::Potion)||changed)Log(b);
        }
    }
    const uint32_t handTypes[2]={KindOf(code[0]),KindOf(code[1])};
    {std::lock_guard lock(g_meleeEquipmentMutex);
        if(g_meleeEquipment.id[0]!=id[0]||g_meleeEquipment.id[1]!=id[1])g_meleeEquipment={};
        g_meleeEquipment.id[0]=id[0];g_meleeEquipment.id[1]=id[1];
        g_meleeEquipment.type[0]=handTypes[0];g_meleeEquipment.type[1]=handTypes[1];
        g_meleeEquipment.flail[0]=framevr::reach::FlailCode(code[0]);g_meleeEquipment.flail[1]=framevr::reach::FlailCode(code[1]);
        g_meleeEquipment.quest[0]=uint8_t(framevr::questsmash::WeaponOf(code[0]));g_meleeEquipment.quest[1]=uint8_t(framevr::questsmash::WeaponOf(code[1]));}
    if (g_objLitOffset == -2) CalibrateObjectLights();
    if (g_twoOffset == -2 && g_typeOffset >= 0) CalibrateTwoHanded();
    uint32_t kind = KindOf(code[0]);
    int from = 0;   // the hand the kind came from
    if (!kind && (kind = KindOf(code[1])) != 0) from = 1;
    if (!kind) kind = cls == D2RVR_WEAPON_BOW ? D2RVR_TYPE_BOW : cls == D2RVR_WEAPON_CROSSBOW ? D2RVR_TYPE_CROSSBOW
                    : cls == D2RVR_WEAPON_MELEE ? D2RVR_TYPE_OTHER : D2RVR_TYPE_UNARMED;
    g_type.store(kind);
    g_held.store((code[0].empty() ? 0u : 1u) | (code[1].empty() ? 0u : 2u));
    // Two-handed: the weapon's own "2handed"; without the field, a spear, a polearm
    // or a staff (all two-handed in D2) and nothing else. In both hands: the other
    // hand's slot is empty too - a barbarian's two-handed sword beside another weapon
    // is held in one (a bow's quiver sits in the other slot, but a bow is never held so).
    uint32_t two = 0;
    if (const int t = TwoHandedOf(code[from]); t >= 0) two = (t ? D2RVR_TWO_HANDED : 0u) | D2RVR_TWO_HANDED_KNOWN;
    else if (kind == D2RVR_TYPE_SPEAR || kind == D2RVR_TYPE_POLEARM || kind == D2RVR_TYPE_STAFF) two = D2RVR_TWO_HANDED;
    if ((two & D2RVR_TWO_HANDED) && code[from ^ 1].empty()) two |= D2RVR_TWO_HANDS_ON;
    if (KindOf(code[1]) != 0) two |= D2RVR_LEFT_WEAPON;   // a weapon in the left hand (KindOf: no shield, no quiver)
    g_two.store(two);
    for(int i=0;i<2;++i){
        const auto& c=code[i];
        g_surfaceCode[i].store(handTypes[i]&&c.size()>=3?uint32_t(uint8_t(c[0]))|(uint32_t(uint8_t(c[1]))<<8)|(uint32_t(uint8_t(c[2]))<<16):0);
    }
    g_from.store((uint32_t)from);
    // Flails reach their heads (weapon_reach.h): which hands hold one, and whether the kind's own item is one.
    g_flails.store((framevr::reach::FlailCode(code[0])?1u:0u)|(framevr::reach::FlailCode(code[1])?2u:0u)|(framevr::reach::FlailCode(code[from])?4u:0u));
    if (g_wsmOffset == -2 && g_typeOffset >= 0) CalibrateAttack();
    {   // The melee attack cycle's weapon: nothing but shields in hand is hand-to-hand.
        int weapon = -1, wsm = 0;
        if ((code[0].empty() || IsShield(code[0])) && (code[1].empty() || IsShield(code[1])))
            weapon = (int)framevr::attackspeed::Weapon::HandToHand;
        else AttackInputs(code[from], (two & D2RVR_TWO_HANDS_ON) != 0, weapon, wsm);
        g_attackWeapon.store(weapon);
        g_attackWsm.store(wsm);
        AttackInputs(code[1],false,weapon,wsm);g_offAttackWeapon=weapon;g_offAttackWsm=wsm;
    }
    {   // FNV-1a over both codes: a new grip for any change of what the hands hold
        uint32_t h = 2166136261u;
        for (const std::string* c : {&code[0], &code[1]}) {
            for (const char ch : *c) { h ^= (uint8_t)ch; h *= 16777619u; }
            h ^= 0xFFu; h *= 16777619u;
        }
        g_handsKey.store(h);
    }
    static std::string told[2];
    if (code[0] != told[0] || code[1] != told[1]) {
        told[0] = code[0]; told[1] = code[1];
        char b[200];
        snprintf(b, sizeof b, "gamestate: hands right '%s' left '%s' -> %s, tab D2R %s%s%s", code[0].c_str(), code[1].c_str(),
                 cls == D2RVR_WEAPON_BOW ? "bow" : cls == D2RVR_WEAPON_CROSSBOW ? "crossbow" : cls == D2RVR_WEAPON_MELEE ? "melee" : "empty",
                 kD2RVRWeaponTypeNames[kind], !(two & D2RVR_TWO_HANDED) || cls != D2RVR_WEAPON_MELEE ? "" : (two & D2RVR_TWO_HANDS_ON) ? ", two-handed, in both hands" : ", two-handed, in one hand (the other holds something)",
                 (two & D2RVR_TWO_HANDED) && cls == D2RVR_WEAPON_MELEE && !(two & D2RVR_TWO_HANDED_KNOWN) ? " (by kind)" : "");
        Log(b);
    }
    g_weapon.store(cls);
    if (g_state) {
        memset(g_state->rightCode, ' ', 4); memset(g_state->leftCode, ' ', 4);
        memcpy(g_state->rightCode, code[0].data(), std::min<size_t>(4, code[0].size()));
        memcpy(g_state->leftCode, code[1].data(), std::min<size_t>(4, code[1].size()));
    }
    Publish();
#ifdef D2RVR_NATIVE_OPENXR
    interactionstate::Capture();
#endif
    ReadJournalRect();
    ReadNpcChoicesRect();
}

std::set<std::string> g_panels;   // open panels, UI thread only

// A panel that takes the controller away from the game. Names as D2R 3.3
// loads them (2026-10-02 log): VendorPanelLayout, PlayerInventoryExpansionLayout,
// BankExpansionLayout, HoradricCubeLayout, CharacterStatsPanel, SkillsTreePanel,
// SkillSelect, QuestLogPanelExpansion, PauseLayoutGarden. The HUD's own panels
// (HUDPanel, MiniMenuPanel, HireablesPanel, TooltipsPanel, ShowItemsPanel...)
// stay open all game and are not menus - "Menu" alone matched MiniMenuPanel.
bool IsMenuPanel(const std::string& n) {
    return framevr::panels::Modal(n);
}

bool Has(const char* s, const char* part) {
    if (!s) return false;
    for (; *s; ++s) if (_strnicmp(s, part, strlen(part)) == 0) return true;
    return false;
}

// The game's cinematics (steamvr/cinema_screen.h): the tracker under its lock - messages on the UI
// thread, world draws on the draw thread, the cap on vrcam's timer; g_cinema the answer for all.
std::mutex g_cinemaLock;
framevr::cinema::Tracker g_cinemaTracker;
std::atomic<bool> g_cinema{false},g_cinemaOn{true};
void TellCinema(const framevr::cinema::Change& c,const char* target,const char* command) {
    if(!c.changed)return;
    char b[300];
    if(c.playing)snprintf(b,sizeof b,"Frame cinema: a cinematic plays ('%s' '%s') - %s",target,command,
        g_cinemaOn.load()?"on the cinema screen":"left as it was ([cinema] enabled=0)");
    else if(c.why==framevr::cinema::Why::Message)snprintf(b,sizeof b,"Frame cinema: the cinematic is over ('%s' '%s')",target,command);
    else snprintf(b,sizeof b,"Frame cinema: the cinematic is over - %s",framevr::cinema::Reason(c.why));
    Log(b);
}
// Where the game lays its movie panels out (their own units, the interface's canvas), once a
// cinematic starts: the cinema screen shows the canvas band, and this line says whether the movie
// fills it. Widget calls on this UI thread, as OnUiMessage runs.
void TellMoviePanels() {
    if(!g_widgets||!g_widgets->findPanel||!g_widgets->getWidgetRect)return;
    for(const char* name:{"InGameMoviePlayerPanel","MoviePlayerPanel","LogoMenuPanel"}) {
        Widgets::WidgetHandle panel=0,movie=0;Widgets::Rect root{},child{};
        if(g_widgets->findPanel(g_ctx,name,&panel)!=Widgets::Result::Success||
           g_widgets->getWidgetRect(g_ctx,panel,&root)!=Widgets::Result::Success)continue;
        const bool found=g_widgets->findWidget&&g_widgets->findWidget(g_ctx,panel,"MoviePlayer",&movie)==Widgets::Result::Success&&
            g_widgets->getWidgetRect(g_ctx,movie,&child)==Widgets::Result::Success;
        char b[240];
        if(found)snprintf(b,sizeof b,"Frame cinema: %s at %d,%d %dx%d, its MoviePlayer at %d,%d %dx%d",name,root.x,root.y,root.width,root.height,
                          child.x,child.y,child.width,child.height);
        else snprintf(b,sizeof b,"Frame cinema: %s at %d,%d %dx%d (no MoviePlayer widget by that name)",name,root.x,root.y,root.width,root.height);
        Log(b);
    }
}
void CinemaMessage(const char* target,const char* command,const char* text) {
    const auto signal=framevr::cinema::Classify(target,command,text);
    if(signal==framevr::cinema::Signal::None)return;
    framevr::cinema::Change c;
    {std::lock_guard lock(g_cinemaLock);c=g_cinemaTracker.Message(signal,GetTickCount64());g_cinema.store(g_cinemaTracker.Playing());}
    TellCinema(c,target,command);
    if(c.changed&&c.playing)TellMoviePanels();
}

// Where D2RLoader's multiplayer panel stands (the game's UI units), once a session for each message of its
// own: to fit the VR keyboard or the main menu's board to it later from a log, not a guess. Widget calls on
// this UI thread, as OnUiMessage runs.
void TellMultiplayerPanel(const char* command) {
    static std::set<std::string> told;
    if(!g_widgets||!g_widgets->findPanel||!g_widgets->getWidgetRect||told.size()>=16||!told.insert(command).second)return;
    Widgets::WidgetHandle panel=0;Widgets::Rect r{};
    const auto found=g_widgets->findPanel(g_ctx,"D2RLoaderMultiplayerPanel",&panel);
    const auto read=found==Widgets::Result::Success?g_widgets->getWidgetRect(g_ctx,panel,&r):found;
    char b[200];snprintf(b,sizeof b,"Frame multiplayer: D2RLoaderMultiplayerPanel at %d,%d %dx%d with '%.40s' (result %u)",
                         r.x,r.y,r.width,r.height,command,unsigned(read));
    Log(b);
}
void TellSheetRects(const char* opened);   // below

// The Collection page: route the CollectionTab button's click to our own message at
// runtime (prepare_collection_tab leaves the button without one), so choosing the
// tab keeps the stash open and shows the Collection page in its place. UI thread
// only; the widget exists only after the panel is built, so callers defer it.
framevr::CallbackTicket g_collectionTabTicket;
// The prepared layout's sixth tab was found on the stash bar the last time the stash opened.
std::atomic<bool> g_collectionTabOnBar{false};
void MaintainCollectionTab(const PluginContext* ctx) {
    if (!g_widgets || !g_widgets->findPanel || !g_widgets->findWidget) {
        g_collectionTabOnBar.store(true);   // cannot be told: the laser keeps taking the sixth tab, as before
        Log("gamestate: no widget service; the Collection tab cannot be routed");
        return;
    }
    Widgets::WidgetHandle panel = 0;
    if (g_widgets->findPanel(ctx, "BankExpansionLayout", &panel) != Widgets::Result::Success || !panel) {
        Log("gamestate: the stash panel was not found to route the Collection tab");
        return;
    }
    Widgets::WidgetHandle button = 0;
    if (g_widgets->findWidget(ctx, panel, framevr::collection::TabWidgetName, &button) != Widgets::Result::Success || !button) {
        g_collectionTabOnBar.store(false);
        Log("gamestate: the Collection tab button is not on the stash bar");
        return;
    }
    g_collectionTabOnBar.store(true);
    // D2RLoader 1.3.1 cannot route the click: the mod's laser takes the tab itself (collection_tab_button.h).
    if (!HasWidgetServiceField(g_widgets, WidgetServiceSetWidgetEventMessageFieldEnd)) {
        Log("gamestate: the Collection tab is on the stash bar; this loader cannot route its click, the laser takes it");
        return;
    }
    const auto result = g_widgets->setWidgetEventMessage(ctx, button, Widgets::EventKind::Click,
                                                         framevr::collection::TabTarget, framevr::collection::TabCommand);
    Log(result == Widgets::Result::Success
            ? "gamestate: the Collection tab is wired to open the collection page"
            : "gamestate: the Collection tab wiring failed");
}
void __cdecl WireCollectionTab(const PluginContext* ctx, void* token) noexcept {
    if (g_collectionTabTicket.Claim(reinterpret_cast<uintptr_t>(token))) MaintainCollectionTab(ctx);
}
void ScheduleCollectionTab(const PluginContext* ctx) {
    if (!g_threads || !g_threads->runOnUiThread) { MaintainCollectionTab(ctx); return; }
    const auto now = GetTickCount64();
    if (g_collectionTabTicket.Expired(now, 2000)) g_collectionTabTicket.Cancel();
    const auto token = g_collectionTabTicket.Start(now);
    if (token && g_threads->runOnUiThread(ctx, &WireCollectionTab, reinterpret_cast<void*>(token)) != Threads::Result::Success)
        g_collectionTabTicket.Claim(token);
}

SharedEvents::UiMessageAction __cdecl OnUiMessage(const PluginContext* ctx, const SharedEvents::UiMessageEvent* e, void*) noexcept {
    if (!e) return SharedEvents::UiMessageAction::Continue;
    const char* target = e->target ? e->target : "";
    const char* command = e->command ? e->command : "";
    const char* text = e->text ? e->text : "";
    static std::set<std::string> seen;
    std::string key = std::string(target) + ":" + command;
    const char* diagnosticText = strcmp(target,"PanelManager")==0 ? text : ""; // Never retain or log edit payloads.
    const std::string keyText = key + ":" + diagnosticText;
    if (seen.size() < 4000 && seen.insert(keyText).second && strcmp(target, "InputMessage") != 0) {
        char b[300];
        snprintf(b, sizeof b, "gamestate: ui message '%s' '%s' text '%.80s'", target, command, diagnosticText);
        Log(b);
    }
    g_nameBox.Message(target, command, text);
    const auto oldEpoch=g_multiplayer.Epoch();const bool wasOpen=g_multiplayer.Open();
    g_multiplayer.Message(target, command, text);
#ifdef D2RVR_NATIVE_OPENXR
    if(!pcvrdesktop::Enabled()) {
        if(target==framevr::keyboard::MultiplayerPanel::Channel || wasOpen!=g_multiplayer.Open() || (g_multiplayer.Open() && !strcmp(target,"PanelManager")))
            mpframeart::mp.Sync(ctx,g_widgets,g_multiplayer.Shown());
        static bool optionsOpen=false;
        const bool prior=optionsOpen;
        if(!strcmp(target,"PanelManager")) {
            if(!strcmp(command,"UnloadAll")||!strcmp(command,"CloseAll")) optionsOpen=false;
            if(!strcmp(text,"SettingsPanel")) {
                if(!strcmp(command,"OpenPanel")||!strcmp(command,"OpenExclusivePanel"))optionsOpen=true;
                if(!strcmp(command,"UnloadPanel")||!strcmp(command,"ClosePanel"))optionsOpen=false;
            }
        } else if(!strcmp(target,"FrontEndNavigation")&&(!strcmp(command,"ToGame")||!strcmp(command,"ToExit"))) optionsOpen=false;
        static bool gearOpen=false;
        if(!strcmp(target,"PanelManager")) {
            const bool priorGear=gearOpen;
            if(!strcmp(command,"UnloadAll")||!strcmp(command,"CloseAll"))gearOpen=false;
            else if(!strcmp(text,"D2RLoaderSettingsPanel")) {
                if(!strcmp(command,"OpenPanel")||!strcmp(command,"OpenExclusivePanel"))gearOpen=true;
                else if(!strcmp(command,"UnloadPanel")||!strcmp(command,"ClosePanel"))gearOpen=false;
            }
            if(priorGear!=gearOpen || gearOpen)mpframeart::gear.Sync(ctx,g_widgets,gearOpen);
        } else if(gearOpen && !strcmp(target,"D2RLoaderSettingsPanelMessage") && !strcmp(command,"SetWideItemDropEnabled")) {
            // Cold open: the loader populates the gear controls after OpenPanel.
            mpframeart::gear.Sync(ctx,g_widgets,true);
        }
        g_stoneMenu.store(optionsOpen||gearOpen||g_multiplayer.Shown());
        if(prior!=optionsOpen || (optionsOpen&&!strcmp(target,"PanelManager")))mpframeart::options.Sync(ctx,g_widgets,optionsOpen);
    }
#endif
    if(oldEpoch!=g_multiplayer.Epoch()||wasOpen!=g_multiplayer.Open())g_field.store(-1);

    if (g_multiplayer.Open() && target == framevr::keyboard::MultiplayerPanel::Channel) TellMultiplayerPanel(command);
    CinemaMessage(target, command, text);
    {
        using framevr::keyboard::Want;
        const Want want = framevr::keyboard::Wanted(g_nameBox, g_multiplayer);
        const bool digits = want == Want::Text;
        const bool shownChanged = g_keyboard.exchange(want != Want::None) != (want != Want::None);
        const bool kindChanged = g_keyboardText.exchange(digits) != digits;
        if (shownChanged || kindChanged)
            Log(want == Want::Name ? "gamestate: name box up (a hero picked) - VR keyboard shown" :
                want == Want::Text ? "gamestate: multiplayer panel open (D2RLoaderMultiplayerPanel) - VR keyboard with digits shown" :
                                     "gamestate: no text box on screen - VR keyboard hidden");
        // Either one's coming up anew brings a closed keyboard back.
        g_keyboardEpoch.store(g_nameBox.Epoch() + g_multiplayer.Epoch());
    }
    // The Collection tab on the stash bar: a stock target (BankPanelMessage, whose own
    // tabs send SelectTab) with the mod's own command, which the game ignores, so the
    // stash stays open and the page shows in it.
    if (!strcmp(target, framevr::collection::TabTarget)) {
        if (!strcmp(command, framevr::collection::TabCommand)) {
            framevr::collection::TabSetWanted(true);
            Log("gamestate: the Collection page was chosen");
        } else if (framevr::collection::TabWanted() && !framevr::collection::TabKept()) {
            // Any other message from the stash bar means one of its own tabs was
            // chosen: the Collection page goes.
            framevr::collection::TabSetWanted(false);
            Log("gamestate: a stash tab was switched; the Collection page goes with it");
        }
        return SharedEvents::UiMessageAction::Continue;
    }
    if (strcmp(target, "PanelManager") == 0) {
        const bool title=!strcmp(text,"TitleScreenPanel");
        if(!strcmp(command,"OpenExclusivePanel")||(title&&!strcmp(command,"OpenPanel")))
            g_titleScreenOpen.store(title);
        else if(!strcmp(command,"CloseAll")||!strcmp(command,"UnloadAll")||
                (title&&(!strcmp(command,"ClosePanel")||!strcmp(command,"UnloadPanel"))))
            g_titleScreenOpen.store(false);
        if(!strcmp(text,"AdvancedStatsPanel")) {
            if(!strcmp(command,"TogglePanel"))g_advancedStatsOpen.store(!g_advancedStatsOpen.load());
            else if(!strcmp(command,"OpenPanel")||!strcmp(command,"OpenExclusivePanel"))g_advancedStatsOpen.store(true);
            else if(!strcmp(command,"ClosePanel")||!strcmp(command,"UnloadPanel"))g_advancedStatsOpen.store(false);
        }
        if(!strcmp(command,"CloseAll")||!strcmp(command,"UnloadAll"))g_advancedStatsOpen.store(false);
        const bool before = g_menu.load() != 0;
        if (!strcmp(command, "OpenPanel") || !strcmp(command, "OpenExclusivePanel")) { if (*text) g_panels.insert(text); }
        else if (!strcmp(command, "ClosePanel") || !strcmp(command, "UnloadPanel")) g_panels.erase(text);
        else if (!strcmp(command, "UnloadAll") || !strcmp(command, "CloseAll")) g_panels.clear();
        // An old layout's TogglePanel (the tab before the runtime routing) still means "show the page".
        // (A TogglePanel is not tracked in the set, as on main: one the game ignored left a stale
        // entry, and the old layout's toggle took the open stash out of it - review of #608, point 9.)
        if (!strcmp(command, "TogglePanel") && !strcmp(text, "BankExpansionLayout")) {
            framevr::collection::TabSetWanted(true);
            Log("gamestate: the Collection tab on the stash bar was chosen (old layout message)");
        }
        // The stash opened: wire the Collection button (it exists only now).
        if ((!strcmp(command, "OpenPanel") || !strcmp(command, "OpenExclusivePanel")) && !strcmp(text, "BankExpansionLayout"))
            ScheduleCollectionTab(ctx);
        // The stash closed: the Collection page goes with it.
        if ((!strcmp(command, "ClosePanel") || !strcmp(command, "UnloadPanel")) && !strcmp(text, "BankExpansionLayout")) {
            if (framevr::collection::TabWanted()) {
                framevr::collection::TabSetWanted(false);
                Log("gamestate: the stash closed; the Collection page goes with it");
            }
        }
        if (!strcmp(command, "OpenPanel") || !strcmp(command, "OpenExclusivePanel") || !strcmp(command, "ClosePanel") ||
            !strcmp(command, "UnloadPanel") || !strcmp(command, "UnloadAll") || !strcmp(command, "CloseAll") ||
            !strcmp(command, "TogglePanel")) g_panelChanges.fetch_add(1);
        g_autoMap.store(g_panels.count("AutoMap") ? 1 : 0);
        framevr::fullmap::g_panel.store(g_panels.count("AutoMap") != 0);
        g_noticePanel.store(g_panels.count("NotificationPanel") != 0);
        {
            const bool gold = std::any_of(g_panels.begin(), g_panels.end(),
                [](const auto& name) { return name.find("Gold") != std::string::npos; });
            if (g_goldBox.exchange(gold) != gold) Log(gold ? "gamestate: a gold box is up (the gold pad shows)" : "gamestate: the gold box is gone");
        }
        g_deathMenu.store(g_panels.count(framevr::panels::DeathMenu)!=0);
        g_upperBandMenu.store(std::any_of(g_panels.begin(),g_panels.end(),
            [](const auto& name){return framevr::panels::UpperBand(name);}));
        g_opaqueMenu.store(std::any_of(g_panels.begin(),g_panels.end(),
            [](const auto& name){return framevr::panels::OpaqueBackground(name);}));
        const bool paused=std::any_of(g_panels.begin(),g_panels.end(),[](const auto& n){return n.starts_with("PauseLayout");});
        const bool pauseChanged=g_pauseOpen.exchange(paused)!=paused;
        if(paused)g_menuOpenUntil=0;
        g_leatherMenu.store(framevr::leather::OnSheet(g_panels));
        g_statsButton.store(framevr::statsbutton::Shown(g_panels));
#ifdef D2RVR_NATIVE_OPENXR
        framevr::runeguide::inventoryOpen.store(
            std::any_of(g_panels.begin(),g_panels.end(),[](const auto& n){return n.starts_with("PlayerInventory");})&&
            std::none_of(g_panels.begin(),g_panels.end(),[](const auto& n){return n.starts_with("HoradricCube")||n.starts_with("AdvancedStats");}));
#endif
        if(std::any_of(g_panels.begin(),g_panels.end(),[](const auto& n){return n.starts_with("QuestLog");}))g_tabAlerts.VisitQuest();
        g_stashButtons.store(framevr::stashbuttons::Shown(g_panels));
        if (!g_stashButtons.load() && framevr::collection::TabWanted()) {   // CloseAll / UnloadAll too (review of #608, point 2)
            framevr::collection::TabSetWanted(false);
            Log("gamestate: no stash panel left; the Collection page goes");
        }
        g_respecButton.store(framevr::respecbutton::Shown(g_panels));
        g_mercStanceButton.store(framevr::mercstancebutton::Shown(g_panels));
        {
            // CandidateListPanel: the game's list for a text box's input method - opened with character creation's name
            // box and with Browse Games' filter, and never closed (owner's 2026-11-17 log), so nothing over the menu.
            static const char* const kFrontBase[] = {"TitleScreenPanel", "TooltipsPanel", "MainMenuPanel", "MainMenuLoadingPanel",
                "MainMenuLinks", "MainMenuButtonRibbon", "CharacterSelectPanel", "ShowItemsPanel", "EmoteWheelPanel", "BlockingPanel",
                "D2RLoaderSettingsPanel", "LogoMenuPanel", "CandidateListPanel"};
            bool over = false, overMultiplayer = false;
            for (const std::string& n : g_panels)
                if (std::none_of(std::begin(kFrontBase), std::end(kFrontBase), [&](const char* b) { return n == b; })) {
                    over = true;
                    if (n != framevr::keyboard::MultiplayerPanel::Panel) overMultiplayer = true;
                }
            g_frontOver.store(over);
            g_optionsBack.store(g_panels.count("SettingsPanel") && !std::any_of(g_panels.begin(),g_panels.end(),[](const std::string& n){return n.find("Modal")!=std::string::npos || n=="DropdownListContents" || n=="D2RLoaderSettingsPanel";}));
            g_frontSettings.store(g_panels.count("D2RLoaderSettingsPanel") != 0);
            g_frontMultiplayer.store(g_panels.count(std::string(framevr::keyboard::MultiplayerPanel::Panel)) != 0 && !overMultiplayer);
        }
        bool menu = false;
        for (const std::string& n : g_panels) if (IsMenuPanel(n)) { menu = true; break; }
        if(menu!=before||pauseChanged)++g_menuEpoch;
        g_menu.store(menu ? 1 : 0);
        int menus=0;bool quest=false;
        for(const auto& name:g_panels)if(IsMenuPanel(name)){++menus;quest=name.find("QuestLog")!=std::string::npos;}
        g_journalOnly=menus==1&&quest;
        const bool npc=menus==1&&g_panels.count("NpcDialogPanel")!=0;
        if(g_npcChoices.exchange(npc)!=npc){std::lock_guard lock(npcChoicesMutex);npcChoicesAt=0;}
        {   // A prompt over a merchant's window (owner 2026-12-11: A after a laser move did nothing at a repair
            // there): the confirmation, quantity and other dialogs the trade, repair and gamble windows open.
            bool vendor=false,prompt=false;
            for(const auto& name:g_panels) {
                if(name.find("Vendor")!=std::string::npos||name.find("Trade")!=std::string::npos||name.find("Gamble")!=std::string::npos)vendor=true;
                if(name!="NpcDialogPanel"&&(name.find("Confirmation")!=std::string::npos||name.find("Quantity")!=std::string::npos||
                   name.find("Modal")!=std::string::npos||name.find("Dialog")!=std::string::npos||name.find("Prompt")!=std::string::npos||
                   name.find("Popup")!=std::string::npos))prompt=true;
            }
            if(g_vendorPrompt.exchange(vendor&&prompt)!=(vendor&&prompt)) {
                std::string open;for(const auto& name:g_panels){if(!open.empty())open+=", ";open+=name;}
                char b[400];snprintf(b,sizeof b,"Frame vendor prompt: %s (%s %s; open: %.300s)",vendor&&prompt?"up":"gone",command,text,open.c_str());Log(b);
            }
        }
        if(!strcmp(text,"NpcDialogPanel")||!strcmp(text,"ScrollSpeechPanel")) {
            if(!strcmp(command,"OpenPanel")||!strcmp(command,"OpenExclusivePanel"))g_talkOpens.fetch_add(1);
            char b[200];snprintf(b,sizeof b,"Frame NPC transition: %s %s; choices=%d speech=%d choice_surface=%d modal_roots=%d",
                command,text,int(g_panels.count("NpcDialogPanel")!=0),int(g_panels.count("ScrollSpeechPanel")!=0),int(npc),menus);Log(b);
        }
        if(g_journalOnly.load())ReadJournalRect();
#ifdef D2RVR_DEVELOPER   // a diagnostic: developer builds only
        if(g_leatherMenu.load()&&!strcmp(command,"OpenPanel"))TellSheetRects(text);
#endif
        if(!strcmp(command,"OpenPanel")||!strcmp(command,"OpenExclusivePanel"))QueueMenuSurvey(text);   // every build: once a panel
        if (menu != before) {
            std::string list;
            for (const std::string& n : g_panels) list += n + " ";
            char b[300]; snprintf(b, sizeof b, "gamestate: menu %s (open: %.200s)", menu ? "OPEN" : "closed", list.c_str()); Log(b);
        }
    }
#ifdef D2RVR_NATIVE_OPENXR
    // Native AcceptChanges is observed even when the output dimensions stay
    // unchanged. Do not listen to ResolutionChanged here: our own WM_SIZE
    // recovery emits that event and would schedule another resize forever.
    if(!strcmp(target,"OptionsPanelMessage")&&!strcmp(command,"AcceptChanges"))
        framevr::resolution::OptionsApplied();
    if(!strcmp(target,"PanelManager")||!strcmp(target,"HUDPanel")||
       (!strcmp(target,"SystemMessage")&&!strcmp(command,"ResolutionChanged")))RefreshToolbarAfterMessage(ctx);
    // A quest update opens the NotificationPanel and sets the journal's alert
    // in the same UI tick (2026-10 logs); a queued one finds the panel open.
    // The journal may set the alert for its own reasons, so only an alert
    // beside the open panel counts, and none while the journal is up.
    if(!strcmp(target,"QuestLogPanelMessage")&&!strcmp(command,"SetQuestAlert"))
        g_tabAlerts.QuestAlert(std::any_of(g_panels.begin(),g_panels.end(),
            [](const auto& n){return n.starts_with("QuestLog");}));
    if(!strcmp(target,"QuestLogPanelMessage")&&!strcmp(command,"SetQuestAlert")&&hud::NativeToolbarHidden()&&
       g_panels.count("NotificationPanel")&&std::none_of(g_panels.begin(),g_panels.end(),
           [](const std::string& name){return name.find("QuestLog")!=std::string::npos;}))
        g_questNotices.fetch_add(1);
#endif
    if (g_state) {
        strncpy_s(g_state->lastUi, key.c_str(), _TRUNCATE);
        Publish();
    }
    return SharedEvents::UiMessageAction::Continue;
}

// Which objects give light, from the game's own Objects table (Objects.txt): Lit0..Lit7,
// the light's radius in each of the object's modes (a torch: 0 unlit, 19 burning), and
// Red/Green/Blue, its colour. The compiled row's offsets are not named by the SDK: found
// once, on the UI thread, as the bytes that read Objects.txt's values for five objects
// at once - a brazier, a tiki torch, a bonfire, a small fire and hellfire (2026-10-07).
struct ObjLight { uint8_t lit[8]; uint8_t rgb[3]; };
constexpr uint32_t kObjMax = 1024;
ObjLight g_objLight[kObjMax];
std::atomic<uint32_t> g_objCount{0};   // rows known; 0 = not (yet)
int g_objLitOffset = -2;                // -2 not tried yet, -1 failed (declared above ReadItems)

void CalibrateObjectLights() {
    g_objLitOffset = -1;
    if (!g_tables || !g_tables->getTable) return;
    static const struct { uint32_t id; uint8_t lit[8]; uint8_t rgb[3]; } kProbe[] = {
        {29, {0, 19, 18, 0, 0, 0, 0, 0}, {255, 236, 176}},   // Brazier
        {37, {0, 19, 19, 0, 0, 0, 0, 0}, {255, 236, 176}},   // TikiTorch1
        {39, {0, 19, 19, 0, 0, 0, 0, 0}, {255, 236, 176}},   // RogueBonfire
        {160, {0, 16, 17, 0, 0, 0, 0, 0}, {255, 255, 255}},  // FireSmall
        {345, {6, 0, 0, 0, 0, 0, 0, 0}, {255, 100, 100}}};   // Hellfire1
    for (DataTables::Bank bank : {DataTables::Bank::Lod, DataTables::Bank::Rotw, DataTables::Bank::Classic}) {
        DataTables::TableView v{};
        v.structSize = DataTables::TableViewSize;
        if (g_tables->getTable(g_ctx, bank, DataTables::TableId::Objects, &v) != DataTables::Result::Success || !v.rows || v.rowCount <= 345 || !v.rowSize)
            continue;
        const uint8_t* rows = (const uint8_t*)v.rows;
        int lit = -1, rgb = -1;
        for (uint32_t o = 0; o + 8 <= v.rowSize && (lit < 0 || rgb < 0); ++o) {
            bool l = lit < 0, c = rgb < 0 && o + 3 <= v.rowSize;
            for (const auto& p : kProbe) {
                const uint8_t* r = rows + (size_t)p.id * v.rowSize;
                l = l && memcmp(r + o, p.lit, 8) == 0;
                c = c && memcmp(r + o, p.rgb, 3) == 0;
            }
            if (l) lit = (int)o;
            if (c) rgb = (int)o;
        }
        char b[160];
        snprintf(b, sizeof b, "gamestate: object lights - bank %u, %u rows of %u bytes, Lit at %d, colour at %d", (unsigned)bank, v.rowCount, v.rowSize, lit, rgb);
        Log(b);
        if (lit < 0 || rgb < 0) continue;
        const uint32_t n = std::min(v.rowCount, kObjMax);
        uint32_t lights = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const uint8_t* r = rows + (size_t)i * v.rowSize;
            memcpy(g_objLight[i].lit, r + lit, 8);
            memcpy(g_objLight[i].rgb, r + rgb, 3);
            for (uint8_t x : g_objLight[i].lit) if (x) { ++lights; break; }
        }
        g_objLitOffset = lit;
        g_objCount.store(n);
        snprintf(b, sizeof b, "gamestate: object lights - %u of %u objects give light", lights, n);
        Log(b);
        return;
    }
    Log("gamestate: object lights NOT found in the Objects table - the ceiling's torches stay as seen in the picture");
}

template <class S> const S* Query(const PluginContext* ctx) {
    const S* s = nullptr;
    return ctx->QueryService(&s) == ServiceQueryResult::Success ? s : nullptr;
}

}  // namespace

// From D2RLoaderLoadPlugin.
void Init(const PluginContext* ctx) {
    g_ctx = ctx;
#ifdef D2RVR_NATIVE_OPENXR
    if(!pcvrdesktop::Enabled())mpframeart::Init(ctx);
    interactionstate::Init(ctx);
    targetlock::Init(ctx);
    respec::Init(ctx);
#endif
    g_threads = Query<ThreadService>(ctx);
    g_widgets = Query<WidgetService>(ctx);
    Log(g_widgets ? "gamestate: widgets ok - the map can be opened and closed directly" : "gamestate: widgets MISSING - the map cannot be set");
    if (g_widgets) {
        char b[160];
        snprintf(b, sizeof b, "gamestate: widget service size %u, setWidgetEventMessage %s", g_widgets->serviceSize,
                 HasWidgetServiceField(g_widgets, WidgetServiceSetWidgetEventMessageFieldEnd) ? "present" : "MISSING");
        Log(b);
    }
    g_inventory = Query<InventoryService>(ctx);
#ifdef D2RVR_NATIVE_OPENXR
    guideRules=Query<GameRuleService>(ctx);
#endif
    g_items = Query<ItemService>(ctx);
    g_events = Query<SharedEventService>(ctx);
    g_tables = Query<DataTableService>(ctx);
    g_strings = Query<LocalizationService>(ctx);
    char b[160];
    snprintf(b, sizeof b, "gamestate: threads %s, inventory %s, items %s, events %s", g_threads ? "ok" : "MISSING",
             g_inventory ? "ok" : "MISSING", g_items ? "ok" : "MISSING", g_events ? "ok" : "MISSING");
    Log(b);
    if (g_events) {
#ifdef D2RVR_NATIVE_OPENXR
        SharedEvents::ItemTooltipListener hint{};
        hint.structSize=sizeof hint;
        hint.region=SharedEvents::ItemTooltipRegion::Description;
        hint.position=SharedEvents::ItemTooltipPosition::Bottom;
        hint.slot=100;
        hint.callback=&GuideDescription;
        SharedEvents::ListenerHandle hintHandle{};
        if(!g_events->registerItemTooltipListener||
           g_events->registerItemTooltipListener(ctx,&hint,&hintHandle)!=SharedEvents::Result::Success)
            Log("gamestate: runeword tooltip registration failed");
#endif
        SharedEvents::UiMessageListener l{};
        l.structSize = sizeof l;
        l.priority = -1000;   // after everyone: only listens
        l.callback = &OnUiMessage;
        if (g_events->registerUiMessageListener(ctx, &l, &g_uiListener) != SharedEvents::Result::Success) Log("gamestate: could not listen to UI messages");
        // Before everyone: each message's start, for the panel adapter when D2RLoader owns the dispatch (panelinput::BeginUiMessage).
        SharedEvents::UiMessageListener first{};
        first.structSize = sizeof first;
        first.priority = 1000000;
        first.callback = [](const PluginContext*, const SharedEvents::UiMessageEvent* e, void*) noexcept {
            if (e) panelinput::BeginUiMessage(e->target, e->command);
            return SharedEvents::UiMessageAction::Continue;
        };
        if (g_events->registerUiMessageListener(ctx, &first, &g_uiFirstListener) != SharedEvents::Result::Success) Log("gamestate: could not listen first to UI messages");
    }
    // Low integrity may read it too (BodyWalk and the game can run at different levels).
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, FALSE};
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;WD)S:(ML;;NW;;;LW)", SDDL_REVISION_1, &sd, nullptr))
        sa.lpSecurityDescriptor = sd;
    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(D2RVR_State), D2RVR_STATE_NAME);
    if (sd) LocalFree(sd);
    if (g_map) g_state = (D2RVR_State*)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(D2RVR_State));
    if (g_state) { memset(g_state, 0, sizeof *g_state); g_state->version = D2RVR_STATE_VERSION; }
}

// vrcam's timer, every 200 ms: queue a read of the hands on the UI thread.
void Tick() {
    if (!g_threads || !g_ctx) return;
    uintptr_t token=0;bool recovered=false;
    {std::lock_guard lock(g_readMutex);
     if(g_readTicket.Expired(GetTickCount64(),1000)){g_readTicket.Cancel();recovered=true;}
     token=g_readTicket.Start(GetTickCount64());}
    if(recovered)Log("gamestate: recovering an abandoned UI read callback");
    if(!token)return;
    if(g_threads->runOnUiThread(g_ctx,&ReadItems,reinterpret_cast<void*>(token))!=Threads::Result::Success) {
        std::lock_guard lock(g_readMutex);g_readTicket.Claim(token);
    }
}

uint32_t WeaponClass() { return g_weapon.load(); }
uint32_t WeaponSet() { return g_set.load(); }
uint32_t WeaponType() { return g_type.load(); }
uint32_t HandsHeld() { return g_held.load(); }
bool LeftShield() {return g_leftShield.load();}
uint32_t PotionHands() {return g_potionHeld.load();}
uint32_t ThrowingPotionCode(int hand) {return hand==0||hand==1?g_potionCode[hand].load():0u;}
uint32_t TwoHanded() { return g_two.load(); }
bool EtherealWeapon(uint32_t id){return id&&(g_etherealId[0].load()==id||g_etherealId[1].load()==id);}
uint32_t ShieldVariant(){return g_shieldVariant.load();}
uint32_t ShieldCode(){return g_shieldCode.load();}
uint32_t SurfaceCode(int body){return g_surfaceCode[body<0?g_from.load():unsigned(body)&1u].load();}
uint32_t WeaponHand() { return g_from.load(); }
// Flails (weapon_reach.h): bit 0 body location 4 holds one, bit 1 location 5, bit 2 the item WeaponType() came from.
uint32_t Flails() { return g_flails.load(); }
uint32_t HandsKey() { return g_handsKey.load(); }
framevr::dualwield::Equipment MeleeEquipment(){std::lock_guard lock(g_meleeEquipmentMutex);return g_meleeEquipment;}
void SetMeleeOrder(uint32_t right,uint32_t left) {
    std::lock_guard lock(g_meleeEquipmentMutex);
    if(framevr::dualwield::SamePair(right,left,g_meleeEquipment)){g_meleeEquipment.displayed[0]=right;g_meleeEquipment.displayed[1]=left;}
}
int AttackWeapon(int hand) { return hand==1?g_offAttackWeapon.load():g_attackWeapon.load(); }
int AttackWsm(int hand) { return hand==1?g_offAttackWsm.load():g_attackWsm.load(); }
bool MenuOpen() { return g_menu.load() != 0; }
// A cinematic plays and goes on the cinema screen ([cinema] enabled): steamvr/cinema_screen.h.
bool CinemaPlaying() { return g_cinemaOn.load() && g_cinema.load(); }
bool TitleScreenOpen() { return g_titleScreenOpen.load(); }
void SetCinemaEnabled(bool on) {
    if (g_cinemaOn.exchange(on) != on) Log(on ? "Frame cinema: [cinema] enabled=1 - cinematics on a screen in the world"
                                              : "Frame cinema: [cinema] enabled=0 - cinematics left as they were");
}
// DrawGameScreen ran (vrcam's hook, the draw thread): a cinematic whose end was missed ends.
void CinemaWorldDrawn(uint64_t now) {
    if (!g_cinema.load()) return;
    framevr::cinema::Change c;
    {std::lock_guard lock(g_cinemaLock);c=g_cinemaTracker.WorldDrawn(now);g_cinema.store(g_cinemaTracker.Playing());}
    TellCinema(c, "", "");
}
// vrcam's timer: the cap.
void CinemaTick(uint64_t now) {
    if (!g_cinema.load()) return;
    framevr::cinema::Change c;
    {std::lock_guard lock(g_cinemaLock);c=g_cinemaTracker.Tick(now);g_cinema.store(g_cinemaTracker.Playing());}
    TellCinema(c, "", "");
}
uint32_t MenuEpoch() { return g_menuEpoch.load(); }
uint64_t LocalPlayer() { return g_player.load(); }
int32_t LeftDurability() { return g_leftDurability.load(); }
// D2RLoader game-thread callback only: raise the active-set left-hand item's
// durability back to `value` through the SDK's validated edit. Never lowers it,
// never exceeds its maximum, ignores indestructible items.
bool RestoreLeftDurability(const PluginContext* ctx, int32_t value) {
    const PlayerHandle player = g_player.load();
    ItemHandle item = InvalidItemHandle;
    if (!ctx || !g_inventory || !g_items || player == InvalidPlayerHandle || value <= 0 ||
        g_inventory->getEquippedItem(ctx, player, 5, &item) != Inventory::Result::Success || item == InvalidItemHandle) return false;
    Items::ItemInfo info{};
    info.structSize = sizeof info;
    if (g_items->getItemInfo(ctx, item, &info) != Items::Result::Success || info.maximumDurability <= 0 ||
        info.durability >= value || value > info.maximumDurability) return false;
    Items::ItemEdit edit{};
    edit.structSize = sizeof edit;
    edit.fields = Items::EditFieldBit(Items::EditField::Durability);
    edit.durability = static_cast<uint32_t>(value);
    return g_items->editItem(ctx, player, item, &edit) == Items::Result::Success;
}
uint32_t DataBank() {return uint32_t(g_bank);} // UI-thread-only table bank
void MenuMap(bool wanted) {g_menuMapAt.store(wanted?GetTickCount64():0);}
// An object's light in a mode: its radius (Objects.txt Lit, 0 = none) and colour 0..1.
int ObjectLight(uint32_t txt, uint32_t mode, float rgb[3]) {
    if (txt >= g_objCount.load() || mode > 7) return 0;
    const ObjLight& o = g_objLight[txt];
    for (int c = 0; c < 3; ++c) rgb[c] = o.rgb[c] / 255.0f;
    return o.lit[mode];
}

uint32_t QuestNotices(){return g_questNotices.load();}
bool NoticePanelOpen(){return g_noticePanel.load();}
bool NoticeText(int kind,char* out,uint32_t size) {
    if(kind<0||kind>=framevr::notice::Kinds||!out||!size)return false;
    std::lock_guard lock(noticeMutex);
    if(!noticeTexts[kind][0])return false;
    snprintf(out,size,"%s",noticeTexts[kind]);return true;
}
bool JournalOnly(){return g_journalOnly.load();}
bool OpaqueMenuOpen(){return g_opaqueMenu.load();}
bool UpperBandMenuOpen(){return g_upperBandMenu.load();}
bool DeathMenuOpen(){return g_deathMenu.load();}
bool PauseOpen(){return g_pauseOpen.load();}
bool LeatherMenuOpen(){return g_leatherMenu.load();}
bool StashButtonsShown(){return g_stashButtons.load();}
// All WidgetHandle values stay inside the SDK. Draw the persistent marks as
// small XR layers so the loader's tab scissor cannot crop the overhanging +.
void MenuBadgeArtReady(bool ready){g_menuBadgeArtReady.store(ready);}
void MenuPoints(uint64_t session,int stats,int skills) {
    using namespace framevr::menualerts;
    g_tabAlerts.Session(session);View view;view.session=session;
#ifdef D2RVR_NATIVE_OPENXR
    if(session&&hud::NativeToolbarHidden()&&g_leatherMenu.load()&&g_panels.count("UISwitcher")&&
       g_widgets&&g_widgets->findPanel&&g_widgets->findWidget&&g_widgets->getWidgetRect&&g_widgets->setWidgetVisible) {
        Widgets::WidgetHandle panel=0,anchor=0,container=0,viewport=0,bar=0;
        auto child=[&](auto parent,const char* name,auto& out){return g_widgets->findWidget(g_ctx,parent,name,&out)==Widgets::Result::Success;};
        auto rect=[&](auto widget,Rect& out){Widgets::Rect r{};if(g_widgets->getWidgetRect(g_ctx,widget,&r)!=Widgets::Result::Success)return false;
            out={r.x,r.y,r.width,r.height};return true;};
        Rect a{},c{},v{},b{};
        if(g_widgets->findPanel(g_ctx,"ControllerOverlay",&panel)==Widgets::Result::Success&&
           child(panel,"Anchor",anchor)&&child(anchor,"TopTabsContainer",container)&&
           child(container,"UISwitcherTabs",bar)&&rect(anchor,a)&&rect(container,c)&&rect(bar,b)) {
            // Older loader versions have no viewport wrapper.
            if(child(container,"D2RLoaderControllerTabViewport",viewport)){if(!rect(viewport,v))v={};}
            else v={0,0,c.w,c.h};
            const auto pending=g_tabAlerts.Pending(stats,skills);unsigned wanted=0,shown=0;
            for(int i=0;i<Count;++i) {
                if(pending[i])wanted|=1u<<i;
                char name[24];std::snprintf(name,sizeof name,"Image%d",Tab[i]);
                Widgets::WidgetHandle tab=0,icon=0;Rect t{};
                if(!child(bar,name,tab)||!rect(tab,t))continue;
                if(pending[i])view.marks[i]=Place(a,c,v,b,t);
                // Hide the native duplicate only once we can supply its replacement.
                if(g_menuBadgeArtReady.load()&&Place(a,c,v,b,t).size>0&&child(tab,"Indicator",icon))g_widgets->setWidgetVisible(g_ctx,icon,false);
                if(view.marks[i].size>0)shown|=1u<<i;
            }
            view.at=GetTickCount64();
            static unsigned previous=~0u;const unsigned status=wanted|(shown<<Count);
            if(previous!=status){previous=status;char line[140];std::snprintf(line,sizeof line,
                "Frame menu alerts: pending=%u placed=%u (quest=1 character=2 skills=4)",wanted,shown);Log(line);}
        }
    }
#endif
    std::lock_guard lock(g_tabAlertsMutex);g_tabAlertView=view;
}
framevr::menualerts::View MenuAlerts(){
    std::lock_guard lock(g_tabAlertsMutex);
    if(!g_leatherMenu.load()||!g_player.load()||g_tabAlertView.session!=g_player.load()||
       !g_tabAlertView.at||GetTickCount64()-g_tabAlertView.at>650)return {};
    return g_tabAlertView;
}
namespace {
void ReadAdvancedStats(){
    framevr::statsscroll::Rect result{};
#ifdef D2RVR_NATIVE_OPENXR
    if(g_leatherMenu.load()&&g_advancedStatsOpen.load()&&g_widgets&&g_widgets->findPanel&&g_widgets->findWidget&&g_widgets->getWidgetRect){
        Widgets::WidgetHandle panel=0,list=0;Widgets::Rect p{},r{};
        if(g_widgets->findPanel(g_ctx,"AdvancedStatsPanel",&panel)==Widgets::Result::Success&&
           g_widgets->findWidget(g_ctx,panel,"ListContainer",&list)==Widgets::Result::Success&&
           g_widgets->getWidgetRect(g_ctx,panel,&p)==Widgets::Result::Success&&
           g_widgets->getWidgetRect(g_ctx,list,&r)==Widgets::Result::Success){
            result=framevr::statsscroll::NativeContent({p.x,p.y,p.width,p.height},{r.x,r.y,r.width,r.height},
                framevr::resolution::UiSize(0));
        }
    }
#endif
    std::lock_guard lock(g_statsRectMutex);
    if(std::memcmp(&g_statsRect,&result,sizeof result)){
        char line[140];std::snprintf(line,sizeof line,"Frame stats drag: content pixels %d,%d %dx%d",result.x,result.y,result.w,result.h);Log(line);
    }
    g_statsRect=result;g_statsRectAt=GetTickCount64();
}
}
bool AdvancedStatsRect(int32_t out[4]){
    std::lock_guard lock(g_statsRectMutex);
    if(!g_leatherMenu.load()||!g_advancedStatsOpen.load()||!g_player.load()||!g_statsRect.h||GetTickCount64()-g_statsRectAt>650)return false;
    out[0]=g_statsRect.x;out[1]=g_statsRect.y;out[2]=g_statsRect.w;out[3]=g_statsRect.h;return true;
}
bool StatsButtonShown(){return g_statsButton.load();}
bool CursorItemHeld(){return g_cursorItem.load()&&GetTickCount64()-g_cursorItemAt.load()<600;}
uint64_t CursorItemReadAt(){return g_cursorItemAt.load();}
#ifdef D2RVR_NATIVE_OPENXR
bool RespecButtonShown(){return g_respecButton.load()&&respec::Available();}
bool MercStanceButtonShown(){return g_mercStanceButton.load()&&::companionai::IsEnabled();}   // shown while Mercenary control (companion_ai) is on
#else
bool MercStanceButtonShown(){return false;}   // the mercenary AI is in the native OpenXR build only
bool RespecButtonShown(){return false;}   // the reset engine is in the native OpenXR build only
#endif
uint32_t PanelChanges(){return g_panelChanges.load();}
bool KeyboardShown(){return g_keyboard.load();}
bool KeyboardText(){return g_keyboardText.load();}
// The stash's own gold box only (Withdraw / Deposit): the inventory's drop-gold box and any other
// "Gold" panel keep the game's own controls (bearstonem's review of #608, point 4).
bool GoldBoxShown(){return g_goldBox.load()&&g_stashButtons.load();}
bool CollectionTabOnBar(){return g_collectionTabOnBar.load();}
bool StoneMenuOpen(){return g_stoneMenu.load();}
bool FrontSettingsOpen(){return g_frontSettings.load();}
bool FrontOverlayOpen(){return g_frontOver.load();}
bool FrontMultiplayerOpen(){return g_frontMultiplayer.load();}
uint32_t KeyboardEpoch(){return g_keyboardEpoch.load();}
bool NpcChoicesOnly(){return g_npcChoices.load();}
bool VendorPromptOpen(){return g_vendorPrompt.load();}
bool LaserConfirmMenu(){return g_npcChoices.load()||g_vendorPrompt.load();}
// The Talk / Trade box to the band's middle, inside its height (npc_menu_clearance.h): where the game
// pins it, near the right edge, its right side ran off the VR canvas. Through the game's own layout
// setter, so its clicks and the controller's highlight move with it.
static void MoveNpcBox(Widgets::WidgetHandle panel,Widgets::Rect& root) {
    if(!HasWidgetServiceField(g_widgets,WidgetServiceSetWidgetRectFieldEnd)||!g_widgets->setWidgetRect||root.width<=0||root.height<=0)return;
    const int32_t x=framevr::npcmenu::CentredX(root.width),y=framevr::npcmenu::InsideY(root.y,root.height);
    if(x<=0||(root.x==x&&root.y==y))return;
    const Widgets::Rect moved{x,y,root.width,root.height};
    if(g_widgets->setWidgetRect(g_ctx,panel,&moved)==Widgets::Result::Success)root=moved;
}
void ReadNpcChoicesRect() {
    if(!g_npcChoices.load()||!g_widgets||!g_widgets->getWidgetRect||!g_widgets->findPanel)return;
    Widgets::WidgetHandle panel=0,border=0;Widgets::Rect root{},box{},child{};
    if(g_widgets->findPanel(g_ctx,"NpcDialogPanel",&panel)!=Widgets::Result::Success||
       g_widgets->getWidgetRect(g_ctx,panel,&root)!=Widgets::Result::Success)return;
    box=root;
    // DialogBorder includes the title, all available choices and the outline;
    // the panel also contains a full-screen click catcher which is not content.
    if(g_widgets->findWidget&&g_widgets->findWidget(g_ctx,panel,"DialogBorder",&border)==Widgets::Result::Success) {
        if(g_widgets->getWidgetRect(g_ctx,border,&child)==Widgets::Result::Success&&child.width>0&&child.height>0)
            box={root.x+child.x,root.y+child.y,child.width,child.height};
    }
    if(box.width<16||box.height<16||box.width>3840||box.height>2160||
       box.x<0||box.y<0||box.x>8192||box.y>8192)return;
    std::lock_guard lock(npcChoicesMutex);
    if(!npcChoicesAt||npcChoicesRect[2]!=box.width||npcChoicesRect[3]!=box.height) {
        char b[240];snprintf(b,sizeof b,"Frame NPC choices: native bounds %d,%d %dx%d; root %d,%d %dx%d; border %d,%d %dx%d",
            box.x,box.y,box.width,box.height,root.x,root.y,root.width,root.height,child.x,child.y,child.width,child.height);Log(b);
    }
    npcChoicesRect[0]=box.x;npcChoicesRect[1]=box.y;npcChoicesRect[2]=box.width;npcChoicesRect[3]=box.height;npcChoicesAt=GetTickCount64();
}
bool NpcChoicesRect(int32_t out[4]) {
    std::lock_guard lock(npcChoicesMutex);
    if(!g_npcChoices.load()||!npcChoicesAt||GetTickCount64()-npcChoicesAt>650)return false;
    std::copy_n(npcChoicesRect,4,out);return true;
}
uint32_t TalkOpens(){return g_talkOpens.load();}
// Once a session per panel: where the game puts the tabbed menu's widgets (their own
// units), to compare with what shows on the leather (2026-10-28, a ghost square beside the
// menu). Widget calls on this UI thread, as OnUiMessage runs.
namespace {   // the declaration above OnUiMessage is in this file's anonymous namespace
void TellSheetRects(const char* opened) {
    static std::set<std::string> told;
    if(!g_widgets||!g_widgets->findPanel||!g_widgets->getWidgetRect||!opened||!*opened||told.size()>24)return;
    for(const char* name:{opened,"UISwitcher","ControllerOverlay"}) {
        if(!told.insert(name).second)continue;
        Widgets::WidgetHandle panel=0;Widgets::Rect r{};
        const auto found=g_widgets->findPanel(g_ctx,name,&panel);
        const auto read=found==Widgets::Result::Success?g_widgets->getWidgetRect(g_ctx,panel,&r):found;
        char b[200];snprintf(b,sizeof b,"gamestate: leather menu panel '%s' rect %d,%d %dx%d (result %u)",name,r.x,r.y,r.width,r.height,unsigned(read));Log(b);
    }
}
// The menu survey (owner 2026-12-03: "apply #635's menu fix more broadly"): once a session per panel, where the
// game put each panel it opens and the panel's Background (the stone frame #635 replaced for Options, the gear
// and the multiplayer panel), in layout units and on the native UI screen, a moment after the open (built by
// then). The offset of the frame's centre from the panel's says which menus sit off like those did. UI thread.
struct MenuSurveyItem { std::string panel; ULONGLONG at; };
std::vector<MenuSurveyItem> g_menuSurvey;
void QueueMenuSurvey(const char* panel) {
    if(!panel||!*panel||g_menuSurvey.size()>=16)return;
    g_menuSurvey.push_back({panel,GetTickCount64()+300});
}
void RunMenuSurvey() {
    if(g_menuSurvey.empty()||!g_widgets||!g_widgets->findPanel||!g_widgets->getWidgetRect)return;
    static std::set<std::string> told;
    const bool screen=HasWidgetServiceField(g_widgets,WidgetServiceGetWidgetScreenRectFieldEnd)&&g_widgets->getWidgetScreenRect;
    const bool child=g_widgets->findWidget!=nullptr;
    const ULONGLONG now=GetTickCount64();
    for(size_t i=0;i<g_menuSurvey.size();) {
        if(now<g_menuSurvey[i].at){++i;continue;}
        const std::string name=g_menuSurvey[i].panel;g_menuSurvey.erase(g_menuSurvey.begin()+i);
        if(told.size()>=64||!told.insert(name).second)continue;
        Widgets::WidgetHandle panel=0,frame=0;Widgets::Rect r{},f{};Widgets::ScreenRect rs{},fs{};
        if(g_widgets->findPanel(g_ctx,name.c_str(),&panel)!=Widgets::Result::Success||
           g_widgets->getWidgetRect(g_ctx,panel,&r)!=Widgets::Result::Success){told.erase(name);continue;}
        const bool haveFrame=child&&g_widgets->findWidget(g_ctx,panel,"Background",&frame)==Widgets::Result::Success&&
                             g_widgets->getWidgetRect(g_ctx,frame,&f)==Widgets::Result::Success;
        const bool panelScreen=screen&&g_widgets->getWidgetScreenRect(g_ctx,panel,&rs)==Widgets::Result::Success;
        const bool frameScreen=screen&&haveFrame&&g_widgets->getWidgetScreenRect(g_ctx,frame,&fs)==Widgets::Result::Success;
        char b[420];
        if(!haveFrame) {
            snprintf(b,sizeof b,"Frame menu survey: '%s' at %d,%d %dx%d; screen %.0f,%.0f %.0fx%.0f; no Background",name.c_str(),
                     r.x,r.y,r.width,r.height,rs.x,rs.y,rs.width,rs.height);
        } else {
            const float dx=frameScreen&&panelScreen?(fs.x+fs.width*.5f)-(rs.x+rs.width*.5f):0.f;
            const float dy=frameScreen&&panelScreen?(fs.y+fs.height*.5f)-(rs.y+rs.height*.5f):0.f;
            snprintf(b,sizeof b,"Frame menu survey: '%s' at %d,%d %dx%d, Background %d,%d %dx%d; screen %.0f,%.0f %.0fx%.0f, Background "
                     "%.0f,%.0f %.0fx%.0f; Background centre off the panel's by %.0f,%.0f%s",name.c_str(),r.x,r.y,r.width,r.height,
                     f.x,f.y,f.width,f.height,rs.x,rs.y,rs.width,rs.height,fs.x,fs.y,fs.width,fs.height,dx,dy,screen?"":" (no screen rects)");
        }
        Log(b);
    }
}
}  // namespace
// Just before the game draws its panels (d2rcam's PanelManager draw, each VR eye pass): the game puts
// the Talk / Trade box back at the right edge on every frame, so a move made between frames (5 times
// a second, 2026-12-12) never reached the picture. On the UI thread only.
void KeepNpcBoxOnCanvas() {
    if(!g_npcChoices.load(std::memory_order_relaxed)||!g_widgets||!g_widgets->findPanel||!g_widgets->getWidgetRect||
       GetCurrentThreadId()!=g_uiThread.load(std::memory_order_relaxed))return;
    Widgets::WidgetHandle panel=0;Widgets::Rect root{};
    if(g_widgets->findPanel(g_ctx,"NpcDialogPanel",&panel)!=Widgets::Result::Success||
       g_widgets->getWidgetRect(g_ctx,panel,&root)!=Widgets::Result::Success)return;
    MoveNpcBox(panel,root);
}
void ReadJournalRect() {
    if(!g_journalOnly.load()||!g_widgets)return;
    Widgets::WidgetHandle panel=0;Widgets::Rect r{};
    if(g_widgets->findPanel(g_ctx,"QuestLogPanelExpansion",&panel)!=Widgets::Result::Success)
        if(g_widgets->findPanel(g_ctx,"QuestLogPanelOriginal",&panel)!=Widgets::Result::Success)return;
    if(g_widgets->getWidgetRect(g_ctx,panel,&r)!=Widgets::Result::Success||r.width<100||r.height<100||r.width>4096||r.height>4096)return;
    std::lock_guard lock(journalMutex);journalRect[0]=r.x;journalRect[1]=r.y;journalRect[2]=r.width;journalRect[3]=r.height;journalAt=GetTickCount64();
}
bool JournalRect(int32_t out[4]) {
    std::lock_guard lock(journalMutex);if(!g_journalOnly.load()||GetTickCount64()-journalAt>650)return false;
    std::copy_n(journalRect,4,out);return true;
}
bool AutoMapOpen() { return g_autoMap.load() != 0; }

// On the UI thread, as widget calls must be: the same message the game's own
// map key sends, so the game opens or closes its map itself.
void __cdecl DispatchAutoMap(const PluginContext* ctx, void* user) noexcept {
    if (!g_widgets || !g_widgets->dispatchUiAction) return;
    const bool open = user != nullptr;
    Widgets::UiAction a{};
    a.structSize = sizeof a;
    a.target = "PanelManager";
    a.command = open ? "OpenPanel" : "ClosePanel";
    a.text = "AutoMap";
    const Widgets::Result r = g_widgets->dispatchUiAction(ctx, &a);
    char b[120];
    snprintf(b, sizeof b, "gamestate: map %s sent to the game (result %u)", open ? "OPEN" : "CLOSE", (unsigned)r);
    Log(b);
}

// The name plate over the target monster: the game's HUDMonsterHealth panel. Its
// rectangle, read on the UI thread (widget calls must be) a few times a second.
std::atomic<int32_t> g_plate[4] = {};
std::atomic<ULONGLONG> g_plateAt{0};
Widgets::WidgetHandle g_platePanel = Widgets::InvalidHandle;
void __cdecl ReadPlate(const PluginContext* ctx, void*) noexcept {
    if (!g_widgets || !g_widgets->findPanel || !g_widgets->getWidgetRect) return;
    static int told = 0;
    static Widgets::Rect last{};
    Widgets::Result r = Widgets::Result::Success;
    if (g_platePanel == Widgets::InvalidHandle) r = g_widgets->findPanel(ctx, "HUDMonsterHealth", &g_platePanel);
    Widgets::Rect rc{};
    if (r == Widgets::Result::Success && g_platePanel != Widgets::InvalidHandle) r = g_widgets->getWidgetRect(ctx, g_platePanel, &rc);
    if (r == Widgets::Result::StaleHandle || r == Widgets::Result::NotFound) g_platePanel = Widgets::InvalidHandle;
    const bool ok = r == Widgets::Result::Success && rc.width > 0 && rc.height > 0;
    if (ok) {
        g_plate[0].store(rc.x); g_plate[1].store(rc.y); g_plate[2].store(rc.width); g_plate[3].store(rc.height);
        g_plateAt.store(GetTickCount64());
    }
    if (told < 6 && (!ok || rc.x != last.x || rc.y != last.y || rc.width != last.width || rc.height != last.height)) {
        ++told;
        last = rc;
        char b[160];
        snprintf(b, sizeof b, "gamestate: the monster's name plate (HUDMonsterHealth) - result %u, at %d,%d size %dx%d",
                 (unsigned)r, rc.x, rc.y, rc.width, rc.height);
        Log(b);
    }
}
// A callback on the game's UI thread (the leather's walk click, vrcam).
bool RunOnUi(Threads::Callback callback) {
    return callback && g_ctx && g_threads && g_threads->runOnUiThread &&
        g_threads->runOnUiThread(g_ctx, callback, nullptr) == Threads::Result::Success;
}
void PollPlate() {
    if (g_ctx && g_threads && g_threads->runOnUiThread && g_widgets) g_threads->runOnUiThread(g_ctx, &ReadPlate, nullptr);
}
// The plate's rectangle (x, y, w, h, the panel's own units), if read lately.
bool PlateRect(int32_t out[4]) {
    if (GetTickCount64() - g_plateAt.load() > 1000) return false;
    for (int i = 0; i < 4; ++i) out[i] = g_plate[i].load();
    return true;
}

bool SetAutoMap(bool open) {
    if (!g_ctx || !g_threads || !g_threads->runOnUiThread || !g_widgets) return false;
    return g_threads->runOnUiThread(g_ctx, &DispatchAutoMap, open ? (void*)1 : nullptr) == Threads::Result::Success;
}

void __cdecl FinishMenuOpen(const PluginContext* ctx,void*) noexcept {
    if(!g_menuOpenUntil)return;
    if(g_pauseOpen.load()){
        g_menuOpenUntil=0;
        return;
    }
    if(GetTickCount64()>=g_menuOpenUntil){g_menuOpenUntil=0;Log("gamestate: controller layout not ready; tabbed menu opening cancelled");return;}
#ifdef D2RVR_NATIVE_OPENXR
    if(!panelinput::ControllerReady())return;
#endif
    g_menuOpenUntil=0;
    Widgets::UiAction action{};action.structSize=sizeof action;
    action.target="PanelManager";action.text=framevr::panels::TabbedMenu;action.command="OpenPanel";
    const auto result=g_widgets->dispatchUiAction(ctx,&action);
    char line[180];snprintf(line,sizeof line,"gamestate: left menu button OpenPanel UISwitcher in controller mode (result %u)",unsigned(result));Log(line);
}
void __cdecl DispatchMenuToggle(const PluginContext* ctx,void*) noexcept {
    if(!g_widgets||!g_widgets->dispatchUiAction)return;
    // The pause menu on its own: no tabbed menu is stacked over it. On the tabbed
    // menu's Save and Exit tab (UISwitcher with PauseLayout inside it) the button
    // still closes the tabbed menu below, as on every other tab.
    if(g_pauseOpen.load()&&!g_panels.count(framevr::panels::TabbedMenu))return;
    // UISwitcher owns the selected page, ControllerOverlay, tabs, focus and
    // close lifecycle. Opening a bare inventory page bypasses that setup and
    // leaves detached pages/overlays after Back or tab changes.
    if(g_menuOpenUntil){g_menuOpenUntil=0;return;} // a second press cancels a pending open
    if(!g_panels.count(framevr::panels::TabbedMenu)){
        g_menuOpenUntil=GetTickCount64()+2000;FinishMenuOpen(ctx,nullptr);return;
    }
    Widgets::UiAction action{};action.structSize=sizeof action;
    action.target="PanelManager";action.text=framevr::panels::TabbedMenu;action.command="ClosePanel";
    const auto result=g_widgets->dispatchUiAction(ctx,&action);
    char line[180];snprintf(line,sizeof line,"gamestate: left menu button %s %s (result %u)",action.command,action.text,unsigned(result));Log(line);
}
bool ToggleMenus() {
    return g_ctx&&g_threads&&g_threads->runOnUiThread&&g_widgets&&g_widgets->dispatchUiAction&&
        g_threads->runOnUiThread(g_ctx,&DispatchMenuToggle,nullptr)==Threads::Result::Success;
}
// Right B the game left unanswered on the leather (leather::Back): close the
// tabbed menu as the left menu button does, on this UI thread, if it is still
// only the menu and its pages (leather::BackCloses) and the cursor holds no item.
void __cdecl DispatchLeatherClose(const PluginContext* ctx,void*) noexcept {
    if(!g_widgets||!g_widgets->dispatchUiAction)return;
    if(!framevr::leather::BackCloses(g_panels)){Log("gamestate: B on the leather - a cube or dialog is open over the menu; left to the game");return;}
    PlayerHandle player=InvalidPlayerHandle;ItemHandle held=InvalidItemHandle;
    if(g_inventory&&g_inventory->getCursorItem&&g_inventory->getLocalPlayer(ctx,&player)==Inventory::Result::Success&&
       player!=InvalidPlayerHandle&&g_inventory->getCursorItem(ctx,player,&held)==Inventory::Result::Success&&held!=InvalidItemHandle) {
        Log("gamestate: B on the leather - an item is on the cursor; menu left open");return;
    }
    Widgets::UiAction action{};action.structSize=sizeof action;
    action.target="PanelManager";action.text=framevr::panels::TabbedMenu;action.command="ClosePanel";
    const auto result=g_widgets->dispatchUiAction(ctx,&action);
    char line[180];snprintf(line,sizeof line,"gamestate: B on the leather went unanswered by the game - ClosePanel UISwitcher (result %u)",unsigned(result));Log(line);
}
// The menu put away over the left shoulder (owner 2026-10-29: "put the inventory away behind
// my back by reaching over left shoulder and pressing grab"): the tabbed menu closed as its
// own menu button does, with whatever page or dialog it has; a cube opened from it, when the
// game closed the tabbed menu for the cube, closed itself. Not with an item on the cursor.
void __cdecl DispatchLeatherStow(const PluginContext* ctx,void*) noexcept {
    if(!g_widgets||!g_widgets->dispatchUiAction)return;
    PlayerHandle player=InvalidPlayerHandle;ItemHandle held=InvalidItemHandle;
    if(g_inventory&&g_inventory->getCursorItem&&g_inventory->getLocalPlayer(ctx,&player)==Inventory::Result::Success&&
       player!=InvalidPlayerHandle&&g_inventory->getCursorItem(ctx,player,&held)==Inventory::Result::Success&&held!=InvalidItemHandle) {
        Log("gamestate: menu put away over the shoulder - an item is on the cursor; menu left open");return;
    }
    std::vector<std::string> close;
    if(g_panels.count(framevr::panels::TabbedMenu))close.push_back(framevr::panels::TabbedMenu);
    else for(const auto& name:g_panels)if(name.starts_with("HoradricCube")||name.starts_with("AdvancedStats"))close.push_back(name);
    if(close.empty()){Log("gamestate: menu put away over the shoulder - no tabbed menu open");return;}
    for(const auto& name:close) {
        Widgets::UiAction action{};action.structSize=sizeof action;
        action.target="PanelManager";action.text=name.c_str();action.command="ClosePanel";
        const auto result=g_widgets->dispatchUiAction(ctx,&action);
        char line[180];snprintf(line,sizeof line,"gamestate: menu put away over the shoulder - ClosePanel %s (result %u)",name.c_str(),unsigned(result));Log(line);
    }
}
bool StowLeatherMenu() {
    return g_ctx&&g_threads&&g_threads->runOnUiThread&&g_widgets&&g_widgets->dispatchUiAction&&
        g_threads->runOnUiThread(g_ctx,&DispatchLeatherStow,nullptr)==Threads::Result::Success;
}
// Right B on the main menu's board with one of D2RLoader's panels open (the cog's, or the multiplayer
// panel): ClosePanel by its name (user: a string literal), on the UI thread.
void __cdecl DispatchFrontClose(const PluginContext* ctx,void* user) noexcept {
    if(!g_widgets||!g_widgets->dispatchUiAction||!user)return;
    const char* name=static_cast<const char*>(user);
    Widgets::UiAction action{};action.structSize=sizeof action;
    if(!strcmp(name,"SettingsPanel")){
        if(!g_optionsBack.load())return;
        action.target="SettingsPanelMessage";action.command="CheckChanges";action.text="Close";
    }else{action.target="PanelManager";action.text=name;action.command="ClosePanel";}
    const auto result=g_widgets->dispatchUiAction(ctx,&action);
    char line[160];snprintf(line,sizeof line,"gamestate: Right B on the main menu - ClosePanel %s (result %u)",name,unsigned(result));Log(line);
}
bool CloseFrontPanel(const char* name) {
    return g_ctx&&g_threads&&g_threads->runOnUiThread&&g_widgets&&g_widgets->dispatchUiAction&&
        g_threads->runOnUiThread(g_ctx,&DispatchFrontClose,const_cast<char*>(name))==Threads::Result::Success;
}
bool FrontOptionsOpen(){return g_optionsBack.load();}
bool CloseFrontOptions(){return CloseFrontPanel("SettingsPanel");}
bool CloseFrontSettings(){return CloseFrontPanel("D2RLoaderSettingsPanel");}
bool CloseFrontMultiplayer(){return CloseFrontPanel("D2RLoaderMultiplayerPanel");}
// What the multiplayer panel's boxes hold (the names D2RCore gives them), as lengths only - never the
// text, a password among them: whether the VR keyboard's letters reached a box, and which. A line only
// when a length changed since the last read. UI thread.
// UI-thread only. Discard requests queued for a previous panel view.
void __cdecl UpdateField(const PluginContext* ctx,void* user) noexcept {
    const auto bits=reinterpret_cast<uintptr_t>(user);unsigned pos=unsigned(bits);bool poll=pos==0;
    if(g_keyboardText.load()&&uint32_t(bits>>32)==g_keyboardEpoch.load()){
        if(!mpfields::Api(g_widgets).ready()){static bool told=false;if(!told){told=true;Log("Frame multiplayer: loader lacks widget focus/screen bounds; native input-method fallback");}g_field.store(-2);}
        else {int next=mpfields::Scan(ctx,g_widgets,poll?-1:int(pos&65535)-1,poll?-1:int(pos>>16)-1);if(g_field.exchange(next)!=next&&next>=0)++g_fieldEpoch;}
    }
    if(poll)g_scanPending.store(false);
}
void MultiplayerField(int x,int y){
    if(!g_keyboardText.load()||!g_threads||!g_ctx||!g_threads->runOnUiThread)return;
    const bool poll=x<0;if(poll&&g_scanPending.exchange(true))return;
    if(!poll&&(x>65534||y<0||y>65534))return;
    uintptr_t v=(uintptr_t(g_keyboardEpoch.load())<<32)|(poll?0u:((unsigned(y+1)<<16)|unsigned(x+1)));
    if(g_threads->runOnUiThread(g_ctx,&UpdateField,reinterpret_cast<void*>(v))!=Threads::Result::Success&&poll)g_scanPending.store(false);
}
int MultiplayerFocus(){return g_field.load();}
uint32_t MultiplayerFocusEpoch(){return g_fieldEpoch.load();}
bool CloseLeatherMenu() {
    return g_ctx&&g_threads&&g_threads->runOnUiThread&&g_widgets&&g_widgets->dispatchUiAction&&
        g_threads->runOnUiThread(g_ctx,&DispatchLeatherClose,nullptr)==Threads::Result::Success;
}
void SetViewMode(uint32_t mode) { if (g_view.exchange(mode) != mode) Publish(); }

}  // namespace gamestate
