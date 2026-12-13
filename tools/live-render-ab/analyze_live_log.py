#!/usr/bin/env python3
"""Summarise a GTA VI live render-size / Helix run from Kyty's logs.

Reads the game log (stderr: "[native upscaler] {json}", "[live transition] ...") and/or the upscaler event file
(KYTY_NATIVE_UPSCALER_LOG, one JSON object per line). Reports, per live transaction: its phases with their monotonic
times, whether the step kept the helper (KYTY_GTA_LIVE_INPLACE) or restarted it, whether HLX completed a 4K composite
at the new size, and the reply time of the first frame there. With KYTY_GTA_IMAGE_PROBE=1 it adds, per render
generation and size: the share of TAA invocations that ended as HLX frames, frames lost to an unresolved composite,
title-TAA waits by reason, the forwarded jitter range verdict, and the title's 1x1 exposure image values.

It classifies what the log can prove about a soft or hazy picture after a step (see REASONS). Nothing here measures
the picture itself: use compare_crops.py on matching screenshots for that.

usage: analyze_live_log.py LOG [LOG...] [--json OUT.json] [--hdr]   (--hdr: the run used HDR output)
"""
import json
import re
import sys

EVENT = re.compile(r'(\{"event":.*\})\s*$')
TRANSITION = re.compile(r'^\[live transition\] (\S+) target=(-?\d+) height=(\d+) render=(\d+)x(\d+) mono=([\d.]+)')

REASONS = {
    'fallback_taa': 'title TAA instead of HLX after the step (wait_size / wait_helper dominate the new size)',
    'unresolved_frames': 'frames whose TAA was skipped but whose composite did not take HLX (showed the jittered scene)',
    'jitter_scale': 'forwarded jitter outside the +-0.5 px range a Halton sequence has (guide scale suspect)',
    'wrong_output': 'HLX completed at an output other than 3840x2160',
    'helper_failed': 'hlx_failed after the step (timeout / status)',
    'no_hlx_at_new_size': 'no completed HLX composite at the new size was logged',
    'inplace_fallback': 'in-place step fell back to a helper restart',
    'hdr_flags_on_sdr': 'HLX created with HDR (0x1) or auto exposure (0x20) on an SDR run: the display-referred scene treated as linear HDR',
}


def events(paths):
    out = []
    for path in paths:
        with open(path, errors='replace') as f:
            for n, line in enumerate(f):
                line = line.rstrip('\n')
                m = TRANSITION.match(line)
                if m:
                    out.append({'event': '_transition_line', 'label': m[1], 'target': int(m[2]), 'height': int(m[3]),
                                'render': [int(m[4]), int(m[5])], 'mono': float(m[6]), '_src': f'{path}:{n + 1}'})
                    continue
                m = EVENT.search(line)
                if not m:
                    continue
                try:
                    e = json.loads(m[1])
                except json.JSONDecodeError:
                    continue
                e['_src'] = f'{path}:{n + 1}'
                out.append(e)
    # The same event can be in both the game log and the event file: keep the first copy of identical objects.
    seen, uniq = set(), []
    for e in out:
        key = json.dumps({k: v for k, v in e.items() if k != '_src'}, sort_keys=True)
        if e['event'] in ('live_switch', 'live_inplace', 'render_generation', 'menu_resolution', 'hlx_failed') and key in seen:
            continue
        seen.add(key)
        uniq.append(e)
    return uniq


