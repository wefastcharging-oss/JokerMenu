// What the menu does: its pages, the effects it holds every frame, and its saved settings.
#include "features.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../core/core.h"
#include "../core/natives.gen.h"
#include "../render/gfx.h"
#include "../ui/lang.h"
#include "../ui/menu.h"

namespace feat {
namespace {

// ---- settings ------------------------------------------------------------------------------------------------------
struct Saved {
    std::wstring name;
    Vector3 at;
};
struct Settings {
    bool god, neverWanted, policeIgnore, everyoneIgnore, noRagdoll, invisible, fleePeds, infAmmo, noclip;
    int runRate;
    bool vehGod, autoRepair, alwaysClean;
    int power;
    int traffic = 4, peds = 4, timeScale;
    bool clockFrozen;
    int hour = 12, weather;
    int lang;
    std::vector<Saved> places;
} S;

const float kRates[] = {1.f, 1.15f, 1.3f, 1.49f};
const float kDensity[] = {0.f, .25f, .5f, .75f, 1.f, 1.5f, 2.f, 3.f};
const float kScales[] = {1.f, .75f, .5f, .3f, .15f};
const float kPower[] = {1.f, 1.5f, 2.f, 3.f, 5.f};
const char* kWeathers[] = {"sunny", "am_clear", "highpressure", "am_mixed", "fog", "am_fog", "am_heavyrain",
                           "am_thunder_storm", "am_thunder_lightning_au", "am_tropical_storm", "hurricane"};
const int kOpenKeys[] = {VK_F8, VK_F9, VK_F10, VK_F11, VK_F6, VK_F5, VK_INSERT, VK_MULTIPLY};

std::wstring iniPath() { return jm::modDir() + L"\\JokerMenu\\JokerMenu.ini"; }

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

int openKeyIndex() {
    for (int i = 0; i < int(std::size(kOpenKeys)); i++)
        if (kOpenKeys[i] == ui::style().openKey) return i;
    return 0;
}
int g_openKey;

void save() {
    CreateDirectoryW((jm::modDir() + L"\\JokerMenu").c_str(), nullptr);
    std::ofstream f(iniPath(), std::ios::binary | std::ios::trunc);
    if (!f) return;
    auto b = [&](const char* k, bool v) { f << k << '=' << (v ? 1 : 0) << "\n"; };
    auto i = [&](const char* k, int v) { f << k << '=' << v << "\n"; };
    f << "; JokerMenu settings: written by the menu when it closes.\n[menu]\n";
    f << "language=" << lang::current() << "\n";
    i("theme", ui::style().theme), i("x", ui::style().x), i("scale", ui::style().scale), i("rows", ui::style().rows);
    i("openKey", ui::style().openKey), b("sideCard", ui::style().sidePanel);
    f << "[player]\n";
    b("god", S.god), b("neverWanted", S.neverWanted), b("policeIgnore", S.policeIgnore), b("everyoneIgnore", S.everyoneIgnore);
    b("noRagdoll", S.noRagdoll), b("fleePeds", S.fleePeds), b("infAmmo", S.infAmmo), i("runRate", S.runRate);
    f << "[vehicle]\n";
    b("god", S.vehGod), b("autoRepair", S.autoRepair), b("alwaysClean", S.alwaysClean), i("power", S.power);
    f << "[world]\n";
    i("traffic", S.traffic), i("peds", S.peds);
    f << "[places]\n";
    for (auto& p : S.places) {
        char xyz[96];
        snprintf(xyz, sizeof(xyz), "%.2f,%.2f,%.2f", p.at.x, p.at.y, p.at.z);
        f << jm::utf8(p.name) << '=' << xyz << "\n";
    }
}

void load(std::string* language) {
    std::ifstream f(iniPath(), std::ios::binary);
    if (!f) return;
    std::string line, section;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') { section = line.substr(1, line.find(']') - 1); continue; }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        int n = atoi(v.c_str());
        bool on = n != 0;
        if (section == "places") {
            Saved p{jm::wide(k), {}};
            if (sscanf_s(v.c_str(), "%f,%f,%f", &p.at.x, &p.at.y, &p.at.z) == 3) S.places.push_back(p);
            continue;
        }
        std::string key = section + "." + k;
        auto& st = ui::style();
        if (key == "menu.language") *language = v;
        else if (key == "menu.theme") st.theme = std::clamp(n, 0, int(ui::themes().size()) - 1);
        else if (key == "menu.x") st.x = std::clamp(n, 0, 3000);
        else if (key == "menu.scale") st.scale = std::clamp(n, 60, 160);
        else if (key == "menu.rows") st.rows = std::clamp(n, 5, 16);
        else if (key == "menu.openKey") st.openKey = n;
        else if (key == "menu.sideCard") st.sidePanel = on;
        else if (key == "player.god") S.god = on;
        else if (key == "player.neverWanted") S.neverWanted = on;
        else if (key == "player.policeIgnore") S.policeIgnore = on;
        else if (key == "player.everyoneIgnore") S.everyoneIgnore = on;
        else if (key == "player.noRagdoll") S.noRagdoll = on;
        else if (key == "player.fleePeds") S.fleePeds = on;
        else if (key == "player.infAmmo") S.infAmmo = on;
        else if (key == "player.runRate") S.runRate = std::clamp(n, 0, 3);
        else if (key == "vehicle.god") S.vehGod = on;
        else if (key == "vehicle.autoRepair") S.autoRepair = on;
        else if (key == "vehicle.alwaysClean") S.alwaysClean = on;
        else if (key == "vehicle.power") S.power = std::clamp(n, 0, 4);
        else if (key == "world.traffic") S.traffic = std::clamp(n, 0, 7);
        else if (key == "world.peds") S.peds = std::clamp(n, 0, 7);
    }
}

