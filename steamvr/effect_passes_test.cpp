// The sizes of reshade/D2R_DepthFog.fx (effect_passes.h): the rule that picks one, and the pass lists in the effect
// itself. A smaller size must be the full technique with exactly the named passes left out, in the same order, for
// both eyes - and nothing but the known readers may sample the interface mask the Lean size no longer keeps.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include "effect_passes.h"
#include "fx_source.h"

using namespace framevr::effectpasses;

static void Require(bool ok, const std::string& what) { if (!ok) throw std::runtime_error(what); }

// technique name -> each pass's text between its braces
static std::map<std::string, std::vector<std::string>> Techniques(const std::string& fx) {
    std::map<std::string, std::vector<std::string>> out;
    size_t at = 0;
    while ((at = fx.find("\ntechnique ", at)) != std::string::npos) {
        at += 11;
        const size_t nameEnd = fx.find_first_of(" \r\n<{", at);
        const std::string name = fx.substr(at, nameEnd - at);
        size_t open = fx.find("\n{", nameEnd);   // after the annotations
        Require(open != std::string::npos, "technique without a body: " + name);
        const size_t close = fx.find("\n}", open);
        Require(close != std::string::npos, "technique not closed: " + name);
        Require(!out.count(name), "technique twice: " + name);
        auto& passes = out[name];
        size_t p = open;
        while ((p = fx.find("pass {", p)) != std::string::npos && p < close) {
            const size_t end = fx.find('}', p);
            passes.push_back(fx.substr(p + 6, end - p - 6));
            p = end;
        }
        at = close;
    }
    return out;
}
static bool Has(const std::string& pass, const char* shader) {
    const std::string key = std::string("PixelShader = ") + shader + ";";
    return pass.find(key) != std::string::npos;
}
static bool HasAny(const std::string& pass, const std::vector<const char*>& shaders) {
    for (const char* s : shaders) if (Has(pass, s)) return true;
    return false;
}
static std::vector<std::string> Without(const std::vector<std::string>& passes, const std::vector<const char*>& shaders) {
    std::vector<std::string> out;
    for (const auto& p : passes) if (!HasAny(p, shaders)) out.push_back(p);
    return out;
}
static size_t Count(const std::string& text, const char* word) {
    size_t n = 0;
    for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) ++n;
    return n;
}

