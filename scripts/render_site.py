"""Render the website examples with Patina and Sculta. Run from the repo root."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

# Enamel, trim, secondary enamel, edge, roughness, weather intensity
styles = {
    'factory': ('F3F6F1','CEDADE','275AE7','A8AFBC',.24,.03),
    'industrial': ('FFB300','F7EBCC','253039','6D4732',.53,.8),
    'field': ('727844','948557','374530','544637',.84,.58),
    'arctic': ('D3E8FC','F9FAFF','6C9CBD','A1C1DB',.69,.42),
    'salvage': ('B54D22','86543B','5F362A','42291F',.92,1),
    'retro': ('20BFB2','FFE4AF','D63536','B9A58C',.28,.13),
}
base = Path('examples/rook-12')
docs = Path('docs')
binary = 'build/patina/patina'


def finish(name):
    main, trim, accent, edge, rough, strength = styles[name]
    lines = []
    for line in (base/'finish.txt').read_text().splitlines():
        if line.startswith('decal old_repairs') and strength < .2:
            break
        lines.append(line)
    lines += (base/'masks.txt').read_text().splitlines()
    for layer, color in [('ochre',main),('porcelain',trim),('petrol',accent)]:
        lines.append(f'set {layer} color=#{color} substrate=#{edge} roughness={rough}')
    for line in lines.copy():
        if not line.startswith('paint '):
            continue
        layer = line.split()[1]
        changes = []
        for field in ['wear','dirt','grime','scratches','opacity']:
            if f' {field}=' in line:
                value = float(line.split(f' {field}=')[1].split()[0])
                changes.append(f'{field}={value*strength:.4f}')
        if changes:
            lines.append(f"set {layer} {' '.join(changes)}")
    lines.append(f'set bare_metal opacity={strength}')
    if name == 'field':
        lines.extend(['mask camo op=noise scale_m=.22 threshold=.49 falloff=.03 seed=52',
                      'paint patches material="*enamel" use_mask=camo color=#292F1C roughness=.84 opacity=.87'])
    if name == 'retro':
        lines.append('set alloy metallic=.98 roughness=.14')
    if name == 'arctic':
        lines.append('set road_dust color=#FAFFFF opacity=.86')
    if name == 'salvage':
        lines.extend(['set bare_metal color=#713315 roughness=.83 metallic=.31',
                      'set joint_dirt opacity=.98 color=#2F1911'])
    return '\n'.join(lines).replace('resolution=4096','resolution=1536')+'\n'


def render(model, name, *args):
    png = temp / (name+'.png')
    report = json.loads(subprocess.check_output([binary,'eval',model,'--strict',*args,
                                                 '--size','900','--out',png]))
    print(name, report['resolution'], report['triangles'], flush=True)
    shutil.copyfile(png, docs/png.name)


with tempfile.TemporaryDirectory(dir='build') as work:
    temp = Path(work)
    for style in styles:
        code = finish(style)
        render(base/'rook-12.sculta','rook-'+style,'--code',code,'--view','low-iso')
        (docs/f'rook-{style}.txt').write_text(code)
    edit = 'set signal color=#18D3CD\nset ground mask_range=[3,0.22]'
    render('examples/relay.glb','relay-revised','--recipe','examples/relay.json',
           '--code',edit,'--out',temp/'relay-revised.json','--out',temp/'relay-revised.glb')
    shutil.copyfile(temp/'relay-revised.json',docs/'relay-revised.json')
