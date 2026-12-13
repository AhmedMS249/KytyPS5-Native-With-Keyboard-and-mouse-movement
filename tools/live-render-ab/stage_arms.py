#!/usr/bin/env python3
"""Stage isolated A/B arms for the GTA VI live render / Helix image tests (no game is started here).

Layout under OUT (btrfs reflink copies; nothing outside OUT is written):
  common/AppDir-public   the public v0.1.8 bundle as built (control backend)
  common/AppDir-test     the same bundle with emulator/elf/kyty_emulator_gta_vi (and, given, selector-relocated.sh)
                         replaced by the test build's
  template/              data, config, cache, state, home, control of an existing isolated arm (save copy included)
  template/save-pristine the title's save directory as staged; restored into every run
  arms/<name>.json       {"appdir": "public"|"test", "env": {...}}: the switches of that arm
  effective.template.json the source arm's launch command and environment, with its paths as placeholders
  launch.py              launch.py ARM [--check]: a fresh run directory runs/<ARM>-<time>/ from template/,
                         the arm's switches, logs inside it. --check = the launcher's dry run (no game).

usage: stage_arms.py --out OUT --source-arm DIR --public-appdir DIR --test-elf FILE [--test-selector FILE]
"""
import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys

TRACE_ONLY = ('KYTY_CRITICAL_PATH', 'KYTY_CRITICAL_PATH_DIR', 'KYTY_CRITICAL_PATH_GPU_EVERY', 'KYTY_CRITICAL_PATH_MIB',
              'KYTY_FRAMEGEN_TIMING', 'KYTY_NATIVE_UPSCALER_STALL', 'KYTY_NATIVE_GPU_FLIP_TRACE')

# Every arm: GTA VI live render menu and live FG on (as the packaged title defaults), 4K output, the run's logs.
BASE = {'KYTY_GTA_LIVE_RENDER': '1', 'KYTY_FRAMEGEN_LIVE': '1'}
PROBE = {'KYTY_GTA_IMAGE_PROBE': '1'}


def arms():
    out = {}
    for up, upn in (('hlx_dlss_e', 'dlss'), ('hlx_fsr4', 'fsr4')):
        for fg, fgn in (('off', 'fgoff'), ('fsr3', 'fgon')):
            for start, sn in (('performance', '1080'), ('quality', '1440')):
                common = dict(BASE, KYTY_UPSCALER=up, KYTY_FRAMEGEN=fg, KYTY_UPSCALE_PRESET=start)
                # control: the public v0.1.8 core, exactly as shipped
                out[f'pub-{upn}-{fgn}-{sn}'] = {'appdir': 'public', 'env': dict(common)}
                # test build, default behaviour (+ the read-only probe for evidence)
                out[f'test-{upn}-{fgn}-{sn}'] = {'appdir': 'test', 'env': dict(common, **PROBE)}
                # test build, in-place live resize
                out[f'inplace-{upn}-{fgn}-{sn}'] = {'appdir': 'test', 'env': dict(common, **PROBE, KYTY_GTA_LIVE_INPLACE='1')}
            # the title's history-control image as HLX's reactive / bias mask (KYTY_GTA_TAA_MASK, on in the launcher's
            # GTA VI defaults) off: its meaning is not proven (nativeUpscaler.cpp: "not a proven alpha mask")
            for start, sn in (('performance', '1080'), ('quality', '1440')):
                common = dict(BASE, KYTY_UPSCALER=up, KYTY_FRAMEGEN=fg, KYTY_UPSCALE_PRESET=start)
                out[f'maskoff-{upn}-{fgn}-{sn}'] = {'appdir': 'test', 'env': dict(common, **PROBE, KYTY_GTA_TAA_MASK='0')}
                # the 3x3 neighbour clamp on HLX's jittered colour input (KYTY_HLX_DESPECKLE, on by default) off: it also
                # clamps legitimate single-pixel detail, more of it at lower render sizes
                out[f'nodespeckle-{upn}-{fgn}-{sn}'] = {'appdir': 'test', 'env': dict(common, **PROBE, KYTY_HLX_DESPECKLE='0')}
            if up == 'hlx_fsr4':
                for start, sn in (('performance', '1080'), ('quality', '1440')):
                    common = dict(BASE, KYTY_UPSCALER=up, KYTY_FRAMEGEN=fg, KYTY_UPSCALE_PRESET=start)
                    out[f'srgb-{upn}-{fgn}-{sn}'] = {'appdir': 'test', 'env': dict(common, **PROBE, KYTY_HLX_COLOR_TRANSFER='srgb')}
    return out


