"""Check the static website, dynamic asset paths and measured benchmark rows."""
from html.parser import HTMLParser
import json
from pathlib import Path
from statistics import median

docs = Path(__file__).resolve().parents[1] / 'docs'


class Site(HTMLParser):
    def __init__(self):
        super().__init__()
        self.files = set()
        self.targets = set()
        self.ids = set()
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
            self.files.update(fields['data-key'] + suffix for suffix in ('-source.png', '-finish.png'))
        if 'data-look' in fields:
            self.files.update('rook-' + fields['data-look'] + ext for ext in ('.png', '.txt'))
        if 'data-step' in fields:
            self.files.add('relay-' + fields['data-step'] + '.png')
        if 'data-img' in fields:
            self.files.add(fields['data-img'] + '.png')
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
page.feed((docs / 'index.html').read_text())
assert page.targets <= page.ids, page.targets - page.ids
for name in page.files:
    assert (docs / name).stat().st_size > 0, name

# The walkthrough promises two edits with every other recipe entry intact.
original = json.loads((docs.parent / 'examples/relay.json').read_text())
revised = json.loads((docs / 'relay-revised.json').read_text())
next(x for x in original['layers'] if x['name'] == 'signal')['color'] = '#18D3CD'
next(x for x in original['masks'] if x['name'] == 'ground')['mask_range'] = [3, 0.22]
assert original == revised

report = json.loads((docs / 'benchmarks.json').read_text())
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
