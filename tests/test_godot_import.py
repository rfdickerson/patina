"""Optional smoke test using a real Godot editor, without a display or plug-ins."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(patina, godot, root):
    examples = Path(__file__).resolve().parents[1] / "examples"
    project = root / "project"
    project.mkdir()
    (project / "project.godot").write_text('config_version=5\n[application]\nconfig/name="Patina test"\n')
    shutil.copyfile(Path(__file__).with_name("verify_import.gd"), project / "verify.gd")
    for name, example in [("panel", "service-panel"), ("ship", "peregrine")]:
        package = root / name
        args = [patina, "bake", examples / f"{example}.glb", "--resolution", "256",
                "--size", "64", "--godot", "--dds", "--out", package]
        if name == "panel":
            args += ["--recipe", examples / "service-panel.json"]
        subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
        manifest = json.loads((package / "manifest.json").read_bytes())
        script = manifest["godot"]["importScript"]
        dest = project / name
        dest.mkdir()
        for path in [package / "model.glb", package / script, *package.glob("*.dds")]:
            shutil.copy2(path, dest)
        # Set the same option as the editor's Import Script picker on a fresh project.
        (dest / "model.glb.import").write_text(
            '[remap]\nimporter="scene"\ntype="PackedScene"\n[params]\n'
            f'import_script/path="res://{name}/{script}"\n')
    shutil.copy2(root / "panel/model.glb", project / "embedded.glb")
    cmd = [godot, "--headless", "--path", project]
    env = dict(os.environ, XDG_CONFIG_HOME=str(root / "config"), XDG_DATA_HOME=str(root / "data"),
               XDG_CACHE_HOME=str(root / "cache"))
    subprocess.run([*cmd, "--import"], env=env, check=True, timeout=90)
    probe = subprocess.run([*cmd, "--script", "verify.gd", "--quit-after", "5"],
                           env=env, check=True, timeout=30, stdout=subprocess.PIPE)
    # A GDScript assertion can stop the function without changing Godot's exit code.
    if b"Verified all Patina imports" not in probe.stdout:
        raise RuntimeError("Godot import probe did not complete")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="patina godot ") as tmp:
        run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(tmp))
