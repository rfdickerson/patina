# Install Patina MCP

Install only for the current client. Keep the original project’s absolute path as the workspace root throughout setup. Stop on errors and explain what went wrong. Do not compile from source or replace a configuration that points elsewhere.

1. Identify the client (Codex or Claude Code) and check for Python 3.11 or newer. Choose Linux x64 or Windows x64 according to the environment running the client. Stop if neither matches.
2. Fetch [the latest stable release](https://api.github.com/repos/rfdickerson/patina/releases/latest). From its `assets` list, select the ZIP ending in `-Linux-runtime.zip` or `-win64-runtime.zip` and the file with the same name plus `.sha256`. Download both via their `browser_download_url` fields. If either is missing, stop.
3. Verify the filename and SHA-256 digest against the checksum file before extraction. Extract to a permanent, versioned folder under the user's home directory. On Linux, restore the executable bit on `patina` if needed.
4. Read the extracted `RUNTIME.md`. From the folder containing the executable, run `python3 register_mcp.py --check --root "<project>"`, substituting the original absolute project path. On Windows use `py -3` in place of `python3` for both commands.
5. After a successful check, run `python3 register_mcp.py --install --root "<project>" --client codex` for Codex. For Claude Code use `--client claude`. Codex stores a user-level entry with a fixed root. Claude Code registers locally for this project.
6. From the project directory verify registration with `codex mcp get patina` or `claude mcp get patina`. Report the runtime location and workspace root. Tell the user to start a new session in this project and check `/mcp`.
