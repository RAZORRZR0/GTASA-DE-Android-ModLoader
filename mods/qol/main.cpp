// QoL: save anywhere, teleport to the map waypoint, keep weapons after death/arrest, auto-reload on weapon switch,
// a HUD toggle and pedestrian/traffic density. Settings: QoL.ini, edited in the pause menu's mods page (ModMenu),
// which calls GTAML_OnConfigChanged on the game thread after each change. SaveNow and TeleportToWaypoint are taps:
// any change of their value runs the action once. Addresses: libUE4.so 1.87.0 exports, offsets from its code
// (see README.md).
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/stat.h>
#include <time.h>

MYMOD(net.gtamod.qol, QoL, 1.0, gtamod)
NEEDGAME(com.rockstargames.gtasa.de)

namespace {

struct CVector { float x, y, z; };

// ---- Config ----------------------------------------------------------------------------------------------------
struct Config {
    int saveNow = 0, saveSlot = 6, teleport = 0, keepWeapons = 3;
    bool autoReload = true, hideHud = false, skipLegal = true;
    float pedDensity = 1.0f, trafficDensity = 1.0f;
} cfg;

char g_ini[PATH_MAX];
time_t g_iniTime;

time_t IniTime() {
    struct stat st;
    return stat(g_ini, &st) == 0 ? st.st_mtime : 0;
}

// One flat pass over the ini: "[Section]" headers and "Key = Value" lines; ';' and '#' start comments.
void LoadConfig() {
    g_iniTime = IniTime();
    FILE* f = fopen(g_ini, "r");
    if (!f) { logger->Info("no %s: defaults", g_ini); return; }
    char line[512], sec[64] = "";
    while (fgets(line, sizeof line, f)) {
        char* s = line;
        while (*s == ' ' || *s == '\t') ++s;
        if (*s == '[') { sscanf(s, "[%63[^]]", sec); continue; }
        if (*s == ';' || *s == '#') continue;
        char key[64], val[64];
        if (sscanf(s, " %63[^= \t] = %63s", key, val) != 2) continue;
        const int i = atoi(val);
        const float v = (float)atof(val);
        if (!strcmp(sec, "Save") && !strcmp(key, "SaveNow")) cfg.saveNow = i;
        else if (!strcmp(sec, "Save") && !strcmp(key, "SaveSlot")) cfg.saveSlot = i;
        else if (!strcmp(sec, "Teleport") && !strcmp(key, "TeleportToWaypoint")) cfg.teleport = i;
        else if (!strcmp(sec, "Weapons") && !strcmp(key, "KeepWeapons")) cfg.keepWeapons = i;
        else if (!strcmp(sec, "Weapons") && !strcmp(key, "AutoReload")) cfg.autoReload = i != 0;
        else if (!strcmp(sec, "HUD") && !strcmp(key, "HideHud")) cfg.hideHud = i != 0;
        else if (!strcmp(sec, "Startup") && !strcmp(key, "SkipLegalScreens")) cfg.skipLegal = i != 0;
        else if (!strcmp(sec, "Population") && !strcmp(key, "PedDensity")) cfg.pedDensity = v;
        else if (!strcmp(sec, "Population") && !strcmp(key, "TrafficDensity")) cfg.trafficDensity = v;
    }
    fclose(f);
    if (cfg.saveSlot < 1 || cfg.saveSlot > 6) cfg.saveSlot = 6;
    if (cfg.keepWeapons < 0 || cfg.keepWeapons > 3) cfg.keepWeapons = 0;
    // shortcut: clamped to 2x; more cars/peds than that hits DE's pool limits, raise only with a limit adjuster.
    cfg.pedDensity = cfg.pedDensity < 0 ? 0 : cfg.pedDensity > 2 ? 2 : cfg.pedDensity;
    cfg.trafficDensity = cfg.trafficDensity < 0 ? 0 : cfg.trafficDensity > 2 ? 2 : cfg.trafficDensity;
}

// ---- Game functions and data (resolved by symbol at load) ------------------------------------------------------
void* g_ue4;
uintptr_t Sym(const char* n) { return aml->GetSym(g_ue4, n); }

void* (*FindPlayerPed)(int);
void* (*FindPlayerVehicle)(int, bool);
bool (*IsPlayerOnAMission)();
int (*SaveSlot)(void* self, int8_t slot, bool);  // C_PcSave::SaveSlot: 0 = saved
void (*PopulateSlotInfo)(void* self);             // refreshes the load menu's slot list
void* g_pcSave;                                    // PcSaveHelper
void (*LoadSceneCollision)(const CVector&);
float (*FindGroundZForCoord)(float, float);
void (*WeaponReload)(void* weapon, void* ped);    // CWeapon::Reload(CPed*)
void (*StorePedsWeapons)(void* ped);
void (*RestorePedsWeapons)(void* ped);
uint8_t* g_savedWeaponSlots;                      // CGameLogic::SavedWeaponSlots
void* (*GetWeaponInfo)(int type, int8_t skill);
void (*RequestModel)(int model, int flags, bool);
void (*LoadAllRequestedModels)(bool);
int (*GiveWeapon)(void* ped, int type, uint32_t ammo, bool);  // CWeapon: type +0, total ammo +0x0C
// CMessages::AddMessageJumpQ(key, text, ms, flag, bool): shows `text` as the subtitle line at once. (CHud's help box
// takes only text keys: literal text comes out as "<text> missing!".)
void (*AddMessageJumpQ)(const char*, char16_t*, uint32_t, uint16_t, bool);
uint8_t* g_radarTrace;                             // CRadar::ms_RadarTrace
float* g_pedDensity;                               // CPopulation::PedDensityMultiplier
float* g_carDensity;                               // CCarCtrl::CarDensityMultiplier
uintptr_t g_pedTeleport;                           // CPed::Teleport, found in the ped's vtable
uintptr_t g_vehTeleport[5];                        // the vehicle classes' Teleport overrides

// CPed: 13 CWeapon of 0x28 bytes at +0x7F0 (type u32 first), current slot (s8) at +0xA10 (CPed::SetCurrentWeapon).
constexpr size_t kWeapons = 0x7F0, kWeaponSize = 0x28, kCurSlot = 0xA10, kSavedWeaponsSize = 13 * kWeaponSize;
// CRadar::ms_RadarTrace: 250 entries of 0x30; +0x08 CVector, +0x29 u16 flags (0x2 in use, 0x4000 custom waypoint).
constexpr int kTraces = 250;
constexpr size_t kTraceSize = 0x30, kTracePos = 0x08, kTraceFlags = 0x29;

void Help(const char* text) {
    static char16_t buf[128];
    size_t n = 0;
    for (; text[n] && n < 127; ++n) buf[n] = (char16_t)(unsigned char)text[n];
    buf[n] = 0;
    if (AddMessageJumpQ) AddMessageJumpQ("QOLMSG", buf, 3000, 1, false);
    logger->Info("%s", text);
}

// ---- Save anywhere ---------------------------------------------------------------------------------------------
// The menu's save (USanAndreasInterface::SaveDataInSlot) first runs the safehouse sleep: 6 h pass, gang wars end,
// pickups and the wanted level are cleared. C_PcSave::SaveSlot is the plain write it ends with.
void SaveNow() {
    if (!SaveSlot || !g_pcSave || !FindPlayerPed || !FindPlayerPed(-1)) return Help("Saving is not available here.");
    if (IsPlayerOnAMission && IsPlayerOnAMission()) return Help("You can't save during a mission.");
    const int r = SaveSlot(g_pcSave, (int8_t)(cfg.saveSlot - 1), false);
    if (PopulateSlotInfo) PopulateSlotInfo(g_pcSave);
    char msg[64];
    snprintf(msg, sizeof msg, r == 0 ? "Game saved in slot %d." : "Saving to slot %d failed.", cfg.saveSlot);
    Help(msg);
}

// ---- Teleport to waypoint --------------------------------------------------------------------------------------
bool FindWaypoint(CVector* out) {
    if (!g_radarTrace) return false;
    for (int i = 0; i < kTraces; ++i) {
        const uint8_t* t = g_radarTrace + i * kTraceSize;
        uint16_t flags;
        memcpy(&flags, t + kTraceFlags, sizeof flags);
        if ((flags & 0x4002) == 0x4002) { memcpy(out, t + kTracePos, sizeof *out); return true; }
    }
    return false;
}

// Teleport is one virtual (CEntity) overridden by CPed and the vehicle classes; its slot is found once from the ped.
int TeleportSlot(void* ped) {
    static int slot = -2;
    if (slot == -2) {
        slot = -1;
        void** vt = *reinterpret_cast<void***>(ped);
        for (int i = 0; i < 256 && g_pedTeleport; ++i)
            if ((uintptr_t)vt[i] == g_pedTeleport) { slot = i; break; }
        logger->Info("Teleport vtable slot %d", slot);
    }
    return slot;
}

void TeleportToWaypoint() {
    CVector pos;
    if (!FindWaypoint(&pos)) return Help("Place a waypoint on the map first.");
    void* ped = FindPlayerPed ? FindPlayerPed(-1) : nullptr;
    const int slot = ped ? TeleportSlot(ped) : -1;
    if (slot < 0 || !LoadSceneCollision || !FindGroundZForCoord) return Help("Teleport is not available here.");
    void* ent = ped;
    if (void* veh = FindPlayerVehicle ? FindPlayerVehicle(-1, false) : nullptr) {
        const uintptr_t fn = (uintptr_t)(*reinterpret_cast<void***>(veh))[slot];
        bool known = false;
        for (uintptr_t t : g_vehTeleport) known |= t && t == fn;
        if (!known) return Help("Teleport doesn't work with this vehicle.");
        ent = veh;
    }
    LoadSceneCollision(pos);  // the destination's collision, so the ground below it is found and solid
    const float ground = FindGroundZForCoord(pos.x, pos.y);
    pos.z = (ground > pos.z ? ground : pos.z) + 1.0f;
    auto teleport = reinterpret_cast<void (*)(void*, CVector, bool)>((*reinterpret_cast<void***>(ent))[slot]);
    teleport(ent, pos, false);
    logger->Info("teleported to %.1f %.1f %.1f", pos.x, pos.y, pos.z);
}

// ---- Keep weapons ----------------------------------------------------------------------------------------------
// CGameLogic::Update runs HandleRespawnAtHospital (wasted) / HandleRespawnAtPoliceStation (busted); both clear the
// player's weapons. Store them before and give them back after, through the game's own Store/RestorePedsWeapons;
// its SavedWeaponSlots buffer is put back afterwards, so scripts that use it are unaffected.
// RestorePedsWeapons gives back only weapons whose models are loaded, so they are loaded first (CWeaponInfo +0x0C and
// +0x10 are the model ids, -1 = none; SavedWeaponSlots entries are CWeapon: type at +0).
void LoadWeaponModels() {
    if (!GetWeaponInfo || !RequestModel || !LoadAllRequestedModels) return;
    for (size_t i = 0; i < kSavedWeaponsSize; i += kWeaponSize) {
        const int type = *reinterpret_cast<int32_t*>(g_savedWeaponSlots + i);
        const uint8_t* info = type ? (const uint8_t*)GetWeaponInfo(type, 1) : nullptr;
        for (int off = 0x0C; info && off <= 0x10; off += 4)
            if (const int model = *reinterpret_cast<const int32_t*>(info + off); model >= 0) RequestModel(model, 0, false);
    }
    LoadAllRequestedModels(false);
}

void RespawnKeepingWeapons(void (*orig)(), bool keep) {
    void* ped = keep && StorePedsWeapons && RestorePedsWeapons && g_savedWeaponSlots ? FindPlayerPed(-1) : nullptr;
    if (!ped) return orig();
    uint8_t backup[kSavedWeaponsSize];
    memcpy(backup, g_savedWeaponSlots, sizeof backup);
    StorePedsWeapons(ped);
    orig();
    LoadWeaponModels();
    RestorePedsWeapons(ped);
    // Anything RestorePedsWeapons left out (seen: brass knuckles in slot 0) is given back directly.
    for (size_t i = 0; GiveWeapon && i < kSavedWeaponsSize; i += kWeaponSize) {
        const int32_t* saved = reinterpret_cast<const int32_t*>(g_savedWeaponSlots + i);
        const int32_t* now = reinterpret_cast<const int32_t*>((uint8_t*)ped + kWeapons + i);
        if (saved[0] && now[0] != saved[0]) GiveWeapon(ped, saved[0], (uint32_t)saved[3], true);
    }
    memcpy(g_savedWeaponSlots, backup, sizeof backup);
}
void (*o_RespawnHospital)();
void H_RespawnHospital() { RespawnKeepingWeapons(o_RespawnHospital, cfg.keepWeapons & 1); }
void (*o_RespawnPolice)();
void H_RespawnPolice() { RespawnKeepingWeapons(o_RespawnPolice, cfg.keepWeapons & 2); }

// ---- Auto-reload -----------------------------------------------------------------------------------------------
void (*o_SetCurrentWeapon)(void*, int);
void H_SetCurrentWeapon(void* ped, int slot) {
    if (cfg.autoReload && WeaponReload && ped && FindPlayerPed && ped == FindPlayerPed(-1)) {
        const int cur = *reinterpret_cast<int8_t*>((uint8_t*)ped + kCurSlot);
        if (cur >= 0 && cur < 13 && cur != slot) {
            uint8_t* weapon = (uint8_t*)ped + kWeapons + cur * kWeaponSize;
            if (*reinterpret_cast<uint32_t*>(weapon) != 0) WeaponReload(weapon, ped);
        }
    }
    o_SetCurrentWeapon(ped, slot);
}

// ---- HUD toggle ------------------------------------------------------------------------------------------------
void (*o_HudDraw)();
void H_HudDraw() { if (!cfg.hideHud) o_HudDraw(); }
void (*o_TouchDrawAll)(uintptr_t, uintptr_t);
void H_TouchDrawAll(uintptr_t a, uintptr_t b) { if (!cfg.hideHud) o_TouchDrawAll(a, b); }

// ---- Intro skip ------------------------------------------------------------------------------------------------
// The startup legal screens (UI_RatingsScreen_SA, UI_PrivacyScreen_SA) are UUI_LegalScreen widgets; the game shows
// each one whose ShouldShow is true (ratings: always; privacy: until the current policy version is accepted).
// The policy is not marked accepted, it is only not shown.
bool (*o_LegalShouldShow)(void*);
bool H_LegalShouldShow(void* screen) { return cfg.skipLegal ? false : o_LegalShouldShow(screen); }

// ---- Density ---------------------------------------------------------------------------------------------------
// The game and mission scripts set both multipliers; whatever they last wrote is the base we scale. Applied each
// frame at the start of CGameLogic::Update, before the population code reads them.
float g_pedBase = 1, g_carBase = 1, g_pedWritten = -1, g_carWritten = -1;
void ScaleDensity(float* p, float& base, float& written, float scale) {
    if (!p) return;
    if (*p != written) base = *p;
    written = *p = base * scale;
}
void ConfigChanged();
void (*o_GameLogicUpdate)();
void H_GameLogicUpdate() {
    // The ini edited without ModMenu (a file manager): picked up within about a second.
    static int frame;
    if (++frame % 60 == 0 && IniTime() != g_iniTime) ConfigChanged();
    ScaleDensity(g_pedDensity, g_pedBase, g_pedWritten, cfg.pedDensity);
    ScaleDensity(g_carDensity, g_carBase, g_carWritten, cfg.trafficDensity);
    o_GameLogicUpdate();
}

// ----------------------------------------------------------------------------------------------------------------
void Hook(const char* sym, void* fn, void** orig) {
    const uintptr_t p = Sym(sym);
    if (!p || !aml->Hook((void*)p, fn, orig)) logger->Error("hook failed: %s", sym);
}

void ConfigChanged() {
    const Config before = cfg;
    LoadConfig();
    if (cfg.saveNow != before.saveNow) SaveNow();
    if (cfg.teleport != before.teleport) TeleportToWaypoint();
}

}  // namespace

