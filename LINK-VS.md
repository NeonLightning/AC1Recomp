# Link VS for Armored Core on Linux and Wine

## Connect from the game

Link VS supports Armored Core US 1.0 and 1.1. The Unity preview uses the native game presenter for Link VS with either Vulkan or OpenGL.

On both PCs, start Armored Core US 1.0 or 1.1 with OpenGL or Vulkan and choose **VS Mode (Link)** at the title screen. Use **Assemble** if needed, then select **VS Start** to open the connection menu. No launcher needs to stay open.

- Choose **Host**, confirm the port and select **Serve**. Share the LAN address and TCP port with your opponent.
- Choose **Client** to open the on-screen keypad. Enter the host IPv4 address, choose **OK**, match the port and select **Connect**. Use **Start** or **Enter** to finish editing a field.
- Both games continue automatically once connected. Choose **Cancel** or press **B / Esc** on the role selection or waiting screen to return to the VS menu without starting. Select **VS Start** again to retry.
- During a match, use **Link VS → Connection → Disconnect** to end the link. The match continues while the menu is open. Disconnecting may show the game’s communication error screen before it returns to the title.

Use a trusted network. The in-game host listens on TCP port 9418 by default, displays a LAN address and does not contact a public IP service. For two players on one PC use the launcher method below for separate controller assignments and memory card copies.

## Connect from the launcher

Complete setup for Armored Core on both PCs first. Starting with 0.2.6, the Windows ZIP and Linux AppImage include the build tools. For a Windows ZIP under Wine, run `bash runtime/Launcher-Wine.sh` from the extracted folder. Open the main launcher and choose **Link VS**. Check your controller and mod selections before starting the session.

For a source build, run `./scripts/Launcher.sh` for Linux or `./scripts/Launcher-Wine.sh` for the Windows build under Wine on each PC. Choose Armored Core, check the disc in **Game**, then select **Link VS**.

1. Choose **Host** to see LAN addresses. For internet play, **Look up WAN IP** requests your public IPv4 address from api.ipify.org. LAN and same-PC play work offline.
2. Pick a TCP port (default 9418, range 1–65535) and click **Serve**. Share the IP and port with the other player.
3. The other player chooses **Client**, enters the host IPv4 address and the same port, then clicks **Connect**. Use the LAN IP on the same network. Each player needs their own game build and disc.
4. Leave the launchers open. Both games start automatically. In each game select **VS Mode (Link)** and **VS Start**. **Stop** cancels a pending connection. **Disconnect** ends the session for both players.

Choose **Controls > Scheme > Control device** in each launcher before serving
or connecting. Automatic uses the first pad for Host and the second for Client
when two are connected. With one pad, choose Keyboard in the other launcher.
Press a controller button on the Scheme page to identify it. A manual choice
uses the physical device ID when available. The two launcher windows keep
independent selections while running and share the saved launcher defaults.

The host accepts one compatible peer on all IPv4 interfaces. The handshake identifies the protocol, with no authentication or encryption. Use a trusted network. The public IP lookup does not test reachability. Internet play depends on routing, firewall rules, NAT and latency. The launcher does not change those settings.

Host and client use the main memory card folder selected in System. Close single-player first. When two local Link VS sessions use that folder, the second saves to a fresh copy in its own `card-copies/session-*/` folder. Existing role-specific saves remain untouched. Each role keeps settings and a game.log in `link/host/` or `link/client/` beside the game executable. The launcher stores the port in `launcher.ini`. Source builds run directly from `build/linux/` and `build/windows/`. Set `PSX_SIO1_TRACE=1` for detailed logs. Set `AC1_LINK_BIND=127.0.0.1` to restrict Serve to this computer. Run `python3 scripts/test_link_network.py` to test packet handling without launching a game.

## Two Wine windows on one PC

Run `bash runtime/Launcher-Wine.sh` twice in separate terminals for an extracted ZIP. For a source build, use `./scripts/Launcher-Wine.sh`. Use **Host > Serve** in one
and **Client > Connect** with `127.0.0.1` and the same port in the other.
The script honors WINEPREFIX and otherwise creates a dedicated prefix under
`$XDG_DATA_HOME/AC1Recomp-mptest/wine` (default `~/.local/share/AC1Recomp-mptest/wine`).
The default prefix uses GLX on X11 or XWayland to avoid Wine EGL pixel format errors on NVIDIA. Custom Wine prefixes keep their own graphics settings.
Let Wine finish initializing before starting the second launcher.
If VS Start times out, re-enter VS Mode on both sides and start together.

### Opening the Windows executable directly

Opening `build/windows/ArmoredCoreLauncher.exe` from a file manager uses its Wine
prefix (usually `~/.wine`) and skips Launcher-Wine.sh. If Wine reports
`No matching GL pixel format available` on NVIDIA, enable GLX for both programs
in that prefix. These settings apply to every copy with either executable name.

```bash
wine reg add 'HKCU\Software\Wine\AppDefaults\ArmoredCoreLauncher.exe\X11 Driver' /v UseEGL /d N /f
wine reg add 'HKCU\Software\Wine\AppDefaults\AC1.exe\X11 Driver' /v UseEGL /d N /f
```

To rebuild locally on CachyOS, run `./scripts/build_wine.sh` from this checkout
after generating the US game sources. It uses CMake, Ninja, MinGW-w64 and
Python 3, and downloads the pinned Windows Python runtime if missing.
Keep the checkout intact. The Windows launcher uses the link scripts in this tree.

## Two native Linux windows on one PC

Run `./scripts/Link-VS.sh` from the Linux checkout. This starts two AC1 windows.
Player 1 uses the main cards and player 2 starts with a copy. The two windows keep separate settings and logs under
`.cache/link/player1/` and `.cache/link/player2/`. Closing one game ends the pair.

1. At each title screen press Start (Return), select **VS Mode (Link)** and confirm.
2. Select **VS Start** on both consoles (X on the keyboard). If the handshake times out, re-enter VS Mode on both.
3. Use the first and second SDL gamepads in enumeration order. With one pad, keep the second window focused for keyboard control. Keyboard input follows focus.

Run `./scripts/Link-VS.sh --trace` for detailed serial traffic in each player's `game.log`.
Use `--disc "/path/to/Armored Core.cue"` to change the disc for both consoles.

## Developer notes

The local two-window developer script requires a private AC1 build with locally generated game
code and a matching US disc. Rebuild on Linux with `./scripts/build.sh linux`.
The Linux Link-VS.sh script refreshes both copies of the executable on each run. It uses an
inherited Unix socket pair with no listening port. SIO1 exchanges control lines
and bytes with an eight-byte receive FIFO and IRQ8. Serial timing is approximate.
The standalone game launched without a socket keeps its original disconnected port.

Avoid pausing, fast-forwarding, rewinding or restoring one console during a match.
Link state is outside the individual game snapshots. Link VS is supported by the original Armored Core title. It does not require recomp-net.