// ---- game helpers --------------------------------------------------------------------------------------------------
Entity me() { return PLAYER::PLAYER_PED_ID(); }
Entity myVehicle() {
    Entity p = me();
    return p.valid() ? PED::GET_VEHICLE_PED_IS_USING(p, false) : Entity{};
}
Entity mover() {
    Entity v = myVehicle();
    return v.valid() ? v : me();
}
void teleport(Entity e, Vector3 p) { ENTITY::SET_ENTITY_COORDS(e, p, false, false, false, false, -1.0f); }

bool groundZ(Vector3 at, float* z) {
    Vector3 normal;
    float found = 0;
    at.z = 1000.f;
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<uint64_t>(&found), reinterpret_cast<uint64_t>(&normal)))
        return false;
    *z = found;
    return true;
}

void toast(const char* english, wchar_t icon = 0xE73E) { ui::notify(T(english), icon); }

// teleport with the ground streamed in first
struct {
    bool active;
    Vector3 dest;
    ULONGLONG until;
} g_tp;
float holdZ(Vector3 d) { return std::max(150.f, d.z + 50.f); }

void teleportToward(Vector3 d) {
    g_tp = {true, d, GetTickCount64() + 8000};
    teleport(mover(), vec(d.x, d.y, holdZ(d)));
}

void tickTeleport() {
    if (!g_tp.active) return;
    Entity e = mover();
    Vector3 d = g_tp.dest;
    STREAMING::REQUEST_COLLISION_AT_COORD(vec(d.x, d.y, holdZ(d)));
    float z = 0;
    if (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) && groundZ(d, &z)) {
        teleport(e, vec(d.x, d.y, z + 1.f));
        g_tp.active = false;
        toast("Teleported", 0xE707);
    } else if (GetTickCount64() > g_tp.until) {
        g_tp.active = false;
        if (d.z > 1.f) teleport(e, vec(d.x, d.y, d.z + 1.f));
        toast("The ground did not load: placed at the point's height", 0xE7BA);
    } else {
        teleport(e, vec(d.x, d.y, holdZ(d)));
    }
}

// free flight: the camera's direction, W/S to move, Shift faster, Space / Ctrl up and down
void tickNoclip() {
    Entity e = mover();
    if (!e.valid()) return;
    Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
    float rx = rot.x * 3.14159265f / 180.f, rz = rot.z * 3.14159265f / 180.f;
    Vector3 dir = vec(-sinf(rz) * cosf(rx), cosf(rz) * cosf(rx), sinf(rx));
    Vector3 p = ENTITY::GET_ENTITY_COORDS(e, false);
    float sp = jm::keyDown(VK_SHIFT) ? 2.4f : 0.6f;
    if (jm::keyDown('W')) p.x += dir.x * sp, p.y += dir.y * sp, p.z += dir.z * sp;
    if (jm::keyDown('S')) p.x -= dir.x * sp, p.y -= dir.y * sp, p.z -= dir.z * sp;
    if (jm::keyDown(VK_SPACE)) p.z += sp;
    if (jm::keyDown(VK_CONTROL)) p.z -= sp;
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    ENTITY::SET_ENTITY_ROTATION(e, vec(0, 0, rot.z), 2, true);
    ENTITY::SET_ENTITY_COORDS(e, p, false, false, false, false, -1.0f);
}