def transactions(evs):
    """Live transactions from live_switch events (JSON form preferred; the stderr form when no JSON exists)."""
    sw = [e for e in evs if e['event'] == 'live_switch']
    if not sw:
        sw = [dict(e, phase=e['label'], render_h=e['height']) for e in evs if e['event'] == '_transition_line']
    out, cur = [], None
    ends = {'network_active', 'inplace_active', 'native_active', 'render_confirmed', 'already_selected', 'memory_guard',
            'fg_drain_timeout'}
    for e in sw:
        ph = e.get('phase')
        if cur is None:
            cur = {'target': e.get('target'), 'render_h': e.get('render_h'), 'phases': [], 'from': e.get('render')}
        cur['phases'].append({'phase': ph, 'mono': e.get('mono'), 'render': e.get('render'), 'level': e.get('level')})
        if ph in ends or ph.endswith('failed') or ph.endswith('timeout') or ph in ('configuration_changed', 'start_not_idle',
                                                                                    'start_refused', 'level_mismatch',
                                                                                    'title_size_mismatch', 'gpu_size_unconfirmed',
                                                                                    'inplace_backend_failed'):
            # A step that is followed by a network start continues as the same transaction.
            if ph == 'render_confirmed' and cur.get('render_h'):
                pass
            cur['end'] = ph
            out.append(cur)
            cur = None
    if cur is not None:
        cur['end'] = None
        out.append(cur)
    for t in out:
        ms = [p['mono'] for p in t['phases'] if p.get('mono') is not None]
        t['seconds'] = round(ms[-1] - ms[0], 3) if len(ms) > 1 else 0.0
        names = [p['phase'] for p in t['phases']]
        t['in_place'] = 'title_resize_inplace' in names
        t['restart'] = 'retire_helper' in names or 'inplace_fallback_restart' in names or 'start_network' in names
        t['ok'] = t['end'] in ('network_active', 'inplace_active', 'native_active', 'render_confirmed', 'already_selected')
    return out


def probe_windows(evs):
    return [e for e in evs if e['event'] == 'gta_image_probe']


def summarise(evs, hdr_run=False):
    s = {'transactions': transactions(evs), 'reasons': [], 'notes': []}
    s['generations'] = [{k: e.get(k) for k in ('generation', 'why', 'level', 'output_h')} for e in evs if e['event'] == 'render_generation']
    s['inplace'] = [{k: v for k, v in e.items() if k != '_src'} for e in evs if e['event'] == 'live_inplace']
    s['completed_sizes'] = [{'render': e.get('render'), 'output': e.get('output')} for e in evs if e['event'] == 'menu_resolution']
    s['hlx_failed'] = [{k: v for k, v in e.items() if k != '_src'} for e in evs if e['event'] == 'hlx_failed']
    s['jitter'] = [{k: e.get(k) for k in ('generation', 'render', 'max_abs', 'verdict')} for e in evs if e['event'] == 'gta_jitter_range']
    s['settings'] = [{k: e.get(k) for k in ('upscaler', 'preset', 'level', 'output_h', 'in_place')} for e in evs if e['event'] == 'settings']
    s['layout_flags'] = [e.get('flags') for e in evs if e['event'] == 'hlx_connected']
    # Probe windows per (generation, render).
    per = {}
    for w in probe_windows(evs):
        key = (w.get('generation'), tuple(w.get('render') or []))
        a = per.setdefault(key, {'generation': key[0], 'render': list(key[1]), 'windows': 0, 'seconds': 0.0, 'armed': 0, 'hlx': 0,
                                 'lost': 0, 'wait_size': 0, 'wait_helper': 0, 'live_transition': 0, 'jitter': None,
                                 'exposure': None})
        a['windows'] += 1
        a['seconds'] += w.get('seconds') or 0.0
        for k in ('armed', 'hlx', 'lost', 'wait_size', 'wait_helper', 'live_transition'):
            a[k] += (w.get('routes') or {}).get(k, 0)
        if (w.get('jitter') or {}).get('n'):
            a['jitter'] = w['jitter']
        if (w.get('exposure') or {}).get('reads'):
            a['exposure'] = w['exposure']
    for a in per.values():
        inv = a['armed'] + a['wait_size'] + a['wait_helper'] + a['live_transition']
        a['invocations'] = inv
        a['hlx_share'] = round(a['hlx'] / inv, 4) if inv else 0.0
    s['per_size'] = sorted(per.values(), key=lambda a: (a['generation'] or 0, a['render']))

    # What the log proves about each completed render step.
    for t in s['transactions']:
        if not t.get('render_h'):
            continue
        h = t['render_h']
        new = [a for a in s['per_size'] if a['render'] and a['render'][1] == h]
        done = [c for c in s['completed_sizes'] if c['render'] and c['render'][1] == h]
        if not done:
            s['reasons'].append(('no_hlx_at_new_size', h))
        for c in done:
            if c['output'] != [3840, 2160]:
                s['reasons'].append(('wrong_output', h, c['output']))
        for a in new:
            if a['invocations'] >= 60 and a['hlx_share'] < 0.9 and (a['wait_size'] + a['wait_helper']) > a['hlx']:
                s['reasons'].append(('fallback_taa', h, a['hlx_share'], a['wait_size'], a['wait_helper']))
            if a['lost'] > 0:
                s['reasons'].append(('unresolved_frames', h, a['lost']))
            if a['jitter'] and a['jitter'].get('verdict') not in ('ok', None):
                s['reasons'].append(('jitter_scale', h, a['jitter']))
    if any(e.get('phase') == 'fallback' for e in s['inplace']):
        s['reasons'].append(('inplace_fallback',))
    # GTA VI's SDR composite route strips HDR and auto exposure (0x58; 0x158 with KYTY_HLX_COLOR_TRANSFER=srgb). The HDR
    # composite variant keeps 0x79. On an SDR run (the default; --hdr for an HDR one) 0x1 or 0x20 is a wrong setup.
    for f in s['layout_flags']:
        try:
            v = int(str(f), 0)
        except ValueError:
            continue
        if (v & 0x21) and not hdr_run and any(e['event'] == 'hlx_composite' for e in evs):
            s['reasons'].append(('hdr_flags_on_sdr', hex(v)))
    if s['hlx_failed']:
        s['reasons'].append(('helper_failed', len(s['hlx_failed'])))
    if not probe_windows(evs):
        s['notes'].append('no gta_image_probe lines: run with KYTY_GTA_IMAGE_PROBE=1 for per-size route and jitter evidence')
    return s


