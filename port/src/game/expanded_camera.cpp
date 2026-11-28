#include "expanded_camera.hpp"

#include <libvu0.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <numbers>
#include <string_view>

#include "camerafollow.hpp"
#include "collision.hpp"
#include "gameutil.hpp"
#include "platform/paths.hpp"

/* Ported from Dark Cloud Expanded's tools/stubs/town_camera_collision.s, camera_height.s and
 * camera_norm_side.s (SubA, SubB, SubC), with the tunables IsoPatch/ElfCameraPatches.cs injects into
 * them, BSD 2-Clause, Copyright (c) 2023, Gundorada Workshop; the full notice is in
 * expanded_town_map_data.cpp. The order of the steps and every constant follow Expanded; the comments
 * keep its reasons. Its scratch words on the mailbox page (the smoothed stick, the persisted eye E_prev,
 * the rest height and the last frame's line-of-sight flag) are this file's state. */

namespace dc::game::expanded {

namespace {

// The tunables (ElfCameraPatches.PatchNativeCameraPostPass), as injected.
constexpr float kBaseDistance = 70.0f;       // resting orbit distance when nothing blocks (vanilla's camera_near_dist)
constexpr float kTownRestHeight = 5.0f;      // resting eye height above the pivot
constexpr float kFishingRestHeight = 40.0f;  // the fishing camera's own SetHeight(40), its rest while fishing
constexpr float kCeilingProbe = 80.0f;       // how far up the ceiling probe looks for a tunnel roof
constexpr float kMinCeilingClearance = 4.0f; // the eye stays this far below a ceiling
constexpr float kStickDeadzone = 0.3f;       // right-stick Y below this does nothing
constexpr float kStickScale = -25.0f;        // manual height offset at full deflection (up raises)
constexpr float kStickEase = 0.1f;           // per-frame ease of the stick offset
constexpr float kHeightEase = 0.3f;          // per-frame ease of the height toward its target
constexpr float kDistanceEase = 0.3f;        // per-frame ease of the distance toward its target
constexpr float kSlideMargin = 8.0f;         // swept-slide standoff and proximity reach
constexpr float kSlideBias = 0.125f;         // angle-axis weight in the slide: small = free glide
constexpr float kSlideFriction = 0.6f;       // contact drag at full tangency; head-on contact is undamped
constexpr float kClimbPeak = 60.0f;          // the climb curve's height at full pinch
constexpr float kClimbK = (kClimbPeak - kTownRestHeight) / (kBaseDistance * kBaseDistance);
constexpr float kClimbRise = 2.0f;          // max climb rise per frame
constexpr float kSlideGain = 0.0f;          // the angle reacquisition slide, off in Expanded
constexpr float kMinGroundClearance = 6.0f; // the eye never gets closer than this to the ground under it
constexpr float kHeightFallRate = 2.0f;     // max world-space height drop per frame
constexpr float kWarpBreak = 400.0f;        // a y jump bigger than this is a warp: no descent bound
constexpr float kGroundGlideGain = 0.0f;    // the pinned, occluded glide toward the player, off in Expanded
constexpr float kGlideMinDistance = 12.0f;
constexpr float kDescentHold = 15.0f; // height excess above rest that freezes outward distance recovery
constexpr float kReacqGate = kBaseDistance - 1.0f;

// Fixed values in the stubs.
constexpr float kGroundProbe = 500.0f;
constexpr float kNoCeiling = 131072.0f;
constexpr float kGroundGuardMax = 40.0f; // a "floor" higher than this above the pivot is a rim, not a floor
constexpr float kGuardInert = -1000.0f;
constexpr float kTeleport2 = 65536.0f; // 256 units: a bigger jump of the eye is a warp, no sweep
constexpr float kXzBreak = 128.0f;
constexpr float kStickSteer = 0.25f;

constexpr int kPolyCap = 6144; // Expanded's arena holds 4505; Brownboo gathers up to about 680

CCPoly g_polys[kPolyCap];

struct CameraState {
    float e_prev[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // last frame's constrained eye (all zero = none yet)
    float stick = 0.0f;                         // the smoothed stick height offset
    int   last_los = -1;                        // last frame's line of sight (>= 0 = the player was hidden)
    float rest_override = std::numeric_limits<float>::quiet_NaN();
    int   max_gather = 0;
};

CameraState g_cam;

void Log(std::string_view line) {
    std::printf("[Camera] %.*s\n", static_cast<int>(line.size()), line.data());
    std::error_code       error;
    std::filesystem::path dir = PathsSaveRoot() / "logs";
    std::filesystem::create_directories(dir, error);
    std::ofstream out(dir / "town.txt", std::ios::app);
    out << "[Camera] " << line << '\n';
}

// SubA/SubB (v3, one-sided): the hit polygon's authored normal, normalized.
void UnitNormal(const CCPoly &poly, float *n) {
    const float len = std::sqrt(poly.normal[0] * poly.normal[0] + poly.normal[1] * poly.normal[1] + poly.normal[2] * poly.normal[2]);
    const float inv = 1.0f / len;
    n[0] = poly.normal[0] * inv;
    n[1] = poly.normal[1] * inv;
    n[2] = poly.normal[2] * inv;
}

int Cast(CCPoly *polys, int count, float *from, float *to, float *hit) {
    return CheckHit(polys, count, from, to, hit, 1, 0);
}

float Wrap(float lead) {
    constexpr float kPi = std::numbers::pi_v<float>;
    if (kPi < lead) {
        lead -= 2.0f * kPi;
    }
    if (lead < -kPi) {
        lead += 2.0f * kPi;
    }
    return lead;
}

struct HeightIn {
    float ref[3];
    float h_min;       // the ground floor, pivot-relative
    float rest_target; // REST_H + stick after the ceiling duck, before the ground floor
};

// camera_height.s: the reacquisition gate, the world-space descent bound with its warp skips, the
// hard ground floor, the pinned glide and the descent hold.
void HeightSub(CCameraFollow *camera, const HeightIn &in, float &h_e, float &dist_target) {
    if (camera->distance < kReacqGate) {
        h_e = camera->height; // pinched inside rest: freeze the height target at the current height
    }
    float        desired = h_e + in.ref[1];
    const float *ep = g_cam.e_prev;
    const bool   xz_warp = std::abs(ep[0] - in.ref[0]) > kXzBreak || std::abs(ep[2] - in.ref[2]) > kXzBreak;
    if (!xz_warp && std::abs(ep[1] - desired) < kWarpBreak) {
        desired = std::max(desired, ep[1] - kHeightFallRate);
    }
    const float floor = in.h_min + in.ref[1];
    const bool  pinned = desired < floor;
    desired = std::max(desired, floor);
    if (pinned && g_cam.last_los >= 0) {
        const float current = camera->distance;
        dist_target = std::max(current - current * kGroundGlideGain, kGlideMinDistance);
    }
    const float excess = desired - (in.rest_target + in.ref[1]);
    if (!(excess < kDescentHold) && camera->distance < dist_target) {
        dist_target = camera->distance; // still descending: the boom may shorten but never extend
    }
    h_e = desired - in.ref[1];
}

} // namespace

bool TownCameraOn() {
    return true;
}

CCPoly *TownCameraPolys() {
    return g_polys;
}

int TownCameraPolyCapacity() {
    return kPolyCap;
}

void TownCameraMapLoaded() {
    g_cam.e_prev[0] = g_cam.e_prev[1] = g_cam.e_prev[2] = g_cam.e_prev[3] = 0.0f;
    g_cam.last_los = -1;
}

void TownCameraSetRestHeight(float height) {
    g_cam.rest_override = height;
}

void TownCameraCollide(CCameraFollow *camera, CCPoly *polys, int count, float stick_x, float stick_y, bool fishing) {
    if (camera == nullptr || polys == nullptr) {
        return;
    }
    if (count > g_cam.max_gather) {
        g_cam.max_gather = count;
        if (count > 400) {
            Log(std::format("gather {} camera polygons (vanilla's buffer held 400, this one {})", count, kPolyCap));
        }
    }

    sceVu0FVECTOR ref;
    camera->GetRef(ref); // the rendered look-at, what's on screen (not the follow target)
    ref[3] = 0.0f;
    const float s = sinf(camera->angle); // the rendered angle is the basis; pushes land on the target angle
    const float c = cosf(camera->angle);

    sceVu0FVECTOR eye = {ref[0] + camera->distance * s, ref[1] + camera->height, ref[2] + camera->distance * c, 0.0f};
    sceVu0FVECTOR to;
    sceVu0FVECTOR hit;

    // The ceiling over the eye (tunnel duck).
    to[0] = eye[0];
    to[1] = eye[1] + kCeilingProbe;
    to[2] = eye[2];
    to[3] = 0.0f;
    const float ceiling_y = Cast(polys, count, eye, to, hit) >= 0 ? hit[1] : kNoCeiling;

    // The ground under the eye (two-sided: a floor guard for stick-down, not an occlusion test).
    to[1] = eye[1] - kGroundProbe;
    const float ground_y = Cast(polys, count, eye, to, hit) >= 0 ? hit[1] : 0.0f;

    // The right stick: X steering suppresses the reacquisition; Y gives the smoothed height offset.
    const bool  steering = std::abs(stick_x) > kStickSteer;
    const float stick_target = stick_y * stick_y > kStickDeadzone * kStickDeadzone ? stick_y * kStickScale : 0.0f;
    g_cam.stick += (stick_target - g_cam.stick) * kStickEase;

    float       dist_target = kBaseDistance;
    const float rest = std::isnan(g_cam.rest_override) ? (fishing ? kFishingRestHeight : kTownRestHeight) : g_cam.rest_override;
    float       h_target = rest + g_cam.stick;
    const float h_max = (ceiling_y - ref[1]) - kMinCeilingClearance;
    if (h_max < h_target) {
        h_target = h_max;
    }
    // SubC: a floor more than 40 above the pivot is a rim towering over the player, not a floor.
    float ground_diff = ground_y - ref[1];
    if (kGroundGuardMax < ground_diff) {
        ground_diff = kGuardInert;
    }
    const float h_min = ground_diff + kMinGroundClearance;
    const float rest_target = h_target;
    if (h_target < h_min) {
        h_target = h_min;
    }

    float          h_e = camera->height + (h_target - camera->height) * kHeightEase;
    const HeightIn in = {
        {ref[0], ref[1], ref[2]},
        h_min,
        rest_target
    };
    HeightSub(camera, in, h_e, dist_target);
    const float d_e = camera->distance + (dist_target - camera->distance) * kDistanceEase;

    // The swept slide, from last frame's constrained eye to this frame's target E1.
    sceVu0FVECTOR e1 = {ref[0] + d_e * s, ref[1] + h_e, ref[2] + d_e * c, 0.0f};

    // Line of sight pivot to E_prev: the climb only runs while the player is visible.
    const int los = Cast(polys, count, ref, g_cam.e_prev, hit);
    g_cam.last_los = los;

    float      *ep = g_cam.e_prev;
    const bool  have_prev = ep[0] != 0.0f || ep[1] != 0.0f || ep[2] != 0.0f;
    const float dx = ep[0] - e1[0], dy = ep[1] - e1[1], dz = ep[2] - e1[2];
    const float delta2 = dx * dx + dy * dy + dz * dz;

    auto commit_raw = [&]() {
        ep[0] = e1[0];
        ep[1] = e1[1];
        ep[2] = e1[2];
        camera->distance = d_e;
        camera->height = h_e;
    };

    if (!have_prev || kTeleport2 < delta2) {
        commit_raw();
        return;
    }

    // Proximity extension: the cast's tip reaches the margin past E1 along the motion, so contact is a
    // band of small corrections instead of a binary crossing. Nearly stationary: cast to E1 itself.
    sceVu0FVECTOR tip;
    float        *cast_to = e1;
    if (!(delta2 < 1.0f)) {
        const float len = std::sqrt(delta2);
        const float scale = (len + kSlideMargin) / len;
        tip[0] = ep[0] + (e1[0] - ep[0]) * scale;
        tip[1] = ep[1] + (e1[1] - ep[1]) * scale;
        tip[2] = ep[2] + (e1[2] - ep[2]) * scale;
        tip[3] = 0.0f;
        cast_to = tip;
    }
    sceVu0FVECTOR from = {ep[0], ep[1], ep[2], 0.0f};
    sceVu0FVECTOR hit_p;
    const int     wall = Cast(polys, count, from, cast_to, hit_p);
    if (wall < 0) {
        commit_raw();
        return;
    }
    float n[3];
    UnitNormal(polys[wall], n);
    const float p = n[0] * (e1[0] - hit_p[0]) + n[1] * (e1[1] - hit_p[1]) + n[2] * (e1[2] - hit_p[2]);
    const float need = kSlideMargin - p;
    if (!(0.0f < need)) {
        commit_raw();
        return;
    }

    // Weighted control-space slide: dist and height resolve, the angle axis is down-weighted.
    const float n_d = n[0] * s + n[2] * c;
    const float n_t = n[0] * c - n[2] * s;
    const float l2w = n_d * n_d + n[1] * n[1] + kSlideBias * n_t * n_t;
    const float k = need / l2w;
    float       a = k * n_d;
    float       cv = k * n[1];
    float       b = k * n_t * kSlideBias;
    float       d2 = d_e + a;
    float       h2 = h_e + cv;
    camera->next_angle += b / d_e;

    // Friction: damp the target angle's lead over the rendered angle while touching.
    {
        float lead = Wrap(camera->next_angle - camera->angle);
        lead -= (1.0f - kSlideFriction) * std::abs(n_t) * lead;
        camera->next_angle = camera->angle + lead;
    }

    // Reacquisition toward rest along the wall (gain 0 in Expanded), only with the stick idle.
    if (!steering) {
        const float dot = (kBaseDistance - d2) * n_d;
        const float st = -dot * n_t * kSlideGain;
        b += st;
        camera->next_angle += st / d2;
    }

    // The climb: h = REST_H + K (BASE - d')^2, only while the player is visible, rate-limited, raise only.
    {
        float intrusion = kBaseDistance - d2;
        if (los >= 0) {
            intrusion = 0.0f;
        }
        intrusion = std::max(intrusion, 0.0f);
        float curve = kTownRestHeight + kClimbK * intrusion * intrusion;
        curve = std::max(curve, h_min);
        curve = std::min(curve, h_max);
        curve = std::min(curve, camera->height + kClimbRise);
        curve = std::max(curve, h_e);
        cv = curve - h_e;
        h2 = curve;
    }

    // Corner check: cast the old origin to the final target and resolve a second plane if it crosses.
    sceVu0FVECTOR fin = {ref[0] + s * d2, ref[1] + h2, ref[2] + c * d2, 0.0f};
    sceVu0FVECTOR hit2;
    const int     wall2 = Cast(polys, count, from, fin, hit2);
    if (wall2 >= 0) {
        float n2[3];
        UnitNormal(polys[wall2], n2);
        const float p2 = n2[0] * (fin[0] - hit2[0]) + n2[1] * (fin[1] - hit2[1]) + n2[2] * (fin[2] - hit2[2]);
        const float need2 = kSlideMargin - p2;
        if (need2 > 0.0f) {
            const float dd = need2 * (n2[0] * s + n2[2] * c);
            d2 += dd;
            a += dd;
            const float dh = need2 * n2[1];
            h2 += dh;
            cv += dh;
            const float dt = need2 * (n2[0] * c - n2[2] * s);
            b += dt;
            camera->next_angle += dt / d2;
            h2 = std::max(h2, h_min);
            h2 = std::min(h2, h_max);
        }
    }

    // Persist the actual displacement, tangential slide included, as next frame's sweep origin.
    ep[0] = e1[0] + a * s + b * c;
    ep[1] = e1[1] + cv;
    ep[2] = e1[2] + a * c - b * s;
    camera->distance = d2;
    camera->height = h2;
}

} // namespace dc::game::expanded
