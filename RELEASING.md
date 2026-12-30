# Release checklist

1. Verify the version in CMakeLists.txt, vcpkg.json, README.md and docs/index.html.
2. Confirm project licensing and distribution rights for the code, example models and artwork. The repository contains dependency notices and a CC0 environment credit. No project-wide license has been selected.
3. Check the Linux and Windows builds in the GitHub Actions workflow. For a local release, run the README build commands, then run `python3 register_mcp.py --check` from the checkout. Test direct Sculta loading on a machine with Sculta installed.
4. Generate the archive with `cmake --build build/patina --target package`. Verify the SHA256 file and run `python3 tests/check_package.py PATH_TO_ZIP`. This exercises a fresh extraction with the building example, asset previews and mask export.
5. Review the changes and artifact contents for machine-specific paths and credentials. Include the examples, docs, notices and test sources. Keep local builds, generated bakes and client configuration out of Git.
6. For GitHub Pages, select the release branch and the `/docs` directory. Check the comparison slider, all three assets, the Rook layer inspector and quickstart. Links target `rfdickerson/patina`.
7. After approval to publish, tag the tested commit and attach the verified platform ZIPs and checksums to its release. The build workflow only uploads CI artifacts.
