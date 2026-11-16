// AML glue and script-command layer for Rubbish-DE on GTA SA DE Android (libUE4.so 1.87.0, arm64).
// A command is encoded as SA bytecode in a private buffer and handed to the game's own
// CRunningScript::ProcessCommandsXToY handler; outputs land in the private script's local variables.
// Offsets of the locals and the compare flag are measured at start (GetPointerToScriptVariable /
// UpdateCompareFlag on a scratch script), so no CRunningScript layout beyond base IP/IP is assumed.
#include <mod/amlmod.h>
#include <android/log.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include "game.h"

MYMOD(net.gtamod.rubbish, Rubbish-DE, 1.0.1, gtamod)
NEEDGAME(com.rockstargames.gtasa.de)

void rubbish_start();

static const char *TAG = "Rubbish-DE";
void log_line(const char *fmt, ...)
{
    va_list a; va_start(a, fmt); __android_log_vprint(ANDROID_LOG_INFO, TAG, fmt, a); va_end(a);
}

static std::map<std::string, std::string> ini;
std::string ini_get(const char *section, const char *key)
{
    auto it = ini.find(std::string(section) + "/" + key);
    return it == ini.end() ? "" : it->second;
}
bool ini_has(const char *section, const char *key) { return ini.count(std::string(section) + "/" + key) != 0; }
static void ini_load(const std::string &path)
{
    FILE *f = fopen(path.c_str(), "r");
    if (!f) { log_line("no %s, defaults used", path.c_str()); return; }
    char line[1024]; std::string sec;
    auto trim = [](std::string s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? std::string() : s.substr(a, b - a + 1); };
    while (fgets(line, sizeof line, f)) {
        std::string l = trim(line);
        if (l.empty() || l[0] == ';' || l[0] == '#') continue;
        if (l[0] == '[') { sec = trim(l.substr(1, l.find(']') - 1)); continue; }
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        ini[sec + "/" + trim(l.substr(0, eq))] = trim(l.substr(eq + 1, l.find_first_of(";#", eq) - eq - 1)); // value up to ; or #, as the PC script reads it
    }
    fclose(f);
}

float rnd() { return (float)(rand() / ((double)RAND_MAX + 1)); }

// ---- game
typedef bool (*Handler)(uint8_t *s, int op);
static Handler handlers[25];
static void (*Init)(uint8_t *s);
static int32_t *(*GetPtrVar)(uint8_t *s, uint8_t type);
static void (*UpdateCompareFlag)(uint8_t *s, uint8_t f);
static void (*o_Process)();
static void (*o_ClearSpace)(const void *pos, void *ent, float r);
static uint8_t **objPool, **vehPool, *laRiots, *scriptSpace;
static int32_t *onMissionFlag;
static void (*tickFn)();
static bool busy;

alignas(16) static uint8_t S[0x400]; // private CRunningScript (0x130 in 1.87.0)
static int localsOff = -1, condOff = -1;
enum { IP_BASE = 0x18, IP = 0x20 };

// CREATE_OBJECT_NO_OFFSET / SET_OBJECT_COORDINATES clear space for a "mission entity", which
// deletes street cars with their drivers around our litter (PC 1.0.1 traffic bug). Our commands skip it.
static void H_ClearSpace(const void *pos, void *ent, float r) { if (!busy) o_ClearSpace(pos, ent, r); }
static void H_Process() { o_Process(); if (tickFn) tickFn(); }
void game_tick(void (*fn)()) { tickFn = fn; }

static void reset(const uint8_t *code)
{
    memset(S, 0, sizeof S);
    Init(S);
    *(const uint8_t **)(S + IP_BASE) = code;
    *(const uint8_t **)(S + IP) = code;
}

struct Cmd
{
    uint8_t b[128]; int n = 0;
    explicit Cmd(int op) { b[0] = op & 0xFF; b[1] = op >> 8; n = 2; }
    Cmd &i(int v) { b[n++] = 0x01; memcpy(b + n, &v, 4); n += 4; return *this; }
    Cmd &f(float v) { b[n++] = 0x06; memcpy(b + n, &v, 4); n += 4; return *this; }
    Cmd &out(int idx) { b[n++] = 0x03; b[n++] = idx; b[n++] = 0; return *this; }  // local int/float var
    Cmd &str(int idx) { b[n++] = 0x0B; b[n++] = idx; b[n++] = 0; return *this; }  // local 8-byte string var
    bool run()
    {
        int op = b[0] | b[1] << 8;
        reset(b);
        *(uint8_t **)(S + IP) = b + 2;
        busy = true;
        handlers[op / 100](S, op);
        busy = false;
        return S[condOff] != 0;
    }
    int32_t I(int idx) const { return ((int32_t *)(S + localsOff))[idx]; }
    float F(int idx) const { return ((float *)(S + localsOff))[idx]; }
    Vec3 V3() const { return {F(0), F(1), F(2)}; }
};

