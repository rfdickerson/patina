# Coast 88

A portable FM radio with a telescoping aerial, five preset keys and a ribbed rubber grip. The [Sculta model](coast.sculta) defines 61 parts in millimetres and produces 33,676 triangles. The [Patina recipe](finish.txt) adds orange enamel, brass trim, the tuning scale and markings. It uses no external images.

The cabinet has a 13 mm radius on the front lip and a tighter 3 mm curve at the gasket. The speaker trim, tuning knob and headphone jack use revolved profiles. The metal handle follows a bent rail with a rounded rectangular cross section.

## Render the radio

Run these Bash commands from the repository root after building Patina. Put `sculta` on your PATH or set `SCULTA_EXE` to its absolute path. Use fresh output filenames.

```bash
mkdir -p out/coast
./build/patina/patina preview examples/radio/coast.sculta \
  --resolution 4096 --view low-iso --size 900 --out out/coast/source.png

for channel in shaded base roughness metallic; do
  ./build/patina/patina eval examples/radio/coast.sculta \
    --code "$(cat examples/radio/finish.txt)" --strict --channel "$channel" \
    --view low-iso --size 900 --out "out/coast/$channel.png"
done
```

Compare the orange case with the steel handle in the metallic view. The exposed chips along the case are brighter than the surrounding enamel. In the roughness view, look for the light rubber grip and the dark polished trim.

To inspect the paint loss alone, replace `--channel "$channel"` with `--mask-view chips` in a single run. The mask combines curvature and noise on the enamel parts. The 4K recipe gives every triangle a texel of its own. If you lower the resolution, check the lint report and use `--channel issues` to locate details that lose coverage.
