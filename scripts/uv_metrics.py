"""Area-weighted shape and texel-density checks on paired UV study exports."""
import json
from pathlib import Path
import struct

import numpy as np


def _transform(node):
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=float).reshape(4, 4).T
    x, y, z, w = node.get('rotation', (0, 0, 0, 1))
    cross = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    matrix = np.eye(4)
    matrix[:3, :3] = (np.eye(3) + 2 * (w * cross + cross @ cross)) * node.get('scale', 1)
    matrix[:3, 3] = node.get('translation', (0, 0, 0))
    return matrix


def load(path, *, geometry_only=False):
    """Expand the active GLB scene into world-space corners and UVs in draw order."""
    data = Path(path).read_bytes()
    magic, version, size, n, tag = struct.unpack_from('<4sIII4s', data)
    if (magic, version, size, tag) != (b'glTF', 2, len(data), b'JSON') or data[24+n:28+n] != b'BIN\0':
        raise ValueError(f'Expected a GLB 2.0 with an embedded buffer in {path}')
    doc = json.loads(data[20:20+n])

    def values(index, kind, components):
        a = doc['accessors'][index]
        view = doc['bufferViews'][a['bufferView']]
        types = {5121: 'u1', 5123: '<u2', 5125: '<u4'} if kind == 'SCALAR' else {5126: '<f4'}
        if a['type'] != kind or a['componentType'] not in types or view['buffer'] or 'sparse' in a:
            raise ValueError(f'Unsupported accessor {index} in {path}')
        dtype = np.dtype(types[a['componentType']])
        offset = 28 + n + view.get('byteOffset', 0) + a.get('byteOffset', 0)
        stride = view.get('byteStride', components * dtype.itemsize)
        return np.ndarray((a['count'], components), dtype, data, offset, (stride, dtype.itemsize))

    positions, uvs = [], []

    def visit(index, parent):
        node = doc['nodes'][index]
        if 'skin' in node or 'EXT_mesh_gpu_instancing' in node.get('extensions', {}):
            raise ValueError(f'Expected ordinary static mesh nodes in {path}')
        world = parent @ _transform(node)
        if 'mesh' in node:
            for p in doc['meshes'][node['mesh']]['primitives']:
                if p.get('mode', 4) != 4 or 'targets' in p:
                    raise ValueError(f'Expected static triangles in {path}')
                attrs = p['attributes']
                xyz = values(attrs['POSITION'], 'VEC3', 3)
                ids = values(p['indices'], 'SCALAR', 1) if 'indices' in p else np.arange(len(xyz))
                ids = ids.reshape(-1, 3)
                positions.append((xyz @ world[:3, :3].T + world[:3, 3])[ids])
                if not geometry_only:
                    uvs.append(values(attrs['TEXCOORD_0'], 'VEC2', 2)[ids])
        for child in node.get('children', []):
            visit(child, world)

    for root in doc['scenes'][doc.get('scene', 0)]['nodes']:
        visit(root, np.eye(4))
    return np.concatenate(positions), None if geometry_only else np.concatenate(uvs).astype(float)


def _metrics(positions, uvs):
    """Use a local orthonormal frame on each triangle to remove its 3D orientation."""
    if positions.shape[1:] != (3, 3) or uvs.shape != (len(positions), 3, 2):
        raise ValueError('Expected three XYZ and three UV corners per triangle')
    edges = positions[:, 1:] - positions[:, :1]
    duv = uvs[:, 1:] - uvs[:, :1]
    area = 0.5 * np.linalg.norm(np.cross(edges[:, 0], edges[:, 1]), axis=1)
    uv_area = 0.5 * np.abs(duv[:, 0, 0] * duv[:, 1, 1] - duv[:, 0, 1] * duv[:, 1, 0])
    if not area.size or np.any(area == 0) or not np.isfinite(area + uv_area).all():
        raise ValueError('Empty mesh, zero-area 3D face or non-finite coordinates')
    # QR expresses the two world edges in their own plane. Solve for the UV Jacobian.
    planar = np.linalg.qr(edges.transpose(0, 2, 1), mode='r').transpose(0, 2, 1)
    scales = np.linalg.svd(np.linalg.solve(planar, duv), compute_uv=False)
    ratio = np.full_like(area, np.inf)
    np.divide(scales[:, 0], scales[:, 1], out=ratio, where=(uv_area > 0) & (scales[:, 1] > 0))
    return area, uv_area, ratio


