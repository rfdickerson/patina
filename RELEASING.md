# Release checklist

1. Verify the version in CMakeLists.txt, vcpkg.json, README.md and docs/index.html.
2. Confirm project licensing and distribution rights for the code, example models and artwork. The repository contains dependency notices and a CC0 environment credit. No project-wide license has been selected.
3. Check the Linux and Windows builds in the GitHub Actions workflow. For a local release, run the README build commands, then run `python3 register_mcp.py --check` from the checkout. Test direct Sculta loading on a machine with Sculta installed.
4. Generate the archive with `cmake --build build/patina --target package`. Verify the SHA256 file and run `python3 tests/check_package.py PATH_TO_ZIP`. This exercises a fresh extraction with the building example, asset previews and mask export.
5. Review the changes and artifact contents for machine-specific paths and credentials. Include the examples, docs, notices and test sources. Keep local builds, generated bakes and client configuration out of Git.
6. For GitHub Pages, select the release branch and the `/docs` directory. Check the comparison slider, all three assets, the Rook layer inspector and quickstart. Links target `rfdickerson/patina`.
7. After approval to publish, tag the tested commit and attach the verified platform ZIPs and checksums to its release. The build workflow only uploads CI artifacts.

## Reproduce the website examples

Run from the repository root with a Release build in `build/patina`, Sculta on PATH, Python 3.11+ and GNU time on Linux.

- `python3 scripts/render_site.py` regenerates the six Rook previews and text recipes, plus the Northline revision and portable JSON. It overwrites those assets under `docs/`.
- Run `python3 scripts/benchmark_site.py > build/site-runs.json` separately from rendering. This runs three fresh 2048px GLB exports per asset. It prints each completed measurement to stderr and saves the complete report to stdout. Compare the recorded lint counts and output sizes across trials.
- When publishing new measurements, replace `docs/benchmarks.json` and update the table, platform and warning notes in `docs/index.html`. Run `python3 tests/check_site.py` and `node --check docs/patina.js`.
- For ChatGPT Sites, use the contents of `docs/` at the existing Patina site's web root. Preserve the audience and confirm the URL and file contents after deployment.
