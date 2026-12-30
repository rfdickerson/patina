"""Run from repo root on Linux with GNU time, Sculta and a release build of Patina."""
import json
import platform
import subprocess
import sys
import tempfile
from pathlib import Path

binary = 'build/patina/patina'
rook = Path('examples/rook-12')
cases = {
    'Northline 04': ['examples/relay.glb', '--recipe', 'examples/relay.json'],
    'Peregrine': ['examples/peregrine.glb', '--recipe', 'examples/rescue.json'],
    'Rook 12': [str(rook / 'rook-12.sculta'), '--code',
                '\n'.join((rook / f).read_text() for f in ('finish.txt', 'masks.txt'))],
}
cpu = next(line.split(':')[1].strip() for line in Path('/proc/cpuinfo').read_text().splitlines()
           if line.startswith('model name'))
runs = []
with tempfile.TemporaryDirectory(dir='build') as temp:
    for name, args in cases.items():
        for trial in range(3):
            output = Path(temp) / f'asset-{len(runs)}.glb'
            stats = Path(temp) / 'time'
            cmd = ['/usr/bin/time', '-f', '%e %M', '-o', stats, binary, 'eval', *args,
                   '--strict', '--resolution', '2048', '--out', str(output)]
            result = json.loads(subprocess.check_output(cmd))
            elapsed, rss = stats.read_text().split()
            with output.open('rb') as glb:
                assert result['resolution'] == 2048 and glb.read(4) == b'glTF'
            runs.append(dict(asset=name, trial=trial+1, seconds=float(elapsed), peakKiB=int(rss),
                             glbBytes=output.stat().st_size, triangles=result['triangles'],
                             layers=len(result['layers']), decals=len(result['decals']),
                             lint={x['code']:x.get('count',1) for x in result['lint']}))
            print(json.dumps(runs[-1]), file=sys.stderr, flush=True)
print(json.dumps(dict(cpu=cpu, os=platform.freedesktop_os_release()['PRETTY_NAME'],
                      patina=subprocess.check_output([binary,'--help'],text=True).splitlines()[0],
                      resolution=2048, runs=runs), indent=2))
