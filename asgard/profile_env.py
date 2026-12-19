#!/usr/bin/env python3
"""The launch settings a game's profile gives the host, for Linux (Asgard OS): what the Android app's launcher adds from the profile at every start.

Since 0.2.x the host is one program for every game (NX_GENERIC_HOST): the profile's constants come from the pack (profile.bin, game.tsv), but its row sets
reach the host only as DM_* variables, which the Android launcher builds from game.tsv (android/app/build.gradle's ueMallocOf, fpsLockerOf, fpsLockOf,
drsFloorOf, fpsLockerPlanOf; GameActivity.settingsEnv). Without them a Linux start lost every game's engine frame-limit rows, reviewed FPSLocker writes and
plans, dynamic-resolution floors and Unreal allocator rows. This prints them as NAME=value lines, one a line, for peanuts.sh to export:

    asgard/profile_env.py <pack folder>

The rows are serialized and checked as build.gradle does (a malformed row is left out with a note on stderr, where the gradle build would stop: a pack
made elsewhere should still start). The frame plan follows GameActivity: a profile whose FPSLocker plan is for other main builds starts the game at its
own rate (Game owned), unless the profile has an engine frame-limit row (fps_lock) for this main, which Asgard's frame rate cap then drives (Persona 5
Royal 1.0.0). Player choices (the frame rate cap, Display, FSR...) are Asgard's own settings, which peanuts.sh exports; they are not read here.
"""
import re
import sys
from pathlib import Path

LOCKER_KINDS = {'zero_i32', 'target_f32', 'frame_ms_f32', 'frame_ms2_f32', 'vsync_u32', 'inverse_f32', 'frame_scaled_f32', 'target_scaled_f32',
                'time_ratio_f32', 'flag_cap_u8', 'target_i32', 'zero_u16', 'time_step_pair_f32', 'constant_i32', 'elapsed_fps_f32', 'flag_cap_u32_gt',
                'step_ticks_u32', 'target_offset_f32', 'frame_offset_ms_f32', 'vsync_index_u32', 'vsync_floor_u32', 'zero_u8'}
LOCK_KINDS = {'fps_f32', 'vsyncs_i32', 'ms_f32', 'fps_i32', 'ticks_u32', 'secs_f32', 'mode_u32', 'fps_f64', 'min_vsyncs_i32', 'extra_vsyncs_u8',
              'interval_i32', 'interval_mode_u32'}
UE_KINDS = {'UE5', 'UE4_27', 'UE5_6', 'UE3', 'UE4_20'}
BUILD = re.compile(r'[0-9a-f]{32}')


def rows(text, key):
    """game.tsv's rows of key, each split on tabs (tsvRows)"""
    return [line.split('\t') for line in text.splitlines() if line.startswith(key + '\t')]


def note(msg):
    print(f'profile_env: {msg}', file=sys.stderr)


def joined(text, key, ok, take):
    """The rows of key that ok accepts, each as take(row) joined by ',', the rows by ';'; a refused row is left out with a note"""
    out = []
    for c in rows(text, key):
        if ok(c): out.append(','.join(take(c)))
        else: note(f'a malformed {key} row is left out: {chr(9).join(c)}')
    return ';'.join(out)


def ue_malloc(text):
    def ok(c):
        c = [x.strip() for x in c]
        return (len(c) == 7 and BUILD.fullmatch(c[1]) and c[2] in UE_KINDS and all(re.fullmatch(r'0x[0-9a-f]{1,16}', x) for x in c[3:6])
                and re.fullmatch(r'0x[0-9a-f]{1,8}', c[6]))
    return joined(text, 'ue_malloc', ok, lambda c: [x.strip() for x in c[1:7]])


def fpslocker(text):
    ok = lambda c: (len(c) == 6 and BUILD.fullmatch(c[1]) and c[2] in LOCKER_KINDS and re.fullmatch(r'[@%]?0x[0-9a-f]+(/0x[0-9a-f]+){0,4}', c[3])
                    and c[4] in ('1', '2'))
    a, b = joined(text, 'fpslocker', ok, lambda c: c[1:6]), joined(text, 'fps_memory', ok, lambda c: c[1:6])
    return ';'.join(x for x in (a, b) if x)


def fps_lock(text):
    ok = lambda c: (len(c) == 7 and BUILD.fullmatch(c[1]) and c[2] in LOCK_KINDS and re.fullmatch(r'@0x[0-9a-f]+|0x[0-9a-f]+(/0x[0-9a-f]+){1,4}', c[3])
                    and c[4] in ('1', '2') and re.fullmatch(r'[0-9]{1,10}', c[5]) and re.fullmatch(r"[A-Za-z0-9 ._/()'+:-]{1,47}", c[6]))
    return joined(text, 'fps_lock', ok, lambda c: c[1:7])


