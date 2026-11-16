// Rubbish-DE 1.0.1 for GTA SA DE Android: port of the PC CLEO Redux script (Rubbish-DE.js, same
// logic and defaults). Loose litter (DE's clutter meshes via 15 unused model ids, repointed by
// 904-Rubbish-DE_P.pak) lies around the camera and is lifted by traffic, rotor wash and CJ running.
// Android differences: commands run through game.cpp; the traffic guard is the ClearSpace hook
// there (always on, so model 2821 stays in); the keyboard preview cheat is not ported.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "game.h"

static const float PI = 3.14159265358979f;

// ---- INI
static float num(const char *s, const char *k, float d, float lo, float hi)
{
    std::string v = ini_get(s, k);
    float f = v.empty() ? NAN : strtof(v.c_str(), nullptr);
    return std::isfinite(f) && f >= lo && f <= hi ? f : d;
}
static std::vector<std::string> cfgList(const char *s, const char *k, const char *d)
{
    std::string v = ini_get(s, k); if (v.empty() && !ini_has(s, k)) v = d;
    std::vector<std::string> out; size_t a = 0;
    while (a <= v.size()) {
        size_t b = v.find(',', a); if (b == std::string::npos) b = v.size();
        std::string t = v.substr(a, b - a);
        size_t x = t.find_first_not_of(" \t"), y = t.find_last_not_of(" \t");
        if (x != std::string::npos) out.push_back(t.substr(x, y - x + 1));
        a = b + 1;
    }
    return out;
}
static std::vector<std::string> upper(std::vector<std::string> l) { for (auto &s : l) for (auto &c : s) c = toupper(c); return l; }

// ---- settings
// lift = upward speed range (m/s) at full strength, carry = share of the vehicle's velocity, side =
// push away from the vehicle, drag (1/s), fall = fastest fall (m/s), spin (deg/s), flutter = sway
// while falling, reach = extra stir radius (m), wake = radius per m/s, bounce = kept vertical speed,
// friction = ground slow-down (m/s^2), roll = rolls along the ground, minSpeed = vehicle speed factor.
struct Kind { float lift0, lift1, carry, side, drag, fall, spin, flutter, reach, wake, bounce, friction; bool roll; float minSpeed; };
static const std::map<std::string, Kind> KINDS = {
    {"paper", {2.5f, 5.0f, 0.55f, 1.6f, 2.0f, 1.1f, 540, 1.2f, 1.2f, 0.05f, 0, 7, false, 1}},
    {"light", {1.6f, 3.2f, 0.5f, 1.3f, 1.1f, 3.5f, 420, 0.3f, 1.1f, 0.04f, 0.2f, 4, false, 1}},
    {"roll", {0.6f, 1.4f, 0.6f, 1.0f, 0.35f, 9, 120, 0, 0.9f, 0.03f, 0.3f, 1.3f, true, 1}},
    {"stick", {0.6f, 1.6f, 0.3f, 0.8f, 0.4f, 12, 260, 0, 0.5f, 0, 0.15f, 6, false, 1.4f}},
    {"weed", {1.2f, 2.6f, 0.7f, 1.4f, 0.45f, 6, 300, 0, 1.6f, 0.05f, 0.45f, 1.6f, true, 0.8f}},
};
struct Item { int model; const Kind *kind; std::string kindName; float weight; };
struct Area { float count, riot, total = 0; std::vector<Item> items; };
static std::map<std::string, Area> AREAS;
// "model kind weight" entries, comma separated.
static std::vector<Item> items(const char *section, const char *def)
{
    std::vector<Item> out;
    for (auto &e : cfgList(section, "Items", def)) {
        char kind[32] = ""; int model = 0; float w = 1;
        int n = sscanf(e.c_str(), "%d %31s %f", &model, kind, &w);
        if (n < 2) continue;
        if (n < 3) w = 1;
        auto k = KINDS.find(kind);
        if (model > 0 && k != KINDS.end() && w > 0) out.push_back({model, &k->second, kind, w});
    }
    return out;
}
static struct {
    float enabled, maxDist, spawnDist, fastDist, lookAhead, respawnNew, inMissions, vehicles, helis, onFoot, minSpeed, strength, log;
    std::vector<std::string> townZones, woodsZones, desertZones, offZones;
} settings;
#define trace(...) do { if (settings.log) log_line(__VA_ARGS__); } while (0)
// The pak's 15 ids. Only these are purged as leftovers, whatever the INI lists.
static const std::set<int> OWN_MODELS = {2672, 2675, 2676, 2677, 849, 850, 851, 852, 853, 854, 2821, 2856, 2861, 2866, 2867};