void setNoclip(bool on) {
    Entity e = mover();
    if (!e.valid()) return;
    ENTITY::SET_ENTITY_COLLISION(e, !on, !on, false);
    ENTITY::SET_ENTITY_HAS_GRAVITY(e, !on);
    ENTITY::FREEZE_ENTITY_POSITION(e, false);
}

// ---- live status (the card) --------------------------------------------------------------------------------------
struct Live {
    int health = 0, maxHealth = 1, wanted = 0, hour = 0, minute = 0;
    float speed = 0;
    Vector3 at;
    bool inVehicle = false;
} L;

void readLive() {
    Entity p = me();
    if (!p.valid()) return;
    L.health = ENTITY::GET_ENTITY_HEALTH(p);
    L.maxHealth = std::max(1, ENTITY::GET_ENTITY_MAX_HEALTH(p, false));
    L.wanted = PLAYER::GET_PLAYER_WANTED_LEVEL(p);
    Entity v = myVehicle();
    L.inVehicle = v.valid();
    L.speed = ENTITY::GET_ENTITY_SPEED(L.inVehicle ? v : p) * 3.6f;
    L.at = ENTITY::GET_ENTITY_COORDS(p, false);
    L.hour = CLOCK::GET_CLOCK_HOURS();
    L.minute = CLOCK::GET_CLOCK_MINUTES();
}

void drawCard(float x, float y, float w) {
    const auto& th = ui::themes()[ui::style().theme % ui::themes().size()];
    const float s = ui::style().scale / 100.f, h = 250 * s, r = 16 * s;
    const bool rtl = lang::rtl();
    auto al = rtl ? gfx::RIGHT : gfx::LEFT;
    auto mx = [&](float ox, float ww) { return rtl ? x + w - ox - ww : x + ox; };
    gfx::shadow(x, y, w, h, r, 26 * s, 0x000000C8);
    gfx::rect(x, y, w, h, 0x0C0C14EE, r);
    gfx::outline(x, y, w, h, 0xFFFFFF14, 1, r);
    gfx::gradient(x, y, w, 4 * s, th.a, th.b, true, 2 * s);
    gfx::text(T("LIVE STATUS"), mx(18 * s, w - 36 * s), y + 12 * s, w - 36 * s, 26 * s, 13 * s, th.b, al, gfx::BODY, 700);
    float ry = y + 44 * s;
    // health bar
    float hp = std::clamp(float(L.health) / float(L.maxHealth), 0.f, 1.f);
    gfx::icon(0xEB52, mx(16 * s, 24 * s), ry, 24 * s, 24 * s, 15 * s, 0xFF5C7AFF);
    gfx::text(T("Health"), mx(48 * s, 120 * s), ry, 120 * s, 24 * s, 15 * s, 0xE6E6F0FF, al);
    gfx::text(std::to_wstring(int(hp * 100 + 0.5f)) + L"%", mx(w - 86 * s, 70 * s), ry, 70 * s, 24 * s, 15 * s, 0xFFFFFFFF,
              rtl ? gfx::LEFT : gfx::RIGHT, gfx::BODY, 700);
    gfx::rect(x + 18 * s, ry + 30 * s, w - 36 * s, 6 * s, 0xFFFFFF14, 3 * s);
    float bw = (w - 36 * s) * hp;
    gfx::gradient(rtl ? x + w - 18 * s - bw : x + 18 * s, ry + 30 * s, bw, 6 * s, 0xFF416CFF, 0xFF9A8BFF, true, 3 * s);
    ry += 50 * s;
    // wanted stars
    gfx::icon(0xE7C1, mx(16 * s, 24 * s), ry, 24 * s, 24 * s, 15 * s, 0xFFC857FF);
    gfx::text(T("Wanted"), mx(48 * s, 120 * s), ry, 120 * s, 24 * s, 15 * s, 0xE6E6F0FF, al);
    for (int i = 0; i < 5; i++)
        gfx::icon(i < L.wanted ? 0xE735 : 0xE734, rtl ? x + 18 * s + i * 22 * s : x + w - 18 * s - (5 - i) * 22 * s, ry,
                  22 * s, 24 * s, 14 * s, i < L.wanted ? 0xFFC857FF : 0xFFFFFF40);
    ry += 36 * s;
    // speed, position, time
    wchar_t buf[96];
    swprintf_s(buf, L"%.0f km/h", L.speed);
    gfx::icon(0xEC4A, mx(16 * s, 24 * s), ry, 24 * s, 24 * s, 15 * s, th.b);
    gfx::text(T(L.inVehicle ? "Vehicle speed" : "Speed"), mx(48 * s, 150 * s), ry, 150 * s, 24 * s, 15 * s, 0xE6E6F0FF, al);
    gfx::text(buf, mx(w - 136 * s, 120 * s), ry, 120 * s, 24 * s, 15 * s, 0xFFFFFFFF, rtl ? gfx::LEFT : gfx::RIGHT, gfx::BODY, 700);
    ry += 34 * s;
    swprintf_s(buf, L"%.0f, %.0f, %.0f", L.at.x, L.at.y, L.at.z);
    gfx::icon(0xE707, mx(16 * s, 24 * s), ry, 24 * s, 24 * s, 15 * s, th.b);
    gfx::text(T("Position"), mx(48 * s, 110 * s), ry, 110 * s, 24 * s, 15 * s, 0xE6E6F0FF, al);
    gfx::text(buf, mx(w - 186 * s, 170 * s), ry, 170 * s, 24 * s, 14 * s, 0xC8C8D8FF, rtl ? gfx::LEFT : gfx::RIGHT);
    ry += 34 * s;
    swprintf_s(buf, L"%02d:%02d", L.hour, L.minute);
    gfx::icon(0xE823, mx(16 * s, 24 * s), ry, 24 * s, 24 * s, 15 * s, th.b);
    gfx::text(T("Game time"), mx(48 * s, 150 * s), ry, 150 * s, 24 * s, 15 * s, 0xE6E6F0FF, al);
    gfx::text(buf, mx(w - 136 * s, 120 * s), ry, 120 * s, 24 * s, 15 * s, 0xFFFFFFFF, rtl ? gfx::LEFT : gfx::RIGHT, gfx::BODY, 700);
}