int main(int argc, char** argv) { try {
    Require(argc == 2, "expected D2R_DepthFog.fx path");

    // The rule.
    Require(SizeFor(0) == Lean, "nothing optional wanted is the Lean size");
    Require(SizeFor(Sky) == Mask && SizeFor(ShaderCeiling) == Mask && SizeFor(Sky | ShaderCeiling) == Mask, "the sky and the shader ceiling read the mask");
    for (const uint32_t use : {uint32_t(HudShift), uint32_t(GamePieces), uint32_t(DebugLines), uint32_t(TableKey)}) {
        Require(SizeFor(use) == Full, "a pass of its own needs the Full size");
        Require(SizeFor(use | Sky) == Full, "... with the sky too");
    }
    Require(SizeFor(FrameStamp) == Lean && SizeFor(FrameStamp | Sky) == Mask, "the frame stamp is drawn at every size: it asks for none");
    // The open air is a leave, not a need: under a sky and with nothing the Open size lacks.
    Require(SizeFor(OpenAir | Sky) == Open && SizeFor(OpenAir | Sky | FrameStamp) == Open, "the open air under a sky is the Open size");
    Require(SizeFor(OpenAir) == Lean, "no sky wanted: not the Open size");
    Require(SizeFor(OpenAir | Sky | ShaderCeiling) == Mask, "a ceiling wanted now ends the Open size");
    for (const uint32_t use : {uint32_t(HudShift), uint32_t(GamePieces), uint32_t(DebugLines), uint32_t(TableKey)})
        Require(SizeFor(OpenAir | Sky | use) == Full, "a pass of its own needs the Full size in the open too");
    // So is the dungeon: with no sky and no shader ceiling, and nothing the Dungeon size lacks.
    Require(SizeFor(Indoors) == Dungeon && SizeFor(Indoors | FrameStamp) == Dungeon, "a dungeon is the Dungeon size");
    for (const uint32_t use : {uint32_t(Sky), uint32_t(ShaderCeiling)})
        Require(SizeFor(Indoors | use) == Mask, "a sky or a shader ceiling wanted now ends the Dungeon size");
    for (const uint32_t use : {uint32_t(HudShift), uint32_t(GamePieces), uint32_t(DebugLines), uint32_t(TableKey)})
        Require(SizeFor(Indoors | use) == Full, "a pass of its own needs the Full size in a dungeon too");
    for (const Size size : {Lean, Mask, Full, Open, Dungeon}) {
        Require(Available(size, true, true, true, true) == size, "all sizes there");
        Require(Available(size, false, false, false, false) == Full, "an older effect has only the Full pair");
    }
    Require(Available(Lean, false, true, true, true) == Mask && Available(Mask, true, false, true, true) == Full && Available(Open, true, true, false, true) == Mask &&
            Available(Dungeon, true, true, true, false) == Lean && Available(Dungeon, false, true, true, false) == Mask, "the next larger size there is");
    char text[200];
    Describe(0, text, sizeof text);
    Require(!strcmp(text, "none"), "nothing optional reads none");
    Describe(Sky | HudShift | TableKey, text, sizeof text);
    Require(!strcmp(text, "interface mask for the sky, HUD shift, table key"), text);
    char tiny[8];
    Describe(~0u, tiny, sizeof tiny);   // never past the buffer
    Require(strlen(tiny) < sizeof tiny, "a short buffer is not overrun");

    // The effect: the ten techniques and nothing else.
    std::ifstream file(argv[1], std::ios::binary);
    Require(bool(file), "cannot read the effect");
    const auto noCr = [](std::string text) { text.erase(std::remove(text.begin(), text.end(), '\r'), text.end()); return text; };   // either line ending
    const std::string fx = noCr(std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()));
    const auto techniques = Techniques(fx);
    Require(techniques.size() == size_t(SizeCount) * 2, "the effect has " + std::to_string(techniques.size()) + " techniques, not ten");
    const std::vector<const char*> maskPasses = {"PS_HudCopy", "PS_HudMask", "PS_HudStore", "PS_HudMaskStore"};
    const std::vector<const char*> fullPasses[2] = {{"PS_Hud", "PS_GameHud", "PS_Phantom", "PS_TableKey", "PS_Stamp"},
                                                    {"PS_HudR", "PS_GameHudR", "PS_PhantomR", "PS_TableKeyR", "PS_StampR"}};
    for (int eye = 0; eye < 2; ++eye) {
        for (int size = 0; size < SizeCount; ++size) {
            const auto found = techniques.find(Technique[size][eye]);
            Require(found != techniques.end(), std::string("no technique ") + Technique[size][eye]);
            Require(int(found->second.size()) == Passes[size],
                    std::string(Technique[size][eye]) + " has " + std::to_string(found->second.size()) + " passes, effect_passes.h says " + std::to_string(Passes[size]));
        }
        const auto& full = techniques.at(Technique[Full][eye]);
        Require(Passes[Full] == PassesBefore, "the Full size is the effect as it was");
        size_t mask = 0, own = 0;
        for (const auto& p : full) { mask += HasAny(p, maskPasses); own += HasAny(p, fullPasses[eye]); }
        Require(mask == 4 && own == 5, "the Full size has each optional pass once");
        // The always-on passes: Lean is Full less the nine, Mask is Full less the five, order kept.
        // Each smaller size ends with the stamp's own small pass, in place of the Full size's pass over the picture.
        auto maskSize = Without(full, fullPasses[eye]);
        auto leanSize = Without(maskSize, maskPasses);
        for (const int size : {int(Mask), int(Lean)}) {
            const auto& list = techniques.at(Technique[size][eye]);
            const std::string strip = std::string("PixelShader = PS_StampStrip") + (eye ? "R;" : ";");
            Require(!list.empty() && list.back().find("VertexShader = VS_StampStrip;") != std::string::npos && list.back().find(strip) != std::string::npos &&
                    list.back().find("VertexCount = 3;") != std::string::npos && list.back().find("RenderTarget") == std::string::npos,
                    std::string(Technique[size][eye]) + " does not end with the stamp strip, three vertices into the picture");
            (size == Mask ? maskSize : leanSize).push_back(list.back());
        }
        Require(!HasAny(full.back(), {"PS_StampStrip"}) && Count(full.back(), "PS_Stamp") == 1, "the Full size keeps its own stamp pass, last");
        Require(techniques.at(Technique[Mask][eye]) == maskSize, std::string(Technique[Mask][eye]) + " is not the full technique less the five feature passes");
        // Open is Mask less the passes of the shader's ceiling and its lights, its fog pass the one without their code.
        auto openSize = Without(maskSize, {"PS_Fire", eye ? "PS_TorchCandsR" : "PS_TorchCands", "PS_TorchMerge", "PS_TorchStore", "PS_VoidGlow8", "PS_VoidGlow32",
                                           "PS_HMapMerge", "PS_HMapStore", "PS_SupMerge", "PS_SupStore", "PS_HMapGenStore", "PS_Peaks", "PS_DomeSeeds"});
        openSize.erase(std::remove_if(openSize.begin(), openSize.end(), [](const std::string& p) { return p.find("ComputeShader = ") != std::string::npos; }), openSize.end());
        size_t fogPasses = 0;
        for (auto& p : openSize) {
            const std::string from = eye ? "= PS_DepthFogR;" : "= PS_DepthFog;", to = eye ? "= PS_DepthFogOpenR;" : "= PS_DepthFogOpen;";
            if (const size_t at = p.find(from); at != std::string::npos) { p.replace(at, from.size(), to); ++fogPasses; }
        }
        Require(fogPasses == 1 && maskSize.size() - openSize.size() == 15, "the Open size leaves out the ceiling's 15 passes and has one fog pass");
        Require(techniques.at(Technique[Open][eye]) == openSize, std::string(Technique[Open][eye]) + " is not the Mask technique less the ceiling's passes");
        // Dungeon is Lean less the same passes and the void's fog and the sky's edges, its fog pass the one without their code.
        std::vector<std::string> dungeonSize;
        size_t dungeonFog = 0;
        for (auto p : leanSize) {
            if (p.find("ComputeShader = ") != std::string::npos ||
                HasAny(p, {"PS_VoidFog", "PS_VoidFogR", "PS_VoidFogBlurH", "PS_VoidFogBlurV", "PS_SkyEdge", "PS_Fire", "PS_TorchCands", "PS_TorchCandsR", "PS_TorchMerge",
                           "PS_TorchStore", "PS_VoidGlow8", "PS_VoidGlow32", "PS_HMapMerge", "PS_HMapStore", "PS_SupMerge", "PS_SupStore", "PS_HMapGenStore", "PS_Peaks", "PS_DomeSeeds"}))
                continue;
            const std::string from = eye ? "= PS_DepthFogR;" : "= PS_DepthFog;", to = eye ? "= PS_DepthFogDungeonR;" : "= PS_DepthFogDungeon;";
            if (const size_t at = p.find(from); at != std::string::npos) { p.replace(at, from.size(), to); ++dungeonFog; }
            dungeonSize.push_back(p);
        }
        Require(dungeonFog == 1 && leanSize.size() - dungeonSize.size() == 19, "the Dungeon size leaves out 19 passes of Lean and has one fog pass");
        Require(techniques.at(Technique[Dungeon][eye]) == dungeonSize, std::string(Technique[Dungeon][eye]) + " is not the Lean technique less the sky's and the ceiling's passes");
        Require(techniques.at(Technique[Lean][eye]) == leanSize, std::string(Technique[Lean][eye]) + " is not the full technique less the nine optional passes");
    }
    // The right eye's lists are the left eye's with its own entry points.
    {
        auto left = techniques.at(Technique[Full][0]);
        const auto& right = techniques.at(Technique[Full][1]);
        const char* const kOwn[] = {"PS_VoidFog", "PS_TorchCands", "CS_RecordHeights", "PS_DepthFog", "PS_Outline", "PS_GripTrace", "VS_Immunity", "VS_TeleportArc", "VS_SkyEdge",
                                    "PS_Hud", "PS_GameHud", "PS_Phantom", "PS_TableKey", "PS_Stamp"};
        for (auto& p : left)
            for (const char* name : kOwn)
                for (const char* end : {";", "<"}) {
                    const std::string from = std::string("= ") + name + end, to = std::string("= ") + name + "R" + end;
                    if (const size_t at = p.find(from); at != std::string::npos) p.replace(at, from.size(), to);
                }
        Require(left == right, "the right eye's full technique differs from the left eye's by more than its entry points");
    }

    // The proof the Lean size rests on: who reads what the four mask passes write. A new reader anywhere must be
    // given a Use bit (and a line in vrcam's OnFinishEffects) before this count is changed.
    const std::string all = noCr(fxsource::ReadWithIncludes(argv[1]));
    Require(Count(all, "HudMaskSmp") == 5, "HudMaskSmp: its sampler, PS_HudMaskStore, IsHud and the void of the two fog passes - " + std::to_string(Count(all, "HudMaskSmp")) + " found");
    Require(Count(all, "IsHud(") == 4, "IsHud: itself, twice in Hud (the HUD shift) and once in TableKey - " + std::to_string(Count(all, "IsHud(")) + " found");
    Require(Count(all, "HudCurSmp") == 5 && Count(all, "HudPrevSmp") == 4 && Count(all, "HudMaskOldSmp") == 2, "the mask's own textures are read by the mask passes only");
    Require(Count(all, "SameInBothEyes(") == 2, "SameInBothEyes is PS_HudMask's alone");
    {   // the fog pass reads the mask only inside its sky / ceiling block
        const size_t block = all.find("if (SkyOn || CeilOn) {"), read = all.find("tex2Dlod(HudMaskSmp, float4(uv, 0, 0)).r > 0.0;\n            if (hud)");
        const size_t after = all.find("float3 litColour = colour;");
        Require(block != std::string::npos && read != std::string::npos && after != std::string::npos && block < read && read < after,
                "the fog pass's read of the interface mask is no longer inside its SkyOn || CeilOn block");
    }
    // The passes the Open size leaves out find nothing without the shader's ceiling, and only the ceiling reads what they keep.
    Require(Count(all, "if (!CeilOn || !CeilTorches || GameLightsOn) return 0.0;") == 3, "the torch passes do nothing without the ceiling");
    Require(Count(all, "if (!CeilOn || SkyOn) return 0.0;") == 2, "the void's glow is not looked for without the ceiling");
    Require(Count(all, "if (!CeilOn || !CeilDome || ") == 1, "no heights are recorded without the ceiling");
    {   // the Open size's fog pass has none of the code its size promises to do without
        const size_t from = all.find("float3 DepthFogOpen("), to = all.find("float3 DepthFogDungeon(");
        Require(from != std::string::npos && to != std::string::npos && from < to, "DepthFogOpen, then DepthFogDungeon");
        const std::string open = all.substr(from, to - from);
        for (const char* name : {"Ceil", "Light", "Wisp", "SkyCut", "SkyEdgeFix", "SkyBlendDark"})
            Require(!Count(open, name), std::string("DepthFogOpen uses ") + name);
    }
    // What the Dungeon size leaves out besides: only the sky and the shader's ceiling read it.
    Require(Count(all, "VoidFogSmp") == 11 && Count(all, "ParticleFog(") == 3, "the void's fog: its sampler, its blur's nine, ParticleFog - and that in the two other fog passes");
    Require(Count(all, "SkyEdgeSmp") == 2, "the sky's edges: their sampler and SkyAt");
    {   // the Dungeon size's fog pass reads none of it, and lights what is drawn as DepthFogWorld does
        const size_t from = all.find("float3 DepthFogDungeon("), to = all.find("float3 UnderInterface(");
        Require(from != std::string::npos && to != std::string::npos && from < to, "DepthFogDungeon, then UnderInterface");
        const std::string dungeon = all.substr(from, to - from);
        for (const char* name : {"SkyOn", "SkyAt", "Sky(", "SkyCut", "SkyEdge", "CeilOn", "Ceiling(", "ParticleFog", "VoidGlow", "HudMask", "Wisp"})
            Require(!Count(dungeon, name), std::string("DepthFogDungeon uses ") + name);
        const size_t worldAt = all.find("float3 DepthFogWorld("), worldEnd = all.find("float DepthOpen(");
        Require(worldAt != std::string::npos && worldEnd != std::string::npos && worldAt < worldEnd, "DepthFogWorld, then DepthOpen");
        const std::string world = all.substr(worldAt, worldEnd - worldAt);
        for (const char* line : {"* (NearPlane / d);", "const float3 eP = eye == 0 ? CeilEye0 : CeilEye1;", "const float3 worldP = eP + off;", "const float3 dX = ddx(worldP);",
                                 "const float3 dY = ddy(worldP);", "const float3 nrm = cross(dX, dY);", "float3 N = (nLen > 1e-5) ? (nrm / nLen) : float3(0.0, 1.0, 0.0);",
                                 "if (dot(N, off) > 0.0) N = -N;", "SceneLight(worldP, N)", "if (HeroLightOn) lit += HeroLight(worldP, N, eP);",
                                 "litColour += colour * lit * 1.2 + lit * 0.05;"})
            Require(Count(world, line) >= 1 && Count(dungeon, line) == 1, std::string("our lights in DepthFogWorld and DepthFogDungeon differ: ") + line);
    }
    // Each pass the smaller sizes leave out writes the picture back unchanged while its feature is off.
    Require(all.find("if (shift == 0.0 || uv.y < HudTop) return c;") != std::string::npos, "Hud passes through without a shift");
    Require(all.find("if (!TableKeyOn || DepthWidth() < 16) return c;") != std::string::npos, "TableKey passes through when off");
    Require(all.find("if (!StampOn || y != BUFFER_HEIGHT - 1 || i < 0) return c;") != std::string::npos, "Stamp passes through when off");
    Require(all.find("if (!StampOn || y != BUFFER_HEIGHT - 1 || i < 0) discard;") != std::string::npos, "the stamp strip writes nothing when off or outside its 48 pixels");
    Require(all.find("if (!ShieldDebugOn) return c;") != std::string::npos && all.find("if (PhantomOn) c = Segment(") != std::string::npos &&
            all.find("if (BoneOn) {") != std::string::npos, "Phantom draws only under its three switches");
    Require(all.find("[branch] if (LabelsOn)") != std::string::npos && all.find("[branch] if (GameBarOn) p = ") != std::string::npos &&
            all.find("[branch] if (GameMapOn)") != std::string::npos, "GameHud draws only under its three switches");

    printf("Effect sizes: Lean %d, Mask %d, Open %d, Dungeon %d, Full %d passes an eye (was %d); pass lists and mask readers pinned\n", Passes[Lean], Passes[Mask], Passes[Open], Passes[Dungeon], Passes[Full], PassesBefore);
    return 0;
} catch (const std::exception& e) { fprintf(stderr, "effect-passes-test: %s\n", e.what()); return 1; } }