def drs_floor(text):
    rs = rows(text, 'drs_floor')
    if len({c[1] if len(c) > 1 else '' for c in rs}) != len(rs):
        note('two drs_floor rows for one build: none is passed'); return ''
    pair = r'@0x[0-9a-f]+=0x([0-9a-f]{8}|[0-9a-f]{16})'
    ok = lambda c: (len(c) == 6 and BUILD.fullmatch(c[1]) and re.fullmatch(r'@0x[0-9a-f]+', c[2]) and re.fullmatch(r'0x[0-9a-f]{8}', c[3])
                    and re.fullmatch(pair + r'(/' + pair + r'){0,7}', c[4]) and re.fullmatch(r"[A-Za-z0-9 ._()'+:-]{1,47}", c[5]))
    return joined(text, 'drs_floor', ok, lambda c: c[1:6])


def fpslocker_plan(text):
    ok = lambda c: len(c) == 5 and BUILD.fullmatch(c[1])
    a, b = joined(text, 'fpslocker_plan', ok, lambda c: c[1:5]), joined(text, 'fps_plan', ok, lambda c: c[1:5])
    return ';'.join(x for x in (a, b) if x)


def flag(text, key):
    """A switch row: on when the profile has the row at all, whatever it holds (build.gradle: tsvRows(g, key).isEmpty() ? '' : '1')"""
    return bool(rows(text, key))


def main_build(pack_tsv):
    """The main module's build ID the pack's code was rewritten from (pack.tsv build rows, Pack.builds)"""
    for c in rows(pack_tsv, 'build'):
        for b in c[1:]:
            k, _, v = b.partition('=')
            if k == 'main' and v: return v.strip().lower()
    return ''


def env(game_tsv, pack_tsv):
    """The NAME=value pairs, in GameActivity's order"""
    out = []
    main = main_build(pack_tsv)
    plan, locker, locks = fpslocker_plan(game_tsv), fpslocker(game_tsv), fps_lock(game_tsv)
    plan120 = bool(rows(game_tsv, 'fps_plan_120'))
    plan_main = {r.split(',', 1)[0] for r in plan.split(';') if r}
    lock_main = {r.split(',', 1)[0] for r in locks.split(';') if r}
    has_plan = not plan or main in plan_main   # Profile.fpsLockerPlanMatches: a profile without a plan has nothing to miss
    owned = not has_plan and main not in lock_main   # ASGARD: an engine frame-limit row for this main is a lock the cap drives
    ue = ue_malloc(game_tsv)
    if ue: out.append(('DM_UE_MALLOC', ue))
    if owned:
        out += [('DM_FPSLOCKER', ''), ('DM_FPSLOCKER_OWNED', '1'), ('DM_FPSLOCKER_INTERVAL', '0'), ('DM_FPS_TARGET', '0'), ('DM_FPS_LIMIT', '0'),
                ('DM_PRESENT_INTERVAL', 'game'), ('DM_FPS_DECOUPLE', '0')]
        note(f'main {main or "?"} has none of the profile\'s FPSLocker plans and no frame-limit row: the game runs at its own rate (Game owned)')
    else:
        if not plan120 and (locker or plan) and has_plan: out.append(('DM_FPSLOCKER_INTERVAL', '1'))
        if has_plan and plan: out.append(('DM_FPSLOCKER_PLAN', plan))
        if not plan120 and locker: out.append(('DM_FPSLOCKER', locker))
    if locks: out.append(('DM_FPS_LOCK_ROWS', locks))
    floors = drs_floor(game_tsv)
    if floors: out.append(('DM_DRS_FLOOR_ROWS', floors))
    if flag(game_tsv, 'thermal_cap'): out.append(('DM_THERMAL_CAP', '1'))
    if flag(game_tsv, 'fps_step_elapsed'): out.append(('DM_FPS_ELAPSED_STEP', '1'))
    return out


def main(argv):
    if len(argv) != 2:
        print(__doc__.split('\n\n')[2].strip(), file=sys.stderr); return 2
    pack = Path(argv[1])
    try:
        game_tsv = (pack / 'game.tsv').read_text(encoding='utf-8')
    except OSError as e:
        note(f'no profile in the pack ({e}): nothing to add'); return 0
    try: pack_tsv = (pack / 'pack.tsv').read_text(encoding='utf-8')
    except OSError: pack_tsv = ''
    for k, v in env(game_tsv, pack_tsv):
        print(f'{k}={v}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
