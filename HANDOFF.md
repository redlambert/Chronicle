# Handoff: quest unlocks and weapon looks (zip 21, Dec 19 2026)

Zip: chronicle-unlocks-and-looks.zip. Untested, and not compiled in the chat workspace (the game headers need Kazarov's generated SDK headers); the GitHub Actions build is the first compile. port/src/game/town_moveset.cpp did pass a clang syntax check.

## Alec's decisions in this chat
- Quest content only (not gameplay) waits for the second area: a quest giver in Norune, Matataki, Queens or Muska Lacka offers "Any quests for me?" only once they're taken care of (house parts all in AND outdoor wish met), locked in the first time
- Brownboo and Yellow Drops keep their unlocks: Pickle, Mint, the Demon Shaft rumour (only the tower hint until the Demon Shaft has been entered), the crystal puzzle
- The Mayor's "Any quests for me?" shows only once Norune is at 100% (Norune's completion event seen). After that his not-yet lines follow the story: Chronicle 2 held, game cleared, 3 or more characters, else "come back when you're more experienced"
- His Dark Genie line is on the moment the game is cleared, not when the Demon Shaft is entered
- Spirit Beast: only the float-up, floor probe, glow and pellet shrink; the wings, mask and cape are held off
- He is starting a new game for the playthrough, so quests already under way on an old save don't matter

## Changes
- port/src/quest/enhanced_quests.cpp
  - `TakenCareOf(quest_id, town, model_code)`: finds the villager in `EdEventInfo.villagers` by model code (same match as the framework), takes their house plot (`character_no`); taken care of = `RequestMet(town, plot)` where the plot has a wish, else `PartComplete(town, plot)`; no house (-1) = nothing to wait for. Locked in with the flag `cared_<quest id>` in the "enhanced" progress (quests.json). Only checked in the town itself (`NowEditMap`). Added to hunts, fishing quests and rumours (Brownboo's falls through to `Always()`)
  - `PlotHasWish`: the wish plots per town, read off editground.cpp's request checks: Norune 0-7, Matataki 0-7, 14, 16, Queens 0-9, Muska Lacka 0-7, 10
  - Mayor: option gated on `SV_GEORAMA_DATA::request_event_flag` of Norune (the same int editloop.cpp reads as `complete_event_seen`, set by the completion event 0x83 that plays when every request is met). Journey line at `PartySize() >= 3`. Dark Genie line on `Flag("game_cleared")`
  - `EnhancedGameCleared()` sets `game_cleared` (console `[Mayor] game cleared`)
- port/src/quest/enhanced.hpp: `EnhancedGameCleared()` declared
- port/src/game/memcard.cpp: the ending's save menu (`SAVE_MENU_MODE_ENDING`) calls `dc::quest::EnhancedGameCleared()` before the save is written, so the flag lands in that save's quests.json
- port/src/game/expanded_weapons.cpp
  - `PelletSpriteItem`: Double Impact (and its sphere on Super Steve) draws the Steel Slingshot's cell
  - `GraceStep`: Angel Gear guard start arms `NewChangeFx` (as movechara.cpp's GAME_TASK_CHARA_CHANGED does), plays SE 0xF through `SndSeSeqPlayStop(0xF, 90, 0)`, flash `setUnitAmbientAnime(60, 1, 130, 114, 75)`; console `[AngelGear]`
  - Matador: `Pellet::hidden`, `BullLaunch/BullStep/BullDraw`; `FloorModel::Draw` takes an optional tint and dim (ambient = ambient x dim + tint). Console `[Matador]`
  - Cat: float-up splice at file load (`moveset::SpliceCatFloat`), clip `kCatFloat` {285, 294, 0.75}, phase `Float` between Ready and Leap (jump at motion frame 293 or after 40 steps), the float pose held to t = 0.5 of the leap then the leap clip; `CatFloor()` probe (setCollisionData + three CheckHit casts, mode 1) in Fall, Seek and the leap's landing; launch ground = target's height else Xiao's; glow via `fx::GlowDisc` between frames "kosibone" and "sebone2" (console says whether they were found; falls back to 3 units above the root); pellet sprite drawn shrinking at the cat while it grows in
- port/include/game/expanded_weapons.hpp: `PelletHidden(slot)`
- port/src/game/shot_effect.cpp: `CSHOT::draw` skips hidden pellets
- port/src/game/town_moveset.cpp, port/include/game/town_moveset.hpp: `SpliceCatFloat(cat, donor, out, log)`: boundary keys at 160 and 169 on every donor track (SampleTrack), then `SpliceByJoint` 160..169 into 285..294; logs tracks written, joints missing, and whether the cat already had keys there
- PORT_CHECKLIST.md: rows for Double Impact, Matador, Spirit Beast, Angel Shooter, Quest talk menus and the Mayor; counts and order of work

## Unverified (from code reading only)
- That the s86 cat and e04c04cat share joint names (the splice logs it)
- That the cat's torso bones are named "kosibone" and "sebone2" in the s86 file (Expanded renames them cat_kosibone / cat_sebone2 in its own pack; the console logs found or not)
- The Matador tint numbers come from Expanded's ambient add; the port's ambient scale may differ
- `request_event_flag` being set by the completion event's script (inferred: editloop.cpp would otherwise replay the event every time Georama mode closes)

## Still open from before
- Miniboss hue turn: grey and dark enemies barely change; waiting on Alec's pick
- Paused: the floating-ember floor shadow
- Alec was weighing whether the miniboss rate is too high; no change
- The Mayor's Enhanced "mid-journey" address 0x21CE702A is unmapped; Alec chose 3 characters instead
- Spirit Beast wings, mask and cape: held off. Expanded builds them into a new cat model (CatWingGraft.cs, CatCapeBake.cs, CatMaskBake.cs, ~2,000 lines); its wing and cape textures are flat colours it makes itself and its mask shape is drawn by code, which conflicts with Alec's no-generated-textures rule, so ask him before any of it
