# Architecture: one core, games as data

Peanuts Native runs every Switch 1 game on the same core. A game's profile describes the game or makes it better than on the
console; it is meant never to be the setting that makes the game work. Adding a game is meant to be a change to its own profile
folder only. This page is the target; the Levels section shows how far the repository is from it today.

## Rules

- **P1 One core.** The runtime host (`dm/host`), the graphics replay (`dm/gfx/vk_android`, `dm/gfx/nvn`), the code rewriter
  (`dm/tools/patch_nso.py` and the files in `scripts/pack_android.py` `REWRITER`) and the shader translator (`dm/gfx/tools/dmsh_*`,
  `vk_android_*`) are the same for every game.
- **P2 A profile describes or improves.** Allowed in `dm/games/<title ID>/`: the game's identity, its memory layout, build data for
  the builder (shader tables), enhancements (frame rate, aspect, resolution choices) and game facts the host cannot find out by itself.
  Key test: remove the key once; if the game still works, only worse, it is an enhancement or a game fact; if it breaks, the cause
  is in the core.
- **P3 A core gap is debt, not a feature.** A key the ledger in `dm/tools/docs_patches.py` marks `goal: host` (for example
  `tex_flush_upload`) hides a core problem. It stays only with the condition that removes it. Ask for the core fix with the
  "Core fix request" issue form instead of adding a new one. A few ledger `goal: host` keys (for example `gpu_timestamps`) are game
  facts awaiting reclassification; those need no issue.
- **P4 Versioned seams.** The pack format (`pack.tsv` `format 1`) is never bumped silently; new information goes in optional rows.
  The rewriter key stays a byte hash: an edit that does not change the output adds a verified `dm/tools/rewriter_equiv/` copy in the
  same pull request. Gate numbers between rewritten code and the host are only appended, never renumbered or reused
  (`peanuts/obs-gates.tsv`, checked by `peanuts/tests/test_obs_gates.py`).
- **P5 Shared code never names a game.** No title ID, build ID or game-only branch in shared code. A game's difference is a key or a
  row in its profile. Code for one game's feature (a mod's cups and HUD, for example) is moving to a mod library loaded only for it.
- **One-game changes in shared code** ship on for every game after the maintainer's multi-game check (the standard set: Hollow
  Knight, Super Mario Odyssey, Mario Kart 8 Deluxe, Octopath Traveler 0, plus the games the change names). If a fix cannot pass, it is
  a ledgered core-gap key with the condition that removes it and the owner's OK, or it does not land.
- **Profile code** (`patches.py`) ships with the app and uses only `nso_asm`, `struct` and the rewriter's `ctx` helpers (`here`, `emit`,
  `state`, `site`, `put`, `render_scale`; `peanuts/tests/test_patch_api.py`). A need beyond them becomes a rewriter helper. Each patch's
  `BINDING` purpose says what it is: frame rate and power are enhancements; address space, race and runtime are repairs, which
  `game_levels.py` counts and which become rewriter or host work.

## Levels

`python3 peanuts/scripts/game_levels.py` prints how deep each game reaches into shared code (CI prints it on every pull request):
L0 data only, L1 a core-gap key or a `DM_` option row, L2 code in the profile (`patches.py`), L3 named in shared code. The aim is
that L3 reaches zero and L1 shrinks as core gaps are fixed. L1 counts every ledger `goal: host` key; a few of them (for example
`gpu_timestamps`) are still to be reclassified as game facts.

## Guardrails

`peanuts/scripts/pr_ready.py` warns (one release as warnings, then must-fix):

- `gameid`: a title or build ID added to shared code (`peanuts/scripts/check_game_ids.py`; today's ones are in
  `peanuts/game-ids-allowlist.tsv`, a list that only shrinks).
- `key`: a new `game.tsv` key without a profile that sets it, or without its ledger row.
- `regress`: a change to shared runtime code: list in the pull request the games you ran it on; the maintainer adds the multi-game
  check before it lands (a warning, not yet a required check).
- `chain`: a shader chain change without a per-game impact table in the pull request body (today a text check only).
- `rewriter`: an edit of only comments, docstrings or formatting to a rewriter file without its `dm/tools/rewriter_equiv/` copy (whose
  output the author checks is the same), which would make every pack rewrite.