// ---- pages ---------------------------------------------------------------------------------------------------------
int g_placesPage = -1;
int g_langIndex;

std::wstring pct(float m) { return std::to_wstring(int(m * 100 + 0.5f)) + L"%"; }

void rebuildPlaces();

void buildPages() {
    using namespace ui;
    int main = addPage({"Main menu", 0xE80F, {}});
    int player = addPage({"Player", 0xE77B, {}});
    int vehicle = addPage({"Vehicle", 0xE804, {}});
    int tp = addPage({"Teleport", 0xE707, {}});
    int world = addPage({"World", 0xE909, {}});
    int weather = addPage({"Time and weather", 0xE706, {}});
    int settings = addPage({"Settings", 0xE713, {}});
    g_placesPage = addPage({"Saved places", 0xE728, {}});

    page(main).items = {
        separator("FEATURES"),
        link("Player", "God mode, wanted level, movement and more", 0xE77B, player),
        link("Vehicle", "Repair, protect and boost your vehicle", 0xE804, vehicle),
        link("Teleport", "Waypoint, saved places and free flight", 0xE707, tp),
        link("World", "Traffic, people, fires and slow motion", 0xE909, world),
        link("Time and weather", "Set the clock and the sky", 0xE706, weather),
        separator("MENU"),
        link("Settings", "Language, colours, size and keys", 0xE713, settings),
        info("Version", 0xE946, [] { return std::wstring(L"0.1.0"); }),
    };

    page(player).items = {
        separator("PROTECTION"),
        toggle("God mode", "Nothing can hurt you", 0xEA18, &S.god, [] {
            if (!S.god) ENTITY::SET_ENTITY_INVINCIBLE(me(), false), ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me(), true);
        }),
        action("Heal", "Full health right now", 0xEB52, [] {
            Entity p = me();
            ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, false), Entity{}, false, false);
            toast("Healed", 0xEB52);
        }),
        toggle("No ragdoll", "You don't fall over when hit", 0xE805, &S.noRagdoll, [] {
            if (!S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(me(), true);
        }),
        separator("POLICE"),
        toggle("Never wanted", "The police never come after you", 0xE7C1, &S.neverWanted, [] {
            if (!S.neverWanted) PLAYER::SET_DISABLE_PLAYER_WANTED_LEVEL(me(), false), PLAYER::SET_MAX_WANTED_LEVEL(5);
        }),
        action("Clear wanted level", "Your stars go, once", 0xE894, [] {
            PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me());
            toast("Wanted level cleared", 0xE7C1);
        }),
        toggle("Police ignore you", "The police don't react to what you do", 0xED1A, &S.policeIgnore, [] {
            if (!S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(me(), false);
        }),
        toggle("Everyone ignores you", "Nobody reacts to you", 0xE716, &S.everyoneIgnore, [] {
            if (!S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me(), false);
        }),
        toggle("People flee", "People in the street run from you", 0xE7EE, &S.fleePeds),
        separator("MOVEMENT"),
        choice("Run speed", "How fast you run", 0xE805, &S.runRate, {"Normal", "Fast", "Faster", "Fastest"}),
        toggle("Invisible", "Nobody can see you (you can't either)", 0xE890, &S.invisible, [] {
            ENTITY::SET_ENTITY_VISIBLE(me(), !S.invisible);
        }),
        separator("COMBAT"),
        toggle("Infinite ammo", "Your clip never runs out", 0xE945, &S.infAmmo, [] {
            WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), S.infAmmo);
        }),
    };

    page(vehicle).items = {
        separator("CARE"),
        action("Repair", "Fixes the vehicle you're in", 0xE90F, [] {
            Entity v = myVehicle();
            if (!v.valid()) return toast("You're not in a vehicle", 0xE7BA);
            VEHICLE::SET_VEHICLE_FIXED(v);
            VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1000.f);
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
            toast("Vehicle repaired", 0xE90F);
        }),
        action("Clean", "Washes the vehicle you're in", 0xE790, [] {
            Entity v = myVehicle();
            if (!v.valid()) return toast("You're not in a vehicle", 0xE7BA);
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
        separator("DRIVING"),
        choice("Engine power", "More power from the engine", 0xEC4A, &S.power, {"Normal", "x1.5", "x2", "x3", "x5"}),
        action("Boost", "A burst of speed forward", 0xE945, [] {
            Entity v = myVehicle();
            if (!v.valid()) return toast("You're not in a vehicle", 0xE7BA);
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, ENTITY::GET_ENTITY_SPEED(v) + 30.f, false);
        }),
        action("Stop now", "The vehicle stops dead", 0xE71A, [] {
            Entity v = myVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, false), ENTITY::SET_ENTITY_VELOCITY(v, vec(0, 0, 0));
        }),
        action("Flip upright", "Puts the vehicle back on its wheels", 0xE7AD, [] {
            Entity v = myVehicle();
            if (!v.valid()) return toast("You're not in a vehicle", 0xE7BA);
            ENTITY::SET_ENTITY_ROTATION(v, vec(0, 0, ENTITY::GET_ENTITY_HEADING(v)), 2, true);
            VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, false, 0, false);
        }),
        action("Start the engine", "Turns the engine on at once", 0xE7E8, [] {
            Entity v = myVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_ENGINE_ON(v, true, true, false);
        }),
    };

    page(tp).items = {
        action("To the waypoint", "Takes you to the point marked on the map", 0xE707, [] {
            if (!HUD::IS_WAYPOINT_ACTIVE()) return toast("No waypoint on the map", 0xE7BA);
            teleportToward(MAP::GET_WAYPOINT_COORDS());
        }),
        action("Forward 10 m", "A short hop the way you face", 0xE74A, [] {
            Entity e = mover();
            teleport(e, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(e, vec(0, 10, 0)));
        }),
        action("Up 50 m", "Straight up into the sky", 0xE70E, [] {
            Entity e = mover();
            Vector3 p = ENTITY::GET_ENTITY_COORDS(e, false);
            teleport(e, vec(p.x, p.y, p.z + 50));
        }),
        toggle("Free flight", "Fly with W/S, Space and Ctrl; Shift is faster", 0xE709, &S.noclip, [] { setNoclip(S.noclip); }),
        separator("SAVED PLACES"),
        action("Save this place", "Keeps where you stand to come back later", 0xE74E, [] {
            Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), false);
            wchar_t name[48];
            swprintf_s(name, L"%s %zu", T("Place").c_str(), S.places.size() + 1);
            S.places.push_back({name, p});
            rebuildPlaces();
            save();
            toast("Place saved", 0xE74E);
        }),
        link("Saved places", "Go to a place you saved", 0xE728, g_placesPage),
    };
    rebuildPlaces();

    page(world).items = {
        choice("Traffic", "How many cars drive around", 0xE804, &S.traffic,
               {"None", "25%", "50%", "75%", "Normal", "150%", "200%", "300%"}),
        choice("People", "How many people walk around", 0xE716, &S.peds,
               {"None", "25%", "50%", "75%", "Normal", "150%", "200%", "300%"}),
        choice("Slow motion", "Slows the whole game down", 0xE916, &S.timeScale, {"Off", "75%", "50%", "30%", "15%"}, [] {
            if (!S.timeScale) MISC::SET_TIME_SCALE(1.f);
        }),
        action("Put out fires", "Every fire within 60 m goes out", 0xE7C3, [] {
            FIRE::STOP_FIRE_IN_RANGE(ENTITY::GET_ENTITY_COORDS(me(), false), 60.f);
            toast("Fires put out", 0xE7C3);
        }),
    };

    page(weather).items = {
        number("Hour", "Sets the clock (Enter applies)", 0xE823, &S.hour, 0, 23, 1,
               [](int h) { wchar_t b[8]; swprintf_s(b, L"%02d:00", h); return std::wstring(b); },
               [] { CLOCK::SET_CLOCK_TIME(S.hour, 0, 0, false); toast("Time set", 0xE823); }, true),
        toggle("Freeze the clock", "Time stands still", 0xE769, &S.clockFrozen, [] { CLOCK::PAUSE_CLOCK(S.clockFrozen, false); }),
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

    std::vector<const char*> themeNames;
    for (auto& t : ui::themes()) themeNames.push_back(t.name);
    auto& st = ui::style();
    g_openKey = openKeyIndex();
    page(settings).items = {
        number("Language", "The menu's language", 0xF2B7, &g_langIndex, 0, int(lang::available().size()) - 1, 1,
               [](int i) { return lang::available()[i].name; },
               [] {
                   lang::select(lang::available()[g_langIndex].code);
                   save();
               }),
        choice("Colours", "The menu's colours", 0xE790, &st.theme, themeNames),
        number("Size", "How big the menu is", 0xE8E9, &st.scale, 60, 160, 5, [](int v) { return std::to_wstring(v) + L"%"; }),
        number("Position", "How far from the left edge", 0xE8B9, &st.x, 0, 1700, 10, [](int v) { return std::to_wstring(v); }),
        number("Rows", "How many rows show at once", 0xE8FD, &st.rows, 5, 16, 1, [](int v) { return std::to_wstring(v); }),
        toggle("Live status card", "The card beside the menu", 0xE7F4, &st.sidePanel),
        choice("Open key", "The key that opens the menu", 0xE765, &g_openKey,
               {"F8", "F9", "F10", "F11", "F6", "F5", "Insert", "Num *"}, [] { ui::style().openKey = kOpenKeys[g_openKey]; }),
        action("Save settings", "Writes them to JokerMenu.ini now", 0xE74E, [] { save(); toast("Settings saved", 0xE74E); }),
    };
    page(settings).items[0].kind = Kind::Choice;  // a list of languages: it wraps, and has no bar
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
            if (i < S.places.size()) teleportToward(S.places[i].at);
        });
        it.raw = S.places[i].name;
        items.push_back(it);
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
}

