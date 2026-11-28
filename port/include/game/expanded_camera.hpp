#pragma once

/* Dark Cloud Expanded's town camera collision overhaul (github.com/Tororoi/DarkCloud-Expanded,
 * IsoPatch/ElfCameraPatches.cs with tools/stubs/town_camera_collision.s, camera_norm_side.s and
 * camera_height.s, and Town/TownCameraPolyBuffer.cs), rewritten natively. Vanilla's wall slide,
 * rotation gating, snaps and height clamps are switched off in EdMoveChara, and this controller
 * owns the follow camera's distance and height instead. */

#include "common.h"

namespace dc::game {
class CCameraFollow;
class CCPoly;
} // namespace dc::game

namespace dc::game::expanded {

/** Whether the overhaul is on (EdMoveChara skips vanilla's camera collision when it is). */
bool TownCameraOn();

/** The camera-wall gather buffer: big enough for a whole town's gather (vanilla's holds 400). */
CCPoly *TownCameraPolys();

/** How many polygons TownCameraPolys() holds. */
int TownCameraPolyCapacity();

/** A town has just been set up: the next frame starts the sweep afresh. */
void TownCameraMapLoaded();

/** The resting eye height: the town's 5, or a fishing spot's (map zip 6). NaN puts the default back. */
void TownCameraSetRestHeight(float height);

/**
 * One frame of the controller, where vanilla raised the eye over the floor: ceiling duck, ground
 * floor, right-stick height, the eased distance and height, the swept slide against the walls, the
 * climb over a wall and the corner check.
 */
void TownCameraCollide(CCameraFollow *camera, CCPoly *polys, int count, float stick_x, float stick_y, bool fishing);

} // namespace dc::game::expanded
