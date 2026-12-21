<p align="center">
  <img src="assets/akebi-bounce.gif" width="240" height="240" alt="Akebi bouncing logo">
</p>

<h1 align="center">Akebi Silver</h1>

<p align="center">
  <a href="#getting-started">Getting started</a> ·
  <a href="#features">Features</a> ·
  <a href="#profiles-and-files">Profiles and files</a> ·
  <a href="#building-from-source">Build</a>
</p>

[![Akebi Silver’s in-game demo screenshot](assets/menu-demo.png)](assets/menu-demo.png)

## Getting started

1. [Build the x64 DLL](#building-from-source) if you don't already have `akebi-silver.dll`.
2. Launch the game.
3. Use [TPShell-Inject](https://github.com/Taiga74164/TPShell-Inject) to load `akebi-silver.dll` into Silver Palace.
4. Press <kbd>Insert</kbd> to open the menu.


| Control | Action |
| --- | --- |
| <kbd>Insert</kbd> | Show or hide the menu. Change the shortcut in **Settings → General**. |
| Keyboard icon | Click to assign a hotkey. Press <kbd>Esc</kbd> to cancel or right-click an existing binding to clear it. |
| Profile name | Open **Settings** to switch profiles or save a copy. |
| Number beside a tab | See how many features are enabled in that tab. |

## Features

[Player](#player) · [Movement](#movement) · [Teleport](#teleport) · [Combat](#combat) · [World](#world) · [ESP](#esp) · [Visual](#visual) · [Settings](#settings)

### Player

| Feature | What it does |
| --- | --- |
| **God Mode** | Prevents damage to the active character. |
| **Infinite Stamina** | Keeps the team's stamina full. |
| **Infinite Ultimate** | Refills ultimate energy during combat. |
| **Infinite Reactor Energy** | Keeps the reactor gauge full. |
| **Super Armor** | Prevents stagger and knockdowns. |

### Movement

| Feature | What it does |
| --- | --- |
| **No Clip** | Fly with optional collision removal. Use <kbd>Space</kbd> to rise, <kbd>Ctrl</kbd> to descend and <kbd>Shift</kbd> to boost. You can interact and loot while flying; mounting is blocked until it is turned off. |
| **No World Boundary** | Turn off the invisible walls at the edge of the map. |
| **Player Speed** | Adjust movement speed and choose whether it applies in combat. Switch pace to apply a change. |
| **Infinite Mount Stamina** | Removes sprint and flight costs while riding. Stamina recovers normally. |

### Teleport

| Feature | What it does |
| --- | --- |
| **Teleport** | Save, rename and revisit locations on the current map, or enter coordinates. |
| **Teleport Route** | Visit saved stops in order. Set a wait time, loop the route or step through it manually. Combat pauses the route. |
| **Marker Teleport** | Jump to a tracked quest or choose a visible marker on the current map. |
| **Waypoint Teleport** | Visit the nearest loaded fast travel point or choose one from the distance list. Activate it manually when you arrive. |
| **Loot Teleport** | Visit the nearest unvisited spot in a chosen category. Use **Undo last teleport** to return or **Forget visited** to reset the list. |

### Combat

| Feature | What it does |
| --- | --- |
| **Battle Actions** | Kill or stun nearby enemies once, or add a team revive. |
| **No Skill Cooldown** | Refill skill charges and energy during combat. Ultimates have their own toggle under **Player**. |
| **Damage Multiplier** | Scale the party's attack. |
| **Auto Parry** | Block when an enemy's parry cue appears and hold the block until the hit or its projectile arrives. Works while the menu is open or the window is unfocused. Attacks without a cue aren't parried. |
| **Always Crit** | Make party hits critical. |
| **Kill Aura** | Repeat the selected kill or stun action within a radius. |
| **Enemy Vacuum** | Gather nearby battle enemies in front of you. Bosses are optional. |
| **Dumb Enemies** | Disable group AI in battles started after enabling the feature. |

### World

| Feature | What it does |
| --- | --- |
| **Game Speed** | Change the game speed. The adjustment pauses in combat by default. |
| **Freeze World** | Stop everything except you while out of combat. |
| **Instant Inspect** | Complete inspections as soon as they begin. |
| **Auto Puzzle** | Pick locks, open safes, guide Wallborne Maze balls and complete puzzles that follow the game's rule sets, such as wire loops. Each kind has its own toggle. Safe combinations are also shown; adjust **Safe code size** from 20 to 64 px (default 36 px). |
| **Auto Skip Dialogue** | Advance dialogue at a configurable interval and stop at choices. |
| **Auto Skip Story** | Skip a story segment and confirm its summary. |
| **Fast Cinematics** | Jump to the end of videos and speed up scripted scenes. |
| **Loot Range** | Set the pickup radius to 3–100 metres for loot. |
| **Auto Loot** | Take nearby loot on foot. Choose chests, crates and packages, food and gifts, materials, collectibles or loot drops; the categories match the overlay markers. Safe boxes and postboxes count as chests. Postboxes and loot drops are absorbed without the Focus ability, within 7 metres or the Loot Range radius when that is on. Combination safes belong to Auto Puzzle; books and letters stay manual. |
| **Time of Day** | Set the time and weather outside scripted scenes. |

### ESP

**Overlay markers** can show names, distances, lines and boxes. Adjust label size (12–32 px), add a dark label background, and set line and box thickness independently (1–6 px). The sample marker previews changes as you make them.

Set a maximum distance, hide opened, collected or solved objects, and choose a color for each category.

- **World filters** cover chests and postboxes, crates and packages, materials, food and gifts, collectibles and lore, drops, puzzles and safes, waypoints, NPCs, rails and hooks, clues and notices, and other interactables. Objects without a name rule are sorted by the game's own content folders.
- **Monster filters** separate overworld and battle enemies. Show all tiers, elites and bosses, or bosses only.

ESP filters change what you see. Auto Loot has its own toggles for the same loot categories.

### Visual

| Feature | What it does |
| --- | --- |
| **Custom UID Text** | Replace the UID label on the HUD. Clear the text to restore it. |
| **Camera FOV** | Offset the camera's field of view in degrees. |
| **Free Camera** | Detach the camera and fly it with the mouse and WASD. Space rises, Ctrl descends, Shift boosts. The game gets no input while it is on. |
| **FPS Unlock** | Set the frame rate cap, or remove it. V-Sync still limits the rate. |
| **Hide Damage Numbers** | Hide floating damage and healing values. |

### Settings

- **General** controls the menu shortcut, game input and the console. Lock the menu's position and size or choose **Reset menu window** to center it at the default size.
- **Overlay** controls the active feature list, FPS counter and notifications. Adjust text size and screen margins, then preview a notification to check its size and duration.
- **Edit layout** lets you drag all three panels, including previews of hidden panels. Choose **Save & lock** to save the layout to your profile, or press **Esc** to cancel. Positions adapt to resolution changes. **Reset positions** restores the default corners.
- **Profiles** lets you switch configurations, save a copy or reload changes from disk.

## Profiles and files

Akebi Silver stores files beside the DLL. When manually mapped, it uses the game executable's folder instead. Existing profiles and saved teleport locations carry over without renaming any files.

| File | Contents |
| --- | --- |
| `configs/default.json` | Default feature settings, hotkeys and saved locations. Each additional profile has its own JSON file. |
| `configs/.active` | Name of the active profile. |
| `configs/imgui.ini` | Menu size and position. |
| `akebi-silver.log` | Startup messages, feature activity and errors. |

If you edit a profile externally, autosave pauses to protect the file. In **Settings → Profiles**, choose **Reload profile from disk** to accept the edits and discard unsaved local changes, or **Save as** to keep the current settings under a new name.

## Building from source

Install Visual Studio 2026 with the **Desktop development with C++** workload, the **v145** toolset and a Windows 10 or 11 SDK.

Open [`akebi-silver.sln`](akebi-silver.sln) and build **Release | x64**, or run the following from the repository root in a Visual Studio Developer PowerShell.

```powershell
msbuild .\akebi-silver.sln /m /p:Configuration=Release /p:Platform=x64
```

The resulting DLL is `bin\Release-x64\akebi-silver.dll`.

<details>
<summary>Source layout</summary>

| Directory | Purpose |
| --- | --- |
| [`cheat/`](cheat/) | DLL entry point and feature implementations. |
| [`core/`](core/) | Menu, profiles, hotkeys and DirectX 11/12 rendering. |
| [`sdk/`](sdk/) | Runtime integration with the game. |
| [`cppsdk/`](cppsdk/) | Generated game SDK. |
| [`vendor/`](vendor/) | Dear ImGui, MinHook and nlohmann/json. |
| [`build/`](build/) | Shared MSBuild settings. |

</details>
