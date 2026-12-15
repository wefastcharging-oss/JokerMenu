// What the menu does: its pages, the effects it keeps up every frame, the on-screen HUD, and its saved settings.
#include "features.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "../core/core.h"
#include "../core/natives.gen.h"
#include "../render/gfx.h"
#include "../ui/lang.h"
#include "../ui/menu.h"

namespace feat {
namespace {

constexpr float kPi = 3.14159265f;

// =====================================================================================================================
// State
// =====================================================================================================================
struct Place {
    std::wstring name;
    Vector3 at;
};

struct State {
    // player
    bool god, autoHeal, noRagdoll, superJump, invisible, ghost, seatbelt, breath, neverWanted, policeIgnore,
        everyoneIgnore, fleePeds, bulletTime;
    int runRate, regen, wanted;
    // weapons
    bool infAmmo, autoRefill, multiShot, hideWeapon;
    int gun;  // what a shot does to the thing you aim at
    // vehicle
    bool vehGod, autoRepair, alwaysClean, strong, unbreakableLights, noGravityCar, invisibleCar, hornBoost, carJump,
        burnout, fullBeam, siren, interiorLight;
    int power, lights, speedCap;
    // teleport / flight
    bool fly;
    int flySpeed = 1;
    // world
    int traffic = 4, peds = 4, timeScale, gravity, wind, rain, clockSpeed;
    bool noTrains, noBoats, noCops, blackout, storm;
    // time
    bool clockFrozen;
    int hour = 12, weather;
    // display
    bool speedo = true, targetInfo = true, showCoords, showFps;
    int crosshair = 1, units;
    std::vector<Place> places;
} S;

const float kRates[] = {1.f, 1.15f, 1.3f, 1.49f};
const float kRegen[] = {1.f, 2.f, 5.f, 20.f};
const float kDensity[] = {0.f, .25f, .5f, .75f, 1.f, 1.5f, 2.f, 3.f};
const float kScales[] = {1.f, .75f, .5f, .3f, .15f};
const float kPower[] = {1.f, 1.5f, 2.f, 3.f, 5.f, 10.f};
const float kSpeedCap[] = {0.f, 50.f / 3.6f, 80.f / 3.6f, 120.f / 3.6f, 200.f / 3.6f};
const float kFly[] = {0.25f, 0.7f, 1.8f, 5.f};
const float kWind[] = {-1.f, 0.f, 4.f, 9.f, 12.f};
const float kRain[] = {-1.f, 0.f, .3f, .7f, 1.f};
const int kClock[] = {0, 1, 4, 9, 29};  // extra game minutes per real second
const char* kWeathers[] = {"sunny", "am_clear", "highpressure", "am_mixed", "fog", "am_fog", "am_heavyrain",
                           "am_thunder_storm", "am_thunder_lightning_au", "am_tropical_storm", "hurricane"};
const int kOpenKeys[] = {VK_F8, VK_F9, VK_F10, VK_F11, VK_F6, VK_F5, VK_INSERT, VK_MULTIPLY};
enum Gun { GUN_OFF, GUN_EXPLODE, GUN_FIRE, GUN_KILL, GUN_PUSH, GUN_LIFT, GUN_FREEZE, GUN_DELETE, GUN_TELEPORT, GUN_LIGHTNING, GUN_STEAL };

uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) {
        h += uint8_t(tolower(*s));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

void toast(const char* english, wchar_t icon = 0xE73E) { ui::notify(T(english), icon); }

// =====================================================================================================================
// Settings file: one table says which setting lives under which name, for both reading and writing.
// =====================================================================================================================
struct Setting {
    const char* section;
    const char* key;
    bool* b;
    int* i;
    int lo, hi;
};
int g_openKey, g_langIndex;

std::vector<Setting> settingsTable() {
    auto& st = ui::style();
    auto B = [](const char* s, const char* k, bool* p) { return Setting{s, k, p, nullptr, 0, 1}; };
    auto I = [](const char* s, const char* k, int* p, int lo, int hi) { return Setting{s, k, nullptr, p, lo, hi}; };
    return {
        I("menu", "theme", &st.theme, 0, int(ui::themes().size()) - 1), I("menu", "x", &st.x, 0, 3000),
        I("menu", "scale", &st.scale, 60, 160), I("menu", "rows", &st.rows, 5, 16), I("menu", "openKey", &st.openKey, 1, 254),
        B("menu", "sideCard", &st.sidePanel),
        B("player", "god", &S.god), B("player", "autoHeal", &S.autoHeal), B("player", "noRagdoll", &S.noRagdoll),
        B("player", "superJump", &S.superJump), B("player", "seatbelt", &S.seatbelt), B("player", "breath", &S.breath),
        B("player", "neverWanted", &S.neverWanted), B("player", "policeIgnore", &S.policeIgnore),
        B("player", "everyoneIgnore", &S.everyoneIgnore), B("player", "fleePeds", &S.fleePeds),
        B("player", "bulletTime", &S.bulletTime), I("player", "runRate", &S.runRate, 0, 3), I("player", "regen", &S.regen, 0, 3),
        B("weapons", "infAmmo", &S.infAmmo), B("weapons", "autoRefill", &S.autoRefill), B("weapons", "multiShot", &S.multiShot), I("weapons", "gun", &S.gun, 0, 10),
        B("vehicle", "god", &S.vehGod), B("vehicle", "autoRepair", &S.autoRepair), B("vehicle", "alwaysClean", &S.alwaysClean),
        B("vehicle", "strong", &S.strong), B("vehicle", "unbreakableLights", &S.unbreakableLights),
        B("vehicle", "hornBoost", &S.hornBoost), B("vehicle", "carJump", &S.carJump), I("vehicle", "power", &S.power, 0, 5),
        I("vehicle", "speedCap", &S.speedCap, 0, 4), I("flight", "speed", &S.flySpeed, 0, 3),
        I("world", "traffic", &S.traffic, 0, 7), I("world", "peds", &S.peds, 0, 7), B("world", "noTrains", &S.noTrains),
        B("world", "noBoats", &S.noBoats), B("world", "noCops", &S.noCops),
        B("display", "speedo", &S.speedo), B("display", "targetInfo", &S.targetInfo), B("display", "coords", &S.showCoords),
        B("display", "fps", &S.showFps), I("display", "crosshair", &S.crosshair, 0, 2), I("display", "units", &S.units, 0, 1),
    };
}

std::wstring settingsDir() { return jm::modDir() + L"\\JokerMenu"; }

void save() {
    CreateDirectoryW(settingsDir().c_str(), nullptr);
    std::ofstream f(settingsDir() + L"\\JokerMenu.ini", std::ios::binary | std::ios::trunc);
    if (!f) return;
    f << "; JokerMenu settings, written when the menu closes. Hand edits are kept if the menu is closed.\n";
    f << "[menu]\nlanguage=" << lang::current() << "\n";
    const char* section = "menu";
    for (const Setting& s : settingsTable()) {
        if (strcmp(s.section, section)) f << "[" << (section = s.section) << "]\n";
        f << s.key << '=' << (s.b ? int(*s.b) : *s.i) << "\n";
    }
    f << "[hotkeys]\n";
    for (auto& [label, vk] : ui::hotkeys()) f << label << '=' << vk << "\n";
    f << "[places]\n";
    for (auto& p : S.places) {
        char xyz[96];
        snprintf(xyz, sizeof(xyz), "%.2f,%.2f,%.2f", p.at.x, p.at.y, p.at.z);
        f << jm::utf8(p.name) << '=' << xyz << "\n";
    }
}

void load(std::string* language) {
    std::ifstream f(settingsDir() + L"\\JokerMenu.ini", std::ios::binary);
    if (!f) return;
    auto table = settingsTable();
    std::string line, section;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') { section = line.substr(1, line.find(']') - 1); continue; }
        size_t eq = line.rfind('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (section == "places") {
            Place p{jm::wide(k), {}};
            if (sscanf_s(v.c_str(), "%f,%f,%f", &p.at.x, &p.at.y, &p.at.z) == 3) S.places.push_back(p);
        } else if (section == "hotkeys") {
            if (int vk = atoi(v.c_str())) ui::hotkeys()[k] = vk;
        } else if (section == "menu" && k == "language") {
            *language = v;
        } else {
            for (const Setting& s : table)
                if (section == s.section && k == s.key) {
                    int n = std::clamp(atoi(v.c_str()), s.lo, s.hi);
                    if (s.b) *s.b = n != 0;
                    else *s.i = n;
                }
        }
    }
}

