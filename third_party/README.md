# Texture codecs

These files are vendored unchanged for offline Windows builds. Both are used under their MIT license. The Windows package includes the upstream notices.

- [bc7enc](https://github.com/richgel999/bc7enc_rdo/tree/b9438627eef73a1157e84201b6fa6eb2ffd6d9f0) by Richard Geldreich, Jr. supplies `bc7enc.cpp`, `bc7enc.h` and `LICENSE`. Patina uses its CPU BC7 encoder.
- [bcdec](https://github.com/iOrange/bcdec/tree/80859ed3b7afb1c527a2a99d70c61457bea72d0c) by Sergii Kudlai supplies `bcdec.h` and `LICENSE`. Patina uses its BC5 and BC7 decoders for compressed previews.

The BC5 encoder comes from `stb_dxt.h` in the same stb dependency as the PNG reader.

## Build dependencies

The distribution also includes the MIT notices for [nlohmann/json](https://github.com/nlohmann/json) and [stb](https://github.com/nothings/stb) in this directory. Their headers are supplied by the build environment. The bundled Hangar Interior environment and its attribution are described in the [README](../README.md).
