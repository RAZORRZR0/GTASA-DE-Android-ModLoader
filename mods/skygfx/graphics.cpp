// [Graphics]: the PC-style detail settings DE's mobile menu folds into presets, as console variables the Android
// mobile renderer still reads. Each key is a choice (ModMenu shows the labels from SkyGfx.ini); 0 keeps the game's
// value. Ours are set with ECVF_SetByCode, which outranks the menu's scalability presets, so they survive preset changes.
#include <mod/amlmod.h>
#include <stdio.h>
#include "skygfx.h"

using namespace skygfx;

namespace {

constexpr int kMaxChoices = 8;

struct CVar {
    const char* name;
    float values[kMaxChoices];  // per choice 1..n; choice 0 is the game's value
    float game;                 // the game's value before we first overrode it; < -1 when untouched
};

struct Setting {
    int Config::*field;
    int choices;  // highest valid choice
    CVar cvars[2];
};

Setting g_settings[] = {
    {&Config::gfxViewDistance, 6, {{"r.ViewDistanceScale", {0.4f, 0.6f, 0.8f, 1, 1.5f, 2}, -2}}},
    {&Config::gfxMeshDetail, 4, {{"r.StaticMeshLODDistanceScale", {2, 1.5f, 1, 0.7f}, -2}}},
    {&Config::gfxFoliage, 4, {{"foliage.DensityScale", {0.25f, 0.5f, 0.75f, 1}, -2}}},
    {&Config::gfxShadowQuality, 4, {{"r.Shadow.MaxCSMResolution", {512, 1024, 2048, 4096}, -2},
                                     {"r.Shadow.CSM.MaxMobileCascades", {1, 2, 3, 4}, -2}}},
    {&Config::gfxShadowDistance, 5, {{"r.Shadow.DistanceScale", {0.5f, 0.7f, 1, 1.5f, 2}, -2}}},
    {&Config::gfxAntiAliasing, 3, {{"r.MobileMSAA", {1, 2, 4}, -2}}},
    {&Config::gfxTextureFiltering, 5, {{"r.MaxAnisotropy", {1, 2, 4, 8, 16}, -2}}},
    // t.MaxFPS is the phone's only 30 FPS cap: UE's frame pacer already runs at 60 (pace=60, rhi.SyncInterval=1).
    {&Config::gfxFrameRate, 3, {{"t.MaxFPS", {30, 60, 0}, -2}}},
};

void Apply() {
    for (Setting& s : g_settings) {
        int choice = cfg.*s.field;
        if (choice < 0 || choice > s.choices) choice = 0;
        for (CVar& c : s.cvars) {
            if (!c.name) continue;
            if (choice > 0) {
                if (c.game < -1) c.game = GetCVarFloat(c.name, -1);
                if (!SetCVarFloat(c.name, c.values[choice - 1])) SKY_LOG("Graphics: no cvar %s", c.name);
            } else if (c.game >= -1) {
                // shortcut: restores with SetByCode, so later menu preset changes skip this cvar until restart.
                if (c.game >= 0) SetCVarFloat(c.name, c.game);
                c.game = -2;
            }
        }
    }
}

void Status() {
    char line[512];
    int n = snprintf(line, sizeof line, "Graphics:");
    for (const Setting& s : g_settings)
        for (const CVar& c : s.cvars)
            if (c.name && n < (int)sizeof line)
                n += snprintf(line + n, sizeof line - n, " %s=%g", c.name, GetCVarFloat(c.name, -1));
    SKY_LOG("%s", line);
}

// The game re-applies its 30 FPS limit through UEngine::SetMaxFPS at the cvar's current priority, so it would
// overwrite ours; while FrameRate is chosen, its calls carry our limit instead.
void (*o_SetMaxFPS)(void*, float);
void H_SetMaxFPS(void* engine, float fps) {
    static const float kFps[] = {30, 60, 0};  // same as the FrameRate row in g_settings
    const int choice = cfg.gfxFrameRate;
    if (choice >= 1 && choice <= 3) fps = kFps[choice - 1];
    o_SetMaxFPS(engine, fps);
}

// A loaded save brings the 30 FPS limit back by a path that skips UEngine::SetMaxFPS (seen on device: 30 FPS until
// the next ini reload), so a chosen FrameRate is re-applied about every 2 s from the time-of-day tick.
void ReapplyFrameRate(void*, void*, float, float) {
    static int frames;
    if (!OnGameThread() || ++frames % 120 != 0) return;
    static const float kFps[] = {30, 60, 0};
    const int choice = cfg.gfxFrameRate;
    if (choice >= 1 && choice <= 3) SetCVarFloat("t.MaxFPS", kFps[choice - 1]);
}

void Init() {
    void* p = Sym("_ZN7UEngine9SetMaxFPSEf");
    if (!p || !aml->Hook(p, (void*)&H_SetMaxFPS, (void**)&o_SetMaxFPS)) SKY_LOG("Graphics: SetMaxFPS hook failed");
    Observe(Point::Tick, ReapplyFrameRate);
    if (cfg.log >= 1) Status();
}

Registrar reg(Feature{"Graphics", Init, Apply, false, Status});

}  // namespace