// =====================================================================================================================
// Game helpers
// =====================================================================================================================
Entity me() { return PLAYER::PLAYER_PED_ID(); }
Entity myVehicle() {
    Entity p = me();
    return p.valid() ? PED::GET_VEHICLE_PED_IS_USING(p, false) : Entity{};
}
Entity mover() {
    Entity v = myVehicle();
    return v.valid() ? v : me();
}
Vector3 where(Entity e) { return ENTITY::GET_ENTITY_COORDS(e, false); }
float dist(Vector3 a, Vector3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
void place(Entity e, Vector3 p) { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, p, false, false, false, 0.f); }

Vector3 camForward() {
    Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    float pitch = r.x * kPi / 180.f, yaw = r.z * kPi / 180.f;
    return vec(-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
}

bool groundAt(Vector3 at, float* z) {
    Vector3 normal;
    float found = 0;
    at.z = 1200.f;
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<uint64_t>(&found), reinterpret_cast<uint64_t>(&normal)))
        return false;
    *z = found;
    return true;
}
bool waterAt(Vector3 at, float* z) {
    float h = 0;
    if (!WATER::GET_WATER_HEIGHT_NO_WAVES(at, reinterpret_cast<uint64_t>(&h))) return false;
    *z = h;
    return true;
}

Entity needVehicle() {
    Entity v = myVehicle();
    if (!v.valid()) toast("You're not in a vehicle", 0xE7BA);
    return v;
}

void push(Entity e, Vector3 f) { ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(e, 1, f, false, false, true, false); }

void erase(Entity e) {
    if (!e.valid() || e == me()) return;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, true, true);
    ENTITY::DELETE_ENTITY(reinterpret_cast<uint64_t>(&e));
}

Entity closestVehicle(float radius) {
    Vector3 at = where(me());
    Entity own = myVehicle();
    for (int flags : {70, 127, 0}) {
        Entity v = VEHICLE::GET_CLOSEST_VEHICLE(at, radius, 0, flags);
        if (v.valid() && v != own) return v;
    }
    return {};
}

Entity closestPed(float radius) {
    Entity out;
    if (!PED::GET_CLOSEST_PED(where(me()), radius, true, true, reinterpret_cast<uint64_t>(&out), false, true, true, false)) return {};
    return out == me() ? Entity{} : out;
}

// =====================================================================================================================
// Teleport: a small job that lifts you above the target, waits for the world to stream in, then sets you down on
// ground, on water, or (after 7 s) at the target's own height. The spot you left is kept for "Back".
// =====================================================================================================================
struct Jump {
    bool busy;
    Vector3 to;
    ULONGLONG giveUp;
    int frames;
    bool haveBack;
    Vector3 back;
} g_jump;

void teleportTo(Vector3 to, bool rememberBack = true) {
    Entity e = mover();
    if (!e.valid()) return;
    if (rememberBack) g_jump.back = where(e), g_jump.haveBack = true;
    g_jump.busy = true, g_jump.to = to, g_jump.frames = 0, g_jump.giveUp = GetTickCount64() + 7000;
    place(e, vec(to.x, to.y, std::max(to.z, 0.f) + 300.f));
    ENTITY::FREEZE_ENTITY_POSITION(e, true);
}

void stepJump() {
    if (!g_jump.busy) return;
    Entity e = mover();
    Vector3 t = g_jump.to;
    STREAMING::REQUEST_COLLISION_AT_COORD(t);
    float ground = 0, water = 0;
    bool g = ++g_jump.frames > 3 && groundAt(t, &ground), w = waterAt(t, &water);
    bool late = GetTickCount64() > g_jump.giveUp;
    if (!(g && ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e)) && !late) return;
    float z = g ? ground : (w ? water : t.z);
    if (w && water > z) z = water;
    ENTITY::FREEZE_ENTITY_POSITION(e, false);
    place(e, vec(t.x, t.y, z + 1.2f));
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    g_jump.busy = false;
    toast(g || w ? "Teleported" : "The ground did not load: placed at the point's height", g || w ? 0xE707 : 0xE7BA);
}

// =====================================================================================================================
// Flight: velocity eases toward where the keys point (camera-relative: W/S forward and back, A/D sideways, E/Q up
// and down, Shift x3). Collision and gravity are off while flying.
// =====================================================================================================================
Vector3 g_flyVel;

void setFly(bool on) {
    Entity e = mover();
    if (!e.valid()) return;
    ENTITY::SET_ENTITY_COLLISION(e, !on, !on, false);
    ENTITY::SET_ENTITY_HAS_GRAVITY(e, !on);
    g_flyVel = vec(0, 0, 0);
    if (!on) ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
}

void stepFly() {
    Entity e = mover();
    if (!e.valid() || ui::isOpen()) return;
    Vector3 f = camForward();
    Vector3 right = vec(f.y, -f.x, 0);
    float rl = std::sqrt(right.x * right.x + right.y * right.y);
    if (rl > 0.01f) right.x /= rl, right.y /= rl;
    Vector3 want{};
    auto add = [&](Vector3 d, float k) { want.x += d.x * k, want.y += d.y * k, want.z += d.z * k; };
    if (jm::keyDown('W')) add(f, 1);
    if (jm::keyDown('S')) add(f, -1);
    if (jm::keyDown('D')) add(right, 1);
    if (jm::keyDown('A')) add(right, -1);
    if (jm::keyDown('E')) want.z += 1;
    if (jm::keyDown('Q')) want.z -= 1;
    float sp = kFly[S.flySpeed] * (jm::keyDown(VK_SHIFT) ? 3.f : 1.f);
    const float ease = 0.18f;
    g_flyVel.x += (want.x * sp - g_flyVel.x) * ease;
    g_flyVel.y += (want.y * sp - g_flyVel.y) * ease;
    g_flyVel.z += (want.z * sp - g_flyVel.z) * ease;
    Vector3 p = where(e);
    p.x += g_flyVel.x, p.y += g_flyVel.y, p.z += g_flyVel.z;
    Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    ENTITY::SET_ENTITY_ROTATION(e, vec(0, 0, r.z), 2, true);
    place(e, p);
}

// =====================================================================================================================
// Timed effects: explosions and flashes spread over time (air strike, fireworks, storm)
// =====================================================================================================================
struct Blast {
    ULONGLONG at;
    Vector3 where;
    int type;
    float size;
    bool flash;
};
std::vector<Blast> g_blasts;

void queueBlast(ULONGLONG delay, Vector3 p, int type, float size, bool flash = false) {
    g_blasts.push_back({GetTickCount64() + delay, p, type, size, flash});
}

void stepBlasts() {
    ULONGLONG now = GetTickCount64();
    for (size_t i = 0; i < g_blasts.size();) {
        if (g_blasts[i].at > now) { i++; continue; }
        const Blast& b = g_blasts[i];
        if (b.flash) MISC::FORCE_LIGHTNING_FLASH();
        FIRE::ADD_EXPLOSION(b.where, b.type, b.size, true, false, 0.6f);
        g_blasts.erase(g_blasts.begin() + i);
    }
}

float frand(float lo, float hi) { return lo + (hi - lo) * float(rand()) / float(RAND_MAX); }

// =====================================================================================================================
// Guns: what one shot does to the thing you aim at
// =====================================================================================================================
Entity g_aimed;

Entity aimedAt() {
    Entity t;
    int player = PLAYER::GET_PLAYER_INDEX();
    if (!PLAYER::IS_PLAYER_FREE_AIMING(player)) return {};
    if (!PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(player, reinterpret_cast<uint64_t>(&t))) return {};
    return t.valid() && ENTITY::DOES_ENTITY_EXIST(t) ? t : Entity{};
}

void shoot(Entity t) {
    Vector3 at = where(t);
    switch (S.gun) {
        case GUN_EXPLODE: FIRE::ADD_EXPLOSION(at, 2, 1.f, true, false, 0.5f); break;
        case GUN_FIRE: FIRE::START_ENTITY_FIRE(t, 1.f, 0, 0); break;
        case GUN_KILL: ENTITY::SET_ENTITY_HEALTH(t, 0, me(), false, false); break;
        case GUN_PUSH: {
            Vector3 f = camForward();
            push(t, vec(f.x * 60, f.y * 60, f.z * 60 + 8));
            break;
        }
        case GUN_LIFT: push(t, vec(0, 0, 45)); break;
        case GUN_FREEZE: ENTITY::FREEZE_ENTITY_POSITION(t, true); break;
        case GUN_DELETE: erase(t); break;
        case GUN_TELEPORT: teleportTo(at); break;
        case GUN_LIGHTNING:
            MISC::FORCE_LIGHTNING_FLASH_AT_COORDS(at);
            queueBlast(120, at, 2, 1.2f, true);
            break;
        case GUN_STEAL:
            if (ENTITY::IS_ENTITY_A_VEHICLE(t)) {
                Entity driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(t, -1);
                if (driver.valid() && driver != me()) erase(driver);
                PED::SET_PED_INTO_VEHICLE(me(), t, -1);
            }
            break;
        default: break;
    }
}

