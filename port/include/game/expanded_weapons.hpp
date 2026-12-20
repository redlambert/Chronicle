#pragma once

/* Dark Cloud Expanded's weapon effects (github.com/Tororoi/DarkCloud-Expanded), ported as native
 * code. Each effect lives here; the game files call in through the small hooks below, each
 * marked "Dark Cloud Expanded" where it sits. */

#include <string_view>

#include "common.h"
#include "itemdata.hpp"

namespace dc::game {

class CCharacter;
class CCollisionData;
class CDungeonMap;
class CMonstorUnit;
class CSHOT;
class CSHOT_EFFECT;
class ClsMes;
struct BT_SHOT_EFFECT;
struct MONSTOR;

namespace expanded {

/**
 * The weapon in Toan's hand while he is the active character on a dungeon floor, else -1.
 */
int ToanWeapon();

/**
 * Whether the item is in a carried weapon slot or in storage.
 */
bool Owned(int item_no);

// Which weapons carry which effect, their build-up lines included.

/** Shamshir's "Swift Strikes": the five combo swings play a third faster. */
bool SwiftStrikes(int item_no);
/** Small Sword's "Quick Draw": the opening swing skips its wind-up. */
bool QuickDraw(int item_no);
/** Tsukikage's "Moonlit Focus": charge attacks build twice as fast. */
bool MoonlitFocus(int item_no);
/** Dark Cloud's "Guard Crush": Toan's hits pass every guard. */
bool GuardCrush(int item_no);
/** Dusack's "No Fool's Gold": a waking mimic can be hit. */
bool NoFoolsGold(int item_no);
/** Baselard's "Heavy Hand" throw, which the Claymore also has. */
bool HeavyHand(int item_no);
/** Cross Hinder's "Sanctifier": double damage and ABS against undead. */
bool Sanctifier(int item_no);
/** Sun Sword's "Solar Harvest": a kill may drop a Sun attachment. */
bool SolarHarvest(int item_no);
/** The bone key's "Gravedigger" and the Cross Hinder: reviving undead stay down. */
bool KeepsUndeadDown(int item_no);
/** Sax's "Fine Fare": 0 for none, 1 Sax, 2 Dusack, 3 the 7 Branch Sword and its line. */
int FineFareTier(int item_no);
/** Cross Hinder, Big Bang and Sword of Zeus: lock-on reaches twice as far. */
bool LongLockOn(int item_no);

// Hooks called from the game.

/**
 * ToanKey_Play, before it reads the motion: Quick Draw's skip and Swift Strikes' swing speed.
 * Updates time when the motion was moved.
 */
void ToanSwingStep(float &time);

/**
 * Toan's attack for a swing: the held sword's own, or more where an effect raises it.
 */
int ToanAttack(int attack);

/**
 * How much farther than retail the active character's lock-on reaches.
 */
float LockOnRate();

/**
 * Extra charge Toan's held attack gathers each step, on top of retail's 1/60.
 */
float ExtraChargePerStep();

/**
 * Toan's knockback for the hit just set: retail's figures, or the held sword's own throw.
 */
void ToanKickBack(float *origin, float speed, float decay);

/**
 * The hit Toan's swing sets: the radius, after moving the position out along a grown blade.
 */
float ToanHitSphere(float *hit_pos, float radius);

/**
 * Every walking step on a dungeon floor: curses, resistances, the Kitchen Knife's blessing,
 * blade sizes, the Wise Owl Sword's hints and the other ongoing effects.
 */
void DungeonStep();

/**
 * Each step HealingWater runs, with whether the party stands in a healing spring.
 */
void SpringStep(bool in_spring);

/**
 * Whether a weapon effect stops the active character from taking this ailment.
 */
bool AilmentBlocked(int ailment);

/**
 * Defense the held weapon adds to the active character's guard against a hit.
 */
int DefenseBonus();

/**
 * Toan's hit damage against a monster, after retail's formula: the undead bonus.
 */
float ToanDamage(float damage, const MONSTOR &monster);

/**
 * Whether the active character's guard blocks even heavy hits (7th Heaven's "Divine Guard").
 */
bool PerfectGuard();

/**
 * Whether a hit lands through this monster's guard window: Toan's with Guard Crush, or a
 * charged Matador pellet's.
 */
bool PassesGuard(int hit_owner, int hit);

/**
 * Whether Toan's hits land on this monster while its script holds it invincible.
 */
bool PassesInvincibility(const MONSTOR &monster);

/**
 * The ABS a kill gives the weapon, after retail's own; also any kill drop the weapon adds.
 */
int KillAbs(int exp, const MONSTOR &monster, const WEAPON_HAVE *weapon);

/**
 * A weapon's description in the menus, rewritten to say what its effects do: the vanilla
 * entry's name line, then the new text. Null where the window, the line or the weapon has no
 * new text, so the bank's own entry is read.
 */
short *MenuDescription(const ClsMes *mes, const short *buff, int line);

/**
 * The weapon in the active character's hand on a dungeon floor while that character is chara,
 * else -1.
 */
int HeldBy(int chara);

/**
 * Super Steve's "Sphere Inheritance": the weapon a SynthSphere attached to this weapon was made
 * from, when the weapon is Super Steve; else -1.
 */
int SphereWeapon(const WEAPON_HAVE *weapon);

/**
 * The weapon whose effect chara carries while out: the held one, or for Xiao holding Super Steve,
 * the weapon its SynthSphere came from. -1 when chara is not out.
 */
int EffectOf(int chara);

/**
 * Dark Cloud Expanded: copies the sphere weapon's icon into the HUD sheet's spare cell, when Xiao
 * is out with a sphere on Super Steve. Called each time the game copies the equipped weapon's.
 */
void SphereIconCopy();

/**
 * Dark Cloud Expanded: draws that icon over Steve on the dungeon HUD, at the HUD's alpha.
 */
void SphereIconDraw(int alpha);

/**
 * Dark Cloud Expanded: the weapon whose cell of the pellet sheet a player pellet is drawn from: a
 * slingshot's sphere on Super Steve brings its own; else the weapon itself.
 */
int PelletSpriteItem(int item_no);

/**
 * Partisan: Ungaga's three combo swings play a third faster. Called each step of his swings.
 */
void UngagaSwingStep();

/**
 * Goro's swing damage with his held hammer's effect (Inferno) added.
 */
int GoroAttack(int attack);

/**
 * An enemy's defense against a hit from owner's weapon: 0 for a sea enemy against the
 * Javelin.
 */
float EnemyDefense(float defense, const MONSTOR &monster, int owner);

/**
 * A hit from owner's weapon has landed on monster, after the weapon's own ailments were
 * rolled; poisoned says whether this hit poisoned it. Snail's goo and Scorpion's venom.
 */
void OnEnemyHit(MONSTOR &monster, int owner, bool poisoned);

/**
 * How close a fish must be to the hook to bite it: 2 units, twice the game's 1, so fish take the
 * bait more reliably.
 */
inline constexpr float kFishBiteReach = 2.0f;

/**
 * The hour the town music comes back each morning: 9:00, two hours before the game's 11:00.
 */
inline constexpr float kTownMusicReturns = 9.0f;

/**
 * The weapon ability bit Confuse takes, past the game's thirteen.
 */
inline constexpr int kConfuseAbilityBit = 14;

/**
 * A hit from owner's weapon has landed on monster with the weapon flags hit_flags: the Confuse
 * ability's roll.
 */
void ConfuseRoll(MONSTOR &monster, int owner, int hit_flags);

/**
 * Where a monster's "where is the player" asks go while it is confused or provoked: the point to
 * go for on the enemy it is after, written to target. False when it is after the player.
 */
bool MonsterTarget(int monster_no, float *target);

/**
 * A monster's attack sphere at at is live this step: a confused or provoked one's blow is planted
 * for the enemies too.
 */
void OnMonsterAttack(int attacker, const float *at, float radius, int damage);

/**
 * The hit victim's sphere at position takes, from the one CCollisionData::FindMonsterHit found:
 * past the confused enemies' blows it may not take. -1 for none.
 */
int MonsterHitFor(int victim, int hit, const float *position, float radius);

/**
 * A monster's shot reaches at this step: a confused or provoked shooter's shot is planted for the
 * enemies too. target is the shot's own target mode.
 */
void OnMonsterShot(int attacker, int target, const float *at, float radius, int damage);

/**
 * Whether a shot aimed at the party at position is stopped by Babel's Spear or the Cactus
 * standing in its way.
 */
bool ShotBlocked(const float *position, int target);

/**
 * Whether one of the game's explosion shots leaves the party alone: Big Bang's wielder is immune.
 */
bool ShotSparesPlayer(const BT_SHOT_EFFECT *shot);

/**
 * Whether a bomb's blast leaves the party alone, by the blast's target mode: Big Bang's wielder
 * is immune.
 */
bool BombSparesPlayer(int target);

/**
 * Dark Cloud Expanded: whether this monster's blows leave the party alone (the Pocklekul's
 * pockle, whose blows only the enemies take).
 */
bool SparesPlayer(int monster_no);

/**
 * The system message that names weapon ability bit in the status window.
 */
int AbilityMessage(int bit);

/**
 * The mod's own system message line, or null where the line is not one.
 */
short *SystemText(int line);

/**
 * Whether the world map may offer Demon Shaft: only once the game has been cleared.
 */
bool DemonShaftOpen();

/**
 * Gives a weapon the abilities it carries natively in Expanded (Babel's Spear's Confuse).
 */
void TagAbilities(WEAPON_HAVE *weapon);

/**
 * The ability flags a weapon is built up with: flags, plus what it carries natively.
 */
int DefaultAbilities(int weapon_no, int flags);

/**
 * A hit from owner has just taken amount off monster's life (the Cactus's Absorb).
 */
void OnEnemyDamaged(const MONSTOR &monster, int owner, int amount);

/**
 * The WHP a wear of amount costs the active character's weapon: half for a nearly broken
 * Steel Slingshot.
 */
float WearAmount(float amount);

/**
 * The gap between the flames of Osmond's flamethrower: 2, or 4 for the Skunk.
 */
float FlameSpacing();

/**
 * Circle Amplifier: how many times over every magic circle works. 1, or 2 while a Crysknife
 * or a Magical Hammer is owned, or 3 while both are.
 */
int CircleMultiplier();

/**
 * Circle Amplifier: the powders a "to max" circle drops into the bag, one fewer than the
 * multiplier, while there is room.
 */
void CircleReward(int item_no);

/**
 * Sevenfold Rite: the level a 7 Branch Sword must reach before it can be Status Broken.
 */
constexpr int kSevenfoldLevel = 7;

/**
 * The share of a weapon's stats its Status Break sphere keeps: 0.6, or 0.77 for a 7 Branch Sword.
 */
float StatusBreakFactor(int item_no);

/**
 * Sevenfold Rite: a Status Break has just been confirmed for weapon. Gives back whether it is
 * refused (a 7 Branch Sword below +7), which then holds until the next break: the break is
 * cancelled mid-animation, the sword kept and no sphere made.
 */
bool SevenfoldRefuses(const WEAPON_HAVE &weapon);

/**
 * Whether the last Status Break confirmed was refused by Sevenfold Rite.
 */
bool SevenfoldRefused();

/**
 * The break result window's line, saying a refused 7 Branch Sword break failed; null otherwise.
 */
short *SevenfoldRefusalText(const ClsMes *mes, int line);

/**
 * The most ABS a weapon may hold: its max, or twice that while Overtraining holds.
 */
int AbsCap(int max_exp);

/**
 * The ABS a weapon starts its new level with: 0, or what it held past its max while
 * Overtraining holds. Called before the level goes up.
 */
int LevelUpCarry(WEAPON_HAVE *weapon);

/**
 * A kill credited to the active character with weapon: the drops weapon effects add.
 */
void OnKill(const MONSTOR &monster, WEAPON_HAVE *weapon, float *position);

/**
 * The item a chest hands over once Toan opens it: Fine Fare's upgrades.
 */
int ChestItem(int item_no);

/**
 * The value a monster script's random roll gives, or -1 to keep retail's.
 */
int ScriptRandom(int bound);

/**
 * An attachment just placed in a weapon's hole: the Buster Sword's boost.
 */
void OnAttach(WEAPON_HAVE *weapon, int hole);

/**
 * An attachment about to leave a weapon's hole: undoes what OnAttach gave it.
 */
void OnDetach(WEAPON_HAVE *weapon, int hole);

/**
 * Square on the selected quick-use item: Escape and Repair Powder's own use (Dark Cloud
 * Enhanced). True when it was one of them, so the game's own use is skipped.
 */
bool UseQuickPowder();

/**
 * Shows text in the dungeon's message window for frames steps.
 */
void ShowDungeonMessage(std::string_view text, int frames);

/**
 * A steal from monster has just landed for owner: Steal Shot takes its projectile.
 */
void OnSteal(const MONSTOR &monster, int owner);

/**
 * A shot owner is about to fire from origin along direction: fires the stolen projectile in its
 * place and returns true, or returns false to let the shot go as it would.
 */
bool FireStolenShot(const float *origin, const float *direction, int damage, int owner);

/**
 * Each step of Xiao's shot action, with whether she holds the shot back: the charge of the
 * Matador and Dragon's Y. Returns true on the step the charge fills.
 */
bool XiaoAimStep(bool holding);

/**
 * Xiao has let go of her shot while still drawing: whether Quick Draw (Super Steve with a Small
 * Sword, Tsukikage or Heaven's Cloud sphere) fires it at once.
 */
bool QuickDrawRelease();

/**
 * Each dungeon step: Super Steve's Swift Strikes and Quick Draw on Xiao's own shot.
 */
void XiaoSphereStep();

/**
 * Xiao is about to fire a pellet: Steal Shot, the charged shots and Double Impact fire their own
 * in its place and return true; false lets the pellet go as it would.
 */
bool XiaoShot(CSHOT *shots, const float *world, const float *vector, int damage);

/**
 * The game has just started a pellet in slot: it carries none of the mod's marks.
 */
void OnPelletSpawned(int slot);

/**
 * Before a pellet's collision each step: a ricochet still leaving the monster it bounced off is
 * moved here instead, and true returned to skip the game's test and move.
 */
bool PelletDeparts(CSHOT *shots, int slot);

/**
 * Dark Cloud Expanded: whether a player pellet is drawn as something else (the Matador's charged
 * pellet flies as the slingshot), so its own sprite is skipped.
 */
bool PelletHidden(int slot);

/**
 * Dark Cloud Expanded's Pocklekul: whether the floor's own spawner leaves this spawn out, keeping
 * the last free monster slot for a summoned pockle while the Pocklekul is in hand.
 */
bool KeepPockleSlot(const CMonstorUnit &unit);

/**
 * A pellet has just planted its hit and ended, on a monster or not: the charged pellets' kick
 * and guard pass, and the ricochet.
 */
void OnPelletHit(CSHOT *shots, int slot, bool monster);

/**
 * Each step of the dungeon loop, beside the main character's effect: the borrowed shots fly.
 */
void StolenShotStep();

/**
 * Each dungeon draw, beside the main character's effect: the stolen shots draw.
 */
void StolenShotDraw();

/**
 * Each step Ruby holds a charge: Mobius Ring's growing damage, and the held ball's size.
 */
void RubyChargeStep(float charge_time, int ball_slot);

/**
 * The damage of a shot Ruby fires: Mobius Ring's after a held full charge, else damage.
 */
int RubyShotDamage(int damage);

/**
 * A shot Ruby just started in effect's slot: its size and hit radius, grown by Mobius Ring
 * for a charged release, back to their own for anything else.
 */
void OnRubyShot(CSHOT_EFFECT *effect, int slot, bool charged);

/**
 * Toan's whirlwind just started in effect's slot: Typhoon's size and reach for it.
 */
void OnToanWhirl(CSHOT_EFFECT *effect, int slot);

/**
 * Whether Toan's charge may become the whirlwind: the skill learned, and a sword that keeps it
 * (the Sword of Zeus gives it up for its own charge).
 */
bool WhirlwindUnlocked();

/**
 * Ungaga's first combo swing is hitting, its spear tip at tip: Hercules' Wrath's primed strike.
 */
void UngagaStrike(const float *tip);

/**
 * A script asks for an item from usable (ended by -1): the floor's key, when Skeleton Key opens
 * its locked door without one, or -1 to let the item window open as it would.
 */
int SkeletonKey(const int *usable);

/**
 * The active character's weapon, copied as it was, has just broken and been taken from the
 * bag: Atlamillia Insurance saves it as a SynthSphere.
 */
void OnWeaponBroke(const WEAPON_HAVE &weapon);

/**
 * A save has been loaded or a new game started: Atlamillia Insurance's waiting spheres are read
 * back from the save's quest file.
 */
void InsuranceLoad();

/**
 * Every monster of a new floor has been placed and the floor's key handed out: Dark Cloud
 * Expanded's miniboss roll.
 */
void OnMonstersPlaced(CMonstorUnit *unit);

/**
 * A weapon from Enhanced's table of the dungeon, for its floor, or -1.
 */
int RandomDungeonWeapon(int dungeon, int floor);

/**
 * Whether the monster in this slot is the Pocklekul's pockle.
 */
bool IsPockleSlot(int monster_no);

/**
 * Whether a pockle's kind is loading mid-floor.
 */
bool QuietModelLoad();

/**
 * Enhanced's clown: picks the two boxes' items for a floor of a dungeon. Returns false to leave
 * them to the game.
 */
bool PieroItems(int map_no, int floor_no, int *item0, int *item1);

/**
 * A floor's chests and atla have just been placed (main_floor 0 for its back floor): Enhanced's
 * chest randomizer rerolls them, then an insured SynthSphere's chest joins them.
 */
void OnFloorEvents(CDungeonMap *map, int floor_no, int main_floor);

/**
 * An attachment has just gone into the bag's slot: an insured chest's SynthSphere takes on the
 * broken weapon's stats.
 */
void OnAttachmentAdded(int slot);

/**
 * The Heal ability's frame counter, which ticks at threshold: Guardian Grace keeps it within a
 * second of the tick while Xiao guards.
 */
int HealCounter(int counter, int threshold);

/**
 * The Heal ability has just given its 1 HP: Guardian Grace's pulse.
 */
void OnHealTick();

/**
 * An ability of the weapon item_no has spent base_whp (its cost before Endurance): paid
 * through the game's own wear on the next walking step, if that weapon is still in hand.
 */
void DrainWhp(int item_no, float base_whp);

/**
 * How much larger than its description a shot effect slot hits (Mobius Ring's grown orbs).
 */
float ShotRadiusScale(const CSHOT_EFFECT *effect, int slot);

/**
 * How many of an item are in carried weapon slots and in storage.
 */
int OwnedCount(int item_no);

/**
 * A magic circle about to work: the circle it works as (Favoured Circles turns bad ones good).
 */
int FavourCircle(int kind);

/**
 * The stat circle with Favoured Circles: its loss lands as a gain. False when the armlet is not
 * owned, so the circle works as it would.
 */
bool FavouredStatCircle(WEAPON_HAVE *weapon, int amp);

/**
 * The rage circle with Favoured Circles: every enemy is slowed instead. False when the armlet
 * is not owned.
 */
bool FavouredRageCircle(CMonstorUnit *unit, int amp);

/**
 * How far fish notice a bait: Bait Flamboyance and Venom Lure added to radius.
 */
float BaitRadius(int item_no, float radius);

/**
 * Whether bait is kept when the float sinks or a fish gets away (Blessed Bait).
 */
bool KeepsBait();

/**
 * The floor's monster models are about to load: drops every borrowed shot copied from the last
 * ones, whose models and textures are about to be overwritten.
 */
void OnMonstersLoading();

/**
 * Each draw of the main character, after its weapon, with the scene's ambient light: the
 * Mirage's decoy, a still copy of Ungaga.
 */
void DecoyDraw(const float *scene_ambient);

/**
 * The dungeon's raster pass, after the floor's torches: the heat shimmer over the Mirage's decoy.
 */
void DecoyHaze();

/**
 * Monster m is drawn stopped: one the Sun Sword's flash has blinded plays its species' guard loop
 * while it lasts, then lowers the guard (its return clip) before it moves again. True when it
 * sets the monster's motion itself, so the stop doesn't freeze it.
 */
bool CowerMotion(int m, CCharacter &chara);

/**
 * A new floor begins: clears what each effect remembers of the last.
 */
void OnFloorStart();

/**
 * Dark Cloud Expanded: draws what Ungaga's Babel's Spear, Cactus and Terra Sword left standing.
 */
void ColumnDraw();

/**
 * Dark Cloud Expanded: stops a monster's move into a column standing on the floor.
 */
bool MonsterBlocked(int monster_no);

/**
 * Dark Cloud Expanded: each turn of the Heal ability's clock, whether the weapon has Heal or not.
 */
void OnHealCycle();

} // namespace expanded


} // namespace dc::game