// ---- where litter goes: county boxes from info.zon (x1, y1, x2, y2); towns etc. by info-zone prefix
struct County { const char *area; float x1, y1, x2, y2; };
static const County COUNTIES[] = {
    {"city", 44.6147f, -2892.97f, 2997.06f, -768.027f},      // Los Santos
    {"city", 869.461f, 596.349f, 2997.06f, 2993.87f},        // Las Venturas
    {"city", -2997.47f, -1115.58f, -1213.91f, 1659.68f},     // San Fierro
    {"desert", -480.539f, 596.349f, 869.461f, 2993.87f},     // Bone County
    {"desert", -2997.47f, 1659.68f, -480.539f, 2993.87f},    // Tierra Robada
    {"woods", -1213.91f, -768.027f, 2997.06f, 596.349f},     // Red County
    {"woods", -1213.91f, -2892.97f, 44.6147f, -768.027f},    // Flint County
    {"woods", -2997.47f, -2892.97f, -1213.91f, -1115.58f},   // Whetstone
};
static bool inList(const std::string &zone, const std::vector<std::string> &l)
{
    for (auto &z : l) if (zone.compare(0, z.size(), z) == 0) return true;
    return false;
}
static bool zoneLogged;
static const char *areaAt(float x, float y, float z) // nullptr = no litter here
{
    std::string zone = GET_NAME_OF_INFO_ZONE(x, y, z);
    for (auto &c : zone) c = toupper(c);
    if (!zoneLogged) { zoneLogged = true; trace("first info zone name: \"%s\"", zone.c_str()); }
    const char *area = nullptr;
    if (!zone.empty() && inList(zone, settings.offZones)) return nullptr;
    if (!zone.empty() && inList(zone, settings.townZones)) area = "city";
    else if (!zone.empty() && inList(zone, settings.woodsZones)) area = "woods";
    else if (!zone.empty() && inList(zone, settings.desertZones)) area = "desert";
    else {
        area = "city";
        for (auto &b : COUNTIES) if (x >= b.x1 && x <= b.x2 && y >= b.y1 && y <= b.y2) { area = b.area; break; }
    }
    return AREAS[area].count > 0 || AREAS[area].riot > 0 ? area : nullptr;
}

// ---- models: a request is released once loaded or after 3 s (must not stay requested across a save)
static std::map<int, int> requests;
static bool modelReady(int model, int now)
{
    if (HAS_MODEL_LOADED(model)) return true;
    if (!requests.count(model)) { REQUEST_MODEL(model); requests[model] = now; }
    return false;
}
static void releaseModels(int now)
{
    for (auto it = requests.begin(); it != requests.end();)
        if (now - it->second > 3000 || HAS_MODEL_LOADED(it->first)) { MARK_MODEL_AS_NO_LONGER_NEEDED(it->first); it = requests.erase(it); }
        else ++it;
}
static const Item *pickItem(const std::string &area, int now)
{
    Area &a = AREAS[area];
    float r = rnd() * a.total; const Item *item = &a.items.back();
    for (auto &i : a.items) if ((r -= i.weight) < 0) { item = &i; break; }
    if (modelReady(item->model, now)) return item;
    for (auto &i : a.items) if (modelReady(i.model, now)) return &i;
    return nullptr;
}