// Two extra bullets from the camera, a little apart, with the weapon in your hands.
void extraBullets(Entity p) {
    uint32_t w = WEAPON::GET_PED_CURRENT_HELD_WEAPON(p);
    if (!w) return;
    Vector3 c = CAM::GET_GAMEPLAY_CAM_COORD(), f = camForward();
    Vector3 from = vec(c.x + f.x * 2, c.y + f.y * 2, c.z + f.z * 2);
    for (int i = 0; i < 2; i++) {
        float sx = frand(-1.6f, 1.6f), sz = frand(-1.2f, 1.2f);
        Vector3 to = vec(c.x + f.x * 150 + sx, c.y + f.y * 150 - sx * 0.5f, c.z + f.z * 150 + sz);
        MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(from, to, 40, true, w, p, true, -1.f, false, p, Entity{});
    }
}

void stepGuns(Entity p) {
    g_aimed = aimedAt();
    static ULONGLONG lastExtra;
    if (S.multiShot && PED::IS_PED_SHOOTING(p) && GetTickCount64() - lastExtra > 90) lastExtra = GetTickCount64(), extraBullets(p);
    static ULONGLONG last;
    if (!S.gun || !g_aimed.valid() || !PED::IS_PED_SHOOTING(p)) return;
    ULONGLONG now = GetTickCount64();
    if (now - last < 150) return;
    last = now;
    shoot(g_aimed);
}

// =====================================================================================================================
// Live numbers for the card and the HUD
// =====================================================================================================================
struct Live {
    int health = 0, maxHealth = 1, wanted = 0, hour = 0, minute = 0, money = 0;
    float speed = 0, carHealth = 1, fps = 0;
    Vector3 at;
    bool inVehicle = false, aiming = false;
    int targetHealth = -1;
} L;

void readLive(Entity p) {
    L.health = ENTITY::GET_ENTITY_HEALTH(p);
    L.maxHealth = std::max(1, ENTITY::GET_ENTITY_MAX_HEALTH(p, false));
    L.wanted = PLAYER::GET_PLAYER_WANTED_LEVEL(p);
    L.at = where(p);
    L.hour = CLOCK::GET_CLOCK_HOURS();
    L.minute = CLOCK::GET_CLOCK_MINUTES();
    L.money = int(PED::GET_PED_MONEY(p));
}

void readFast(Entity p) {
    Entity v = myVehicle();
    L.inVehicle = v.valid();
    L.speed = ENTITY::GET_ENTITY_SPEED(L.inVehicle ? v : p) * 3.6f;
    if (L.inVehicle) L.carHealth = std::clamp(float(ENTITY::GET_ENTITY_HEALTH(v)) / float(std::max(1, ENTITY::GET_ENTITY_MAX_HEALTH(v, false))), 0.f, 1.f);
    L.aiming = PLAYER::IS_PLAYER_FREE_AIMING(PLAYER::GET_PLAYER_INDEX());
    L.targetHealth = -1;
    if (g_aimed.valid()) {
        int h = ENTITY::GET_ENTITY_HEALTH(g_aimed), m = std::max(1, ENTITY::GET_ENTITY_MAX_HEALTH(g_aimed, false));
        L.targetHealth = std::clamp(h * 100 / m, 0, 100);
    }
    float dt = MISC::GET_FRAME_TIME();
    if (dt > 0) L.fps += (1.f / dt - L.fps) * 0.08f;
}

const ui::Theme& theme() { return ui::themes()[ui::style().theme % ui::themes().size()]; }

// =====================================================================================================================
// HUD: speedometer, crosshair with the target's health, corner read-outs
// =====================================================================================================================
void drawSpeedo() {
    const auto& th = theme();
    const float sw = 1080.f * gfx::screenAspect();
    const float R = 92, cx = sw - 150, cy = 1080 - 170;
    float shown = S.units ? L.speed / 1.609f : L.speed;
    float top = S.units ? 200.f : 320.f;
    float k = std::clamp(shown / top, 0.f, 1.f);
    gfx::shadow(cx - R - 22, cy - R - 22, 2 * R + 44, 2 * R + 44, R + 22, 24, 0x00000090);
    gfx::circle(cx, cy, R + 18, 0x0B0B12D8);
    gfx::arc(cx, cy, R, -130, 260, 0xFFFFFF1C, 10);
    if (k > 0.004f) {
        gfx::arc(cx, cy, R, -130, 260 * k, th.a, 10);
        gfx::arc(cx, cy, R, -130 + 260 * k - 0.5f, 0.5f, th.b, 14);
    }
    for (int i = 0; i <= 10; i++) {  // ticks
        float a = (-130 + 26.f * i - 90) * kPi / 180.f;
        float r1 = R - 16, r2 = R - (i % 5 ? 22 : 28);
        gfx::line(cx + r1 * std::cos(a), cy + r1 * std::sin(a), cx + r2 * std::cos(a), cy + r2 * std::sin(a),
                  i % 5 ? 0xFFFFFF50 : 0xFFFFFFB0, i % 5 ? 1.5f : 2.5f);
    }
    wchar_t num[16];
    swprintf_s(num, L"%d", int(shown + 0.5f));
    gfx::text(num, cx - 80, cy - 34, 160, 56, 50, 0xFFFFFFFF, gfx::CENTER, gfx::TITLE, 700);
    gfx::text(S.units ? L"mph" : L"km/h", cx - 60, cy + 18, 120, 22, 15, th.b, gfx::CENTER, gfx::BODY, 600);
    // the vehicle's health under the dial
    float bw = 96;
    gfx::rect(cx - bw / 2, cy + 50, bw, 5, 0xFFFFFF1C, 2.5f);
    uint32_t hc = L.carHealth > 0.5f ? 0x4ADE80FF : (L.carHealth > 0.25f ? 0xFACC15FF : 0xF87171FF);
    gfx::rect(cx - bw / 2, cy + 50, bw * L.carHealth, 5, hc, 2.5f);
}

void drawCrosshair() {
    const auto& th = theme();
    const float sw = 1080.f * gfx::screenAspect(), cx = sw / 2, cy = 540;
    bool on = g_aimed.valid();
    uint32_t c = on ? th.b : 0xFFFFFFD0;
    gfx::circle(cx, cy, 2.5f, c);
    gfx::arc(cx, cy, 11, 20, 50, c, 2);
    gfx::arc(cx, cy, 11, 110, 50, c, 2);
    gfx::arc(cx, cy, 11, 200, 50, c, 2);
    gfx::arc(cx, cy, 11, 290, 50, c, 2);
    if (S.targetInfo && L.targetHealth >= 0) {
        float w = 120;
        gfx::rect(cx - w / 2, cy + 26, w, 6, 0x00000080, 3);
        gfx::gradient(cx - w / 2, cy + 26, w * L.targetHealth / 100.f, 6, 0xFF416CFF, 0xFF9A8BFF, true, 3);
        gfx::text(std::to_wstring(L.targetHealth) + L"%", cx - 40, cy + 34, 80, 20, 13, 0xFFFFFFE0, gfx::CENTER, gfx::BODY, 700);
    }
}

void drawCorner() {
    std::wstring lines;
    wchar_t buf[96];
    if (S.showFps) swprintf_s(buf, L"%.0f FPS   ", L.fps), lines += buf;
    if (S.showCoords) swprintf_s(buf, L"X %.1f   Y %.1f   Z %.1f", L.at.x, L.at.y, L.at.z), lines += buf;
    if (lines.empty()) return;
    float w = gfx::textWidth(lines, 14, gfx::BODY, 600) + 24;
    gfx::rect(12, 12, w, 28, 0x0B0B12C0, 8);
    gfx::text(lines, 24, 12, w - 24, 28, 14, 0xFFFFFFE0, gfx::LEFT, gfx::BODY, 600);
}

void drawHud() {
    if (S.speedo && L.inVehicle) drawSpeedo();
    if (S.crosshair == 2 || (S.crosshair == 1 && L.aiming)) drawCrosshair();
    drawCorner();
}

