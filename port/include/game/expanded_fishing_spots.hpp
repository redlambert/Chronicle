#pragma once

/* Dark Cloud Expanded's new fishing spots (github.com/Tororoi/DarkCloud-Expanded, Fishing/ and
 * IsoPatch/), made natively: the Queens canal (from the north bank, and from the canal floor at
 * low tide), the Brownboo lake and the Yellow Drops west bank. Also the Queens canal ladder
 * (CanalLadderCarve, CanalTide's tide gate, CanalWaterEffects' ripples): the Moon Factory's ladder
 * on the canal's south wall, climbable at low tide, "The tide is too high to climb down." at any
 * other, and ripple rings under you while you stand in the drained canal and round its rails.
 *
 * Expanded bakes each spot into the disc: a fishing sign in the town's scene, a trigger on the
 * sign, new event.stb labels (the entry menu 400, the quit menu 133 and the bait change 134) and
 * the fishing menu text copied from Norune's message files. Here the sign is drawn from Muska
 * Lacka's own sign model and picture, the trigger is an event point added when the town loads,
 * the three labels run as native events (calling the same script commands Expanded's scripts
 * do) when the town's event.stb has none of its own, and the menu text is read from your Norune
 * files whenever the town has no message of that number.
 *
 * Also here, as Expanded does it per spot: the fish depth, the line split above and below the
 * float (the hang below the float sets the hook's depth), the longer cast at Queens and Yellow
 * Drops, the fishing camera heights (Queens' kept under the canal-wall tops by the tide), the
 * fish walls added to the session's polygons, and the Queens casts stopping at the bridges. */

#include "common.h"

namespace dc::game {
class CCPoly;
class ClsMes;
} // namespace dc::game

namespace dc::game::expanded {

/**
 * EdInit, every map start: picks the town's spot, adds its trigger and readies its sign.
 */
void FishingSpotsMapLoaded();

/**
 * Once a frame from EditLoop: the trigger kept in place, the sign's collision, the camera's
 * resting height while fishing and the line put back once a session ends.
 */
void FishingSpotsStep();

/** The quick time change cleared the villagers' texture blocks: puts the signs' pictures back. */
void FishingSpotsTimeChanged();

/**
 * The fishing sign, drawn after the town's second ground pass.
 */
void FishingSpotsDraw();

/**
 * Whether label `no` of the town's event.stb is one of the spot's native events (the town has
 * no label of its own by that number). `program` is the loaded event.stb.
 */
bool FishingEventOwns(int no, const void *program, bool has_label);

/**
 * Starts native event `no` and runs its first frame: false when it ended in that frame (the
 * walking prompt with no X press is an event that ends at once, as Expanded's is).
 */
bool FishingEventStart(int no);

/**
 * Whether a native event is running.
 */
bool FishingEventActive();

/**
 * One frame of the running native event: false once it has ended.
 */
bool FishingEventStep();

/**
 * Another event started: the native one stops.
 */
void FishingEventCancel();

/**
 * Text for message `line` of window `mes` where the town has none (the fishing menus 20, 21 and 22
 * and the catch bubble 2000, from Norune's files), or null.
 */
short *FishingSpotText(ClsMes *mes, int line);

/**
 * The fishing session's polygon buffers: the gather in _LOAD_FISHING_DATA and the session's own
 * copy (vanilla's held 1024 and froze the game past it; these hold 16,384).
 */
CCPoly *FishingGatherBuffer();
CCPoly *FishingPolyBuffer();
int     FishingPolyCapacity();

/**
 * _LOAD_FISHING_DATA has gathered `count` polygons: Brownboo's ladder tops are dropped and the
 * town's fish walls appended. Gives the new count.
 */
int FishingSpotPolys(CCPoly *polys, int count, int capacity);

/**
 * How far under the water the fish are placed (vanilla 12).
 */
float FishingFishDepth();

/**
 * The fishing camera's height (vanilla 40).
 */
float FishingCameraHeight();

/**
 * The rest length of the line below the float (segments 19 to 23); vanilla's is distp.
 */
float FishLineBelow();

/**
 * Around FishLineStep in EdMoveChara: the cast pay-out before it, the Queens bridge stops after.
 */
void FishingLineBeforeStep();
void FishingLineAfterStep();

/**
 * FishingCheckUkiHook, after the rectangle checks pass: whether a float dragged against the
 * Queens canal walls or the bridges spoils the cast.
 */
bool FishingUkiDragged(const float *uki);

/**
 * FishLineStep's float ground: whether the floor under the float is overhead (a Queens bridge
 * deck or pipe top above the float) and not to be landed on.
 */
bool FishingSkipUkiLift(float floor_y);

} // namespace dc::game::expanded
