#include "expanded_fishing_spots.hpp"

#include <libvu0.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "character.hpp"
#include "clsmes.hpp"
#include "collision.hpp"
#include "data/data_read.hpp"
#include "dataread.hpp"
#include "ebattle.hpp"
#include "edit.hpp"
#include "editloop.hpp"
#include "editloop3.hpp"
#include "editmapscript.hpp"
#include "expanded_camera.hpp"
#include "expanded_canal.hpp"
#include "expanded_town_maps.hpp"
#include "fishing.hpp"
#include "frame.hpp"
#include "framevu1.hpp"
#include "gamepad.hpp"
#include "main.hpp"
#include "mainselect.hpp"
#include "mds.hpp"
#include "mglib.hpp"
#include "npcharacter.hpp"
#include "platform/paths.hpp"
#include "runscript.hpp"
#include "texture.hpp"

namespace dc::game::expanded {

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kPi = 3.14159265f;

constexpr int kMapQueens = 2;
constexpr int kMapBrownboo = 14;
constexpr int kMapYellowDrops = 23;

// FishingLabelIds: the entry menu's label, and the two labels fishing mode asks the town for (the
// quit menu on Circle, the bait change on Square).
constexpr int kLabelEntry = 400;
constexpr int kLabelQuit = 133;
constexpr int kLabelBait = 134;

// The event messages Expanded copies from Norune's e01_1.mes (the entry menu, the no-rod line, the
// quit menu) and the catch bubble from its e01talk_1.mes.
constexpr int kMesEntryMenu = 20;
constexpr int kMesNoRod = 21;
constexpr int kMesQuitMenu = 22;
constexpr int kMesCatch = 2000;

constexpr int kFishingRod = 185;

// FishingScripts' models.
char kFishingModel[] = "chara/c01d_turi.chr";
char kFishingModelCfg[] = "c01d_turi.cfg";
char kNormalModel[] = "chara/c01d.chr";
char kNormalModelCfg[] = "info.cfg";

// FishLineShallow.VanillaDistp and the CustomFishingSpot line constants.
constexpr float kVanillaDistp = 1.6666666f;
constexpr float kHookBodyDrop = 3.47f;     // the hook's rest depth is 5 x distpBelow + this
constexpr float kShortLineStart = 0.9f;    // the reeled line, a little taut for a cleaner sling
constexpr float kExtendedCastAbove = 2.0f; // the cast pays out to this
constexpr float kVanillaFishDepth = 12.0f;
constexpr float kVanillaCamHeight = 40.0f;

// Queens: the fishing eye is kept under the canal-wall tops (y70) by the tide.
constexpr float kQueensWallTop = 70.0f;
constexpr float kQueensWallClear = 4.0f;
constexpr float kQueensCamMin = 12.0f;
constexpr float kQueensLowTide = 15.0f;     // below this level the canal is drained
constexpr float kQueensFishDepthLow = 7.0f; // the fish and the hook at low tide

// FishingCastPayout's tunables.
constexpr float kCastRodTipFront = 2.0f;
constexpr float kCastWindupThresh = -5.0f;
constexpr float kCastRetractDist = 6.0f;
constexpr float kCastPayoutRate = 0.25f;
constexpr float kCastCarryFactor = 1.16f;

// The fishing sign (SignPlacements, SceneBaker.BuildKanbanCollision).
constexpr int   kSignTextureBlock = 0x3E;
constexpr float kSignBoxX = 6.5f; // the sign's collision box, sign-local: x -6.5..6.5, y 0..16, z -1..2
constexpr float kSignBoxZ0 = -1.0f;
constexpr float kSignBoxZ1 = 2.0f;
constexpr float kSignBoxY = 16.0f;
constexpr float kPlayerRadius = 1.5f;

/**
 * One of FishingSpots.Spots, with its sign from SignPlacements.
 */
struct Spot {
    int         map_no;
    const char *map_name;
    const char *name;
    int         area;           // FishingLoadFish's area: 5 Brownboo, 6 Queens, 7 Yellow Drops
    float       x1, z1, x2, z2; // the cast rectangle (also the fish's and the polygon gather's)
    float       water, ground;  // water is NaN at Queens: the tide's level
    float       trig[3];        // the trigger, world space, radius 10
    float       stand[3];       // where the player is put to fish
    float       facing;         // and the way they face (forward = sin, cos)
    float       fish_depth;     // the fish (and the hook) this far under the water
    float       camera_height;  // the fishing camera's height
    bool        long_cast;      // the extended cast pay-out (Queens and Yellow Drops)
    float       sign[3];        // the sign's base
    float       sign_yaw;       // its turn, degrees
    bool        sign_solid;     // whether you bump into it (it stands on walkable ground)
};

const Spot kSpots[] = {
    {kMapQueens,      "e03", "Queens canal",        6, -240.0f, -100.0f, 900.0f,  150.0f, kNaN,  10.0f,  {250.0f, 70.0f, -70.0f}, {250.0f, 70.0f, -70.0f}, 0.0f,     14.08f, kVanillaCamHeight, true,  {250.0f, 70.0f, -64.0f}, 180.0f, true },
    {kMapBrownboo,    "s04", "Brownboo lake",       5, -250.0f, -240.0f, 250.0f,  240.0f, 0.0f,  -15.0f, {212.0f, 12.0f, -53.0f}, {212.0f, 10.0f, -53.0f}, 3.14159f, 6.0f,   kVanillaCamHeight, false, {212.0f, 9.0f, -61.0f},  0.0f,   false},
    {kMapYellowDrops, "s13", "Yellow Drops liquid", 7, -692.0f, -156.0f, -378.0f, 270.0f, 5.25f, -15.0f, {-465.0f, 30.0f, 40.0f}, {-468.0f, 30.0f, 40.0f}, -1.5708f, 8.0f,   30.0f,             true,  {-465.0f, 30.0f, 40.0f}, 90.0f,  true },
};

// FishingCollision.BrownbooLadders: the in-water ladders, whose top platforms the float must not
// land on.
constexpr float kBrownbooLadders[][2] = {
    {0.0f,   74.0f  },
    {-57.0f, 48.0f  },
    {32.0f,  -67.0f },
    {82.0f,  109.0f },
    {62.0f,  -127.0f},
    {-55.0f, -116.0f},
    {-91.0f, 76.0f  },
};
constexpr float kLadderRadius = 45.0f;
constexpr float kLadderTopMinY = 25.0f;

// camera_norm_side.s's box table: the Queens bridges' legs (obj44 west, obj40 east), x0, x1, z0,
// z1, y0, y1.
constexpr float kBridgeBoxes[4][6] = {
    {-73.07f, -22.93f, 35.0f,  50.0f,  0.0f, 47.0f}, // west bridge, south legs
    {-73.07f, -22.93f, -50.0f, -36.0f, 0.0f, 47.0f}, // west bridge, north legs
    {774.93f, 825.07f, 35.0f,  50.0f,  0.0f, 47.0f}, // east bridge, south legs
    {774.93f, 825.07f, -50.0f, -36.0f, 0.0f, 47.0f}, // east bridge, north legs
};

constexpr int kGatherCapacity = 16384;

// ── State ────────────────────────────────────────────────────────────────────────────────────

const Spot *g_spot = nullptr;  // the town's spot
bool        g_session = false; // a session started from the spot is under way
int         g_point = -1;      // the trigger's event point

alignas(16) CCPoly g_gather[kGatherCapacity];
alignas(16) CCPoly g_polys[kGatherCapacity];

// The session's line, resolved when it starts (LineConfigSplit).
float g_above_start = 1.0f;
float g_above = 1.0f;
float g_below = kVanillaDistp;
bool  g_distp_scaled = false;
float g_rod_rest_front = 0.0f;
bool  g_wound_up = false;
bool  g_paying_out = false;
bool  g_wall_latch = false;
float g_last_rest = kNaN;

// Norune's message files, for the menu text.
std::vector<std::uint8_t> g_norune_event;
std::vector<std::uint8_t> g_norune_talk;
bool                      g_norune_tried = false;

// The sign: Muska Lacka's kanban model and its e01b24 picture.
struct Sign {
    std::vector<u_long128> mds;
    std::vector<u_long128> arena;
    std::vector<u_long128> image;
    CDataAlloc2<1>         alloc;
    CFrame                *frame = nullptr;
    bool                   tried = false;
    bool                   entered = false;
};

Sign g_sign;
int  g_last_mode = -1;

// ── Logging ──────────────────────────────────────────────────────────────────────────────────

void Log(std::string_view line) {
    std::printf("[Fishing] %.*s\n", static_cast<int>(line.size()), line.data());
    std::error_code       error;
    std::filesystem::path dir = PathsSaveRoot() / "logs";
    std::filesystem::create_directories(dir, error);
    std::ofstream out(dir / "town.txt", std::ios::app);
    out << "[Fishing] " << line << '\n';
}

// ── Helpers ──────────────────────────────────────────────────────────────────────────────────

// Whether the spot's own town is the one loaded (not a building in it).
bool Here() {
    return g_spot != nullptr && MapNo == g_spot->map_no && std::string_view(EditMapName) == g_spot->map_name;
}

bool IsQueens() {
    return g_spot != nullptr && g_spot->map_no == kMapQueens;
}

float QueensWater() {
    return CanalLevel();
}

bool QueensLowTide() {
    return QueensWater() < kQueensLowTide;
}

float SpotWater() {
    if (g_spot == nullptr) {
        return 0.0f;
    }
    return std::isnan(g_spot->water) ? QueensWater() : g_spot->water;
}

// The rest length below the float that rests the hook at `depth` (CustomFishingSpot.BelowForDepth).
float BelowForDepth(float depth) {
    return std::max((depth - kHookBodyDrop) / 5.0f, 0.2f);
}

void ResolveLine() {
    g_above_start = 1.0f;
    g_above = 1.0f;
    g_below = kVanillaDistp;
    if (g_spot == nullptr) {
        return;
    }
    if (IsQueens()) {
        // Low tide: a near-vanilla cast onto shallow water; otherwise the long cast down from the
        // bank onto deep water, with a vanilla hang.
        if (QueensLowTide()) {
            g_above_start = kShortLineStart;
            g_below = BelowForDepth(kQueensFishDepthLow);
        } else {
            g_above_start = kShortLineStart;
            g_above = kExtendedCastAbove;
        }
        return;
    }
    g_below = BelowForDepth(g_spot->fish_depth);
    if (g_spot->long_cast) {
        g_above_start = kShortLineStart;
        g_above = kExtendedCastAbove;
    }
}

RS_STACKDATA I(int v) {
    RS_STACKDATA s{};
    s.type = RS_INT;
    s.i = v;
    return s;
}

RS_STACKDATA F(float v) {
    RS_STACKDATA s{};
    s.type = RS_FLOAT;
    s.f = v;
    return s;
}

RS_STACKDATA S(char *v) {
    RS_STACKDATA s{};
    s.type = RS_STR;
    s.s = v;
    return s;
}

RS_STACKDATA P(RS_STACKDATA *v) {
    RS_STACKDATA s{};
    s.type = RS_PTR;
    s.p = v;
    return s;
}

// Calls script command `id` with the arguments, as an EXT call would.
int Ext(int id, std::initializer_list<RS_STACKDATA> args = {}) {
    if (EdEventScript.ext_func_table == nullptr || id < 0 || id >= EdEventScript.ext_func_num || EdEventScript.ext_func_table[id] == nullptr) {
        Log(std::format("script command {} not found", id));
        return 0;
    }
    RS_STACKDATA stack[12] = {};
    int          n = 0;
    for (const RS_STACKDATA &a : args) {
        if (n < 12) {
            stack[n++] = a;
        }
    }
    return EdEventScript.ext_func_table[id](stack, n);
}

short *FindMessage(std::vector<std::uint8_t> &file, int line) {
    if (file.size() < 4) {
        return nullptr;
    }
    auto      *words = reinterpret_cast<short *>(file.data());
    const auto total = file.size() / 2;
    const int  count = words[0];
    if (count <= 0 || static_cast<std::size_t>(1 + count * 2) >= total) {
        return nullptr;
    }
    short *body = &words[1];
    for (int i = 0; i < count; i++) {
        if (line == body[i * 2 + 1]) {
            const std::size_t at = 1 + static_cast<std::size_t>(count) + static_cast<std::size_t>(static_cast<unsigned short>(body[i * 2 + 2]));
            return at < total ? &words[at] : nullptr;
        }
    }
    return nullptr;
}

void LoadNoruneText() {
    if (g_norune_tried) {
        return;
    }
    g_norune_tried = true;
    const std::string event_path = std::format("gedit/e01/e01_{}.mes", LanguageCode);
    const std::string language = LanguageCode > LANG_JAPANESE ? "_" + std::to_string(LanguageCode) : "";
    const std::string talk_path = "gedit/e01/e01talk" + language + ".mes";
    const bool        event_ok = dc::data::DataReadReadFile(event_path, g_norune_event);
    const bool        talk_ok = dc::data::DataReadReadFile(talk_path, g_norune_talk);
    Log(std::format("Norune's fishing text: {} {}, {} {}", event_path, event_ok ? "read" : "NOT READ", talk_path, talk_ok ? "read" : "NOT READ"));
    for (int line : {kMesEntryMenu, kMesNoRod, kMesQuitMenu}) {
        if (FindMessage(g_norune_event, line) == nullptr) {
            Log(std::format("Norune's event message {} not found", line));
        }
    }
    if (FindMessage(g_norune_talk, kMesCatch) == nullptr) {
        Log(std::format("Norune's talk message {} not found", kMesCatch));
    }
}

// ── The sign (IsoAssetCarver.CarveKanban, CarveTim2) ─────────────────────────────────────────

std::uint32_t U32(const std::vector<std::uint8_t> &b, std::size_t at) {
    std::uint32_t v = 0;
    if (at + 4 <= b.size()) {
        std::memcpy(&v, &b[at], 4);
    }
    return v;
}

void PutU32(std::vector<std::uint8_t> &b, std::size_t at, std::uint32_t v) {
    if (at + 4 <= b.size()) {
        std::memcpy(&b[at], &v, 4);
    }
}

void PutF32(std::vector<std::uint8_t> &b, std::size_t at, float v) {
    if (at + 4 <= b.size()) {
        std::memcpy(&b[at], &v, 4);
    }
}

// Muska Lacka's sign as a one-node MDS: its node with the mesh right after, the node made the root
// with an identity matrix at the origin (BuildInjectedScene's bakeIdentity).
std::vector<std::uint8_t> CarveKanban(const std::vector<std::uint8_t> &scene, const char **why) {
    static constexpr char kName[] = "kanban";
    std::size_t           ki = std::string::npos;
    for (std::size_t i = 0; i + sizeof(kName) <= scene.size(); i++) {
        if (std::memcmp(&scene[i], kName, sizeof(kName)) == 0) {
            ki = i;
            break;
        }
    }
    if (ki == std::string::npos || ki < 8) {
        *why = "no kanban node in gedit/e04/scene.scn";
        return {};
    }
    std::size_t mds = std::string::npos;
    for (std::size_t i = ki - 8 + 1; i-- > 0;) {
        if (std::memcmp(&scene[i], "MDS\0", 4) == 0) {
            mds = i;
            break;
        }
    }
    if (mds == std::string::npos) {
        *why = "no MDS block before the kanban node";
        return {};
    }
    const std::uint32_t table = U32(scene, mds + 0xC);
    const std::uint32_t count = U32(scene, mds + 8);
    std::size_t         node = std::string::npos;
    for (std::uint32_t i = 0; i < count && i < 4096; i++) {
        const std::size_t at = mds + table + static_cast<std::size_t>(i) * 0x70;
        if (at + 0x70 > scene.size()) {
            break;
        }
        const char *name = reinterpret_cast<const char *>(&scene[at + 8]);
        if (std::string_view(name, strnlen(name, 0x20)) == kName) {
            node = at;
            break;
        }
    }
    if (node == std::string::npos) {
        *why = "the kanban node is not in its MDS block's table";
        return {};
    }
    const std::size_t   mdt = mds + U32(scene, node + 0x28);
    const std::uint32_t mdt_size = U32(scene, mdt + 8);
    if (mdt + 4 > scene.size() || std::memcmp(&scene[mdt], "MDT", 3) != 0 || mdt_size == 0 || mdt + mdt_size > scene.size()) {
        *why = "the kanban mesh is not where its node says";
        return {};
    }
    std::vector<std::uint8_t> out(0x10 + 0x70 + mdt_size, 0);
    std::memcpy(out.data(), "MDS\0", 4);
    PutU32(out, 4, U32(scene, mds + 4));
    PutU32(out, 8, 1);
    PutU32(out, 0xC, 0x10);
    std::memcpy(&out[0x10], &scene[node], 0x70);
    PutU32(out, 0x10 + 0x28, 0x80);
    PutU32(out, 0x10 + 0x2C, 0xFFFFFFFFu);
    constexpr std::size_t kMatrix = 0x10 + 0x30;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            PutF32(out, kMatrix + static_cast<std::size_t>(r * 4 + c) * 4, r == c ? 1.0f : 0.0f);
        }
    }
    for (int k = 0; k < 3; k++) {
        PutF32(out, kMatrix + static_cast<std::size_t>(12 + k) * 4, 0.0f);
    }
    std::memcpy(&out[0x80], &scene[mdt], mdt_size);
    return out;
}