// =====================================================================================================================
// The card beside the menu
// =====================================================================================================================
void drawCard(float x, float y, float w) {
    const auto& th = theme();
    const float s = ui::style().scale / 100.f, h = 286 * s, r = 16 * s;
    const bool rtl = lang::rtl();
    auto al = rtl ? gfx::RIGHT : gfx::LEFT, ar = rtl ? gfx::LEFT : gfx::RIGHT;
    auto mx = [&](float ox, float ww) { return rtl ? x + w - ox - ww : x + ox; };
    gfx::shadow(x, y, w, h, r, 26 * s, 0x000000C8);
    gfx::rect(x, y, w, h, 0x0C0C14EE, r);
    gfx::outline(x, y, w, h, 0xFFFFFF14, 1, r);
    gfx::gradient(x, y, w, 4 * s, th.a, th.b, true, 2 * s);
    gfx::text(T("LIVE STATUS"), mx(18 * s, w - 36 * s), y + 12 * s, w - 36 * s, 26 * s, 13 * s, th.b, al, gfx::BODY, 700);
    float ry = y + 44 * s;
    auto row = [&](wchar_t icon, uint32_t ic, const char* label, const std::wstring& value) {
        gfx::icon(icon, mx(16 * s, 24 * s), ry, 24 * s, 24 * s, 15 * s, ic);
        gfx::text(T(label), mx(48 * s, 150 * s), ry, 150 * s, 24 * s, 15 * s, 0xE6E6F0FF, al);
        if (!value.empty())
            gfx::text(value, mx(w - 196 * s, 180 * s), ry, 180 * s, 24 * s, 15 * s, 0xFFFFFFFF, ar, gfx::BODY, 700);
    };
    float hp = std::clamp(float(L.health) / float(L.maxHealth), 0.f, 1.f);
    row(0xEB52, 0xFF5C7AFF, "Health", std::to_wstring(int(hp * 100 + 0.5f)) + L"%");
    gfx::rect(x + 18 * s, ry + 30 * s, w - 36 * s, 6 * s, 0xFFFFFF14, 3 * s);
    float bw = (w - 36 * s) * hp;
    gfx::gradient(rtl ? x + w - 18 * s - bw : x + 18 * s, ry + 30 * s, bw, 6 * s, 0xFF416CFF, 0xFF9A8BFF, true, 3 * s);
    ry += 50 * s;
    row(0xE7C1, 0xFFC857FF, "Wanted", L"");
    for (int i = 0; i < 5; i++)
        gfx::icon(i < L.wanted ? 0xE735 : 0xE734, rtl ? x + 18 * s + i * 22 * s : x + w - 18 * s - (5 - i) * 22 * s, ry,
                  22 * s, 24 * s, 14 * s, i < L.wanted ? 0xFFC857FF : 0xFFFFFF40);
    ry += 36 * s;
    wchar_t buf[96];
    swprintf_s(buf, L"%.0f %s", S.units ? L.speed / 1.609f : L.speed, S.units ? L"mph" : L"km/h");
    row(0xEC4A, th.b, L.inVehicle ? "Vehicle speed" : "Speed", buf);
    ry += 34 * s;
    swprintf_s(buf, L"$%d", L.money);
    row(0xE8C7, 0x4ADE80FF, "Pocket cash", buf);
    ry += 34 * s;
    swprintf_s(buf, L"%.0f, %.0f, %.0f", L.at.x, L.at.y, L.at.z);
    row(0xE707, th.b, "Position", buf);
    ry += 34 * s;
    swprintf_s(buf, L"%02d:%02d", L.hour, L.minute);
    row(0xE823, th.b, "Game time", buf);
}

// =====================================================================================================================
// Pages
// =====================================================================================================================
int g_placesPage = -1;
void rebuildPlaces();

ui::Item vehicleAction(const char* label, const char* desc, wchar_t icon, void (*fn)(Entity)) {
    return ui::action(label, desc, icon, [fn] {
        Entity v = needVehicle();
        if (v.valid()) fn(v);
    });
}