// ModMenu calls this on the game thread after it saved QoL.ini.
extern "C" __attribute__((visibility("default"))) void GTAML_OnConfigChanged() { ConfigChanged(); }

extern "C" void OnModLoad() {
    logger->SetTag("QoL");
    g_ue4 = aml->GetLibHandle("libUE4.so");
    if (!g_ue4) { logger->Error("libUE4.so not loaded"); return; }
    const char* dir = aml->GetConfigPath();
    snprintf(g_ini, sizeof g_ini, "%s%sQoL.ini", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/");
    LoadConfig();

    FindPlayerPed = (decltype(FindPlayerPed))Sym("_Z13FindPlayerPedi");
    FindPlayerVehicle = (decltype(FindPlayerVehicle))Sym("_Z17FindPlayerVehicleib");
    IsPlayerOnAMission = (decltype(IsPlayerOnAMission))Sym("_ZN11CTheScripts18IsPlayerOnAMissionEv");
    SaveSlot = (decltype(SaveSlot))Sym("_ZN8C_PcSave8SaveSlotEab");
    PopulateSlotInfo = (decltype(PopulateSlotInfo))Sym("_ZN8C_PcSave16PopulateSlotInfoEv");
    g_pcSave = (void*)Sym("PcSaveHelper");
    LoadSceneCollision = (decltype(LoadSceneCollision))Sym("_ZN10CStreaming18LoadSceneCollisionERK7CVector");
    FindGroundZForCoord = (decltype(FindGroundZForCoord))Sym("_ZN6CWorld19FindGroundZForCoordEff");
    WeaponReload = (decltype(WeaponReload))Sym("_ZN7CWeapon6ReloadEP4CPed");
    StorePedsWeapons = (decltype(StorePedsWeapons))Sym("_ZN10CGameLogic16StorePedsWeaponsEP4CPed");
    RestorePedsWeapons = (decltype(RestorePedsWeapons))Sym("_ZN10CGameLogic18RestorePedsWeaponsEP4CPed");
    g_savedWeaponSlots = (uint8_t*)Sym("_ZN10CGameLogic16SavedWeaponSlotsE");
    GetWeaponInfo = (decltype(GetWeaponInfo))Sym("_ZN11CWeaponInfo13GetWeaponInfoE11eWeaponTypea");
    RequestModel = (decltype(RequestModel))Sym("_ZN10CStreaming12RequestModelEiib");
    LoadAllRequestedModels = (decltype(LoadAllRequestedModels))Sym("_ZN10CStreaming22LoadAllRequestedModelsEb");
    GiveWeapon = (decltype(GiveWeapon))Sym("_ZN4CPed10GiveWeaponE11eWeaponTypejb");
    AddMessageJumpQ = (decltype(AddMessageJumpQ))Sym("_ZN9CMessages15AddMessageJumpQEPKcPtjtb");
    g_radarTrace = (uint8_t*)Sym("_ZN6CRadar13ms_RadarTraceE");
    g_pedDensity = (float*)Sym("_ZN11CPopulation20PedDensityMultiplierE");
    g_carDensity = (float*)Sym("_ZN8CCarCtrl20CarDensityMultiplierE");
    g_pedTeleport = Sym("_ZN4CPed8TeleportE7CVectorh");
    const char* veh[] = {"_ZN11CAutomobile8TeleportE7CVectorh", "_ZN5CBike8TeleportE7CVectorh",
                         "_ZN5CBoat8TeleportE7CVectorh", "_ZN6CTrain8TeleportE7CVectorh", "_ZN7CObject8TeleportE7CVectorh"};
    for (int i = 0; i < 5; ++i) g_vehTeleport[i] = Sym(veh[i]);

    Hook("_ZN10CGameLogic23HandleRespawnAtHospitalEv", (void*)H_RespawnHospital, (void**)&o_RespawnHospital);
    Hook("_ZN10CGameLogic28HandleRespawnAtPoliceStationEv", (void*)H_RespawnPolice, (void**)&o_RespawnPolice);
    Hook("_ZN4CPed16SetCurrentWeaponEi", (void*)H_SetCurrentWeapon, (void**)&o_SetCurrentWeapon);
    Hook("_ZN4CHud4DrawEv", (void*)H_HudDraw, (void**)&o_HudDraw);
    Hook("_ZN15CTouchInterface7DrawAllEb", (void*)H_TouchDrawAll, (void**)&o_TouchDrawAll);
    Hook("_ZN10CGameLogic6UpdateEv", (void*)H_GameLogicUpdate, (void**)&o_GameLogicUpdate);
    Hook("_ZN15UUI_LegalScreen25ShouldShow_ImplementationEv", (void*)H_LegalShouldShow, (void**)&o_LegalShouldShow);
    logger->Info("loaded: slot %d keepWeapons %d autoReload %d ped %.2f traffic %.2f", cfg.saveSlot, cfg.keepWeapons,
                 cfg.autoReload, cfg.pedDensity, cfg.trafficDensity);
}