// ---- pieces
struct Piece {
    int obj, model; const Kind *K; bool stick;
    float x, y, z, gz, rx, ry, rz, tx, ty, vx, vy, vz, wx, wy, wz, ph;
    enum { REST, AIR, SLIDE } state;
    std::string area;
};
static std::vector<Piece *> pieces;
static struct { int created, moved, lifted, lost, purged; } stats;
static float rand2(float a, float b) { return a + rnd() * (b - a); }
static float clampTilt(float v) { return std::max(-25.f, std::min(25.f, v)); }
static bool groundZ(float x, float y, float z, float &g)
{
    g = GET_GROUND_Z_FOR_3D_COORD(x, y, z);
    return std::isfinite(g) && g != 0;
}
// The ring litter lives in grows with camera speed (LookAheadSeconds of travel, up to FastMaxDistance).
static struct { float keep, inner, speed, heading; } view;
static bool hasLastCam; static float lastCamX, lastCamY;
static void updateView(const Vec3 &cam, float dt)
{
    if (hasLastCam && dt > 0) {
        float vx = (cam.x - lastCamX) / dt, vy = (cam.y - lastCamY) / dt, sp = hypotf(vx, vy);
        if (sp < 150) { float e = 1 - expf(-3 * dt); view.speed += (sp - view.speed) * e; if (sp > 1) view.heading = atan2f(vy, vx); }
    }
    float extra = view.speed * settings.lookAhead;
    view.keep = std::min(settings.fastDist, settings.maxDist + extra);
    view.inner = std::max(2.5f, view.keep - (settings.maxDist - settings.spawnDist) - extra * 0.25f);
}
struct Spot { float x, y, z; const char *area; };
// On the ground near CJ's height, open sky above, not under water, in an area with litter on.
static bool findSpot(const Vec3 &cam, float refZ, bool fill, Spot &out)
{
    float max = fill ? settings.maxDist : view.keep, inner = fill ? 2.5f : view.inner;
    bool ahead = !fill && view.speed > 6;
    for (int attempt = 0; attempt < 5; attempt++) {
        float ang = ahead ? view.heading + rand2(-1.3f, 1.3f) : rnd() * PI * 2;
        float r = fill ? inner + (max - inner) * sqrtf(rnd()) : rand2(inner, max);
        float x = cam.x + cosf(ang) * r, y = cam.y + sinf(ang) * r, gz;
        if (!groundZ(x, y, refZ + 3, gz) || gz > refZ + 3 || gz < refZ - 12) continue;
        float water = GET_WATER_HEIGHT_AT_COORDS(x, y, false);
        if (water > -500 && water > gz - 0.05f) continue;
        if (!IS_LINE_OF_SIGHT_CLEAR(x, y, gz + 0.3f, x, y, gz + 8, true, false, false, false, false)) continue;
        if (!fill && !ahead && attempt < 3 && IS_POINT_ON_SCREEN(x, y, gz, 0.5f)) continue;
        const char *area = areaAt(x, y, gz);
        if (!area) continue;
        out = {x, y, gz, area};
        return true;
    }
    return false;
}
static void restTilt(float x, float y, float z, float &rx, float &ry)
{
    float gx, gy;
    rx = groundZ(x, y + 0.4f, z + 1, gy) ? clampTilt(atan2f(gy - z, 0.4f) * 180 / PI) : 0;
    ry = groundZ(x + 0.4f, y, z + 1, gx) ? clampTilt(-atan2f(gx - z, 0.4f) * 180 / PI) : 0;
}
static void place(Piece *p, const Spot &s)
{
    float rx, ry; restTilt(s.x, s.y, s.z, rx, ry);
    p->x = s.x; p->y = s.y; p->z = p->gz = s.z; p->rx = p->tx = rx; p->ry = p->ty = ry; p->rz = rnd() * 360;
    p->state = Piece::REST; p->vx = p->vy = p->vz = p->wx = p->wy = p->wz = 0; p->ph = rnd() * 6; p->area = s.area;
    SET_OBJECT_COORDINATES(p->obj, p->x, p->y, p->z + 0.02f);
    SET_OBJECT_ROTATION(p->obj, p->rx, p->ry, p->rz);
}
static bool create(const Spot &s, int now)
{
    const Item *item = pickItem(s.area, now);
    if (!item) return false;
    int obj = CREATE_OBJECT_NO_OFFSET(item->model, s.x, s.y, s.z + 0.02f);
    if (!DOES_OBJECT_EXIST(obj)) return false;
    SET_OBJECT_COLLISION(obj, false);
    FREEZE_OBJECT_POSITION(obj, true);
    // A temporary object is not written into save games; the handle stays valid until it is deleted.
    MARK_OBJECT_AS_NO_LONGER_NEEDED(obj);
    Piece *p = new Piece();
    p->obj = obj; p->model = item->model; p->K = item->kind; p->stick = item->kindName == "stick";
    place(p, s);
    pieces.push_back(p);
    stats.created++;
    return true;
}
// The game deletes temporary objects on its own, and not every object command checks its handle,
// so each command on a piece is preceded by this check in the same frame.
static bool alive(Piece *p) { return DOES_OBJECT_EXIST(p->obj) && GET_OBJECT_MODEL(p->obj) == p->model; }
static void drop(Piece *p) { auto i = std::find(pieces.begin(), pieces.end(), p); if (i != pieces.end()) { pieces.erase(i); delete p; } }
static void forget(Piece *p) { drop(p); stats.lost++; }
static bool pieceOnScreen(Piece *p) { return IS_POINT_ON_SCREEN(p->x, p->y, p->z + 0.1f, 0.6f); }
static void remove(Piece *p) { if (alive(p)) DELETE_OBJECT(p->obj); drop(p); }
static void clearAll() { while (!pieces.empty()) remove(pieces.back()); }
// Objects of our 15 models that are not in the list: left by an earlier run or a save.
static int purgeLeftovers()
{
    std::set<int> own; for (auto p : pieces) own.insert(p->obj);
    int purged = 0;
    for (int h : pool_handles(false)) {
        if (own.count(h) || !DOES_OBJECT_EXIST(h)) continue;
        if (OWN_MODELS.count(GET_OBJECT_MODEL(h))) { DELETE_OBJECT(h); purged++; }
    }
    if (purged) trace("purged %d leftover objects", purged);
    stats.purged += purged;
    return purged;
}
// A few pieces per frame: still there, still ours (a deleted object's slot can be reused).
static size_t checkAt;
static void checkPieces()
{
    for (int k = 0; k < 2 && !pieces.empty(); k++) {
        checkAt = (checkAt + 1) % pieces.size();
        Piece *p = pieces[checkAt];
        if (!alive(p)) forget(p);
    }
}

