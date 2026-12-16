# AC1Recomp

Play **Armored Core**, **Project Phantasma**, and **Master of Arena** on Windows or Linux with widescreen support, customizable controls, and in-game settings.

<a href="https://recomplauncher.com/game/ac1recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Getting started

You'll need your own US disc image for each game. Choose a CHD, CUE, or supported BIN file. Keep the BIN files beside their CUE. **Master of Arena** needs both discs in order.

| Download | How to start |
| --- | --- |
| Windows ZIP | Extract everything and open `ArmoredCoreLauncher.exe`. |
| Linux tar.gz | Extract everything and open `ArmoredCoreLauncher`. |
| Linux AppImage | Allow the file to run as a program, then open it. |

Keep the `runtime` folder beside the launcher. If you're using Wine and the Windows launcher closes immediately, try running `bash runtime/Launcher-Wine.sh` from the extracted folder.

1. Choose a game and select your disc image in the **Game** tab.
2. Click **⚙ SET UP**. A second window opens. For Armored Core, it's called **AC1**.
3. Follow the prompts, install any tools it asks for, and choose **Generate & rebuild**. Let it finish, even if the window closes.
4. Reopen the launcher and click **▶ PLAY**. Keep your disc image available for future launches.

## Controls and saves

Choose your controller under **Controls → Scheme → Control device**.

Find your saves under **System → Memory card folder**. Back up that folder before updating. If you use RecompLauncher, back up `recompdata/saves/`.

## In-game overlay

Press **Esc** or the controller’s **Guide** button to open the menu while playing. Use the arrow keys, D-pad, or left stick to move and adjust settings. Press **Enter** or **A** to select, and **Esc** or **B** to go back.

| Menu | What you can change |
| --- | --- |
| **Display** | Switch between widescreen and the original 4:3 view, toggle fullscreen, resize the window, or adjust scanlines and image smoothing. |
| **Graphics** | Change resolution, smooth jagged edges, reduce geometry wobble, adjust VSync, choose a CRT filter, or skip video cutscenes. |
| **Audio** | Mute the game, adjust volume, or choose whether sound plays during fast-forward. |
| **Input** | Choose the controller port, enable twin-stick controls, or copy face buttons to the shoulder buttons. |
| **Disc** | Reinsert the current disc or switch discs in Master of Arena. Choose **Selected disc**, then **Insert disc and resume**. |
| **System** | Resume, save or load a state, restart the game, return to the launcher, or quit. |

**Twin-stick controls** let you move and strafe with the left stick and turn and aim with the right. With **Duplicate face buttons** enabled, use **L1** to switch weapons, **R1** to boost, **L2** for the energy blade, and **R2** to fire.

**Save states** let you pick up at the exact moment you saved. Under **System**, choose a **State slot**, then **Save state**. To return to it, select the same slot and choose **Load state**. Use a different slot to keep your previous state.

## Multiplayer with Link VS

Link VS is experimental and works with the original **Armored Core**. Finish setup on both sides and close single-player first. Use a trusted network. Host mode checks your public IP through api.ipify.org.

1. **Host** — Open **Link VS**, choose **Host**, and click **Serve**. Share the LAN address and port with the other player.
2. **Client** — Choose **Client**, enter the host's address and port, and click **Connect**. The default port is `9418`.
3. Leave both launchers open. In both games, choose **VS Mode (Link) → VS Start**. Use **Disconnect** to end the session.

Each player uses their own single-player saves. Avoid pausing, fast-forwarding, or loading a save state during a match.

**Playing on one PC?** Open the launcher twice and connect to `127.0.0.1`. With two controllers, **Automatic** assigns one to each player. If both windows use the same memory cards, the second plays on a copy. Its changes stay separate.

## More help

See the [reference guide](scripts/REFERENCE.md) for launcher settings, RecompLauncher, and instructions for building from source.
