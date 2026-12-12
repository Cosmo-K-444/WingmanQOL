# Permanent MCP server on the PC — prepared package

Status: **prepared on the VM only. Not installed.**
Run the installer on the PC only after the go-ahead for the
permanent MCP-on-PC install. Nothing here has touched the PC,
the unit, or any MCP client config.

- The card package serves this package from the unit:
  - Companion **Settings** page links the download and shows a
    copy-paste client config with the unit address.
  - Direct URL: `http://192.168.155.1:7411/api/mcp-pc/wingman-mcp-pc.zip`
  - The zip keeps the layout below (`tools/mcp-pc/` next to
    `companion/mcp-server/`); unzip it and follow these steps.
  - `READ-FIRST.md` on the card carries the same MCP line.

## What this is

1. The WingmanQOL MCP server (`companion/mcp-server/`, plain
   Node 18+, no dependencies) copied to a stable home on the PC:
   `%LOCALAPPDATA%\WingmanQOL\mcp`.
2. A start script and an MCP client config example written
   next to it.
3. Guided scripts only — no silent install, ever:
   - The installer prints its whole plan and asks you to type
     `INSTALL` before writing anything.
   - It checks Node and stops with instructions if Node is
     missing or too old. It never downloads or installs Node.
   - It does not edit any MCP client config, the registry,
     startup items, scheduled tasks, or the firewall.
   - It does not start the server or contact the unit.

## Exact install steps (later, on the PC, after go-ahead)

1. Make sure Node 18+ is installed:
   - Open PowerShell and run `node --version`.
   - If that fails, install Node yourself from nodejs.org,
     then open a fresh PowerShell window.
2. Get the repo onto the PC (or at least this folder plus
   `companion/mcp-server/`), keeping the relative layout:
   `tools/mcp-pc/` next to `companion/mcp-server/`.
3. Preview first — writes nothing:

   ```powershell
   cd <repo>\tools\mcp-pc
   powershell -ExecutionPolicy Bypass -File .\install-mcp-pc.ps1 -WhatIf
   ```

4. Read the plan it prints. Then run it for real:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\install-mcp-pc.ps1
   ```

5. Type `INSTALL` when asked. It then:
   - creates `%LOCALAPPDATA%\WingmanQOL\mcp`,
   - copies `index.mjs`, `mock-state.mjs`, `test.mjs`,
     `package.json`, `README.md`,
   - writes `start-mcp.ps1` and `mcp-client-config.example.json`,
   - verifies every copy by SHA256 and reports OK/FAIL.
6. Wire up your MCP client yourself:
   - Open `%LOCALAPPDATA%\WingmanQOL\mcp\mcp-client-config.example.json`.
   - Merge the `wingman-qol` entry into your client's config
     (the example already contains the real installed path).
   - Restart the client; the `wingman-qol` tools should appear.
7. First check without the unit (optional but recommended):
   - Re-run the installer with `-Mock`, restart the client,
     and ask for the unit state — mock state answers with
     no unit connected.
   - Re-run without `-Mock` to switch back to unit mode.
     Re-running the installer is safe; it overwrites its own
     files and leaves everything else alone.

## Modes and address

- Unit mode (default): the config example sets
  `UNIT_URL=http://192.168.155.1:7411`.
  - That is the USB-network fallback IP and the reliable address.
  - `wingman.local` (mDNS) is planned / in the service-side
    code path but **untested on the unit** — do not depend on
    it yet. Once it is proven on hardware, re-run with
    `-UnitUrl http://wingman.local:7411` if you prefer the name.
  - The unit must be connected by USB and booted with Yes
    (service running) for unit-mode tools to answer.
  - No auth: the unit API is reachable only via the USB
    network link; anyone with USB access to the unit can use it.
- Mock mode (`-Mock`): `MOCK=1`, in-memory state, no unit.
- Manual HTTP mode: `start-mcp.ps1 -Http` serves
  `http://127.0.0.1:47822/mcp` (localhost only, no auth header).
  Stdio is the default and what the config example uses.

## Updating later

1. Pull/copy the newer repo, re-run the installer, type
   `INSTALL` again.
2. Restart the MCP client so it spawns the new copy.
3. Your client config does not change; the path is stable.

## Uninstall (exact steps)

1. Preview — removes nothing:

   ```powershell
   cd <repo>\tools\mcp-pc
   powershell -ExecutionPolicy Bypass -File .\uninstall-mcp-pc.ps1 -WhatIf
   ```

2. Run it for real and type `REMOVE` when asked:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\uninstall-mcp-pc.ps1
   ```

3. It lists the folder contents first, removes only
   `%LOCALAPPDATA%\WingmanQOL\mcp` (and the parent
   `WingmanQOL` folder if it becomes empty), and refuses
   any other path shape.
4. Delete the `wingman-qol` entry from your MCP client
   config yourself, then restart the client.
5. Node, the repo copy, the card, and the unit are untouched.
