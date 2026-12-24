# Local performance builds

The normal Release presets keep the portable CPU target and two GPU frame slots.
For Windows on Zen 4, use the same SDK and game inputs as a normal build and select
`win-amd64-zen4` for both configure and build. This preset enables `RENUT_ZEN4` for
the host and recompiled game. Its executable requires a compatible processor.

## Optional frame buffering

Configure with `RENUT_EXTRA_FRAME=ON` to allow two guest frames ahead and three GPU
frame slots. This can smooth short stalls at the cost of more queued input and GPU
memory. Rebuild the executable and its stream conversion shaders together.

## Limiting frame rate

Choose **Frame Cap** in the launcher or the in-game Graphics menu.
Selecting **240** sets `frame_cap = '240'` in the `[renut]` section.
The limiter sets an upper bound. With VSync enabled, the display paces the game
when its refresh rate is at or below the selected cap. The existing 30 FPS
limits for specific minigames still apply.

## Comparing runs

Use the same save, camera, graphics settings, backend and window size. Set
`renut_time_of_day` to `Afternoon` in the `[renut]` section for Showdown Town
after the intro. Disable VSync, the frame cap and physics logging for throughput
tests. Let shader compilation and loading finish. Keep other GPU workloads idle.

Measure consecutive game swaps and report both average FPS and the 99th percentile
of frame times. A 240 FPS target allows 4.167 ms per frame. Check the percentage
of frames within that budget, including slow frames. Repeat while driving to
check streaming. A stationary camera alone cannot establish gameplay stability.

The standalone tests run without the game or SDK.

```sh
cmake -S tests -B out/checks -G Ninja
cmake --build out/checks
ctest --test-dir out/checks --output-on-failure
```

## Video memory

The log has a `VRAM:` line once a minute: the dedicated memory the game uses and its budget, the shared
(system) memory it spilled into, and how many textures it holds. Above 70% of the budget, textures unused for
10 seconds are freed (60 seconds for ones the game rendered into). If the number keeps climbing in a long
session while the texture count does not, something other than textures is leaking.