// The e01b24 picture out of whichever of the pack's banks holds it, as a one-picture IMG.
bool KeepPicture(std::vector<std::uint8_t> &pak, std::string_view picture, std::vector<u_long128> &image) {
    for (int index = 0; index < 512; index++) {
        char *entry_name = nullptr;
        int   size = 0;
        auto *bank = reinterpret_cast<std::uint8_t *>(GetPackFile(reinterpret_cast<u_int *>(pak.data()), index, &entry_name, &size));
        if (bank == nullptr) {
            break;
        }
        if (size < static_cast<int>(sizeof(IMG_head))) {
            continue;
        }
        const auto *head = reinterpret_cast<const IMG_head *>(bank);
        const auto *entries = reinterpret_cast<const IMG_entry *>(head + 1);
        const u_int count = head->pictures;
        if (count == 0 || count > 1024 || sizeof(IMG_head) + count * sizeof(IMG_entry) > static_cast<std::size_t>(size)) {
            continue;
        }
        for (u_int i = 0; i < count; i++) {
            if (std::string_view(entries[i].name, strnlen(entries[i].name, sizeof(entries[i].name))) != picture) {
                continue;
            }
            std::size_t end = static_cast<std::size_t>(size);
            for (u_int j = 0; j < count; j++) {
                if (entries[j].offset > entries[i].offset && entries[j].offset < end) {
                    end = entries[j].offset;
                }
            }
            if (entries[i].offset >= end) {
                return false;
            }
            constexpr std::size_t kHead = sizeof(IMG_head) + sizeof(IMG_entry);
            const std::size_t     bytes = end - entries[i].offset;
            image.assign((kHead + bytes + 15) / 16, u_long128{});
            auto     *out = reinterpret_cast<std::uint8_t *>(image.data());
            IMG_head  one_head = *head;
            IMG_entry one = entries[i];
            one_head.pictures = 1;
            one.offset = kHead;
            std::memcpy(out, &one_head, sizeof(one_head));
            std::memcpy(out + sizeof(IMG_head), &one, sizeof(one));
            std::memcpy(out + kHead, bank + entries[i].offset, bytes);
            return true;
        }
    }
    return false;
}