void onClose() { save(); }

void tick() {
    Entity p = me();
    if (!p.valid()) return;
    static ULONGLONG slow;
    ULONGLONG now = GetTickCount64();
    // every frame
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
    if (S.timeScale) MISC::SET_TIME_SCALE(kScales[S.timeScale]);
    if (S.neverWanted) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p), PLAYER::SET_DISABLE_PLAYER_WANTED_LEVEL(p, true);
    if (S.fleePeds) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(p);
    if (S.noclip) tickNoclip();
    Entity v = myVehicle();
    if (v.valid() && S.power) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[S.power]);
    tickTeleport();
    // every half second: the game's own scripts set some of these back now and then
    if (now - slow < 500) return;
    slow = now;
    readLive();
    if (S.god) ENTITY::SET_ENTITY_INVINCIBLE(p, true), ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, false);
    if (S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(0);
    if (S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, true);
    if (S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, true);
    if (S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, false);
    if (S.infAmmo) WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, true);
    if (v.valid()) {
        if (S.vehGod) {
            ENTITY::SET_ENTITY_INVINCIBLE(v, true);
            VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, false);
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, false);
        }
        if (S.autoRepair && ENTITY::GET_ENTITY_HEALTH(v) < ENTITY::GET_ENTITY_MAX_HEALTH(v, false)) VEHICLE::SET_VEHICLE_FIXED(v);
        if (S.alwaysClean) VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
    }
}

}  // namespace feat
