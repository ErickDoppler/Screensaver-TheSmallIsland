# The Small Island

A Windows screensaver: inside a ruined capital ship ten kilometres across, a flooded world with a ruined city on its
inside wall, a still lake, an island with one tree, and a worm under it. Outside, a storm. Everything you see is built
and drawn by the program itself: no video, no downloaded models or textures.

![The worm risen from the lake](docs/screenshots/worm.jpg)

| | |
|---|---|
| ![The island and its tree](docs/screenshots/island.jpg) The island and its tree | ![The ship from the sea at noon](docs/screenshots/outside.jpg) The ship from the sea |
| ![The dome above the storm clouds at dusk](docs/screenshots/above-the-storm.jpg) Above the storm at dusk | ![Moonlight through the holes](docs/screenshots/moonlight.jpg) Moonlight through the holes |

![A shaft among the works](docs/screenshots/the-works.jpg)

## Get it

Build it (below). `TheSmallIsland.scr` and `TheSmallIsland.exe` are the same single file.

- **Run it:** start `TheSmallIsland.exe`.
- **Install it as your screensaver:** put `TheSmallIsland.scr` in a folder where it can stay, right-click it and choose **Install**.

**It ends only with Esc.** Moving the mouse or pressing a key takes the camera, it does not close the screensaver.

Needs 64-bit Windows and a graphics card with OpenGL 3.3. A VR headset with an OpenXR runtime is optional.

## The film

Ten minutes, round and round: a free camera circling a kilometre wide, two kilometres up; along the inner shell; the
works in the dark, by headlight; round the island; a circle at height under the light columns; low over the lake;
outside in the storm; in by one of the great ways; up the shafts to the holes; the tree. While it runs, the worm sleeps.

## The duck

Press **1**: you are behind a yellow rubber duck, twenty centimetres long. It swims up to 50 km/h (four times that with
Shift), cannot be hurt, leaves a wake. Take it near the island and the worm wakes, rises under it, and goes for the
duck. Afterwards the worm rests for a couple of minutes. The sea may toss the duck; the camera does not follow every jump.

## Controls

| Key | |
|---|---|
| 1 | the rubber duck |
| 2 - 9, 0 | high circle, inner shell, the works, the island, light columns, low over the lake, the storm, in by a great way, up at the holes |
| Enter | back to the film |
| F | time of day: two hours on, with a fast-forward (starts at noon) |
| Mouse | look round (round the duck) |
| Wheel | zoom |
| W A S D, Space, Ctrl | fly (the duck: W/S swim, A/D steer) |
| Shift | five times faster (the duck: four times) |
| Q / E | slower / faster flying |
| J | ten times as fast, on and off |
| V | headset on and off. Run by hand, the app also finds a headset by itself (`--novr` to stop that); started by Windows as the screen saver, it does not |
| Print Screen | save the picture beside the program, and copy it |
| F1 | help |
| Esc | end |

Half a minute untouched in a camera of your own: back to the film. Untouched at the duck's helm: it paddles round the island by itself, and the worm lets it be.

## Build

Double-click `build.cmd`, or from a terminal:

```bat
build.cmd
```

It uses `g++`, CMake and Ninja from your `PATH`; whatever is missing is downloaded to `%TEMP%\TheSmallIsland-tools`
(SHA-256 checked, nothing is installed). CMake fetches the SDL3 source. The result is `build\TheSmallIsland.scr`
and `build\TheSmallIsland.exe`.

## What is where

| Folder | |
|---|---|
| `src/saver` | the program (`main.cpp`), the world and its film and duck (`island.cpp`), the ship (`capitalgeo.cpp`), its shaders |
| `src/world`, `src/shaders` | the worm: its shape, movement and skin |
| `src/vr` | the headset (OpenXR) |
| `src/core`, `src/gfx`, `src/render` | logging, OpenGL, text |

The world comes from the MegaCities project.

## License

[MIT](LICENSE). Third-party code keeps its own licences: see [THIRD-PARTY.md](THIRD-PARTY.md).