void BuildSign() {
    if (g_sign.tried) {
        return;
    }
    g_sign.tried = true;
    std::vector<std::uint8_t> scene;
    std::vector<std::uint8_t> pak;
    const char               *why = nullptr;
    if (!dc::data::DataReadReadFile("gedit/e04/scene.scn", scene) || !dc::data::DataReadReadFile("gedit/e04/img.pak", pak)) {
        why = "gedit/e04/scene.scn or img.pak not readable";
    }
    std::vector<std::uint8_t> mds;
    if (why == nullptr) {
        mds = CarveKanban(scene, &why);
    }
    if (why == nullptr && !KeepPicture(pak, "e01b24", g_sign.image)) {
        why = "e01b24 is not in gedit/e04/img.pak";
    }
    if (why == nullptr) {
        constexpr std::size_t kArena = 128 * 1024;
        g_sign.mds.assign((mds.size() + 15) / 16, u_long128{});
        std::memcpy(g_sign.mds.data(), mds.data(), mds.size());
        g_sign.arena.assign(kArena / 16, u_long128{});
        g_sign.alloc.base = reinterpret_cast<u_char *>(g_sign.arena.data());
        g_sign.alloc.used = 0;
        g_sign.alloc.limit = static_cast<int>(kArena / 16);
        g_sign.frame = LoadMDSFile(reinterpret_cast<u_int *>(g_sign.mds.data()), &g_sign.alloc, 0, nullptr, nullptr);
        if (g_sign.frame == nullptr) {
            why = "the sign model did not build";
        }
    }
    if (why != nullptr) {
        Log(std::format("fishing sign NOT LOADED: {}", why));
        g_sign.frame = nullptr;
        return;
    }
    Log(std::format("fishing sign loaded ({} byte model, {} byte picture)", mds.size(), g_sign.image.size() * 16));
}

