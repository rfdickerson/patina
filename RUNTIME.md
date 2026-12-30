# Patina runtime

Use this build to texture your own static, untextured GLBs with Codex or Claude Code. It contains the command-line baker, local MCP server, setup helper and notices. The runtime ZIP omits the example assets and offline site. Sculta is optional for importing `.sculta` sources.

## Connect your client

Download the runtime ZIP for your platform and its matching `.sha256` file from [GitHub Releases](https://github.com/rfdickerson/patina/releases/latest). Before extracting, check the SHA-256 digest with `sha256sum -c <filename>.zip.sha256` on Linux or compare `(Get-FileHash <filename>.zip -Algorithm SHA256).Hash` with the checksum on Windows. Extract the verified ZIP to a permanent location. Open a terminal in the extracted directory. The Windows x64 build includes the C++ runtime. The Linux x86-64 build is tested on Ubuntu 24.04. The helper uses Python 3.11+ with the standard library. On Windows, substitute `py -3` for `python3`. Choose an existing project directory for your input files and outputs.

```bash
python3 register_mcp.py --check
python3 register_mcp.py --client codex --root "/path/to/project" --install
```

For Claude Code, use this registration command instead.

```bash
python3 register_mcp.py --client claude --root "/path/to/project" --install
```

The check starts the local server, verifies its version, lists the tools and requests the quickstart. Only `--install` writes client settings. Codex uses the user's config and a 600-second tool timeout. Claude Code uses the `claude` CLI to add a local entry for that project. For manual configuration, replace `--install` with `--print` to get TOML or JSON. Add `--compact` for six tools and shorter replies.

Without Python, configure your client to launch the absolute path to `patina` or `patina.exe` over stdio with arguments `["mcp","--root","/absolute/path/to/project"]`. Linux users who extracted with a tool that lost the executable bit can restore it with `chmod +x ./patina`.

Open a fresh session in your project and check `/mcp`. If an older entry points elsewhere, inspect it with `codex mcp get patina` or `claude mcp get patina` in the project, then update the path in that client. The workspace stays fixed until you reconfigure it. Moving the runtime requires updating the executable path too.

## First finish

Place a static, untextured triangle GLB called `prop.glb` in your project. Try this brief in the connected client.

> Use Patina MCP to inspect prop.glb. Show me the part names. Apply chipped enamel to one visible part and show a 512-pixel preview compared with the source. Check the warnings. Export a GLB and portable JSON recipe under a new output folder. Tell me what you changed and where the files are.

Use paths relative to the configured project. Pass the source only when opening a model. Later edits use the active model. Use `tx` to undo an edit and `inspect` with `topic="quickstart"`, `"materials"`, `"export"` or `"pipeline"` for examples. Adapt any sample input paths to your own files. The full profile also includes `preview`, `validate` and `bake`.

Keep the original model and recipe to repeat the bake. New outputs need unused paths. On Linux, use a filesystem supporting `O_TMPFILE` such as ext4 or Btrfs.

Patina’s original code uses the [MIT license](LICENSE). See [asset permissions](ASSETS.md) and the dependency notices in `licenses/`.