// ---- stirring
static void launch(Piece *p, float vx, float vy, float dx, float dy, float k)
{
    const Kind &K = *p->K; float d = hypotf(dx, dy); if (d == 0) d = 1;
    float s = k * settings.strength;
    p->vx = vx * K.carry * s + dx / d * K.side * s * rand2(0.5f, 1);
    p->vy = vy * K.carry * s + dy / d * K.side * s * rand2(0.5f, 1);
    p->vz = rand2(K.lift0, K.lift1) * std::min(1.4f, s);
    p->wx = rand2(-K.spin, K.spin) * std::min(1.f, s); p->wy = rand2(-K.spin, K.spin) * std::min(1.f, s); p->wz = rand2(-K.spin, K.spin);
    if (p->state != Piece::AIR) stats.lifted++;
    p->state = Piece::AIR;
}
// Vehicles near the camera, from the vehicle pool (re-listed every 250 ms).
struct Car { int h; bool heli; };
static std::vector<Car> traffic; static int trafficAt = -1000000000;
static const std::vector<Car> &listTraffic(const Vec3 &cam, int now)
{
    if (now - trafficAt < 250) return traffic;
    trafficAt = now;
    float range = view.keep + 30;
    traffic.clear();
    for (int h : pool_handles(true)) {
        if (!DOES_VEHICLE_EXIST(h)) continue;
        Vec3 c = GET_CAR_COORDINATES(h);
        if (fabsf(c.x - cam.x) < range && fabsf(c.y - cam.y) < range) traffic.push_back({h, IS_THIS_MODEL_A_HELI(GET_CAR_MODEL(h))});
    }
    return traffic;
}
static void stirByVehicles(const Vec3 &cam, int now, float dt)
{
    for (const Car &v : listTraffic(cam, now)) {
        if (!DOES_VEHICLE_EXIST(v.h)) continue;
        Vec3 c = GET_CAR_COORDINATES(v.h); float speed = GET_CAR_SPEED(v.h);
        if (v.heli) {
            if (!settings.helis) continue;
            // Rotor wash: a push, not a launch; pieces keep being driven outwards and held up.
            for (Piece *p : pieces) {
                float dx = p->x - c.x, dy = p->y - c.y, h = c.z - p->z, d = hypotf(dx, dy); if (d == 0) d = 0.1f;
                if (h < 1.5f || h > 16 || d > 11) continue;
                const Kind &K = *p->K; float k = (1 - h / 16) * (1 - (d / 11) * (d / 11)) * 2 * settings.strength;
                if (p->state != Piece::AIR) { if (k > 0.15f && !p->stick) launch(p, 0, 0, dx != 0 ? dx : 0.1f, dy, k); continue; }
                float push = 9 * k * K.side / 1.6f * dt;
                p->vx += dx / d * push; p->vy += dy / d * push; p->vz += 0.6f * K.lift0 * k * dt * 4;
            }
            continue;
        }
        if (!settings.vehicles || speed < settings.minSpeed) continue;
        Vec3 sv = GET_CAR_SPEED_VECTOR(v.h); float sl = hypotf(sv.x, sv.y); if (sl == 0) sl = 1;
        float vx = sv.x / sl * speed, vy = sv.y / sl * speed;
        for (Piece *p : pieces) {
            if (p->state == Piece::AIR) continue;
            const Kind &K = *p->K;
            if (speed < settings.minSpeed * K.minSpeed || fabsf(p->z - c.z) > 2.5f) continue;
            float dx = p->x - c.x, dy = p->y - c.y, d = hypotf(dx, dy), R = K.reach + 1.0f + speed * K.wake;
            if (d > R) continue;
            float k = std::min(1.5f, 0.4f + (speed - settings.minSpeed) / 15) * (1 - 0.5f * d / R);
            launch(p, vx, vy, dx, dy, k);
        }
    }
}
static void stirOnFoot(int ped)
{
    if (!settings.onFoot || !IS_CHAR_ON_FOOT(ped)) return;
    float speed = GET_CHAR_SPEED(ped);
    if (speed < 2.2f) return;
    Vec3 c = GET_CHAR_COORDINATES(ped), v = GET_CHAR_VELOCITY(ped); float vl = hypotf(v.x, v.y); if (vl == 0) vl = 1;
    for (Piece *p : pieces) {
        if (p->state == Piece::AIR || (p->stick && speed < 5)) continue;
        float dx = p->x - c.x, dy = p->y - c.y;
        if (fabsf(p->z - (c.z - 1)) > 1.2f || hypotf(dx, dy) > 0.55f + p->K->reach * 0.3f) continue;
        launch(p, v.x / vl * speed, v.y / vl * speed, dx, dy, 0.35f);
    }
}