void EnterSignTexture() {
    if (g_sign.frame == nullptr || g_sign.image.empty()) {
        return;
    }
    TexManager.DeleteTextureBlock(kSignTextureBlock);
    TexManager.EnterIMGFile(reinterpret_cast<u_char *>(g_sign.image.data()), kSignTextureBlock, 0, 0);
    g_sign.entered = true;
}

void InvalidateWorld(CFrame *frame) {
    for (; frame != nullptr; frame = frame->brother) {
        frame->world_valid = false;
        InvalidateWorld(frame->child);
    }
}

// ── The trigger ──────────────────────────────────────────────────────────────────────────────

bool PointIsOurs(int index) {
    if (EditMapInfo == nullptr || index <= 0 || index >= 0x100) {
        return false;
    }
    const ED_EVENT_POINT &p = EditMapInfo->work.events.points[index];
    return p.event_type == ED_EVENT_POINT_EVENT && p.side == kLabelEntry && p.parts_no < 0 && p.map_object == nullptr &&
           std::fabs(p.position[0] - g_spot->trig[0]) < 0.01f && std::fabs(p.position[2] - g_spot->trig[2]) < 0.01f;
}

void AddTrigger() {
    g_point = -1;
    if (g_spot == nullptr || EditMapInfo == nullptr) {
        return;
    }
    ED_EVENT_POINT *points = EditMapInfo->work.events.points;
    ED_EVENT_POINT *p = GetNewEventPoint(points, 0x100);
    if (p == nullptr) {
        Log(std::format("{}: no free event point for the fishing trigger", g_spot->name));
        return;
    }
    *p = ED_EVENT_POINT{};
    p->enabled = true;
    p->event_type = ED_EVENT_POINT_EVENT;
    p->parts_no = -1;
    p->map_object = nullptr;
    p->frame = nullptr;
    p->side = kLabelEntry;
    p->start_time = 7.0f; // start == end: always on (ConvertTime of 0 to 24)
    p->end_time = 7.0f;
    p->position[0] = g_spot->trig[0];
    p->position[1] = g_spot->trig[1];
    p->position[2] = g_spot->trig[2];
    p->position[3] = 1.0f;
    p->trigger_range[0] = 10.0f;
    p->trigger_range[1] = 10.0f;
    p->trigger_range[2] = 10.0f;
    g_point = static_cast<int>(p - points);
    EditMapInfo->event_count = std::max(EditMapInfo->event_count, g_point + 1);
}

// ── Villagers (FishingVillagers.HideForSession) ──────────────────────────────────────────────

// _CLEAR_VILLAGER_BUFF frees the villagers' memory for the fishing model and data without deleting
// them; they are taken out of the step and draw until _LOAD_VILLAGER builds them again.
void HideVillagers() {
    int hidden = 0;
    for (CNPCharacter &v : EdVillager) {
        if (v.initialized != 0 || v.frame != nullptr) {
            hidden++;
        }
        v.initialized = false;
        v.motion_no = -1;
        v.frame = nullptr;
        // The cloth list may sit in the freed memory too: pointed at the character's own, empty.
        for (CCloth *&piece : v.cloth_buf) {
            piece = nullptr;
        }
        v.cloth = v.cloth_buf;
    }
    Log(std::format("villagers hidden behind the fade ({})", hidden));
}

// ── Native events ────────────────────────────────────────────────────────────────────────────

enum class Ev {
    None,
    Entry,
    Quit,
    Bait,
};

struct Event {
    Ev           kind = Ev::None;
    int          stage = 0;
    int          wait = 0;
    int          sel = 0;
    bool         held = false;
    RS_STACKDATA out{};
    RS_STACKDATA item{};
    RS_STACKDATA pos[3]{};
    RS_STACKDATA rot[3]{};
};

Event g_ev;

constexpr int kWindow = 1;

