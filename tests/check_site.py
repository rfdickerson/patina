"""Check the static website, dynamic asset paths and measured benchmark rows."""
from html.parser import HTMLParser
from itertools import combinations, product
import json
from pathlib import Path
from statistics import median
from zipfile import ZipFile

docs = Path(__file__).resolve().parents[1] / 'docs'


class Site(HTMLParser):
    def __init__(self):
        super().__init__()
        self.files = set()
        self.targets = set()
        self.ids = set()
        self.markings = []
        self.normal_views = []
        self.comparisons = {}
        self.models = []
        self.presets = []
        self.rows = []
        self.cell = None

    def handle_starttag(self, tag, attrs):
        fields = dict(attrs)
        if 'id' in fields:
            assert fields['id'] not in self.ids
            self.ids.add(fields['id'])
        for attr in ('src', 'href'):
            url = fields.get(attr, '')
            if url.startswith('#'):
                self.targets.add(url[1:])
            elif url and not url.startswith('https://'):
                self.files.add(url)
        if 'data-key' in fields:
            baseline = fields.get('data-before', 'source')
            self.comparisons[fields['data-key']] = baseline
            for finish in (baseline, 'finish'):
                self.files.add(f"{fields['data-key']}-{finish}.png")
        if 'data-model' in fields:
            self.models.append(fields['data-model'])
        if 'data-preset' in fields:
            self.presets.append(fields['data-preset'])
        if 'data-look' in fields:
            self.files.update('rook-' + fields['data-look'] + ext for ext in ('.png', '.txt'))
        if 'data-img' in fields:
            self.files.add(fields['data-img'] + '.png')
        if 'aria-controls' in fields:
            self.targets.update(fields['aria-controls'].split())
        if 'data-frame' in fields:
            self.files.add(f"demos/{fields['data-frame']}.webp")
        if fields.get('id') == 'angle':
            start, stop, step = (int(fields[key]) for key in ('min', 'max', 'step'))
            assert start == 0 and stop == 360 and stop % step == 0
            for angle in range(start, stop, step):
                self.files.add(f'demos/hangar-{angle}.webp')
        if fields.get('name') == 'marking':
            self.markings.append(fields['value'])
        if 'data-normal' in fields:
            self.normal_views.append(fields['data-normal'])
        if tag == 'tr':
            self.rows.append([])
        if tag in ('td', 'th'):
            self.cell = ''

    def handle_data(self, data):
        if self.cell is not None:
            self.cell += data

    def handle_endtag(self, tag):
        if tag in ('td', 'th'):
            self.rows[-1].append(self.cell.strip())
            self.cell = None


page = Site()
html = (docs / 'index.html').read_text(encoding='utf-8')
page.feed(html)
version = json.loads((docs.parent / 'vcpkg.json').read_bytes())['version']
assert f'V{version}' in html and f'CPU BENCHMARKS / Patina {version}' in html
assert (docs.parent / 'README.md').read_text(encoding='utf-8').startswith(f'# Patina {version}\n')
assert page.targets <= page.ids, page.targets - page.ids
assert set(page.comparisons) == {'peregrine', 'comet', 'rook', 'radio'}
assert 'comet' in page.targets and page.comparisons['comet'] == 'clean'
assert 'presets' in page.targets and page.models == ['rook', 'peregrine']
assert set(page.presets) == {'chipped_enamel', 'oxidized_aluminum', 'greased_steel', 'muddy_rubber'}
frames = set()
for model, preset in product(page.models, page.presets):
    stem = f'demos/{model}-{preset}'
    page.files.update([stem + '.webp', stem + '.json'])
    frames.add((docs / (stem + '.webp')).read_bytes())
    expected = json.loads((docs.parent / f'examples/materials/{model}.json').read_bytes())
    shell = next(layer for layer in expected['layers'] if layer['name'] == 'shell')
    if preset != 'chipped_enamel':
        shell.update(preset=preset)
        del shell['color']
    assert json.loads((docs / (stem + '.json')).read_bytes()) == expected, stem
assert len(frames) == 8
assert {'demos/rook-high.png', 'demos/rook-low.png', 'demos/rook-issues.png'} <= page.files
assert len({(docs / f'demos/rook-{view}.png').read_bytes()[16:24]
            for view in ('high', 'low', 'issues')}) == 1
assert {'demos', 'materials', 'lighting', 'decals', 'workshop', 'normals'} <= page.targets
assert page.normal_views == ['lit', 'flat', 'raw']
assert {'demos/vent-base.png', 'demos/vent-normal.png'} <= page.files
assert page.markings == ['badge', 'stripes', 'vent']
for count in range(len(page.markings) + 1):
    for enabled in combinations(page.markings, count):
        page.files.add('demos/' + '-'.join(('panel', *enabled)) + '.webp')
for name in page.files:
    assert (docs / name).stat().st_size > 0, name
    if name.endswith('.webp'):
        assert (docs / name).read_bytes()[8:12] == b'WEBP', name

with ZipFile(docs / 'demos/coast-88.zip') as radio:
    for name in ('coast.sculta', 'finish.txt', 'README.md'):
        entry = 'examples/radio/' + name
        assert radio.read(entry) == (docs.parent / entry).read_bytes(), entry

# Both the comparison slider and the relighting filter need aligned images.
comparisons = [(key, value, 'finish') for key, value in page.comparisons.items()]
for model, baseline, result in comparisons + [('demos/vent', 'base', 'normal')]:
    before = (docs / f'{model}-{baseline}.png').read_bytes()
    after = (docs / f'{model}-{result}.png').read_bytes()
    assert before[16:24] == after[16:24] and before != after, model

report = json.loads((docs / 'benchmarks.json').read_text())
assert report['patina'] == f'Patina {version}'
assert report['resolution'] == 2048 and len(report['runs']) == 9
assert {row[0] for row in page.rows[1:]} == {r['asset'] for r in report['runs']}
for name, *values in page.rows[1:]:
    trials = [r for r in report['runs'] if r['asset'] == name]
    assert [r['trial'] for r in trials] == [1, 2, 3]
    assert len({r['glbBytes'] for r in trials}) == 1
    expected = [
        f"{trials[0]['triangles']:,}", str(trials[0]['layers']),
        f"{median(r['seconds'] for r in trials):.2f} s",
        f"{max(r['peakKiB'] for r in trials) / 1024:.0f} MiB",
        f"{trials[0]['glbBytes'] / 1048576:.1f} MiB",
    ]
    assert values == expected, (name, values, expected)
print(f'Checked {len(page.files)} files, {len(page.targets)} anchors and 9 benchmark runs.')
