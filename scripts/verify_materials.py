"""Replay the two 2K smart material examples from the repository root on Linux."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

BINARY = "build/patina/patina"
MODELS = {"rook": "examples/rook-12/rook-12.sculta", "peregrine": "examples/peregrine.glb"}


def verify(directory, asset, model):
    # The CLI starts from the example. A new MCP server loads the website download.
    # Give both processes fresh output paths and compare the actual PNGs.
    outputs = [f"{asset}.{channel}.png" for channel in ("base", "orm", "normal")]
    timing = directory / f"{asset}.time"
    preview = directory / f"{asset}.png"
    args = ["/usr/bin/time", "-f", "%e %M", "-o", timing, BINARY, "eval", model,
            "--recipe", f"examples/materials/{asset}.json", "--view", "low-iso",
            "--size", "900", "--strict", "--out", preview]
    for name in outputs:
        args += ["--out", directory / name]
    report = json.loads(subprocess.check_output(args))
    assert report["resolution"] == 2048 and report["layers"][0]["preset"] == "chipped_enamel"
    samples = report["atlas"]["decalTexels"]
    assert samples and min(samples) > 0

    messages = [
        dict(id=1, method="initialize", params={"protocolVersion": "2025-06-18"}),
        dict(method="notifications/initialized"),
        dict(id=2, method="tools/call", params=dict(name="eval", arguments=dict(
            source=model, recipe_file=f"docs/demos/{asset}-chipped_enamel.json", strict=True,
            out=[str(directory / "mcp" / name) for name in outputs]))),
    ]
    stream = "".join(json.dumps(dict(jsonrpc="2.0", **msg)) + "\n" for msg in messages)
    replies = subprocess.check_output([BINARY, "mcp", "--root", "."], input=stream, text=True)
    hello, replay = [json.loads(line)["result"] for line in replies.splitlines()]
    assert not replay["isError"], replay["content"][0]["text"]
    result = replay["structuredContent"]
    assert not result["cacheHit"] and result["atlas"]["decalTexels"] == samples
    checksums = {}
    for name in outputs:
        original = (directory / name).read_bytes()
        assert original[:4] == b"\x89PNG" and original == (directory / "mcp" / name).read_bytes(), name
        checksums[name] = hashlib.sha256(original).hexdigest()
    seconds, rss = timing.read_text().split()
    return dict(asset=asset, version=hello["serverInfo"]["version"], seconds=float(seconds),
                peakKiB=int(rss), decalTexels=samples, lint=report["lint"], sha256=checksums)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="Fresh output folder inside this checkout")
    work = parser.parse_args().directory.resolve().relative_to(Path.cwd())
    work.mkdir(parents=True)
    for asset, model in MODELS.items():
        print(json.dumps(verify(work, asset, model)), flush=True)