// FishingScriptBuilder.EmitMenuBody's opening.
void MenuOpen(int message) {
    Ext(196, {I(kWindow), I(0)});
    Ext(198, {I(kWindow), F(0.0f)});
    Ext(192, {I(kWindow), I(message)});
    Ext(197, {I(kWindow), I(9)});
    Ext(195, {I(kWindow), I(0), I(0), I(0), I(0)});
    g_ev.sel = 0;
    g_ev.held = false;
    Ext(199, {I(kWindow), I(0)});
}

void MenuFinish() {
    Ext(199, {I(kWindow), I(-1)});
    Ext(197, {I(kWindow), I(0)});
    Ext(196, {I(kWindow), I(1)});
}

void MenuClose() {
    Ext(193, {I(kWindow)});
}

// One frame of the menu loop: the line chosen, -1 for Circle, -2 while choosing.
int MenuStep(int count) {
    const float ly = GamePad.GetLYf();
    if (ly > 0.5f) {
        if (!g_ev.held && g_ev.sel < count - 1) {
            g_ev.sel++;
        }
        g_ev.held = true;
    } else if (ly < -0.5f) {
        if (!g_ev.held && g_ev.sel > 0) {
            g_ev.sel--;
        }
        g_ev.held = true;
    } else {
        g_ev.held = false;
    }
    if (GamePad.Down(PAD_DOWN) != 0 && g_ev.sel < count - 1) {
        g_ev.sel++;
    }
    if (GamePad.Down(PAD_UP) != 0 && g_ev.sel > 0) {
        g_ev.sel--;
    }
    if (GamePad.Down(PAD_CROSS) != 0) {
        MenuFinish();
        return g_ev.sel;
    }
    if (GamePad.Down(PAD_CIRCLE) != 0) {
        MenuFinish();
        return -1;
    }
    Ext(199, {I(kWindow), I(g_ev.sel)});
    return -2;
}

// FishingScriptBuilder.EmitShowMessage's opening.
void MessageOpen(int message) {
    Ext(196, {I(kWindow), I(0)});
    Ext(192, {I(kWindow), I(message)});
    Ext(197, {I(kWindow), I(8)});
    Ext(195, {I(kWindow), I(0), I(0), I(0), I(0)});
    Ext(197, {I(kWindow), I(0)});
}

bool FadeDone() {
    g_ev.out = I(0);
    Ext(502, {P(&g_ev.out)});
    return g_ev.out.i != 0;
}

bool LoadBusy() {
    g_ev.out = I(0);
    Ext(34, {P(&g_ev.out)});
    return g_ev.out.i != 0;
}

void WorldCoordReset() {
    Ext(7);
}

// FishingScripts.BuildFishingBytecode, after the fade.
void StartSession() {
    const Spot &s = *g_spot;
    g_session = true;
    ResolveLine();
    const float water = SpotWater();
    Ext(998, {I(s.area), F(s.x1), F(s.z1), F(s.x2), F(s.z2), F(water), F(s.ground)});
    Ext(996, {F(s.x1), F(s.z1), F(s.x2), F(s.z2)});
    WorldCoordReset();
    Ext(137, {I(-1), F(s.stand[0]), F(s.stand[1]), F(s.stand[2])});
    Ext(138, {I(-1), F(0.0f), F(s.facing), F(0.0f)});
    Ext(997);
    Ext(500, {I(60)});
    Log(std::format("{}: fishing (area {}, water {}, fish {} under it, line above x{} to x{}, below {:.3f}, camera {})", s.name, s.area, water,
                    FishingFishDepth(), g_above_start, g_above, g_below, FishingCameraHeight()));
}

// Label 400: the "!" by the sign, X for the entry menu (Fish / Exchange FP / Fishing log / Quit).
bool EntryStep() {
    switch (g_ev.stage) {
        case 0:
            Ext(10);
            if (GamePad.Down(PAD_CROSS) == 0) {
                return false;
            }
            Ext(133, {I(-1), I(0)});
            g_ev.wait = 8;
            g_ev.stage = 1;
            return true;
        case 1:
            if (--g_ev.wait > 0) {
                return true;
            }
            MenuOpen(kMesEntryMenu);
            g_ev.stage = 2;
            return true;
        case 2: {
            const int choice = MenuStep(4);
            if (choice == -2) {
                return true;
            }
            if (choice == 0) {
                g_ev.out = I(-1);
                Ext(707, {I(kFishingRod), P(&g_ev.out)});
                if (g_ev.out.i < 0) {
                    MessageOpen(kMesNoRod);
                    g_ev.stage = 3;
                    return true;
                }
                MenuClose();
                Ext(501, {I(30)});
                g_ev.stage = 4;
                return true;
            }
            MenuClose();
            if (choice == 1) {
                Ext(24);
                g_ev.stage = 9;
                return true;
            }
            if (choice == 2) {
                Ext(26);
                g_ev.stage = 9;
                return true;
            }
            return false;
        }
        case 3:
            if (GamePad.Down(PAD_CROSS) == 0 && GamePad.Down(PAD_CIRCLE) == 0) {
                return true;
            }
            MenuClose();
            return false;
        case 4:
            if (!FadeDone()) {
                return true;
            }
            Ext(38);
            Ext(39);
            HideVillagers();
            Ext(999, {S(kFishingModel), S(kFishingModelCfg), I(1)});
            g_ev.stage = 5;
            return true;
        case 5:
            StartSession();
            return false;
        default:
            return false;
    }
}

// Label 133: Circle while fishing, Continue fishing / Quit fishing.
bool QuitStep() {
    switch (g_ev.stage) {
        case 0:
        case 1:
            g_ev.stage++;
            return true;
        case 2:
            Ext(133, {I(-1), I(0)});
            MenuOpen(kMesQuitMenu);
            g_ev.stage = 3;
            return true;
        case 3: {
            const int choice = MenuStep(2);
            if (choice == -2) {
                return true;
            }
            MenuClose();
            if (choice != 1) {
                Ext(3, {I(ED_EVENT_RETURN_FISHING)});
                return false;
            }
            Ext(501, {I(30)});
            g_ev.stage = 4;
            return true;
        }
        case 4:
            if (!FadeDone()) {
                return true;
            }
            // Put the ordinary Toan back where the player is (Norune's exit does this too: loading
            // the model resets its position).
            WorldCoordReset();
            for (int k = 0; k < 3; k++) {
                g_ev.pos[k] = F(0.0f);
                g_ev.rot[k] = F(0.0f);
            }
            Ext(131, {I(-1), P(&g_ev.pos[0]), P(&g_ev.pos[1]), P(&g_ev.pos[2])});
            Ext(139, {I(-1), P(&g_ev.rot[0]), P(&g_ev.rot[1]), P(&g_ev.rot[2])});
            Ext(999, {S(kNormalModel), S(kNormalModelCfg), I(0)});
            WorldCoordReset();
            Ext(137, {I(-1), F(g_ev.pos[0].f), F(g_ev.pos[1].f), F(g_ev.pos[2].f)});
            Ext(138, {I(-1), F(g_ev.rot[0].f), F(g_ev.rot[1].f), F(g_ev.rot[2].f)});
            Ext(995);
            Ext(57);
            g_ev.stage = 5;
            return true;
        case 5:
            if (LoadBusy()) {
                return true;
            }
            Ext(500, {I(60)});
            g_session = false;
            Log(std::format("{}: fishing over", g_spot != nullptr ? g_spot->name : "?"));
            return false;
        default:
            return false;
    }
}

