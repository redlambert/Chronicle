# Handoff: quick-slot Repair Powder fix (Dec 17 2026)

## What happened in play
- Toan, first dungeon, floor 2. Two powders in a Square quick slot were used up with the "Auto Repair" message, the weapon's WHP did not refill, and the weapon broke when it reached 0

## Cause found in code
- `expanded::UseQuickPowder()` (port/src/game/expanded_weapons.cpp), Repair Powder branch, wrote WHP to `NowWeaponHave`
- `NowWeaponHave` points at `WeaponHave`, a copy made by `SetWeaponAttachStatus()` (gameloop.cpp: `NowWeaponHave = &WeaponHave;`). Wear (`BattleSubWeaponDmg` in hitvalue.cpp), the break, and the HUD WHP gauge (shot_freefuncs.cpp) all use the bag weapon `UserStatus->chara_weapons[chara][equipped_weapon_slot[chara]]`
- Result: the powder was used and the message (0xBC, the game's Auto Repair text) and sound played, but the real weapon kept its WHP
- The quick-slot Repair Powder shows the same message as Auto Repair Powder, so either one in the slot reads as "auto repair used"
- Auto Repair Powder's own passive path (hitvalue.cpp) writes the bag weapon and was not changed

## Change in this zip
- port/src/game/expanded_weapons.cpp
  - Repair Powder from a quick slot now repairs the bag weapon, then rebuilds `NowWeaponHave` with `SetWeaponAttachStatus()` and refreshes the hand weapon with `MenuWeaponSpSet(&MainWeapon, weapon)`
  - It is used when the bag weapon's WHP is below max, or when the equipped weapon is the broken starting weapon (`CheckDefaultWeapon() == 0`); the broken starting weapon comes back as item_no + 1 via `WepDataListToHaveCopy()` and `EquipWeaponFrame(&DefaultWeapon, ...)`, the same as the battle menu's Repair Powder (battlemenu.cpp ~5640), including the Osmond effect swap
  - Added includes: menu_dungeon.hpp, menu_misc.hpp
- PORT_CHECKLIST.md: note added to the "Repair and Escape Powders as active items" row

## Not compiled here
- A syntax check could not run in the chat workspace (kazarov/port.h is an external dependency); the GitHub Actions build is the first compile

## Also fixed in this zip (same copy-only problem)
- New helpers in expanded_weapons.cpp (anonymous namespace, after `Curse()`): `HeldWeaponInBag()` returns the active character's equipped bag weapon; `SetHeldWhp(whp)` sets its WHP and rebuilds `NowWeaponHave` with `SetWeaponAttachStatus()`
- Quick-slot Repair Powder now uses `SetHeldWhp()`
- Kitchen Knife Spring's Blessing (`SpringStep()`): the mend on stepping into the spring now goes on the bag weapon
- Maneater Blood Price (in `CurseStep()`): the low-WHP check now reads the bag weapon (the copy was never worn down, so the check could not see low WHP), and the +1 WHP goes on the bag weapon
- No `NowWeaponHave->durability_f =` writes are left in expanded_weapons.cpp

## Miniboss magenta name tag (also in this zip)
- In play the miniboss tag has always shown grey
- Cause: `MonsterNameMake(int, bool)` (menu_misc.cpp) asks `Color2Clut(FONT_COLOR_MAGENTA)`, but `FontColorTbl` (gameutil.cpp) had no magenta entry, so `Color2Clut` returned 0 and entry 0 draws with ClsMes's default grey
- Change: port/src/game/gameutil.cpp, `FontColorTbl` entry 14 (one of seven spare greys, 8 to 14) is now `FONT_COLOR_MAGENTA`. The draw code in clsmes.cpp already had magenta's colours
- Unchecked: game text colour codes can pick table entries by number (clsmes.cpp ~1143). No text in the code base was found picking entry 14, but the game's own text data wasn't searched

## Miniboss Stamina off by default (also in this zip)
- Alec's call: the option is now off by default
- port/src/platform/config.hpp: `miniboss_stamina` defaults to false
- port/src/platform/config.cpp: saved as `game.miniboss_stamina_on`; the old `game.miniboss_stamina` key is still read (so it isn't an unknown key) but its value is dropped, so a config saved while the option was on by default starts off. The Game options row key stays `game.miniboss_stamina` (it's only used for text lookup)
- With it off, minibosses get only the game's own stamina state, the same as their species (it comes and goes); Expanded's scaling is unchanged
- Alec is weighing whether the miniboss rate (about 1 per floor on average, at least one on about 65% of floors) is too high; no change made

## Miniboss hue shift (also in this zip)
- Alec's pick (Option A, random fixed turn per miniboss; he chose A, the random fixed turn was Claude's recommendation)
- Why not palettes: the build loads textures through the baked path (`PortLoadBakedTexture`), which makes every texture full colour (Rgba8), so a palette swap would do nothing
- port/src/game/texture.cpp `Enter()`: after `PortCreateTexture`, textures entered into block 42 (the block `DrawMonstor` reloads) call `PortKeepHueSource(tbp, decoded)`
- port/src/render/texture_registry.cpp/.hpp: `PortKeepHueSource` keeps a copy of the decoded pixels per key; `PortSetDrawHue(degrees)` sets a turn for what's drawn next; `PortTextureFromTex0` (full-colour image branch) swaps in a turned copy while a turn is set, making it on first use with `PortCreateTexture(..., PortTextureOwner::Other)`. `TurnHue` rotates hue in HSV, keeping saturation, value and alpha; greys are left alone. `PortReleaseKey` releases a texture's turned copies with it, and drops a turned copy from its source's list if released on its own
- port/src/game/expanded_enemies.cpp/.hpp: `Miniboss.hue`; `Promote(..., hue = -1)` picks 60 + 30 x Roll(9) degrees; `RestoreMinibosses` passes each saved miniboss's hue back; new `MinibossHue(slot)`
- port/src/game/monstorunit.cpp `DrawMonstor()`: `render::PortSetDrawHue(expanded::MinibossHue(i))` before `character->Draw()`, back to 0 after
- Follow-ups done in this zip:
  - Attachment parts: `InitMonster` code parents them with `frame->SetParent(chara[m][0].frame)`, so they draw inside the body's `Draw()` and take the turn. No change needed
  - Texture animation: `textureanime.cpp` animates by `PortMoveImage` (image region copies). `PortMoveImage` now repeats each move onto every turned copy of the destination, taking the region from the source's turned copy at the same turn (or the untouched source if it keeps no pixels)
  - Hitch: `MinibossesPlaced()` calls `render::PortPrepareHue(hue)` for each miniboss, which makes every kept monster texture's turned copy at that turn during floor load. Costs one copy of every block-42 texture per distinct turn on the floor. A texture that loads after that point still gets its copy on first draw
  - Registry refactor: `TurnedCopy(key, degrees)` (anonymous namespace) finds or makes a turned copy; the resolver, `PortPrepareHue` and the animation mirror all use it
- Still open: grey and dark enemies barely change (HSV turn leaves greys alone and dark stays dark); waiting on Alec's pick
- Paused, not in this zip: the floating-ember floor shadow (dark shadow, red light at its rim fading out across the floor). Alec liked it from a StockCake "Floating Ember Glow" photo; code was written then set back when he chose the hue shift. Building blocks: `GroundShadow` geometry + `GlowDisc` added blend in expanded_effects.cpp, two procedural textures (crisp shadow disc, rim-to-outward glow ring)