LAUNCH = r'''#!/usr/bin/env python3
"""launch.py ARM [--check]: run one staged arm in a fresh isolated directory (see stage_arms.py)."""
import json, os, pathlib, shutil, subprocess, sys, time
here = pathlib.Path(__file__).resolve().parent
if len(sys.argv) < 2 or not (here / 'arms' / (sys.argv[1] + '.json')).exists():
    print('arms:', ' '.join(sorted(p.stem for p in (here / 'arms').glob('*.json'))))
    sys.exit(2)
arm, check = sys.argv[1], '--check' in sys.argv
spec = json.loads((here / 'arms' / (arm + '.json')).read_text())
tpl = json.loads((here / 'effective.template.json').read_text())
run = here / 'runs' / (arm + ('-check-' if check else '-') + time.strftime('%Y%m%d-%H%M%S'))
run.parent.mkdir(exist_ok=True)
subprocess.run(['cp', '-a', '--reflink=always', str(here / 'template'), str(run)], check=True)
save = run / 'data/runtime/_SaveData' / 'PPSA38500'
if save.exists():
    shutil.rmtree(save)
shutil.copytree(run / 'save-pristine', save, symlinks=True)
# The run's own profile and menu files carry the arm's choices (the menu file would otherwise pin the source arm's).
e = spec['env']
for prof in (run / 'config/profiles').glob('PPSA38500-*.json'):
    d = json.loads(prof.read_text())
    d.update(upscale_preset=e['KYTY_UPSCALE_PRESET'], upscaler=e['KYTY_UPSCALER'], framegen=e['KYTY_FRAMEGEN'])
    prof.write_text(json.dumps(d, indent=2))
for menu in (run / 'config/profiles').glob('PPSA38500-*.json.menu.json'):
    menu.write_text(json.dumps({'upscaler': e['KYTY_UPSCALER'], 'framegen': e['KYTY_FRAMEGEN']}))
appdir = str(here / 'common' / ('AppDir-' + spec['appdir']))
sub = lambda s: s.replace('@RUN@', str(run)).replace('@APPDIR@', appdir)
cmd = [sub(a) for a in tpl['cmd']]
env = {k: sub(v) for k, v in tpl['env'].items()}
env.update(spec['env'])
env['KYTY_NATIVE_UPSCALER_LOG'] = str(run / 'upscaler-events.jsonl')
env['KYTY_FRAME_TIMES'] = str(run / 'frames.csv')
env['KYTY_EMULATOR_SELECTOR_DRY_RUN'] = '1' if check else '0'
(run / 'arm.json').write_text(json.dumps({'arm': arm, 'spec': spec, 'cmd': cmd, 'env': env}, indent=1))
log = run / ('dry-run.log' if check else 'game.log')
with log.open('xb') as f:
    rc = subprocess.call(cmd, env=env, cwd=run / 'data/runtime', stdout=f, stderr=subprocess.STDOUT)
print(f'{arm}: exit {rc}; log {log}')
sys.exit(rc)
'''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--source-arm', required=True)
    ap.add_argument('--public-appdir', required=True)
    ap.add_argument('--test-elf', required=True)
    ap.add_argument('--test-selector', help="this branch's beta/packaging/selector-relocated.sh (forwards the new switches)")
    a = ap.parse_args()
    out, src = pathlib.Path(a.out).resolve(), pathlib.Path(a.source_arm).resolve()
    if out.exists():
        sys.exit(f'{out} exists: stage into a new directory')
    out.mkdir(parents=True)
    (out / 'common').mkdir()
    cp = lambda s, d: subprocess.run(['cp', '-a', '--reflink=always', str(s), str(d)], check=True)
    cp(a.public_appdir, out / 'common/AppDir-public')
    cp(a.public_appdir, out / 'common/AppDir-test')
    elf = out / 'common/AppDir-test/emulator/elf/kyty_emulator_gta_vi'
    elf.unlink()
    shutil.copy2(a.test_elf, elf)
    if a.test_selector:
        sel = out / 'common/AppDir-test/selector-relocated.sh'
        sel.unlink()
        shutil.copy2(a.test_selector, sel)
    (out / 'template').mkdir()
    for d in ('data', 'config', 'cache', 'state', 'home', 'control', 'tmp'):
        if (src / d).exists():
            cp(src / d, out / 'template' / d)
    for d in ('trace',):
        (out / 'template' / d).mkdir(exist_ok=True)
    save = out / 'template/data/runtime/_SaveData/PPSA38500'
    if not save.exists():
        sys.exit('the source arm has no PPSA38500 save copy')
    shutil.copytree(save, out / 'template/save-pristine', symlinks=True)
    eff = json.loads((src / 'effective.json').read_text())
    s = str(src)
    sub = lambda v: v.replace(s + '/AppDir', '@APPDIR@').replace(s, '@RUN@')
    tpl = {'cmd': [sub(x) for x in eff['cmd']], 'env': {k: sub(v) for k, v in eff['env'].items() if k not in TRACE_ONLY}}
    for k in ('KYTY_UPSCALER', 'KYTY_FRAMEGEN', 'KYTY_UPSCALE_PRESET', 'KYTY_GTA_LIVE_INPLACE', 'KYTY_GTA_IMAGE_PROBE',
              'KYTY_HLX_COLOR_TRANSFER'):
        tpl['env'].pop(k, None)
    (out / 'effective.template.json').write_text(json.dumps(tpl, indent=1))
    (out / 'arms').mkdir()
    for name, spec in arms().items():
        (out / 'arms' / f'{name}.json').write_text(json.dumps(spec, indent=1))
    (out / 'launch.py').write_text(LAUNCH)
    (out / 'launch.py').chmod(0o755)
    sha = lambda p: hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
    manifest = {'source_arm': s, 'public_appdir': str(pathlib.Path(a.public_appdir).resolve()),
                'public_gta_elf_sha256': sha(out / 'common/AppDir-public/emulator/elf/kyty_emulator_gta_vi'),
                'test_elf': str(pathlib.Path(a.test_elf).resolve()), 'test_gta_elf_sha256': sha(elf),
                'test_selector_sha256': sha(out / 'common/AppDir-test/selector-relocated.sh'),
                'public_selector_sha256': sha(out / 'common/AppDir-public/selector-relocated.sh'),
                'save_pristine_files': sorted(str(p.relative_to(out / 'template/save-pristine'))
                                              for p in (out / 'template/save-pristine').rglob('*') if p.is_file()),
                'arms': sorted(arms())}
    (out / 'STAGE-MANIFEST.json').write_text(json.dumps(manifest, indent=1))
    print(json.dumps({k: manifest[k] for k in ('public_gta_elf_sha256', 'test_gta_elf_sha256')}, indent=1))
    print(f'{len(manifest["arms"])} arms staged in {out}')


if __name__ == '__main__':
    main()