def markdown(s):
    out = ['# Live render-size run summary', '']
    out.append('## Transactions')
    out.append('| # | target | height | in place | restart | end | seconds | phases |')
    out.append('|---|---|---|---|---|---|---|---|')
    for i, t in enumerate(s['transactions']):
        out.append(f"| {i} | {t.get('target')} | {t.get('render_h')} | {int(t['in_place'])} | {int(t['restart'])} | {t['end']} | "
                   f"{t['seconds']} | {' > '.join(p['phase'] for p in t['phases'])} |")
    out += ['', '## Per render generation and size (KYTY_GTA_IMAGE_PROBE)']
    out.append('| gen | render | seconds | TAA inv. | HLX share | lost | wait size | wait helper | transition | jitter max | verdict | exposure last |')
    out.append('|---|---|---|---|---|---|---|---|---|---|---|---|')
    for a in s['per_size']:
        j = a['jitter'] or {}
        ex = a['exposure'] or {}
        out.append(f"| {a['generation']} | {'x'.join(map(str, a['render']))} | {a['seconds']:.1f} | {a['invocations']} | {a['hlx_share']:.3f} | "
                   f"{a['lost']} | {a['wait_size']} | {a['wait_helper']} | {a['live_transition']} | {j.get('max_abs')} | {j.get('verdict')} | "
                   f"{ex.get('last')} |")
    out += ['', '## In-place events', '```']
    out += [json.dumps(e) for e in s['inplace']] or ['(none)']
    out += ['```', '', '## Completed HLX composite sizes (menu_resolution)', '```']
    out += [json.dumps(c) for c in s['completed_sizes']] or ['(none)']
    out += ['```', '', '## Reasons the log supports']
    if not s['reasons']:
        out.append('- none found')
    for r in s['reasons']:
        out.append(f"- `{r[0]}`: {REASONS[r[0]]} {list(r[1:]) if len(r) > 1 else ''}")
    for n in s['notes']:
        out.append(f'- note: {n}')
    return '\n'.join(out) + '\n'


def main(argv):
    js = None
    if '--json' in argv:
        i = argv.index('--json')
        js = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    hdr = '--hdr' in argv
    argv = [a for a in argv if a != '--hdr']
    if not argv:
        print(__doc__)
        return 2
    s = summarise(events(argv), hdr)
    sys.stdout.write(markdown(s))
    if js:
        with open(js, 'w') as f:
            json.dump(s, f, indent=1, default=list)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