void buildPages() {
    using namespace ui;
    int main = addPage({"Main menu", 0xE80F, {}});
    int search = addPage({"Search", 0xE721, {}, true});
    int player = addPage({"Player", 0xE77B, {}});
    int weapons = addPage({"Weapons", 0xE7C8, {}});
    int vehicle = addPage({"Vehicle", 0xE804, {}});
    int doors = addPage({"Doors, lights and windows", 0xE8D4, {}});
    int tp = addPage({"Teleport", 0xE707, {}});
    int nearby = addPage({"Nearby", 0xE81D, {}});
    int world = addPage({"World", 0xE909, {}});
    int weather = addPage({"Time and weather", 0xE706, {}});
    int fun = addPage({"Fun", 0xE76E, {}});
    int display = addPage({"Display", 0xE7F4, {}});
    int settings = addPage({"Settings", 0xE713, {}});
    g_placesPage = addPage({"Saved places", 0xE728, {}});

    page(main).items = {
        link("Search", "Find any option by typing its name", 0xE721, search),
        separator("FEATURES"),
        link("Player", "Protection, police, movement and more", 0xE77B, player),
        link("Weapons", "Ammo and special guns", 0xE7C8, weapons),
        link("Vehicle", "Repair, protect, tune and control your vehicle", 0xE804, vehicle),
        link("Teleport", "Waypoint, saved places and flight", 0xE707, tp),
        link("Nearby", "Act on the closest car or person", 0xE81D, nearby),
        link("World", "Traffic, people, gravity and the elements", 0xE909, world),
        link("Time and weather", "Set the clock and the sky", 0xE706, weather),
        link("Fun", "Air strikes, fireworks and chaos", 0xE76E, fun),
        separator("MENU"),
        link("Display", "Speedometer, crosshair and read-outs", 0xE7F4, display),
        link("Settings", "Language, colours, size and keys", 0xE713, settings),
        info("Version", 0xE946, [] { return std::wstring(L"1.0.0"); }),
    };

    page(player).items = {
        separator("PROTECTION"),
        toggle("God mode", "Nothing can hurt you", 0xEA18, &S.god, [] {
            if (!S.god) ENTITY::SET_ENTITY_INVINCIBLE(me(), false), ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me(), true);
        }),
        action("Heal", "Full health right now", 0xEB52, [] {
            Entity p = me();
            ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, false), Entity{}, false, false);
            PED::CLEAR_PED_BLOOD_DAMAGE(p);
            toast("Healed", 0xEB52);
        }),
        toggle("Auto heal", "Tops your health up when it falls below half", 0xE95E, &S.autoHeal),
        choice("Health regeneration", "How fast health comes back by itself", 0xE9D9, &S.regen, {"Normal", "x2", "x5", "x20"},
               [] { PLAYER::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(PLAYER::GET_PLAYER_INDEX(), kRegen[S.regen]); }),
        toggle("No ragdoll", "You don't fall over when hit", 0xE805, &S.noRagdoll, [] {
            if (!S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(me(), true);
        }),
        toggle("Seatbelt", "You can't be thrown off bikes or out of cars", 0xE72E, &S.seatbelt, [] {
            PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me(), S.seatbelt ? 1 : 0);
        }),
        toggle("Breathe underwater", "Stay under as long as you like", 0xE81E, &S.breath, [] {
            if (!S.breath) PED::SET_PED_MAX_TIME_UNDERWATER(me(), 10.f);
        }),
        separator("POLICE"),
        toggle("Never wanted", "The police never come after you", 0xE7C1, &S.neverWanted, [] {
            if (!S.neverWanted) PLAYER::SET_DISABLE_PLAYER_WANTED_LEVEL(me(), false), PLAYER::SET_MAX_WANTED_LEVEL(5);
        }),
        number("Wanted level", "Sets your stars (Enter applies)", 0xE734, &S.wanted, 0, 5, 1,
               [](int n) { return n ? std::wstring(size_t(n), L'★') : std::wstring(L"—"); },
               [] {
                   Entity p = me();
                   if (S.neverWanted && S.wanted) return toast("Turn off Never wanted first", 0xE7BA);
                   if (!S.wanted) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
                   else PLAYER::SET_MAX_WANTED_LEVEL(5), PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p, S.wanted);
               }, true),
        toggle("Police ignore you", "The police don't react to what you do", 0xED1A, &S.policeIgnore, [] {
            if (!S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(me(), false);
        }),
        toggle("Everyone ignores you", "Nobody reacts to you", 0xE716, &S.everyoneIgnore, [] {
            if (!S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me(), false);
        }),
        toggle("People flee", "People in the street run from you", 0xE7EE, &S.fleePeds),
        separator("MOVEMENT"),
        choice("Run speed", "How fast you run", 0xE805, &S.runRate, {"Normal", "Fast", "Faster", "Fastest"}),
        toggle("Super jump", "Jump many metres high and far", 0xE70E, &S.superJump),
        toggle("Bullet time", "The world slows down while you aim", 0xE916, &S.bulletTime, [] {
            if (!S.bulletTime) MISC::SET_TIME_SCALE(1.f);
        }),
        separator("LOOK"),
        toggle("Invisible", "Nobody can see you (you can't either)", 0xE890, &S.invisible, [] {
            ENTITY::SET_ENTITY_VISIBLE(me(), !S.invisible);
        }),
        toggle("Ghost", "You turn see-through", 0xE7B3, &S.ghost, [] {
            if (S.ghost) ENTITY::SET_ENTITY_ALPHA(me(), 110, false);
            else ENTITY::RESET_ENTITY_ALPHA(me());
        }),
        action("Clean up", "Washes off blood, dirt and water", 0xE790, [] {
            Entity p = me();
            PED::CLEAR_PED_BLOOD_DAMAGE(p);
            PED::CLEAR_PED_WETNESS(p);
            toast("All clean", 0xE790);
        }),
        separator("MORE"),
        action("Pocket cash +$10,000", "Adds money to the cash you carry", 0xE8C7, [] {
            Entity p = me();
            PED::SET_PED_MONEY(p, int(std::min<uint32_t>(PED::GET_PED_MONEY(p) + 10000u, 2000000000u)));
            toast("+$10,000", 0xE8C7);
        }),
        action("Hands up", "Your character raises their hands", 0xE768, [] { TASK::TASK_HANDS_UP(me(), 4000, Entity{}, -1, 0); }),
        action("Stop what you're doing", "Ends any animation or task at once", 0xE71A, [] { TASK::CLEAR_PED_TASKS_IMMEDIATELY(me(), false, false); }),
        action("Kill yourself", "Ends your life on the spot", 0xE8BB, [] {
            if (S.god) S.god = false, ENTITY::SET_ENTITY_INVINCIBLE(me(), false), ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me(), true);
            ENTITY::SET_ENTITY_HEALTH(me(), 0, Entity{}, false, false);
        }),
    };

    page(weapons).items = {
        separator("AMMO"),
        toggle("Infinite ammo", "Your clip never runs out", 0xE945, &S.infAmmo, [] { WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), S.infAmmo); }),
        toggle("Auto refill", "Your clip fills up again while you shoot", 0xE72C, &S.autoRefill),
        action("Full reserve ammo", "Fills the spare ammo of the weapon in your hands", 0xE8B1, [] {
            Entity p = me();
            uint32_t w = WEAPON::GET_PED_CURRENT_HELD_WEAPON(p);
            if (!w) return toast("You're not holding a weapon", 0xE7BA);
            WEAPON::SET_PED_AMMO_BY_TYPE(p, WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(p, w), 9999, 0);
            toast("Ammo filled", 0xE8B1);
        }),
        action("Refill the clip", "Fills the weapon in your hands", 0xE8B1, [] {
            Entity p = me();
            uint32_t w = WEAPON::GET_PED_CURRENT_HELD_WEAPON(p);
            if (!w) return toast("You're not holding a weapon", 0xE7BA);
            WEAPON::SET_AMMO_IN_CLIP(p, w, WEAPON::GET_MAX_AMMO_IN_CLIP(p, w));
            toast("Clip refilled", 0xE8B1);
        }),
        action("Best weapon", "Takes out the best weapon you carry", 0xE7C8, [] {
            Entity p = me();
            uint32_t w = WEAPON::GET_BEST_PED_WEAPON(p, false, false);
            if (w) WEAPON::SET_CURRENT_PED_WEAPON(p, w, true, 0, false, false, 0);
        }),
        action("Reload", "Reloads at once", 0xE72C, [] { WEAPON::MAKE_PED_RELOAD(me()); }),
        toggle("Hide weapon", "Your weapon can't be seen", 0xE890, &S.hideWeapon, [] {
            WEAPON::SET_PED_CURRENT_WEAPON_VISIBLE(me(), !S.hideWeapon, false, false);
        }),
        separator("SPECIAL GUNS"),
        toggle("Triple shot", "Every shot fires two more bullets", 0xE8CB, &S.multiShot),
        choice("Shot effect", "Aim at someone or something and shoot", 0xE7C8, &S.gun,
               {"Off", "Explosive", "Fire", "One-shot kill", "Push away", "Lift up", "Freeze", "Delete", "Teleport there",
                "Lightning", "Take the vehicle"}),
    };

    page(vehicle).items = {
        separator("CARE"),
        vehicleAction("Repair", "Fixes the vehicle you're in", 0xE90F, [](Entity v) {
            VEHICLE::SET_VEHICLE_FIXED(v);
            VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1000.f);
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
            for (int t = 0; t < 8; t++) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
            toast("Vehicle repaired", 0xE90F);
        }),
        vehicleAction("Clean", "Washes the vehicle you're in", 0xE790, [](Entity v) {
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
            toast("Vehicle cleaned", 0xE790);
        }),
        toggle("Vehicle god mode", "Your vehicle takes no damage", 0xEA18, &S.vehGod, [] {
            Entity v = myVehicle();
            if (!v.valid() || S.vehGod) return;
            ENTITY::SET_ENTITY_INVINCIBLE(v, false);
            VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, true);
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, true);
        }),
        toggle("Auto repair", "Damage is fixed as it happens", 0xE72C, &S.autoRepair),
        toggle("Always clean", "Dirt never builds up", 0xE790, &S.alwaysClean),
        toggle("Reinforced", "Stronger body, wheels that never come off", 0xE83D, &S.strong),
        toggle("Unbreakable lights", "Headlights and tail lights never break", 0xE781, &S.unbreakableLights),
        separator("PERFORMANCE"),
        choice("Engine power", "More power from the engine", 0xEC4A, &S.power, {"Normal", "x1.5", "x2", "x3", "x5", "x10"}),
        choice("Speed limiter", "The highest speed the vehicle can go", 0xEC48, &S.speedCap, {"Off", "50 km/h", "80 km/h", "120 km/h", "200 km/h"},
               [] { if (!S.speedCap) if (Entity v = myVehicle(); v.valid()) ENTITY::SET_ENTITY_MAX_SPEED(v, 500.f); }),
        toggle("Horn boost", "Hold E to shoot forward", 0xE7F5, &S.hornBoost),
        toggle("Vehicle jump", "Press Space to jump the vehicle", 0xE70E, &S.carJump),
        toggle("Burnout", "Spins the wheels on the spot", 0xE945, &S.burnout, [] {
            if (Entity v = myVehicle(); v.valid()) VEHICLE::SET_VEHICLE_BURNOUT(v, S.burnout);
        }),
        vehicleAction("Boost", "A burst of speed forward", 0xE945, [](Entity v) {
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, ENTITY::GET_ENTITY_SPEED(v) + 30.f, false);
        }),
        vehicleAction("Stop now", "The vehicle stops dead", 0xE71A, [](Entity v) {
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, false);
            ENTITY::SET_ENTITY_VELOCITY(v, vec(0, 0, 0));
        }),
        separator("CONTROL"),
        link("Doors, lights and windows", "Open, lock, light up and signal", 0xE8D4, doors),
        vehicleAction("Flip upright", "Puts the vehicle back on its wheels", 0xE7AD, [](Entity v) {
            ENTITY::SET_ENTITY_ROTATION(v, vec(0, 0, ENTITY::GET_ENTITY_HEADING(v)), 2, true);
            VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, false, 0, false);
        }),
        vehicleAction("Start the engine", "Turns the engine on at once", 0xE7E8, [](Entity v) { VEHICLE::SET_VEHICLE_ENGINE_ON(v, true, true, false); }),
        toggle("Floating", "The vehicle ignores gravity", 0xE709, &S.noGravityCar, [] {
            if (Entity v = myVehicle(); v.valid()) VEHICLE::SET_VEHICLE_GRAVITY(v, !S.noGravityCar);
        }),
        toggle("Invisible vehicle", "Nobody can see your vehicle", 0xE890, &S.invisibleCar, [] {
            if (Entity v = myVehicle(); v.valid()) ENTITY::SET_ENTITY_VISIBLE(v, !S.invisibleCar);
        }),
        vehicleAction("Launch", "Throws the vehicle into the air", 0xE7EC, [](Entity v) { push(v, vec(0, 0, 40)); }),
        vehicleAction("Blow it up", "The vehicle explodes (get out first!)", 0xE7E7, [](Entity v) {
            VEHICLE::EXPLODE_VEHICLE(v, true, false, Entity{});
        }),
    };

    page(doors).items = {
        separator("DOORS"),
        vehicleAction("Open every door", "Doors, bonnet and boot", 0xE8D4, [](Entity v) {
            for (int d = 0; d < 6; d++) VEHICLE::SET_VEHICLE_DOOR_OPEN(v, d, false, false);
        }),
        vehicleAction("Close every door", "Shuts them all", 0xE8D5, [](Entity v) { VEHICLE::SET_VEHICLE_DOORS_SHUT(v, false); }),
        vehicleAction("Open the bonnet", "The engine cover", 0xE8D4, [](Entity v) { VEHICLE::SET_VEHICLE_DOOR_OPEN(v, 4, false, false); }),
        vehicleAction("Open the boot", "The back of the car", 0xE8D4, [](Entity v) { VEHICLE::SET_VEHICLE_DOOR_OPEN(v, 5, false, false); }),
        vehicleAction("Lock", "Nobody can get in", 0xE72E, [](Entity v) {
            VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 2);
            toast("Vehicle locked", 0xE72E);
        }),
        vehicleAction("Unlock", "Anybody can get in", 0xE785, [](Entity v) {
            VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
            toast("Vehicle unlocked", 0xE785);
        }),
        vehicleAction("Tear the doors off", "Every door falls off", 0xE74D, [](Entity v) {
            for (int d = 0; d < 6; d++) VEHICLE::SET_VEHICLE_DOOR_BROKEN(v, d, false);
        }),
        separator("LIGHTS"),
        choice("Headlights", "Your headlights", 0xE781, &S.lights, {"Automatic", "Always off", "Always on"}, [] {
            if (Entity v = myVehicle(); v.valid()) VEHICLE::SET_VEHICLE_LIGHTS(v, S.lights);
        }),
        toggle("Full beam", "High beams on", 0xE706, &S.fullBeam, [] {
            if (Entity v = myVehicle(); v.valid()) VEHICLE::SET_VEHICLE_FULLBEAM(v, S.fullBeam);
        }),
        vehicleAction("Left indicator", "Blinks the left signal", 0xE76B, [](Entity v) {
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, true, true);
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, false, false);
        }),
        vehicleAction("Right indicator", "Blinks the right signal", 0xE76C, [](Entity v) {
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, false, true);
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, true, false);
        }),
        vehicleAction("Hazard lights", "Both signals blink", 0xE7BA, [](Entity v) {
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, true, true);
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, false, true);
        }),
        vehicleAction("Indicators off", "Stops the signals", 0xE711, [](Entity v) {
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, true, false);
            VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, false, false);
        }),
        toggle("Interior light", "The light inside the cabin", 0xEA80, &S.interiorLight, [] {
            if (Entity v = myVehicle(); v.valid()) VEHICLE::SET_VEHICLE_INTERIORLIGHT(v, S.interiorLight);
        }),
        toggle("Siren lights", "Acts as if the siren were on", 0xE7E7, &S.siren, [] {
            if (Entity v = myVehicle(); v.valid()) VEHICLE::SET_VEHICLE_ACT_AS_IF_HAS_SIREN_ON(v, S.siren);
        }),
        separator("WINDOWS AND TYRES"),
        vehicleAction("Windows down", "Rolls every window down", 0xE74B, [](Entity v) { VEHICLE::ROLL_DOWN_WINDOWS(v); }),
        vehicleAction("Windows up", "Rolls every window up", 0xE74A, [](Entity v) {
            for (int w = 0; w < 4; w++) VEHICLE::ROLL_UP_WINDOW(v, w);
        }),
        vehicleAction("Burst the tyres", "Every tyre goes flat", 0xE7BA, [](Entity v) {
            for (int t = 0; t < 8; t++) VEHICLE::SET_VEHICLE_TYRE_BURST(v, t, true, 1000.f);
        }),
        vehicleAction("Fix the tyres", "Every tyre is like new", 0xE90F, [](Entity v) {
            for (int t = 0; t < 8; t++) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
        }),
    };

    page(tp).items = {
        action("To the waypoint", "Takes you to the point marked on the map", 0xE707, [] {
            if (!HUD::IS_WAYPOINT_ACTIVE()) return toast("No waypoint on the map", 0xE7BA);
            teleportTo(MAP::GET_WAYPOINT_COORDS());
        }),
        action("Back", "Returns you to where you were before the last teleport", 0xE72B, [] {
            if (!g_jump.haveBack) return toast("Nowhere to go back to yet", 0xE7BA);
            Vector3 b = g_jump.back;
            teleportTo(b);
        }),
        action("Forward 10 m", "A short hop the way you face", 0xE74A, [] {
            Entity e = mover();
            place(e, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(e, vec(0, 10, 0)));
        }),
        action("Up 50 m", "Straight up into the sky", 0xE70E, [] {
            Entity e = mover();
            Vector3 p = where(e);
            place(e, vec(p.x, p.y, p.z + 50));
        }),
        action("Sky dive", "Up 800 m and falling", 0xE709, [] {
            Entity p = me();
            if (myVehicle().valid()) return toast("Get out of the vehicle first", 0xE7BA);
            Vector3 at = where(p);
            place(p, vec(at.x, at.y, at.z + 800));
            TASK::TASK_SKY_DIVE(p, true);
        }),
        separator("FLIGHT"),
        toggle("Fly", "W/S forward and back, A/D sideways, E/Q up and down, Shift faster", 0xE709, &S.fly, [] { setFly(S.fly); }),
        choice("Flying speed", "How fast you fly", 0xEC4A, &S.flySpeed, {"Slow", "Normal", "Fast", "Rocket"}),
        separator("SAVED PLACES"),
        action("Save this place", "Keeps where you stand to come back later", 0xE74E, [] {
            wchar_t name[48];
            swprintf_s(name, L"%s %zu", T("Place").c_str(), S.places.size() + 1);
            S.places.push_back({name, where(me())});
            rebuildPlaces();
            save();
            toast("Place saved", 0xE74E);
        }),
        link("Saved places", "Go to a place you saved", 0xE728, g_placesPage),
        action("Forget the last place", "Removes the newest saved place", 0xE74D, [] {
            if (S.places.empty()) return toast("No saved places yet", 0xE7BA);
            S.places.pop_back();
            rebuildPlaces();
            save();
            toast("Place removed", 0xE74D);
        }),
    };
    rebuildPlaces();

    page(nearby).items = {
        separator("CLOSEST VEHICLE"),
        action("Get in", "Takes the driver's seat of the closest vehicle", 0xE804, [] {
            Entity v = closestVehicle(60.f);
            if (!v.valid()) return toast("No vehicle nearby", 0xE7BA);
            Entity driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
            if (driver.valid() && driver != me()) erase(driver);
            PED::SET_PED_INTO_VEHICLE(me(), v, -1);
        }),
        action("Repair it", "Fixes the closest vehicle", 0xE90F, [] {
            Entity v = closestVehicle(60.f);
            if (!v.valid()) return toast("No vehicle nearby", 0xE7BA);
            VEHICLE::SET_VEHICLE_FIXED(v);
        }),
        action("Launch it", "Throws the closest vehicle into the air", 0xE7EC, [] {
            Entity v = closestVehicle(60.f);
            if (!v.valid()) return toast("No vehicle nearby", 0xE7BA);
            push(v, vec(0, 0, 45));
        }),
        action("Blow it up", "The closest vehicle explodes", 0xE7E7, [] {
            Entity v = closestVehicle(60.f);
            if (!v.valid()) return toast("No vehicle nearby", 0xE7BA);
            VEHICLE::EXPLODE_VEHICLE(v, true, false, Entity{});
        }),
        action("Lock it", "Nobody can get into the closest vehicle", 0xE72E, [] {
            Entity v = closestVehicle(60.f);
            if (!v.valid()) return toast("No vehicle nearby", 0xE7BA);
            VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 2);
            toast("Vehicle locked", 0xE72E);
        }),
        action("Make it vanish", "Deletes the closest vehicle", 0xE74D, [] {
            Entity v = closestVehicle(60.f);
            if (!v.valid()) return toast("No vehicle nearby", 0xE7BA);
            erase(v);
        }),
        separator("CLOSEST PERSON"),
        action("Knock them out", "The closest person dies", 0xE8BB, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            ENTITY::SET_ENTITY_HEALTH(p, 0, me(), false, false);
        }),
        action("Set them on fire", "The closest person catches fire", 0xE945, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            FIRE::START_ENTITY_FIRE(p, 1.f, 0, 0);
        }),
        action("Throw them", "The closest person flies away", 0xE7EC, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            Vector3 f = camForward();
            push(p, vec(f.x * 40, f.y * 40, 25));
        }),
        action("Hands up!", "The closest person surrenders", 0xE768, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            TASK::TASK_HANDS_UP(p, 8000, me(), -1, 0);
        }),
        action("Disarm them", "The closest person drops their weapon", 0xE7C8, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            WEAPON::MAKE_PED_DROP_WEAPON(p, false, 0, false, false);
        }),
        action("Spoil their aim", "The closest person shoots blanks", 0xE711, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            WEAPON::SET_PED_CHANCE_OF_FIRING_BLANKS(p, 1.f, 1.f);
        }),
        action("Freeze them", "The closest person can't move", 0xE9CA, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            ENTITY::FREEZE_ENTITY_POSITION(p, true);
        }),
        action("Make them vanish", "Deletes the closest person", 0xE74D, [] {
            Entity p = closestPed(40.f);
            if (!p.valid()) return toast("Nobody nearby", 0xE7BA);
            erase(p);
        }),
        separator("AREA"),
        action("Clear the area", "Removes cars, people and mess within 80 m", 0xE894, [] {
            MISC::CLEAR_AREA(where(me()), 80.f, 0);
            toast("Area cleared", 0xE894);
        }),
        action("Put out fires", "Every fire within 60 m goes out", 0xE7C3, [] {
            FIRE::STOP_FIRE_IN_RANGE(where(me()), 60.f);
            FIRE::STOP_ENTITY_FIRE(me(), false, false);
            toast("Fires put out", 0xE7C3);
        }),
    };

    page(world).items = {
        separator("LIFE"),
        choice("Traffic", "How many cars drive around", 0xE804, &S.traffic, {"None", "25%", "50%", "75%", "Normal", "150%", "200%", "300%"}),
        choice("People", "How many people walk around", 0xE716, &S.peds, {"None", "25%", "50%", "75%", "Normal", "150%", "200%", "300%"}),
        toggle("No random police", "No police cars drive around", 0xED1A, &S.noCops, [] { PED::SET_CREATE_RANDOM_COPS(!S.noCops); }),
        toggle("No trains", "Trains stop running", 0xE7C0, &S.noTrains, [] { VEHICLE::SET_RANDOM_TRAINS(!S.noTrains); }),
        toggle("No boats", "No boats on the water", 0xE7E3, &S.noBoats, [] { VEHICLE::SET_RANDOM_BOATS(!S.noBoats); }),
        separator("PHYSICS"),
        choice("Gravity", "How strongly things fall", 0xE7EC, &S.gravity, {"Normal", "Low", "Very low", "None"},
               [] { MISC::SET_GRAVITY_LEVEL(S.gravity); }),
        choice("Slow motion", "Slows the whole game down", 0xE916, &S.timeScale, {"Off", "75%", "50%", "30%", "15%"}, [] {
            if (!S.timeScale) MISC::SET_TIME_SCALE(1.f);
        }),
        separator("ELEMENTS"),
        choice("Wind", "How hard the wind blows", 0xE9F0, &S.wind, {"Game's own", "Still", "Breeze", "Strong", "Gale"},
               [] { if (S.wind) MISC::SET_WIND_SPEED(kWind[S.wind]); }),
        choice("Rain", "How hard it rains", 0xE9E9, &S.rain, {"Game's own", "Dry", "Light", "Heavy", "Downpour"},
               [] { MISC::SET_RAIN(kRain[S.rain]); }),
        toggle("Blackout", "The city's lights go out in the distance", 0xE708, &S.blackout,
               [] { GRAPHICS::DISABLE_FAR_ARTIFICIAL_LIGHTS(S.blackout); }),
        action("Lightning", "A flash of lightning", 0xE945, [] { MISC::FORCE_LIGHTNING_FLASH(); }),
        action("Clear screen effects", "Removes filters and screen effects", 0xE894, [] {
            GRAPHICS::ANIMPOSTFX_STOP_ALL();
            GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        }),
    };

    page(weather).items = {
        number("Hour", "Sets the clock (Enter applies)", 0xE823, &S.hour, 0, 23, 1,
               [](int h) { wchar_t b[8]; swprintf_s(b, L"%02d:00", h); return std::wstring(b); },
               [] { CLOCK::SET_CLOCK_TIME(S.hour, 0, 0, false); toast("Time set", 0xE823); }, true),
        action("Morning", "07:00", 0xE706, [] { CLOCK::SET_CLOCK_TIME(7, 0, 0, false); }),
        action("Noon", "12:00", 0xE706, [] { CLOCK::SET_CLOCK_TIME(12, 0, 0, false); }),
        action("Sunset", "19:30", 0xE708, [] { CLOCK::SET_CLOCK_TIME(19, 30, 0, false); }),
        action("Midnight", "00:00", 0xE708, [] { CLOCK::SET_CLOCK_TIME(0, 0, 0, false); }),
        toggle("Freeze the clock", "Time stands still", 0xE769, &S.clockFrozen, [] { CLOCK::PAUSE_CLOCK(S.clockFrozen, false); }),
        choice("Clock speed", "How fast the day goes by", 0xE916, &S.clockSpeed, {"Normal", "x2", "x5", "x10", "x30"}),
        separator("SKY"),
        choice("Weather", "Changes the sky (Enter applies)", 0xE706, &S.weather,
               {"Sunny", "Clear", "High pressure", "Mixed", "Fog", "Heavy fog", "Heavy rain", "Thunderstorm", "Lightning",
                "Tropical storm", "Hurricane"},
               [] {
                   MISC::SET_WEATHER_TYPE(joaat(kWeathers[S.weather]), true, false, true, 0.f, false, false);
                   toast("Weather set", 0xE706);
               }, true),
        action("Back to normal weather", "The game's own weather again", 0xE72C, [] {
            MISC::CLEAR_WEATHER_TYPE_PERSIST();
            MISC::CLEAR_OVERRIDE_WEATHER();
        }),
    };

    page(fun).items = {
        action("Air strike on the waypoint", "A rain of explosions where the map is marked", 0xE7E7, [] {
            if (!HUD::IS_WAYPOINT_ACTIVE()) return toast("No waypoint on the map", 0xE7BA);
            Vector3 w = MAP::GET_WAYPOINT_COORDS();
            float z = w.z;
            groundAt(w, &z);
            for (int i = 0; i < 18; i++)
                queueBlast(ULONGLONG(i) * 180, vec(w.x + frand(-25, 25), w.y + frand(-25, 25), z + 0.5f), 2, 2.f, i % 6 == 0);
            toast("Air strike on its way", 0xE7E7);
        }),
        action("Fireworks", "Bursts in the sky above you", 0xE734, [] {
            Vector3 p = where(me());
            for (int i = 0; i < 14; i++)
                queueBlast(ULONGLONG(i) * 260, vec(p.x + frand(-30, 30), p.y + frand(-30, 30), p.z + frand(30, 55)), 2, 0.1f, false);
        }),
        action("Ring of fire", "Explosions in a circle around you", 0xEA80, [] {
            Vector3 p = where(me());
            for (int i = 0; i < 12; i++) {
                float a = i * 2 * kPi / 12;
                queueBlast(ULONGLONG(i) * 90, vec(p.x + 14 * std::cos(a), p.y + 14 * std::sin(a), p.z), 2, 0.6f);
            }
        }),
        toggle("Lightning storm", "Lightning flashes again and again", 0xE945, &S.storm),
        action("Earthquake", "The camera shakes hard for a moment", 0xE7EC, [] {
            CAM::SHAKE_GAMEPLAY_CAM(int(joaat("LARGE_EXPLOSION_SHAKE")), 1.6f);
        }),
        action("Moon jump", "Low gravity and super jump together", 0xE70E, [] {
            S.gravity = S.gravity ? 0 : 2;
            S.superJump = S.gravity != 0;
            MISC::SET_GRAVITY_LEVEL(S.gravity);
            toast(S.gravity ? "Moon jump on" : "Moon jump off", 0xE70E);
        }),
        action("Launch me", "Flings you into the sky", 0xE7EC, [] { push(mover(), vec(0, 0, 60)); }),
    };

    page(display).items = {
        toggle("Speedometer", "A dial in the corner while you drive", 0xEC4A, &S.speedo),
        choice("Units", "Speed in km/h or mph", 0xEC48, &S.units, {"km/h", "mph"}),
        choice("Crosshair", "A dot in the middle of the screen", 0xE7C8, &S.crosshair, {"Off", "While aiming", "Always"}),
        toggle("Target health", "Shows the health of what you aim at", 0xEB52, &S.targetInfo),
        toggle("Coordinates", "Your position at the top of the screen", 0xE707, &S.showCoords),
        toggle("Frame rate", "Frames per second at the top of the screen", 0xE9D9, &S.showFps),
    };

    std::vector<const char*> themeNames;
    for (auto& t : ui::themes()) themeNames.push_back(t.name);
    auto& st = ui::style();
    for (int i = 0; i < int(std::size(kOpenKeys)); i++)
        if (kOpenKeys[i] == st.openKey) g_openKey = i;
    Item language = number("Language", "The menu's language", 0xF2B7, &g_langIndex, 0, int(lang::available().size()) - 1, 1,
                           [](int i) { return lang::available()[i].name; },
                           [] {
                               lang::select(lang::available()[g_langIndex].code);
                               save();
                           });
    language.kind = Kind::Choice;  // a list of languages: it wraps, and has no bar
    page(settings).items = {
        language,
        choice("Colours", "The menu's colours", 0xE790, &st.theme, themeNames),
        number("Size", "How big the menu is", 0xE8E9, &st.scale, 60, 160, 5, [](int v) { return std::to_wstring(v) + L"%"; }),
        number("Position", "How far from the left edge", 0xE8B9, &st.x, 0, 1700, 10, [](int v) { return std::to_wstring(v); }),
        number("Rows", "How many rows show at once", 0xE8FD, &st.rows, 5, 16, 1, [](int v) { return std::to_wstring(v); }),
        toggle("Live status card", "The card beside the menu", 0xE7F4, &st.sidePanel),
        choice("Open key", "The key that opens the menu", 0xE765, &g_openKey, {"F8", "F9", "F10", "F11", "F6", "F5", "Insert", "Num *"},
               [] { ui::style().openKey = kOpenKeys[g_openKey]; }),
        info("Hotkeys", 0xE765, [] { return T("Shift+Enter on any option"); }),
        info("Gamepad", 0xE7FC, [] { return T("RB + Left opens · A select · B back · X hotkey"); }),
        action("Clear all hotkeys", "Removes every hotkey you set", 0xE74D, [] {
            ui::hotkeys().clear();
            toast("Hotkeys cleared", 0xE74D);
        }),
        action("Save settings", "Writes them to JokerMenu.ini now", 0xE74E, [] { save(); toast("Settings saved", 0xE74E); }),
    };
}