def stretch(positions, uvs):
    """Long-to-short UV scale ratio per triangle, infinite for collapsed UVs."""
    return _metrics(positions, uvs)[2]


def measure(positions, uvs):
    """Summed UV area includes overlaps. Percentages refer to the 3D surface."""
    area, uv_area, ratio = _metrics(positions, uvs)
    weights = area / area.sum()
    order = ratio.argsort()
    p95 = ratio[order[np.searchsorted(weights[order].cumsum(), .95)]]
    # Each triangle's linear density relative to the whole mesh's RMS density.
    if uv_area.sum() > 0:
        density = np.sqrt(uv_area / uv_area.sum() / weights)
        outside = float(100 * weights[(density < .8) | (density > 1.2)].sum())
    else:
        outside = None
    return dict(triangles=len(area), uvArea=float(uv_area.sum()), collapsed=int((uv_area == 0).sum()),
                stretchP95=float(p95) if np.isfinite(p95) else None,
                stretchOver125Pct=float(100 * weights[ratio > 1.25].sum()), densityOutside20Pct=outside)


def audit(positions, uvs):
    """Audit a single static mesh node, including layouts that fail strict UV validation."""
    import shapely as shp

    # Like Patina, pair exact 3D edges only when each direction occurs once.
    edges = {}
    for i, face in enumerate(positions.tolist()):
        points = list(map(tuple, face))
        for k in range(3):
            a, b = points[k-1], points[k]
            edges.setdefault((a, b) if a < b else (b, a), []).append((i, k, a < b))
    parent = list(range(len(positions)))

    def root(i):
        while i != parent[i]:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    nonmanifold = 0
    cuts = []
    coords = uvs.tolist()
    for edge, sides in edges.items():
        if len(sides) == 1:
            continue
        if len(sides) != 2 or sides[0][2] == sides[1][2]:
            nonmanifold += 1
            continue
        (i, k, _), (j, l, _) = sides
        if coords[i][k-1] == coords[j][l] and coords[i][k] == coords[j][l-1]:
            parent[root(i)] = root(j)
        else:
            cuts.append(edge)
    # Edge lengths are single precision in Patina, accumulated in double precision.
    delta = np.diff(np.asarray(cuts, dtype=np.float32).reshape(-1, 2, 3), axis=1)
    length = np.linalg.norm(delta, axis=2).sum(dtype=float)
    charts = sum(i == p for i, p in enumerate(parent))

    # A two-dimensional interior intersection excludes shared vertices and edges.
    faces = shp.polygons(uvs)
    i, j = shp.STRtree(faces).query(faces)
    i, j = i[i < j], j[i < j]
    overlap = shp.relate_pattern(faces[i], faces[j], '2********')
    affected = faces[np.union1d(i[overlap], j[overlap])]
    # Union avoids double-counting regions where three or more triangles coincide.
    excess = shp.area(affected).sum() - shp.area(shp.union_all(affected))
    return dict(charts=charts, seamLength_m=float(length), nonManifoldEdges=nonmanifold,
                overlapPairs=int(overlap.sum()), overlapArea=float(excess))


def compare(original_path, smart_path):
    """UV seams may split vertices, but every triangle corner must remain in place."""
    before, after = load(original_path), load(smart_path)
    if not np.array_equal(before[0], after[0]):
        raise ValueError('Triangle positions or draw order changed between layouts')
    return measure(*before), measure(*after)


if __name__ == '__main__':
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('target', type=Path)
    parser.add_argument('--audit', action='store_true',
                        help='Check seams, islands and overlap on single-node exports (Shapely 2)')
    args = parser.parse_args()
    report = dict(zip(('source', 'target'), compare(args.source, args.target)))
    if args.audit:
        for key in report:
            report[key].update(audit(*load(getattr(args, key))))
    print(json.dumps(report, indent=2))
