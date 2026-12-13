# geodrive

Drive an off-road truck anywhere on the real Earth. Real mountains, valleys and canyons with real
elevations, built on the fly from free public elevation and satellite data, in C++ and OpenGL.

![The Matterhorn above Zermatt](docs/images/matterhorn.png)

| Grand Canyon, South Rim | Driving through Yosemite Valley |
|---|---|
| ![Grand Canyon](docs/images/grand-canyon.png) | ![Yosemite](docs/images/yosemite-drive.png) |

## Features

- **The whole planet.** Type any latitude and longitude, or press 1-9 for famous places. Terrain streams in
  around you as you drive, so you can keep going in any direction.
- **Real elevation, about 30 m resolution**, with Sentinel-2 satellite imagery draped on top and two
  rings of detail out to about 100 km.
- **Vehicle physics**: rigid-body chassis, four spring-damper suspensions, tyre grip with a friction
  circle, all-wheel drive, brakes, handbrake slides, and rollovers (press R to flip back).
- **Chase camera and free-flying camera.**
- **Offline after the first visit**: every downloaded tile is cached on disk.
- Runs at 90-150 FPS on integrated Intel Iris Xe graphics.

## Build and run

geodrive runs on Windows. You need Visual Studio 2022 or newer with the C++ workload, which includes CMake.
Dependencies (GLFW, GLM, Dear ImGui, GoogleTest) are downloaded by CMake. The OpenGL loader (glad) and
stb_image are vendored in `third_party/`.

```powershell
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
.\build\windows\Release\geodrive.exe
```

You can also open the folder in Visual Studio, which picks up `CMakePresets.json`.

Command line options: `--lat DEG --lon DEG` to choose the start, `--heading DEG`, `--cache DIR`,
`--threads N`, and for demos: `--aerial`, `--autodrive`, `--screenshot FILE.png`. Run with `--help` for
the full list.

## Controls

| Key | Action |
|---|---|
| W / Up | accelerate |
| S / Down | brake, then reverse |
| A, D / Left, Right | steer |
| Space | handbrake |
| R | flip the truck upright |
| C | toggle the free camera (W A S D move, Q E down and up, Shift fast) |
| Right mouse drag | look around |
| Mouse wheel | zoom the chase camera |
| 1-9 | jump to a famous place |
| F12 | save a screenshot |

## How it works

```
 Worker threads (x4)                          Main thread (owns OpenGL)
 +------------------------------+             +--------------------------------------+
 | TileCache: disk, else HTTP   |  finished   | TileManager: decide which tiles are  |
 | decode PNG / JPEG            | ----------> | needed, upload to GPU (3 per frame), |
 | heightfield, mesh, skirts    |   tiles     | evict, answer ground_at() queries    |
 +------------------------------+             +--------------------------------------+
               ^    requests, closest first                       |
               +--------------------------------------------------+
                                              Vehicle physics at a fixed 120 Hz
                                              Renderer: sky, terrain, vehicle, UI
```

The code is split into three layers:

- `src/core/`: geographic math, terrain heightfields and meshes, and vehicle physics. No OpenGL, no
  operating-system calls and no I/O, so it is fully unit-tested (`tests/`).
- `src/platform/`: all Windows API calls: an HTTP client built on WinHTTP and a download-once disk cache.
- `src/app/`: streaming, rendering, camera, UI and the game loop.

Engineering problems solved along the way:

- **Precision at planet scale.** A 32-bit float has about 7 significant digits, so a position stored in
  planet-sized coordinates jitters by metres. The simulation runs in double precision in a local metric
  frame (x east, y up, z south). That frame is re-centred every 20 km as you drive. Rendering is
  camera-relative: positions are subtracted in double on the CPU, and only small offsets reach the GPU.
- **Depth range.** The view goes from 0.3 m to 400 km. That ratio is far beyond what a normal depth buffer
  can resolve, so the shaders use a logarithmic depth buffer.
- **Map projection.** The tiles are Web Mercator, which stretches distances by 1/cos(latitude). Meshes
  are built in Mercator metres, and the frame scales them by cos(latitude), so distances are true ground
  metres.
- **Physics and graphics agree exactly.** The height query splits each grid cell into the same two
  triangles as the render mesh. A unit test checks this against random points on the mesh.
- **Seams.** Neighbouring tiles' edges can disagree by a few metres. Skirts, strips hanging down from each
  tile edge, hide the cracks. The coarse detail ring skips pixels wherever the fine ring has a tile loaded,
  so the two rings never overlap.
- **Close-up detail.** Satellite imagery is about 15 m per pixel, so the ground near the camera gets a
  procedural noise pattern, fixed to the ground, to give a sense of speed.

## Data sources and licences

- **Elevation:** [Terrain Tiles on AWS Open Data](https://registry.opendata.aws/terrain-tiles/), terrarium
  encoding. It is built from SRTM, GMTED2010, ETOPO1 and other public datasets. See the dataset page for
  the full attribution list.
- **Imagery:** [Sentinel-2 cloudless 2020](https://s2maps.eu) by EOX IT Services GmbH (contains modified
  Copernicus Sentinel data 2020), licensed
  [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). **Non-commercial use only.**
  If no imagery is available for a tile, it is coloured by elevation instead.

Tiles are cached in `%LOCALAPPDATA%\geodrive\cache`.

## Ideas for what's next

- Roads from OpenStreetMap, flattened into the terrain
- DIS (IEEE 1278.1) networking so several drivers, or other simulators, share one world
- Live aircraft from public ADS-B feeds flying overhead
- Quadtree level of detail instead of fixed rings, and shadows