bool game_init(void *ue4)
{
    auto sym = [&](const char *n) { void *p = (void *)aml->GetSym(ue4, n); if (!p) log_line("missing %s", n); return p; };
    char name[96];
    for (int r = 0; r < 25; r++) {
        char part[40]; snprintf(part, sizeof part, "ProcessCommands%dTo%d", r * 100, r * 100 + 99);
        snprintf(name, sizeof name, "_ZN14CRunningScript%zu%sEi", strlen(part), part);
        if (!(handlers[r] = (Handler)sym(name))) return false;
    }
    Init = (decltype(Init))sym("_ZN14CRunningScript4InitEv");
    GetPtrVar = (decltype(GetPtrVar))sym("_ZN14CRunningScript26GetPointerToScriptVariableEh");
    UpdateCompareFlag = (decltype(UpdateCompareFlag))sym("_ZN14CRunningScript17UpdateCompareFlagEh");
    void *process = sym("_ZN11CTheScripts7ProcessEv");
    void *clear = sym("_ZN11CTheScripts26ClearSpaceForMissionEntityERK7CVectorP7CEntityf");
    objPool = (uint8_t **)sym("_ZN6CPools14ms_pObjectPoolE");
    vehPool = (uint8_t **)sym("_ZN6CPools15ms_pVehiclePoolE");
    laRiots = (uint8_t *)sym("gbLARiots");
    scriptSpace = (uint8_t *)sym("_ZN11CTheScripts11ScriptSpaceE");
    onMissionFlag = (int32_t *)sym("_ZN11CTheScripts14OnAMissionFlagE");
    if (!Init || !GetPtrVar || !UpdateCompareFlag || !process || !clear || !objPool || !vehPool || !laRiots || !scriptSpace || !onMissionFlag) return false;

    // locals: where local var 5 lives
    static const uint8_t var5[] = {0x03, 0x05, 0x00};
    reset(var5);
    intptr_t d = (uint8_t *)GetPtrVar(S, 0) - S - 5 * 4;
    if (d < 0 || d + 64 * 4 > (intptr_t)sizeof S) { log_line("locals outside script (%ld)", (long)d); return false; }
    localsOff = (int)d;
    // compare flag: the byte UpdateCompareFlag(1) sets
    reset(var5);
    uint8_t before[sizeof S]; memcpy(before, S, sizeof S);
    UpdateCompareFlag(S, 1);
    for (int k = 0; k < (int)sizeof S; k++) if (S[k] != before[k]) { condOff = k; break; }
    if (condOff < 0) { log_line("compare flag not found"); return false; }
    log_line("script locals +0x%x, compare flag +0x%x", localsOff, condOff);

    aml->Hook(clear, (void *)&H_ClearSpace, (void **)&o_ClearSpace);
    aml->Hook(process, (void *)&H_Process, (void **)&o_Process);
    return true;
}

std::vector<int> pool_handles(bool vehicles)
{
    std::vector<int> out;
    uint8_t *pool = *(vehicles ? vehPool : objPool);
    if (!pool) return out;
    uint8_t *tags = *(uint8_t **)(pool + 8);
    int count = *(int32_t *)(pool + 16);
    if (!tags || count <= 0 || count > 100000) return out;
    for (int i = 0; i < count; i++) if (!(tags[i] & 0x80)) out.push_back(i << 8 | tags[i]);
    return out;
}
bool riots_on() { return *laRiots != 0; }
bool on_mission() { return *(int32_t *)(scriptSpace + *onMissionFlag) != 0; }

