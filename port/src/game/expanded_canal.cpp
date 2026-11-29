#include "expanded_canal.hpp"
#include "mathconst.h"

#include <libvu0.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "camerafollow.hpp"
#include "character.hpp"
#include "edit.hpp"
#include "editground.hpp"
#include "editloop.hpp"
#include "editloop3.hpp"
#include "editmapscript.hpp"
#include "effectmacro.hpp"
#include "framevu1.hpp"
#include "gamemode.hpp"
#include "main.hpp"
#include "mapparts.hpp"
#include "mglib.hpp"
#include "platform/paths.hpp"
#include "savedata.hpp"
#include "texture.hpp"

/* Ported from Dark Cloud Expanded's QueensCanal/CanalTide.cs, CanalEvict.cs, CanalWading.cs,
 * CanalWaterEffects.cs and QueensCanalMist.cs, BSD 2-Clause, Copyright (c) 2023, Gundorada Workshop;
 * the full notice is in expanded_town_map_data.cpp. Expanded drives these from a trainer reading the
 * emulator's memory and from MIPS stubs; here they run in the game's own loop, so the polling,
 * mailboxes and stale-pointer guards it needed are gone. The ladder, its tide gate and the ripple
 * rings come with the fishing signs in map zip 6. */

namespace dc::game::expanded {

namespace {

constexpr int kQueens = 2;
constexpr int kEastHarbor = 19;

// Tide levels (TargetY): morning 8 (canal floor exposed), afternoon and night 31 (vanilla is about
// 30), dusk 52 (the arch crown's underside is 60).
constexpr float kLowTideThreshold = 10.0f;
constexpr float kMizuBaselineY = 30.0f;  // mizu__a01's vertices sit at 30 with the node at 0
constexpr float kRefractionLift = 1.0f;  // the refraction plane just above the mesh, so they don't Z-fight
constexpr float kFadeSnapAlpha = 100.0f; // of 128: the tide jumps while the screen is this dark
constexpr int   kFadeGraceFrames = 180;  // no fade within 3 s: jump anyway

// Tide evict (CanalEvict): caught = below the incoming waterline and in the canal's Z band.
constexpr float kCanalBankY = 31.0f;
constexpr float kCanalZPad = 60.0f;
constexpr int   kEvictArmHold = 60; // a second of flicker tolerance, not a "was recently in" window
constexpr int   kFlagTtl = 900;     // 15 s for a fully black fade to take the warp

// The Sunken Ship dock in East Harbor (SignPlacements.DockSpawnPosition).
constexpr float kDockX = -1311.0f, kDockY = 7.0f, kDockZ = 875.7f, kDockFacing = 0.0f;
constexpr int   kDockTimeout = 1800;

// Waterfall spray (QueensCanalMist): one entry per waterfall mouth, Y at the live tide level.
constexpr float kSprayLean = 0.35f;
constexpr float kSprayVzDebias = 0.5f; // EffectWaterSpray bakes a -0.5 vz into every particle
constexpr float kSprayUp = -0.7f;
constexpr float kSprayUpTaki = -0.5f;
constexpr int   kSprayPeriod = 15;

struct Waterfall {
    float xc, zc, span_x, span_z;
    int   n;
    float lean_x, lean_z, up;
};

constexpr Waterfall kWaterfalls[] = {
    {198.0f,  -27.0f, 8.0f, 0.0f,  1,  0.0f,        kSprayLean,  kSprayUp    },
    {198.0f,  27.0f,  8.0f, 0.0f,  1,  0.0f,        -kSprayLean, kSprayUp    },
    {601.0f,  -27.0f, 8.0f, 0.0f,  1,  0.0f,        kSprayLean,  kSprayUp    },
    {601.0f,  27.0f,  8.0f, 0.0f,  1,  0.0f,        -kSprayLean, kSprayUp    },
    {1100.0f, -27.0f, 8.0f, 0.0f,  1,  0.0f,        kSprayLean,  kSprayUp    },
    {1100.0f, 27.0f,  8.0f, 0.0f,  1,  0.0f,        -kSprayLean, kSprayUp    },
    {1262.0f, 2.0f,   0.0f, 50.0f, 10, -kSprayLean, 0.0f,        kSprayUpTaki},
};

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

struct MizuFrame {
    CFrame *frame;
    float   found_y; // the node's translation Y when found (vanilla is 0), for the log
};

struct CanalState {
    bool                   fresh = true; // a town just loaded: the tide may jump under its black screen
    float                  shown = kNaN;
    float                  prev_target = kNaN;
    int                    pending_frames = 0;
    std::vector<MizuFrame> mizu;
    bool                   mizu_searched = false;
    int                    body = -1;
    bool                   body_searched = false;
    int                    retry_frames = 0; // frames until a missed search runs again
    int                    retries = 0;
    int                    evict_arm = 0;
    int                    flag_ttl = 0;
    bool                   evict_flag = false;
    bool                   wading = false;
};

CanalState g_canal;
int        g_last_body = -1;     // the slot last pinned, kept across a reload
float      g_last_pinned = kNaN; // and the height it was pinned to
bool       g_dock_pending = false;
int        g_dock_age = 0;

void Log(std::string_view line) {
    std::printf("[Canal] %.*s\n", static_cast<int>(line.size()), line.data());
    std::error_code       error;
    std::filesystem::path dir = PathsSaveRoot() / "logs";
    std::filesystem::create_directories(dir, error);
    std::ofstream out(dir / "town.txt", std::ios::app);
    out << "[Canal] " << line << '\n';
}

float TargetLevel() {
    if (SaveData == nullptr) {
        return 31.0f;
    }
    switch (EdGetTime(SaveData->GetNowTime())) {
        case ED_TIME_MORNING:
            return 8.0f;
        case ED_TIME_EVENING:
            return 52.0f;
        default:
            return 31.0f; // afternoon and night
    }
}

float FadeAlpha() {
    float colour[4];
    EdGetFadeColor(colour);
    return colour[3];
}

void CollectMizu(CFrame *frame, std::vector<MizuFrame> &out) {
    for (; frame != nullptr; frame = frame->brother) {
        if (std::strcmp(frame->name, "mizu__a01") == 0) {
            bool seen = false;
            for (const MizuFrame &m : out) {
                seen = seen || m.frame == frame;
            }
            if (!seen) {
                out.push_back({frame, frame->srt != 0 ? frame->position[1] : frame->local[3][1]});
            }
        }
        CollectMizu(frame->child, out);
    }
}

void CollectFrom(CMapParts &parts, std::vector<MizuFrame> &out) {
    if (parts.handle < 0) {
        return;
    }
    for (CFrameVu1 *lod : parts.frame) {
        if (lod != nullptr) {
            CollectMizu(lod, out);
        }
    }
    if (parts.ripple_frame != nullptr) {
        CollectMizu(parts.ripple_frame, out);
    }
}

// The canal's mizu__a01 mesh in every level of detail that holds it.
void FindMizu() {
    g_canal.mizu.clear();
    if (pEditGround == nullptr) {
        return;
    }
    for (CMapParts &p : pEditGround->parts) {
        CollectFrom(p, g_canal.mizu);
    }
    for (CMapParts &p : pEditGround->fixed_parts) {
        CollectFrom(p, g_canal.mizu);
    }
    if (g_canal.mizu.empty()) {
        Log("mizu__a01 not found; the canal surface stays at its vanilla height");
    } else {
        Log(std::format("mizu__a01 found in {} frame(s), translation Y {:.2f} when found", g_canal.mizu.size(), g_canal.mizu.front().found_y));
    }
}

void InvalidateWorld(CFrame *frame) {
    frame->world_valid = 0;
    for (CFrame *c = frame->child; c != nullptr; c = c->brother) {
        InvalidateWorld(c);
    }
}

// The mesh moves by its node's local translation, written outright as Expanded does (the node is
// at 0, so the surface is 30 plus it). The scene never rewrites a static node's local matrix, but
// writing again whenever it differs heals an in-town reload too.
void PinMesh(float level) {
    const float want = level - kMizuBaselineY;
    for (const MizuFrame &m : g_canal.mizu) {
        CFrame *f = m.frame;
        float  &have = f->srt != 0 ? f->position[1] : f->local[3][1];
        if (std::abs(have - want) > 0.01f) {
            have = want;
            InvalidateWorld(f);
        }
    }
}

// The canal's CGroundWater: the active free surface standing between 20 and 80 when first seen
// (the two fountain pools are at about 113 and 5.6). Found once per load, then kept by slot, since
// at low tide the canal sits at the lower fountain's height.
void FindBody() {
    g_canal.body = -1;
    if (pEditGround == nullptr) {
        return;
    }
    for (int i = 0; i < 4; i++) {
        const CGroundWater &w = pEditGround->water_surfaces[i];
        if (w.draw == 0 || w.parts_no >= 0 || w.offset[1] < 20.0f || w.offset[1] > 80.0f) {
            continue;
        }
        g_canal.body = i;
        Log(std::format("canal water surface = slot {} (mapinfo Y {:.1f})", i, w.offset[1]));
        return;
    }
    // A reload that kept the surfaces leaves the canal where it was last pinned.
    if (g_last_body >= 0 && pEditGround->water_surfaces[g_last_body].draw != 0 &&
        std::abs(pEditGround->water_surfaces[g_last_body].offset[1] - g_last_pinned) < 0.01f) {
        g_canal.body = g_last_body;
        Log(std::format("canal water surface = slot {} (still pinned at {:.1f})", g_last_body, g_last_pinned));
        return;
    }
    Log("canal water surface not found; its refraction stays at the vanilla height");
}

void PinBody(float level) {
    if (g_canal.body < 0 || pEditGround == nullptr) {
        return;
    }
    CGroundWater &w = pEditGround->water_surfaces[g_canal.body];
    const float   want = level + kRefractionLift;
    if (std::abs(w.offset[1] - want) > 0.01f) {
        w.offset[1] = want;
    }
    g_last_body = g_canal.body;
    g_last_pinned = want;
}

bool PlayerInCanal() {
    if (Chara == nullptr) {
        return false;
    }
    sceVu0FVECTOR p;
    Chara->GetPosition(p);
    return p[1] <= kCanalBankY && p[2] >= -kCanalZPad && p[2] <= kCanalZPad;
}

void ResetQueens() {
    const bool keep_dock = g_dock_pending;
    g_canal = CanalState{};
    g_dock_pending = keep_dock;
}

// The warp lands with the town's own arrival event, then the player is put on the Sunken Ship dock
// on the first walking frame, with the camera snapped behind him (Expanded bakes a dock-spawn event
// into East Harbor instead).
void DockArrival() {
    if (!g_dock_pending) {
        return;
    }
    if (++g_dock_age > kDockTimeout) {
        g_dock_pending = false;
        Log("dock arrival: East Harbor never reached walking, gave up");
        return;
    }
    if (MapNo != kEastHarbor || GameMode != ED_MODE_WALK || Chara == nullptr) {
        return;
    }
    sceVu0FVECTOR pos = {kDockX, kDockY, kDockZ, 1.0f};
    Chara->SetPosition(pos);
    Chara->SetRotation(0.0f, kDockFacing, 0.0f);
    float yaw = kDockFacing - PI_SHORT;
    if (yaw < PI_SHORT) {
        yaw -= TWO_PI;
    }
    MainCamera.FollowOn();
    MainCamera.SetAngleSoon(yaw);
    MainCamera.SetFollow(pos[0], 14.0f + pos[1], pos[2]);
    EdInitCameraParam(&MainCamera);
    MainCamera.Step(-1);
    g_dock_pending = false;
    Log(std::format("dock arrival: placed at the Sunken Ship dock ({}, {}, {})", kDockX, kDockY, kDockZ));
}

void EvictUpdate(float target) {
    const bool low = g_canal.shown <= kLowTideThreshold;
    if (low && PlayerInCanal()) {
        g_canal.evict_arm = kEvictArmHold;
    } else if (g_canal.evict_arm > 0) {
        g_canal.evict_arm--;
    }

    // The low to non-low boundary. A player who chose to fish isn't caught by the tide.
    if (!std::isnan(g_canal.prev_target) && g_canal.prev_target <= kLowTideThreshold && target > kLowTideThreshold) {
        if (g_canal.evict_arm > 0 && GameMode != ED_MODE_FISHING) {
            g_canal.evict_flag = true;
            g_canal.flag_ttl = kFlagTtl;
            Log(std::format("tide-evict: caught in the draining canal ({:.0f} -> {:.0f}), warping on the black fade", g_canal.prev_target, target));
        } else {
            Log(std::format("tide-evict: boundary ({:.0f} -> {:.0f}) not raised (arm {}, fishing {}, in canal now {})", g_canal.prev_target, target,
                            g_canal.evict_arm, GameMode == ED_MODE_FISHING, PlayerInCanal()));
        }
    }
    g_canal.prev_target = target;

    if (g_canal.evict_flag && --g_canal.flag_ttl <= 0) {
        g_canal.evict_flag = false;
        Log("tide-evict: no fully black fade within 15 s, no warp");
    }
}

} // namespace

float CanalLevel() {
    return std::isnan(g_canal.shown) ? TargetLevel() : g_canal.shown;
}

void CanalMapLoaded() {
    ResetQueens();
}

void CanalStep() {
    DockArrival();

    if (MapNo != kQueens || pEditGround == nullptr) {
        if (!std::isnan(g_canal.shown) || g_canal.mizu_searched) {
            ResetQueens();
        }
        return;
    }

    // A miss is searched again every 5 s, up to 5 times, in case the parts weren't in place yet.
    if ((g_canal.mizu.empty() || g_canal.body < 0) && g_canal.mizu_searched && g_canal.retries < 5 && ++g_canal.retry_frames >= 300) {
        g_canal.retry_frames = 0;
        g_canal.retries++;
        g_canal.mizu_searched = !g_canal.mizu.empty();
        g_canal.body_searched = g_canal.body >= 0;
    }
    if (!g_canal.mizu_searched) {
        FindMizu();
        g_canal.mizu_searched = true;
    }
    if (!g_canal.body_searched) {
        FindBody();
        g_canal.body_searched = true;
    }

    const float target = TargetLevel();
    if (std::isnan(g_canal.shown)) {
        g_canal.shown = target;
        Log(std::format("Queens tide at {:.0f}", target));
    }

    EvictUpdate(target);

    // The tide only ever jumps between levels, hidden in the time-change fade (or the load's own
    // black). With no fade within the grace period it jumps anyway.
    if (std::abs(target - g_canal.shown) > 0.01f) {
        const float alpha = FadeAlpha();
        if (g_canal.fresh || alpha >= kFadeSnapAlpha || ++g_canal.pending_frames > kFadeGraceFrames) {
            Log(std::format("Queens tide {:.0f} -> {:.0f} (fade alpha {:.0f})", g_canal.shown, target, alpha));
            g_canal.shown = target;
            g_canal.pending_frames = 0;
        }
    } else {
        g_canal.pending_frames = 0;
    }
    g_canal.fresh = false;

    PinMesh(g_canal.shown);
    PinBody(g_canal.shown);

    const bool low = g_canal.shown <= kLowTideThreshold;
    const bool wading = low && Chara != nullptr && (GameMode == ED_MODE_WALK || GameMode == ED_MODE_FISHING);
    if (wading != g_canal.wading) {
        Log(wading ? "wading draw on (player before the water)" : "wading draw off");
    }
    g_canal.wading = wading;
}

bool CanalWantsTimeChangeEvent() {
    if (MapNo != kQueens) {
        return false;
    }
    return PlayerInCanal() || g_canal.evict_arm > 0 || g_canal.evict_flag;
}

void CanalTimeChangeSwap() {
    if (MapNo != kQueens) {
        return;
    }
    g_canal.fresh = true;
    Log("tide may jump under the quick time change's crossfade");
}

bool CanalWading() {
    return MapNo == kQueens && g_canal.wading && Chara != nullptr && (GameMode == ED_MODE_WALK || GameMode == ED_MODE_FISHING);
}

void CanalDrawPlayerEarly() {
    TexManager.ReloadTexture(Vif1Packet, 8);
    Chara->TextureAnime(8);
    Chara->Draw();
}

void CanalFadeBlack() {
    if (!g_canal.evict_flag) {
        return;
    }
    if (MapNo != kQueens || GameMode != ED_MODE_EVENT) {
        return; // keep the flag for the time change's own fade
    }
    g_canal.evict_flag = false;
    MapJump(kEastHarbor, -1);
    EdEventInfo.return_code = ED_EVENT_RETURN_MAP_JUMP;
    g_dock_pending = true;
    g_dock_age = 0;
    Log("tide-evict: full black, map jump to East Harbor");
}

void CanalSpray(CEffectGroup *group) {
    if (MapNo != kQueens || group == nullptr || std::isnan(g_canal.shown) || g_canal.shown > kLowTideThreshold) {
        return;
    }
    sceVu0FVECTOR spread = {5.0f, 2.0f, 5.0f, 1.0f};
    int           idx = 0;
    for (const Waterfall &w : kWaterfalls) {
        for (int k = 0; k < w.n; k++, idx++) {
            const float   t = w.n == 1 ? 0.0f : static_cast<float>(k) / static_cast<float>(w.n - 1) * 2.0f - 1.0f;
            sceVu0FVECTOR pos = {w.xc + t * w.span_x, g_canal.shown, w.zc + t * w.span_z, 1.0f};
            const float   bias[3] = {w.lean_x, w.up, w.lean_z + kSprayVzDebias};
            EffectWaterSpray(group, pos, spread, kSprayPeriod, idx, bias);
        }
    }
}

} // namespace dc::game::expanded