void rebuildPlaces() {
    auto& items = ui::page(g_placesPage).items;
    items.clear();
    if (S.places.empty()) {
        items.push_back(ui::info("No saved places yet", 0xE946, [] { return std::wstring(); }));
        return;
    }
    for (size_t i = 0; i < S.places.size(); i++) {
        ui::Item it = ui::action("", "Takes you there", 0xE707, [i] {
            if (i < S.places.size()) teleportTo(S.places[i].at);
        });
        it.raw = S.places[i].name;
        items.push_back(it);
    }
}

// =====================================================================================================================
// Every frame
// =====================================================================================================================
void everyFrame(Entity p, Entity v) {
    if (S.runRate) PED::SET_PED_MOVE_RATE_OVERRIDE(p, kRates[S.runRate]);
    if (S.traffic != 4) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.traffic]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.traffic]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.traffic]);
    }
    if (S.peds != 4) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.peds]);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.peds]);
    }
    if (S.neverWanted) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p), PLAYER::SET_DISABLE_PLAYER_WANTED_LEVEL(p, true);
    if (S.fleePeds) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(p);
    if (S.fly) stepFly();

    // time scale: bullet time wins while aiming, then slow motion
    static bool scaled;
    float scale = S.timeScale ? kScales[S.timeScale] : 1.f;
    if (S.bulletTime && L.aiming) scale = std::min(scale, 0.35f);
    if (scale < 1.f || scaled) MISC::SET_TIME_SCALE(scale), scaled = scale < 1.f;

    // super jump: on the frame a jump starts, throw the player up and the way they face
    static bool wasJumping;
    bool jumping = S.superJump && !v.valid() && PED::IS_PED_JUMPING(p);
    if (jumping && !wasJumping) {
        Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
        ENTITY::SET_ENTITY_VELOCITY(p, vec(f.x * 9, f.y * 9, 16));
    }
    wasJumping = jumping;

    if (v.valid() && !ui::isOpen()) {
        if (S.power) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[S.power]);
        if (S.speedCap) ENTITY::SET_ENTITY_MAX_SPEED(v, kSpeedCap[S.speedCap]);
        if (S.hornBoost && jm::keyDown('E')) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, std::min(ENTITY::GET_ENTITY_SPEED(v) + 1.2f, 90.f), false);
        static bool spaceWas;
        bool space = S.carJump && jm::keyDown(VK_SPACE);
        if (space && !spaceWas && VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(v)) push(v, vec(0, 0, 12));
        spaceWas = space;
    }

    stepGuns(p);
    stepJump();
    stepBlasts();
    readFast(p);
}