// ---- motion
static float wrap180(float a) { return fmodf(fmodf(a + 180, 360) + 360, 360) - 180; }
static void move(Piece *p, float dt)
{
    const Kind &K = *p->K; const float G = 9.8f; float g;
    if (p->state == Piece::AIR) {
        p->vz = std::max(-K.fall, p->vz - G * dt);
        float drag = expf(-K.drag * dt);
        p->vx *= drag; p->vy *= drag;
        if (K.flutter && p->vz < 0) { p->ph += dt * 6; p->vx += cosf(p->ph) * K.flutter * dt * 4; p->vy += sinf(p->ph * 0.7f) * K.flutter * dt * 4; }
        p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt;
        float spinDecay = expf(-0.6f * dt);
        p->wx *= spinDecay; p->wy *= spinDecay;
        p->rx += p->wx * dt; p->ry += p->wy * dt; p->rz += p->wz * dt;
        if (groundZ(p->x, p->y, p->z + 1.5f, g)) p->gz = g;
        if (p->z <= p->gz) {
            p->z = p->gz;
            if (K.bounce && p->vz < -1.2f) { p->vz = -p->vz * K.bounce; p->wx *= 0.5f; p->wy *= 0.5f; }
            else { restTilt(p->x, p->y, p->z, p->tx, p->ty); p->vz = 0; p->state = Piece::SLIDE; }
        }
    } else if (p->state == Piece::SLIDE) {
        float sp = hypotf(p->vx, p->vy), ns = std::max(0.f, sp - K.friction * dt);
        if (sp > 0) { p->vx *= ns / sp; p->vy *= ns / sp; }
        p->x += p->vx * dt; p->y += p->vy * dt;
        if (K.roll && ns > 0) { p->rz = atan2f(p->vy, p->vx) * 180 / PI; p->rx += fmodf(ns * dt / 0.05f * 57.3f, 360); }
        p->wz *= expf(-4 * dt); p->rz += p->wz * dt;
        float e = 1 - expf(-10 * dt);
        if (!K.roll || ns == 0) { p->rx += (p->tx - wrap180(p->rx)) * e; p->ry += (p->ty - wrap180(p->ry)) * e; }
        if (groundZ(p->x, p->y, p->z + 1, g) && fabsf(g - p->z) < 1) p->z = p->gz = g;
        if (ns == 0 && fabsf(wrap180(p->rx) - p->tx) < 0.5f && fabsf(wrap180(p->ry) - p->ty) < 0.5f && fabsf(p->wz) < 5) { p->rx = p->tx; p->ry = p->ty; p->state = Piece::REST; }
    } else return;
    if (!alive(p)) { forget(p); return; }
    SET_OBJECT_COORDINATES(p->obj, p->x, p->y, p->z + 0.02f);
    SET_OBJECT_ROTATION(p->obj, p->rx, p->ry, p->rz);
}

