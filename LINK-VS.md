# Link VS

Both players need a generated game and a local US disc. In this build, choose the same game on both ends. Use matching revisions or discs for a tested pairing.

| Game | Disc selection |
| --- | --- |
| Armored Core | US 1.0 or 1.1 |
| Project Phantasma | US |
| Master of Arena | Disc 1 or Disc 2. Use **Game → Start with** before connecting. |

Run **Set Up** for the selected title after updating. Unity presents both OpenGL and Vulkan sessions when the player is installed. Native Windows gameplay has yet to be verified.

## Connect from the game

Start the selected game on each PC. Choose **VS Mode (Link)** on the title screen, finish any assembly changes and highlight **VS Start**. Confirm to open the connection panel.

- Choose **Host**, confirm the port and select **Serve**. Share the LAN address and TCP port with your opponent.
- Choose **Client** to open the on-screen keypad. Type the host IPv4 address or use the keypad, choose **OK**, match the port and select **Connect**. Use **Start** or **Enter** to finish editing a field.
- Both games continue automatically once connected. Choose **Cancel** or press **B / Esc** on the role selection or waiting screen to return to the VS menu without starting. Select **VS Start** again to retry.
- During a match, use **Link VS → Connection → Disconnect** to end the link. The match continues while the menu is open. Disconnecting may show the game’s communication error screen before it returns to the title.

Use a trusted network. The in-game host listens on TCP port 9418 by default, displays a LAN address and does not contact a public IP service. For two players on one PC use the launcher method below for separate controller assignments and memory card copies.

## Connect from the launcher

Select the game and its disc, then open **Link VS**. Check **Controls → Scheme** before starting. Each game uses the executable generated for that title. The launcher completes the connection before launching the game, so **VS Start** goes straight into the match.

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

## Cards and profiles

Close single-player first. Both launcher roles use the memory cards selected in **System**. A second local session that uses the same folder gets a fresh card copy under `card-copies/session-*/`. Each game has its own host and client settings. AC1 retains `link/host/` and `link/client/`. The sequels use `link/<game-id>/host/` and `link/<game-id>/client/` inside the runtime folder.

Avoid pausing, fast-forwarding, rewinding or loading a snapshot on just one system. Savestates do not capture the other player's side of the cable.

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


## Two windows from a Linux checkout

Generate the selected game first. Each command starts two local copies with a private socket and no listening port.

```bash
./scripts/Link-VS.sh
./scripts/Link-VS.sh --game project-phantasma
./scripts/Link-VS.sh --game master-of-arena --disc-index 1
./scripts/Link-VS.sh --game master-of-arena --disc-index 2
```

Use `--disc "/path/to/game.cue"` to override the image for both seats. At both titles choose **VS Mode (Link) → VS Start**. Player 1 uses the main cards, and player 2 starts with a copy. The first and second SDL controllers are assigned in order. The keyboard follows focus. Closing one game ends the pair.

## Troubleshooting

- If connection fails, check the title, host address, port and builds on both ends. The cable rejects a peer running a different game. If the match times out, re-enter VS Mode on both sides and confirm together.
- For same-PC launcher tests, set `AC1_LINK_BIND=127.0.0.1` to limit the host to this machine. Use `--trace` with the local script or set `PSX_SIO1_TRACE=1` for a detailed serial log.
- In each role folder, check `logs/unity-game.log` for the game, `logs/unity-player.log` for presentation and `game.log` for startup or native mode. Use `python3 scripts/test_link_network.py` for the disc-free helper tests.