// ---- commands (opcode ids: sannybuilder library sa_unreal)
bool DOES_OBJECT_EXIST(int o) { return Cmd(0x03CA).i(o).run(); }
bool DOES_VEHICLE_EXIST(int c) { return Cmd(0x056E).i(c).run(); }
bool HAS_MODEL_LOADED(int m) { return Cmd(0x0248).i(m).run(); }
bool IS_CHAR_IN_ANY_CAR(int p) { return Cmd(0x00DF).i(p).run(); }
bool IS_CHAR_ON_FOOT(int p) { return Cmd(0x044B).i(p).run(); }
bool IS_LINE_OF_SIGHT_CLEAR(float x1, float y1, float z1, float x2, float y2, float z2, bool b, bool c, bool p, bool o, bool fx)
{ return Cmd(0x06BD).f(x1).f(y1).f(z1).f(x2).f(y2).f(z2).i(b).i(c).i(p).i(o).i(fx).run(); }
bool IS_PLAYER_PLAYING(int pl) { return Cmd(0x0256).i(pl).run(); }
bool IS_POINT_ON_SCREEN(float x, float y, float z, float r) { return Cmd(0x00C2).f(x).f(y).f(z).f(r).run(); }
bool IS_THIS_MODEL_A_HELI(int m) { return Cmd(0x0820).i(m).run(); }
int CREATE_OBJECT_NO_OFFSET(int m, float x, float y, float z) { Cmd c(0x029B); c.i(m).f(x).f(y).f(z).out(0).run(); return c.I(0); }
void DELETE_OBJECT(int o) { Cmd(0x0108).i(o).run(); }
void FREEZE_OBJECT_POSITION(int o, bool s) { Cmd(0x0550).i(o).i(s).run(); }
void MARK_OBJECT_AS_NO_LONGER_NEEDED(int o) { Cmd(0x01C4).i(o).run(); }
void MARK_MODEL_AS_NO_LONGER_NEEDED(int m) { Cmd(0x0249).i(m).run(); }
void REQUEST_MODEL(int m) { Cmd(0x0247).i(m).run(); }
void SET_OBJECT_COLLISION(int o, bool s) { Cmd(0x0382).i(o).i(s).run(); }
void SET_OBJECT_COORDINATES(int o, float x, float y, float z) { Cmd(0x01BC).i(o).f(x).f(y).f(z).run(); }
void SET_OBJECT_ROTATION(int o, float x, float y, float z) { Cmd(0x0453).i(o).f(x).f(y).f(z).run(); }
static Vec3 v3(Cmd &&c) { c.out(0).out(1).out(2).run(); return c.V3(); }
static int i1(Cmd &&c) { c.out(0).run(); return c.I(0); }
static float f1(Cmd &&c) { c.out(0).run(); return c.F(0); }
Vec3 GET_ACTIVE_CAMERA_COORDINATES() { return v3(Cmd(0x068D)); }
int GET_AREA_VISIBLE() { return i1(Cmd(0x077E)); }
Vec3 GET_CAR_COORDINATES(int c) { return v3(std::move(Cmd(0x00AA).i(c))); }
int GET_CAR_MODEL(int c) { return i1(std::move(Cmd(0x0441).i(c))); }
float GET_CAR_SPEED(int c) { return f1(std::move(Cmd(0x02E3).i(c))); }
Vec3 GET_CAR_SPEED_VECTOR(int c) { return v3(std::move(Cmd(0x06A2).i(c))); }
Vec3 GET_CHAR_COORDINATES(int p) { return v3(std::move(Cmd(0x00A0).i(p))); }
float GET_CHAR_SPEED(int p) { return f1(std::move(Cmd(0x06AC).i(p))); }
Vec3 GET_CHAR_VELOCITY(int p) { return v3(std::move(Cmd(0x083D).i(p))); }
int GET_CITY_PLAYER_IS_IN(int pl) { return i1(std::move(Cmd(0x0842).i(pl))); }
int GET_GAME_TIMER() { return i1(Cmd(0x01BD)); }
float GET_GROUND_Z_FOR_3D_COORD(float x, float y, float z) { return f1(std::move(Cmd(0x02CE).f(x).f(y).f(z))); }
void GET_MODEL_DIMENSIONS(int m, Vec3 &mn, Vec3 &mx)
{
    Cmd c(0x07E4); c.i(m).out(0).out(1).out(2).out(3).out(4).out(5).run();
    mn = {c.F(0), c.F(1), c.F(2)}; mx = {c.F(3), c.F(4), c.F(5)};
}
std::string GET_NAME_OF_INFO_ZONE(float x, float y, float z)
{
    Cmd c(0x08F1); c.f(x).f(y).f(z).str(0).run();
    char s[9]; memcpy(s, S + localsOff, 8); s[8] = 0;
    return s;
}
int GET_OBJECT_MODEL(int o) { return i1(std::move(Cmd(0x0984).i(o))); }
Vec3 GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS(int p, float x, float y, float z) { return v3(std::move(Cmd(0x04C4).i(p).f(x).f(y).f(z))); }
int GET_PLAYER_CHAR(int pl) { return i1(std::move(Cmd(0x01F5).i(pl))); }
float GET_WATER_HEIGHT_AT_COORDS(float x, float y, bool w) { return f1(std::move(Cmd(0x092E).f(x).f(y).i(w))); }
int STORE_CAR_CHAR_IS_IN_NO_SAVE(int p) { return i1(std::move(Cmd(0x03C0).i(p))); }

extern "C" void OnModLoad()
{
    srand(time(nullptr));
    ini_load(std::string(aml->GetConfigPath()) + "Rubbish-DE.ini");
    void *ue4 = (void *)aml->GetLibHandle("libUE4.so");
    if (!ue4 || !game_init(ue4)) { log_line("off: game symbols not found"); return; }
    rubbish_start();
}