// ---- the pool around the camera
static void maintain(const Vec3 &cam, float refZ, float target, int now, float dt)
{
    bool jumped = !hasLastCam || hypotf(cam.x - lastCamX, cam.y - lastCamY) > 60;
    if (jumped) view.speed = 0; else updateView(cam, dt);
    hasLastCam = true; lastCamX = cam.x; lastCamY = cam.y;
    float max = view.keep;
    int budget = jumped || pieces.size() < target / 2 ? 8 : 3;
    // Out of range: a new object at a fresh spot (DE's motion blur smears a teleported object).
    for (Piece *p : std::vector<Piece *>(pieces)) {
        if (budget <= 0) break;
        if (p->state == Piece::AIR) continue;
        float d = hypotf(p->x - cam.x, p->y - cam.y);
        if (!jumped && d <= max) continue;
        if (!jumped && d < max + 8 && pieceOnScreen(p)) continue;
        budget--;
        if (!alive(p)) { forget(p); continue; }
        if (pieces.size() > target) { remove(p); continue; }
        Spot spot;
        if (!findSpot(cam, refZ, jumped, spot)) continue;
        if (p->area == spot.area && !settings.respawnNew) { place(p, spot); stats.moved++; }
        else { remove(p); create(spot, now); }
    }
    while (budget > 0 && pieces.size() < target) {
        budget--;
        Spot spot;
        if (findSpot(cam, refZ, jumped || pieces.size() < target / 2, spot)) create(spot, now);
    }
    // Too many (riot over, smaller area): drop pieces nobody is looking at.
    for (int i = (int)pieces.size() - 1; i >= 0 && pieces.size() > target && budget > 0; i--) {
        Piece *p = pieces[i];
        if (p->state != Piece::AIR && !pieceOnScreen(p)) { remove(p); budget--; }
    }
}

