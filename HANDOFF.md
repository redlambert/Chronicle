# Handoff: partials matched to the mods (zip 23, Dec 20 2026)

Zip: chronicle-pockle-own-slot.zip, which also carries zip 22 (chronicle-partials-matched.zip), not uploaded before it. Untested and not compiled in the chat workspace (the game headers need Kazarov's generated SDK headers); the GitHub Actions build is the first compile. Zip 21 (quest unlocks and weapon looks) is already on the fork.

## Alec's decisions in this chat
- Of the "Done, partial" rows that are obviously different from the mods, these were picked to match: Confuse ABS, Pockle Call's slot (keep slots free rather than a private monster manager), Sun Sword's blinded enemies, Super Steve's wind burst
- Minibosses keep taking status hits like their species, on purpose: Expanded's immunity is an accident of its stat write, and Alec prefers the non-bug version
- Not picked (still open): the pockle's thrown shots, the shared torch-flame sprite for Sun Sword / Matador / the cat (would need the floor's torch textures and a palette tint per weapon), Matador's launch pose
- Chronicle's own quests (the Mayor's supplies, Carl's slingshot) stay as they are
- SELECT opens the dungeon character ring; D-pad Up is the element picker. Both mods keep character switching on SELECT too

## Changes
- port/src/game/expanded_weapons.cpp
  - Sun Sword: `CowerMotion` now returns whether it set the motion. Steps per monster: Enter (guard loop from its first key), Hold (loop plays while stopped), Lower (return clip once, flags 2|4, stop_timer held at 2 until `motion_state == 3`). Return clip = loop + 1, none for e31a, e69a, e86a (from Expanded's GameData/EnemyGuardMotions.cs; c21a 22 -> 23 fits the rule)
  - Pockle Call (Alec: it must never fail; dropping a species was refused): `PockleKindSlot` loads the pockle into kind slot 9 (`kPockleOwnSlot`), past the floor's 9, from its own allocator (`g_pockle_alloc` over a 2 MB static store), restoring `model_count` after `SetupBaseModel` so the floor's spawner never picks it; `g_pockle_loaded_kind` reuses it and is cleared in `OnMonstersLoading` (the floor's load replaces the monster textures). `PockleSlotKept()` (public `KeepPockleSlot()`) keeps the last free monster slot while `PockleSummoner() >= 0` and no pockle stands. The old shared-buffer room check (kPockleModelRoom) is gone
- port/include/game/monstorunit.hpp: `base_chara`, `model`, `script_data` are 10 long (the 10th for the pockle). The size STATIC_ASSERT is empty in port builds (include/port.h), and nothing reads the unit by raw offset
  - Heaven's Cloud wind burst (`CloudWind`): the summon smoke is replaced by `MasekiEffect[3]` (the thrown Wind Gem's resident effect) set at the impact, `SetDmg(0)` and `SetLifeTime(1)` so it never hit-tests (life_time is decremented before the hit check in shot_effect.cpp); the burst's own hits are unchanged. Console `[HeavensCloud]` if the gem effect has no free slot
- port/include/game/expanded_weapons.hpp: `CowerMotion` returns bool; `KeepPockleSlot(const CMonstorUnit &)`
- port/src/game/monstorunit.cpp: `DrawMonstor` skips the stop freeze for a cowering monster; the floor spawner (`SetupMonstor`'s placement loop) stops placing when `KeepPockleSlot` says so
- PORT_CHECKLIST.md: Confuse and Secret Armlet moved to Done (both checked against the code: friendly-fire hits have owner -1, so a kill credits nobody; Expanded's favoured Rage circle slows enemies too); rows updated for Sun Sword, Pockle Call, Super Steve, Miniboss scaling; counts 120 done, 25 partial

## Unverified (code reading only)
- That each species' guard loop clip loops by itself with motion flags 0 (the game's default for a clip without flag 2)
- That the Wind Gem effect plays its look with its hits switched off by `SetLifeTime(1)`; its own phase sounds may play with the Wind Gem sound
- The floor spawner change only covers the placement loop in monstorunit.cpp; scripted spawns (btsysscript.cpp `_SET_MONSTOR_ID`) are left alone, since story and boss events need them
- That the pockle's textures fit in the monsters' texture block (42) alongside the floor's; the old shared-slot path had the same need

## Still open from before
- Miniboss hue turn: grey and dark enemies barely change; waiting on Alec's pick
- Paused: the floating-ember floor shadow
- Alec was weighing whether the miniboss rate is too high; no change
- Spirit Beast wings, mask and cape: held off; ask Alec before any of it (Expanded's textures for them are generated, against his rule)
- Zip 21's unverified items: the cat float-up splice (joint names), the cat glow bones (kosibone / sebone2), Matador's tint scale