// Label 134: Square while fishing, the bait picker, then the chosen bait on the hook.
bool BaitStep() {
    switch (g_ev.stage) {
        case 0:
            g_ev.stage = 1;
            return true;
        case 1:
            g_ev.item = I(0);
            Ext(25, {P(&g_ev.item)});
            g_ev.stage = 2;
            return true;
        case 2:
            if (g_ev.item.i <= 0) {
                Ext(997);
                return false;
            }
            Ext(49, {I(g_ev.item.i)});
            g_ev.stage = 3;
            return true;
        case 3:
            if (LoadBusy()) {
                return true;
            }
            Ext(39);
            Ext(44, {I(0), I(0)});
            Ext(50, {I(0)});
            g_ev.stage = 4;
            return true;
        case 4:
            Ext(994, {I(g_ev.item.i)});
            Ext(997);
            return false;
        default:
            return false;
    }
}

bool RunStage() {
    switch (g_ev.kind) {
        case Ev::Entry:
            return EntryStep();
        case Ev::Quit:
            return QuitStep();
        case Ev::Bait:
            return BaitStep();
        default:
            return false;
    }
}

// ── The cast (FishingCastPayout) and the Queens bridges (camera_norm_side.s) ────────────────

bool SessionLive() {
    return g_session && g_spot != nullptr && GameMode == ED_MODE_FISHING;
}

float Facing() {
    if (Chara == nullptr) {
        return g_spot != nullptr ? g_spot->facing : 0.0f;
    }
    sceVu0FVECTOR rotation;
    Chara->GetRotation(rotation);
    return rotation[1];
}

float FrontDist(const float *p) {
    if (Chara == nullptr) {
        return 0.0f;
    }
    sceVu0FVECTOR at;
    Chara->GetPosition(at);
    const float f = Facing();
    return (p[0] - at[0]) * std::sin(f) + (p[2] - at[2]) * std::cos(f);
}

