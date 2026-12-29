"""Independent, standard-library checks on a Patina bake of the Sculta Peregrine."""

import json
from pathlib import Path
from struct import Struct, unpack_from
import zlib


class Glb:
    def __init__(self, path):
        data = Path(path).read_bytes()
        magic, version, total, size, tag = unpack_from("<4sIII4s", data)
        assert (magic, version, total, tag) == (b"glTF", 2, len(data), b"JSON")
        length, tag = unpack_from("<I4s", data, 20 + size)
        assert tag == b"BIN\0" and size % 4 == length % 4 == 0 and total == 28 + size + length
        self.doc = json.loads(data[20:20 + size])
        buffer, = self.doc["buffers"]
        assert "uri" not in buffer and 0 <= length - buffer["byteLength"] <= 3
        self.bin = memoryview(data)[28 + size:28 + size + buffer["byteLength"]]

    def view(self, index):
        view = self.doc["bufferViews"][index]
        start = view.get("byteOffset", 0)
        end = start + view["byteLength"]
        assert view["buffer"] == 0 and 0 <= start < end <= len(self.bin) and start % 4 == 0
        return self.bin[start:end]

    def values(self, index):
        accessor = self.doc["accessors"][index]
        components = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[accessor["type"]]
        code = {5121: "B", 5123: "H", 5125: "I", 5126: "f"}[accessor["componentType"]]
        item = Struct("<" + components * code)
        view = accessor["bufferView"]
        data = self.view(view)
        stride = self.doc["bufferViews"][view].get("byteStride", item.size)
        offset = accessor.get("byteOffset", 0)
        assert 0 <= offset and item.size <= stride
        return [item.unpack_from(data, offset + i * stride) for i in range(accessor["count"])]

    def corners(self, primitive, attribute):
        values = self.values(primitive["attributes"][attribute])
        return [values[i] for i, in self.values(primitive["indices"])]

    def check_tangents(self, primitive):
        attrs = primitive["attributes"]
        descriptor = self.doc["accessors"][attrs["TANGENT"]]
        assert descriptor["type"] == "VEC4" and descriptor["componentType"] == 5126
        assert descriptor["count"] == self.doc["accessors"][attrs["POSITION"]]["count"]
        normals, tangents, positions, uv = (self.values(attrs[name]) for name in
                                           ("NORMAL", "TANGENT", "POSITION", "TEXCOORD_0"))
        for n, t in zip(normals, tangents, strict=True):
            assert abs(sum(x*x for x in n) - 1) < 1e-4
            assert abs(sum(x*x for x in t[:3]) - 1) < 1e-4
            assert abs(sum(x*y for x, y in zip(n, t))) < 1e-4 and abs(t[3]) == 1

        # Check local handedness using geometric winding, independent of any
        # reflected instance transform. Planar triangles should point along +U.
        indices = [i for i, in self.values(primitive["indices"])]
        for index in range(0, len(indices), 3):
            i, j, k = indices[index:index + 3]
            e = [b - a for a, b in zip(positions[i], positions[j])]
            f = [b - a for a, b in zip(positions[i], positions[k])]
            face = [e[q-2]*f[q-1] - e[q-1]*f[q-2] for q in range(3)]
            ns = [normals[v] for v in (i, j, k)]
            facing = sum(x * sum(y) for x, y in zip(face, zip(*ns)))
            (u, v), (a, b), (c, d) = uv[i], uv[j], uv[k]
            area = (a - u) * (d - v) - (b - v) * (c - u)
            w = tangents[i][3]
            assert w == tangents[j][3] == tangents[k][3] and w * facing * area > 0
            if ns[0] == ns[1] == ns[2]:
                du = [(x * (d-v) - y * (b-v)) / area for x, y in zip(e, f)]
                assert sum(x * sum(y) for x, y in zip(du, zip(tangents[i], tangents[j], tangents[k]))) > 0

    def check_image(self, texture, path):
        info = self.doc["textures"][texture["index"]]
        image = self.doc["images"][info["source"]]
        assert texture.get("texCoord", 0) == 0 and image["mimeType"] == "image/png"
        png = path.read_bytes()
        assert self.view(image["bufferView"]) == png, f"Wrong or damaged embedded {path.name}"
        assert png[:8] == b"\x89PNG\r\n\x1a\n"
        width, height, depth, color = unpack_from(">IIBB", png, 16)
        assert width == height > 0 and (depth, color) == (8, 2)
        offset, compressed = 8, bytearray()
        while offset < len(png):
            length, tag = unpack_from(">I4s", png, offset)
            end = offset + 8 + length
            assert zlib.crc32(png[offset + 4:end]) == unpack_from(">I", png, end)[0]
            if tag == b"IDAT":
                compressed += png[offset + 8:end]
            offset = end + 4
        assert tag == b"IEND" and len(zlib.decompress(compressed)) == height * (1 + 3 * width)
        return width


def check_glb(original_path, baked_path, output_dir):
    src, out = Glb(original_path), Glb(baked_path)
    normal = Path(output_dir) / "normal.png"
    mapped = normal.is_file()
    for field in ("asset", "scene", "scenes", "nodes", "extensionsUsed"):
        assert src.doc[field] == out.doc[field], f"Changed {field}"
    for before, after in zip(src.doc["meshes"], out.doc["meshes"], strict=True):
        assert before["name"] == after["name"] and before["extras"] == after["extras"]
        for old, new in zip(before["primitives"], after["primitives"], strict=True):
            assert old["extras"] == new["extras"] and old["material"] == new["material"]
            # UV seams can split vertices. Compare all corners in draw order instead of raw indices.
            for name in ("POSITION", "NORMAL"):
                assert src.corners(old, name) == out.corners(new, name), f"{before['name']} {name}"
            if mapped:
                out.check_tangents(new)
            else:
                assert ("TANGENT" in old["attributes"]) == ("TANGENT" in new["attributes"])
            uv = out.corners(new, "TEXCOORD_0")
            assert all(0 <= u <= 1 and 0 <= v <= 1 for u, v in uv)
            for i in range(0, len(uv), 3):
                (u, v), (a, b), (c, d) = uv[i:i + 3]
                assert (a - u) * (d - v) != (b - v) * (c - u), f"Collapsed UV on {before['name']}"

    assert len(out.doc["images"]) == len(out.doc["textures"]) == (3 if mapped else 2)
    for old, new in zip(src.doc["materials"], out.doc["materials"], strict=True):
        for field in ("name", "extensions", "emissiveFactor", "alphaMode", "doubleSided"):
            assert old.get(field) == new.get(field), f"Changed material {field}"
        pbr = new["pbrMetallicRoughness"]
        assert pbr["baseColorFactor"] == [1, 1, 1, old["pbrMetallicRoughness"]["baseColorFactor"][3]]
        assert pbr["roughnessFactor"] == pbr["metallicFactor"] == 1
        assert pbr["baseColorTexture"]["index"] == 0
        assert pbr["metallicRoughnessTexture"] == new["occlusionTexture"] == {"index": 1}
        if mapped:
            assert new["normalTexture"] == {"index": 2}
        else:
            assert "normalTexture" not in new
    color = out.check_image(pbr["baseColorTexture"], Path(output_dir) / "baseColor.png")
    orm = out.check_image(pbr["metallicRoughnessTexture"], Path(output_dir) / "orm.png")
    assert color == orm
    if mapped:
        assert color == out.check_image(new["normalTexture"], normal)
