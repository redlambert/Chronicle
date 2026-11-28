#pragma once

/* Dark Cloud Expanded's Queens canal (github.com/Tororoi/DarkCloud-Expanded, QueensCanal/ and the
 * canal parts of IsoPatch/ElfCanalPatches.cs and ElfWaterPatches.cs), rewritten natively: the tide
 * by time of day, the tide-evict warp on the black fade, the waterfall spray at low tide and the
 * low-tide wading draw order. */

#include "common.h"

namespace dc::game {
class CEffectGroup;
}

namespace dc::game::expanded {

/** A town has just been set up: drops the canal's cached frames and water surface. */
void CanalMapLoaded();

/** The Queens canal's water level now: the level shown, or the time of day's before the first frame. */
float CanalLevel();

/** Once a frame from EditLoop: the Queens tide, the evict bookkeeping and the East Harbor dock arrival. */
void CanalStep();

/** Whether this frame draws the Queens low-tide wading order (player before the water, refraction after). */
bool CanalWading();

/** Draws the player early, before the water pass, for the wading look. */
void CanalDrawPlayerEarly();

/** EdFadeInOut reached full black on a fade out: fires the tide-evict warp if one is waiting. */
void CanalFadeBlack();

/** Spawns the Queens waterfall spray at low tide, next to Matataki's own. */
void CanalSpray(CEffectGroup *group);

} // namespace dc::game::expanded