// ---- main loop
static int lastTime = -1, nextPurge, nextStats, areaAtTime = -1000000000;
static bool started; static const char *areaHere;
static void tick()
{
    int now = GET_GAME_TIMER();
    float dt = lastTime >= 0 && now >= lastTime ? std::min(0.1f, (now - lastTime) / 1000.f) : 0;
    bool reloaded = lastTime >= 0 && now < lastTime;
    lastTime = now;
    if (!started || reloaded) {
        // a reload freed the game's objects: forget our pieces without touching them
        for (auto p : pieces) delete p;
        pieces.clear(); requests.clear(); hasLastCam = false;
        purgeLeftovers(); nextPurge = now + 60000;
        trace(started ? "game loaded" : "started");
        started = true;
    }
    if (!IS_PLAYER_PLAYING(0)) return;
    int ped = GET_PLAYER_CHAR(0);
    bool idle = GET_AREA_VISIBLE() != 0 || (on_mission() && !settings.inMissions);
    if (idle) { if (!pieces.empty()) { clearAll(); trace("cleared (interior or mission)"); } releaseModels(now); return; }
    Vec3 cam = GET_ACTIVE_CAMERA_COORDINATES(), me = GET_CHAR_COORDINATES(ped);
    if (now - areaAtTime > 1000) { areaAtTime = now; areaHere = areaAt(cam.x, cam.y, me.z); }
    bool riot = areaHere && !strcmp(areaHere, "city") && riots_on() && GET_CITY_PLAYER_IS_IN(0) == 1;
    float target = areaHere ? (riot ? AREAS["city"].riot : AREAS[areaHere].count) : 0;
    stirByVehicles(cam, now, dt);
    stirOnFoot(ped);
    for (Piece *p : std::vector<Piece *>(pieces)) move(p, dt);
    maintain(cam, me.z, target, now, dt);
    checkPieces();
    releaseModels(now);
    if (now > nextPurge) { nextPurge = now + 60000; purgeLeftovers(); }
    if (settings.log && now > nextStats) {
        nextStats = now + 10000;
        int air = 0; for (auto p : pieces) air += p->state == Piece::AIR;
        trace("area %s%s pieces %zu/%g air %d traffic %zu created %d moved %d lifted %d lost %d purged %d", areaHere ? areaHere : "none", riot ? " (riot)" : "",
              pieces.size(), target, air, traffic.size(), stats.created, stats.moved, stats.lifted, stats.lost, stats.purged);
    }
}

void rubbish_start()
{
    AREAS["city"] = {num("City", "Count", 32, 0, 300), num("City", "RiotCount", 128, 0, 300), 0, items("City", "2672 paper 3, 2675 paper 3, 2676 paper 3, 2677 paper 3, 849 paper 3, 850 light 2, 851 light 2, 852 roll 2")};
    AREAS["woods"] = {num("Woods", "Count", 24, 0, 300), 0, 0, items("Woods", "853 stick 3, 854 stick 3, 2821 stick 3, 2856 stick 2, 2861 stick 1")};
    AREAS["desert"] = {num("Desert", "Count", 10, 0, 300), 0, 0, items("Desert", "2866 weed 1, 2867 weed 1")};
    for (auto &kv : AREAS) {
        Area &a = kv.second;
        if (a.items.empty()) a.count = a.riot = 0;
        for (auto &i : a.items) a.total += i.weight;
    }
    settings.enabled = num("Main", "Enabled", 1, 0, 1);
    settings.maxDist = num("Main", "MaxDistance", 23, 8, 80);
    settings.spawnDist = num("Main", "SpawnDistance", 20, 4, 80);
    settings.fastDist = num("Main", "FastMaxDistance", 45, 8, 120);
    settings.lookAhead = num("Main", "LookAheadSeconds", 1, 0, 5);
    settings.respawnNew = num("Main", "RespawnAsNewObject", 1, 0, 1);
    settings.inMissions = num("Main", "DuringMissions", 1, 0, 1);
    settings.vehicles = num("Physics", "Vehicles", 1, 0, 1);
    settings.helis = num("Physics", "Helicopters", 1, 0, 1);
    settings.onFoot = num("Physics", "OnFoot", 1, 0, 1);
    settings.minSpeed = num("Physics", "MinVehicleSpeed", 8, 0, 60);
    settings.strength = num("Physics", "Strength", 1, 0, 5);
    settings.townZones = upper(cfgList("Zones", "Town", "MONT, PALO, DILLI, BLUEB, ANGPI, CARSO, BARRA, ELQUE, SUNNN, SUNMA, EBAY"));
    settings.woodsZones = upper(cfgList("Zones", "Woods", "HILLP"));
    settings.desertZones = upper(cfgList("Zones", "Desert", ""));
    settings.offZones = upper(cfgList("Zones", "Off", ""));
    settings.log = num("Debug", "Log", 0, 0, 1);
    if (settings.spawnDist > settings.maxDist - 1) settings.spawnDist = settings.maxDist - 1;
    if (settings.fastDist < settings.maxDist) settings.fastDist = settings.maxDist;
    view.keep = settings.maxDist; view.inner = settings.spawnDist;
    log_line("Rubbish-DE 1.0.1: %s, city %g / woods %g / desert %g", settings.enabled ? "on" : "off", AREAS["city"].count, AREAS["woods"].count, AREAS["desert"].count);
    if (settings.enabled) game_tick(tick);
}