// Some things the game's own scripts set back now and then: hold them twice a second.
void twiceASecond(Entity p, Entity v) {
    readLive(p);
    if (S.god) ENTITY::SET_ENTITY_INVINCIBLE(p, true), ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, false);
    if (S.autoHeal && L.health < L.maxHealth / 2) ENTITY::SET_ENTITY_HEALTH(p, L.maxHealth, Entity{}, false, false);
    if (S.regen) PLAYER::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(PLAYER::GET_PLAYER_INDEX(), kRegen[S.regen]);
    if (S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(0);
    if (S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, true);
    if (S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, true);
    if (S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, false);
    if (S.seatbelt) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 1);
    if (S.breath) PED::SET_PED_MAX_TIME_UNDERWATER(p, 1e6f);
    if (S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, false);
    if (S.infAmmo) WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, true);
    if (S.hideWeapon) WEAPON::SET_PED_CURRENT_WEAPON_VISIBLE(p, false, false, false);
    if (S.autoRefill) {
        uint32_t w = WEAPON::GET_PED_CURRENT_HELD_WEAPON(p);
        if (w) WEAPON::SET_AMMO_IN_CLIP(p, w, WEAPON::GET_MAX_AMMO_IN_CLIP(p, w));
    }
    if (S.noCops) PED::SET_CREATE_RANDOM_COPS(false);
    if (S.storm && rand() % 4 == 0) MISC::FORCE_LIGHTNING_FLASH();
    if (S.clockSpeed) {
        static int half;
        if (++half % 2 == 0) CLOCK::ADD_TO_CLOCK_TIME(0, kClock[S.clockSpeed], 0);
    }
    if (v.valid()) {
        if (S.vehGod) {
            ENTITY::SET_ENTITY_INVINCIBLE(v, true);
            VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, false);
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, false);
        }
        if (S.autoRepair && ENTITY::GET_ENTITY_HEALTH(v) < ENTITY::GET_ENTITY_MAX_HEALTH(v, false)) VEHICLE::SET_VEHICLE_FIXED(v);
        if (S.alwaysClean) VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
        if (S.strong) VEHICLE::SET_VEHICLE_STRONG(v, true), VEHICLE::SET_VEHICLE_WHEELS_CAN_BREAK(v, false);
        if (S.unbreakableLights) VEHICLE::SET_VEHICLE_HAS_UNBREAKABLE_LIGHTS(v, true);
        if (S.noGravityCar) VEHICLE::SET_VEHICLE_GRAVITY(v, false);
        if (S.invisibleCar) ENTITY::SET_ENTITY_VISIBLE(v, false);
    }
}

}  // namespace

void init() {
    lang::load();
    std::string language = "ar";
    load(&language);
    if (!lang::select(language)) lang::select("en");
    for (size_t i = 0; i < lang::available().size(); i++)
        if (lang::available()[i].code == lang::current()) g_langIndex = int(i);
    buildPages();
    ui::setCard(drawCard);
    ui::setHud(drawHud);
}

void onClose() { save(); }

void demo() {
    L.inVehicle = true, L.speed = 148, L.carHealth = 0.72f, L.aiming = true, L.targetHealth = 64, L.fps = 60;
    L.health = 180, L.maxHealth = 200, L.wanted = 2, L.money = 12450, L.hour = 21, L.minute = 40, L.at = vec(-1204.5f, 388.2f, 31.0f);
    S.showCoords = S.showFps = true;
    g_aimed = Entity{1, 1};
}

void tick() {
    Entity p = me();
    if (!p.valid()) return;
    Entity v = myVehicle();
    everyFrame(p, v);
    static ULONGLONG last;
    ULONGLONG now = GetTickCount64();
    if (now - last >= 500) last = now, twiceASecond(p, v);
}

}  // namespace feat