float SlungDist() {
    const float dx = ukip[0][0] - point[0][0];
    const float dy = ukip[0][1] - point[0][1];
    const float dz = ukip[0][2] - point[0][2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

void AmplifyFlight(float f) {
    for (auto &v : ukiv) {
        v[0] *= f;
        v[2] *= f;
    }
    for (auto &v : hookv) {
        v[0] *= f;
        v[2] *= f;
    }
}

void RestoreLine() {
    if (g_distp_scaled) {
        distp = kVanillaDistp;
        g_distp_scaled = false;
    }
}

// One point of the clamp pass: the latched canal walls, then the bridge boxes, pos and old both
// (a stop dead, as Expanded writes them).
void ClampPoint(float *pos, float *old, bool walls, bool fast_only) {
    if (fast_only) {
        const float step = std::fabs(pos[2] - old[2]) + std::fabs(pos[0] - old[0]);
        if (!(0.25f < step)) {
            return;
        }
    }
    if (walls) {
        if (47.0f < pos[2]) {
            pos[2] = old[2] = 47.0f;
        }
        if (pos[2] < -47.0f) {
            pos[2] = old[2] = -47.0f;
        }
    }
    for (const auto &b : kBridgeBoxes) {
        const float x = pos[0];
        const float y = pos[1];
        const float z = pos[2];
        if (x < b[0] || b[1] < x || z < b[2] || b[3] < z || y < b[4] || b[5] < y) {
            continue;
        }
        // Out through the face it came in by, else the nearest.
        if (old[2] < b[2]) {
            pos[2] = old[2] = b[2];
        } else if (b[3] < old[2]) {
            pos[2] = old[2] = b[3];
        } else if (old[0] < b[0]) {
            pos[0] = old[0] = b[0];
        } else if (b[1] < old[0]) {
            pos[0] = old[0] = b[1];
        } else {
            const float px = std::min(x - b[0], b[1] - x);
            const float pz = std::min(z - b[2], b[3] - z);
            if (pz < px) {
                pos[2] = old[2] = (z - b[2] < b[3] - z) ? b[2] : b[3];
            } else {
                pos[0] = old[0] = (x - b[0] < b[1] - x) ? b[0] : b[1];
            }
        }
        return;
    }
}

// ── The sign's collision ─────────────────────────────────────────────────────────────────────

void PushOffSign() {
    if (g_spot == nullptr || !g_spot->sign_solid || Chara == nullptr || (GameMode != ED_MODE_WALK && GameMode != ED_MODE_FISHING)) {
        return;
    }
    sceVu0FVECTOR p;
    Chara->GetPosition(p);
    if (p[1] < g_spot->sign[1] - 2.0f || p[1] > g_spot->sign[1] + kSignBoxY) {
        return;
    }
    const float yaw = g_spot->sign_yaw * kPi / 180.0f;
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    const float dx = p[0] - g_spot->sign[0];
    const float dz = p[2] - g_spot->sign[2];
    // world = lx * (c, -s) + lz * (s, c), in x and z
    float       lx = dx * c - dz * s;
    float       lz = dx * s + dz * c;
    const float x0 = -kSignBoxX - kPlayerRadius;
    const float x1 = kSignBoxX + kPlayerRadius;
    const float z0 = kSignBoxZ0 - kPlayerRadius;
    const float z1 = kSignBoxZ1 + kPlayerRadius;
    if (lx <= x0 || lx >= x1 || lz <= z0 || lz >= z1) {
        return;
    }
    const float push[4] = {lx - x0, x1 - lx, lz - z0, z1 - lz};
    const int   side = static_cast<int>(std::min_element(push, push + 4) - push);
    switch (side) {
        case 0:
            lx = x0;
            break;
        case 1:
            lx = x1;
            break;
        case 2:
            lz = z0;
            break;
        default:
            lz = z1;
            break;
    }
    p[0] = g_spot->sign[0] + lx * c + lz * s;
    p[2] = g_spot->sign[2] - lx * s + lz * c;
    Chara->SetPosition(p);
}

} // namespace

// ── Public ───────────────────────────────────────────────────────────────────────────────────

void FishingSpotsMapLoaded() {
    g_spot = nullptr;
    g_session = false;
    g_ev = Event{};
    g_point = -1;
    g_wall_latch = false;
    g_paying_out = false;
    g_sign.entered = false;
    RestoreLine();
    g_below = kVanillaDistp;
    if (!std::isnan(g_last_rest)) {
        TownCameraSetRestHeight(kNaN);
        g_last_rest = kNaN;
    }
    for (const Spot &s : kSpots) {
        if (s.map_no == MapNo && std::string_view(EditMapName) == s.map_name) {
            g_spot = &s;
        }
    }
    if (g_spot == nullptr) {
        return;
    }
    LoadNoruneText();
    AddTrigger();
    BuildSign();
    // The picture goes in on the first frame drawn, once the town's own textures are in.
    g_last_mode = GameMode;
    Log(std::format("{}: fishing spot ready (trigger point {}, sign {}, {} fish walls)", g_spot->name, g_point,
                    g_sign.frame != nullptr ? "drawn" : "missing", TownFishingWalls(EditMapName).size()));
}

void FishingSpotsStep() {
    if (!Here()) {
        return;
    }
    if (!PointIsOurs(g_point)) {
        AddTrigger();
        if (g_point >= 0) {
            Log(std::format("{}: fishing trigger put back (point {})", g_spot->name, g_point));
        }
    }
    // The town's textures are loaded again across a time change.
    if (g_last_mode == ED_MODE_TIME_CHANGE && GameMode != ED_MODE_TIME_CHANGE) {
        EnterSignTexture();
    }
    g_last_mode = GameMode;

    if (g_session && GameMode == ED_MODE_WALK && !FishingEventActive()) {
        g_session = false;
        Log(std::format("{}: back to walking", g_spot->name));
    }
    if (!g_session) {
        RestoreLine();
    }

    const float rest = SessionLive() ? FishingCameraHeight() : kNaN;
    if (!(std::isnan(rest) && std::isnan(g_last_rest)) && !(rest == g_last_rest)) {
        TownCameraSetRestHeight(rest);
        g_last_rest = rest;
    }

    PushOffSign();
}

void FishingSpotsDraw() {
    if (!Here() || g_sign.frame == nullptr) {
        return;
    }
    if (!g_sign.entered) {
        EnterSignTexture();
    }
    CFrame       *root = g_sign.frame;
    const float   yaw = g_spot->sign_yaw * kPi / 180.0f;
    const float   c = std::cos(yaw);
    const float   s = std::sin(yaw);
    sceVu0FMATRIX place = {};
    place[0][0] = c;
    place[0][2] = -s;
    place[1][1] = 1.0f;
    place[2][0] = s;
    place[2][2] = c;
    place[3][0] = g_spot->sign[0];
    place[3][1] = g_spot->sign[1];
    place[3][2] = g_spot->sign[2];
    place[3][3] = 1.0f;
    root->parent = nullptr;
    root->reference = 0;
    root->srt = 0;
    std::memcpy(root->local, place, sizeof(place));
    InvalidateWorld(root);
    TexManager.ReloadTexture(Vif1Packet, kSignTextureBlock);
    MGDraw(root);
}

bool FishingEventOwns(int no, const void *program, bool has_label) {
    if (!Here() || has_label || program == nullptr || program != EdEventData) {
        return false;
    }
    return no == kLabelEntry || no == kLabelQuit || no == kLabelBait;
}

bool FishingEventStart(int no) {
    g_ev = Event{};
    g_ev.kind = no == kLabelEntry ? Ev::Entry : no == kLabelQuit ? Ev::Quit
                                                                 : Ev::Bait;
    const bool running = RunStage();
    if (!running) {
        g_ev.kind = Ev::None;
    }
    return running;
}

bool FishingEventActive() {
    return g_ev.kind != Ev::None;
}

bool FishingEventStep() {
    if (g_ev.kind == Ev::None) {
        return false;
    }
    const bool running = RunStage();
    if (!running) {
        g_ev.kind = Ev::None;
    }
    return running;
}

void FishingEventCancel() {
    g_ev.kind = Ev::None;
}

short *FishingSpotText(ClsMes *mes, int line) {
    if (!Here() || mes == nullptr) {
        return nullptr;
    }
    if (line == kMesEntryMenu || line == kMesNoRod || line == kMesQuitMenu) {
        for (ClsMes *window : EdEventInfo.messages) {
            if (window == mes) {
                return FindMessage(g_norune_event, line);
            }
        }
        return nullptr;
    }
    if (line == kMesCatch && mes == &EditMes1) {
        return FindMessage(g_norune_talk, line);
    }
    return nullptr;
}

CCPoly *FishingGatherBuffer() {
    return g_gather;
}

CCPoly *FishingPolyBuffer() {
    return g_polys;
}

int FishingPolyCapacity() {
    return kGatherCapacity;
}

int FishingSpotPolys(CCPoly *polys, int count, int capacity) {
    if (!g_session || g_spot == nullptr || polys == nullptr) {
        return count;
    }
    if (g_spot->map_no == kMapBrownboo) {
        int keep = 0;
        int tops = 0;
        for (int i = 0; i < count; i++) {
            const CCPoly &q = polys[i];
            bool          top = std::min({q.vertex[0][1], q.vertex[1][1], q.vertex[2][1]}) >= kLadderTopMinY;
            if (top) {
                const float cx = (q.vertex[0][0] + q.vertex[1][0] + q.vertex[2][0]) / 3.0f;
                const float cz = (q.vertex[0][2] + q.vertex[1][2] + q.vertex[2][2]) / 3.0f;
                top = false;
                for (const auto &l : kBrownbooLadders) {
                    const float dx = cx - l[0];
                    const float dz = cz - l[1];
                    top = top || dx * dx + dz * dz < kLadderRadius * kLadderRadius;
                }
            }
            if (top) {
                tops++;
                continue;
            }
            if (keep != i) {
                polys[keep] = polys[i];
            }
            keep++;
        }
        Log(std::format("{}: {} ladder-top floors dropped from the fishing polygons, {} -> {}", g_spot->name, tops, count, keep));
        count = keep;
    }
    const auto &walls = TownFishingWalls(EditMapName);
    if (walls.empty()) {
        Log(std::format("{}: {} fishing polygons", g_spot->name, count));
        return count;
    }
    if (count + static_cast<int>(walls.size()) > capacity) {
        Log(std::format("{}: {} + {} fish walls would not fit in {}, left out", g_spot->name, count, walls.size(), capacity));
        return count;
    }
    const CCPoly template_poly = count > 0 ? polys[0] : CCPoly{};
    int          added = 0;
    for (const auto &w : walls) {
        const float ux = w[3] - w[0];
        const float uy = w[4] - w[1];
        const float uz = w[5] - w[2];
        const float vx = w[6] - w[0];
        const float vy = w[7] - w[1];
        const float vz = w[8] - w[2];
        float       nx = uy * vz - uz * vy;
        float       ny = uz * vx - ux * vz;
        float       nz = ux * vy - uy * vx;
        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len < 1e-6f) {
            continue;
        }
        nx /= len;
        ny /= len;
        nz /= len;
        CCPoly &q = polys[count + added];
        q = template_poly;
        for (int v = 0; v < 3; v++) {
            q.vertex[v][0] = w[v * 3 + 0];
            q.vertex[v][1] = w[v * 3 + 1];
            q.vertex[v][2] = w[v * 3 + 2];
            q.vertex[v][3] = 1.0f;
        }
        q.normal[0] = nx;
        q.normal[1] = ny;
        q.normal[2] = nz;
        added++;
    }
    Log(std::format("{}: {} fish walls added to the fishing polygons, {} -> {}", g_spot->name, added, count, count + added));
    return count + added;
}

float FishingFishDepth() {
    if (!g_session || g_spot == nullptr) {
        return kVanillaFishDepth;
    }
    if (IsQueens()) {
        return QueensLowTide() ? kQueensFishDepthLow : kVanillaFishDepth;
    }
    return g_spot->fish_depth;
}

float FishingCameraHeight() {
    if (!g_session || g_spot == nullptr) {
        return kVanillaCamHeight;
    }
    float h = g_spot->camera_height;
    if (IsQueens()) {
        h = std::max(kQueensCamMin, std::min(h, kQueensWallTop - kQueensWallClear - QueensWater()));
    }
    return h;
}

float FishLineBelow() {
    return g_session ? g_below : distp;
}

void FishingLineBeforeStep() {
    if (!SessionLive()) {
        RestoreLine();
        return;
    }
    const float start = kVanillaDistp * g_above_start;
    const float target = kVanillaDistp * g_above;
    float       cur = distp;
    const int   cf = chara_fishing;
    if (cf < ED_FISHING_CASTING) {
        g_rod_rest_front = FrontDist(point[0]);
        g_wound_up = false;
    }
    const float rod_forward = FrontDist(point[0]) - g_rod_rest_front;
    if (cf >= ED_FISHING_CASTING && rod_forward < kCastWindupThresh) {
        g_wound_up = true;
    }
    if (cf < ED_FISHING_CASTING || cur > target) {
        cur = cf < ED_FISHING_CASTING ? start : target;
    } else if (cur > start + 0.01f && SlungDist() < kCastRetractDist) {
        cur = start;
    } else if (cur < target && ((g_wound_up && rod_forward > kCastRodTipFront) || cur > start + 0.01f)) {
        cur = std::min(cur + kCastPayoutRate, target);
        AmplifyFlight(kCastCarryFactor);
    }
    const bool paying = cur > start + 0.01f && cur < target;
    if (paying != g_paying_out) {
        std::printf("[Fishing] cast pay-out %s (line %.2f)\n", paying ? "starts" : "ends", cur);
        g_paying_out = paying;
    }
    distp = cur;
    g_distp_scaled = true;
}

void FishingLineAfterStep() {
    if (!SessionLive() || !IsQueens()) {
        return;
    }
    const int cf = chara_fishing;
    if (cf != ED_FISHING_CASTING && cf != ED_FISHING_WAIT_BITE) {
        // The stance latch: the canal walls stop a cast only from a low stance inside the canal (the
        // canal floor, at low tide); casts down from the top never meet them.
        g_wall_latch = std::fabs(point[18][2]) < 60.0f && point[18][1] < 45.0f;
        return;
    }
    const bool fast_only = cf == ED_FISHING_WAIT_BITE;
    for (int i = 18; i < 24; i++) {
        ClampPoint(point[i], old_p[i], g_wall_latch, fast_only);
    }
    for (int i = 0; i < 4; i++) {
        ClampPoint(ukip[i], ukiop[i], g_wall_latch, fast_only);
    }
    for (int i = 0; i < 3; i++) {
        ClampPoint(hookp[i], hookop[i], g_wall_latch, fast_only);
    }
}

bool FishingUkiDragged(const float *uki) {
    if (!SessionLive() || !IsQueens() || chara_fishing != ED_FISHING_WAIT_BITE || uki == nullptr) {
        return false;
    }
    if (std::fabs(uki[2]) > 49.5f) {
        return true;
    }
    constexpr float kInset = 1.5f;
    for (const auto &b : kBridgeBoxes) {
        if (uki[0] < b[0] + kInset || b[1] - kInset < uki[0] || uki[2] < b[2] + kInset || b[3] - kInset < uki[2] || uki[1] < b[4] || b[5] < uki[1]) {
            continue;
        }
        return true;
    }
    // The line through a bridge: the rod up on a deck, the float under that bridge.
    if (point[0][1] > 50.0f) {
        for (int row : {0, 2}) {
            const float xa = kBridgeBoxes[row][0];
            const float xb = kBridgeBoxes[row][1];
            if (point[0][0] < xa || xb < point[0][0]) {
                continue;
            }
            return xa <= uki[0] && uki[0] < xb && uki[1] < 50.0f;
        }
    }
    return false;
}

bool FishingSkipUkiLift(float floor_y) {
    return g_session && IsQueens() && floor_y > point[18][1] + 2.0f;
}

} // namespace dc::game::expanded
