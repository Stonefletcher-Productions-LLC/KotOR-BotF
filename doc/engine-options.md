# Engine Options

Name | Description | Default
--- | --- | ---
game | path to game directory | current working directory
commands-file | execute console commands from a file at startup | empty
dev | enable developer mode | 0
width | render width | 1024
height | render height | 768
winscale | window scale in percents | 100
fullscreen | enable fullscreen | 0
headless | hide the window for scripted batch runs | 0
vsync | enable V-Sync | 1
swap-stall-recovery | on Windows, rebuild the window's swapchain when every buffer swap starts to take two seconds and the window stays black (0 leaves it) | 1
offscreen-frame | draw each frame off the window and copy the finished picture to it, so a half-drawn frame is never shown (0 draws straight to the window; ReShade-friendly mode always does) | 1
fullresworld | draw the world at full resolution, see below | 0
stretch | stretch the screen to the window's shape, see below | 0
wheelzoom | zoom the follow camera with the mouse wheel | 0
grass | enable grass | 1
shadows | enable shadows | 1
particles | enable emitter particles | 1
pbr | enable physically-based rendering | 0
ssao | enable screen-space ambient occlusion | 0
ssr | enable screen-space reflections | 0
fxaa | enable FXAA | 1
sharpen | enable image sharpening | 1
texquality | texture quality | 0
shadowres | shadow map resolution, 2^(10+N) | 1
anisofilter | anisotropic filtering | 2
drawdist | object draw distance in meters | 64
guiscale | GUI layout scale | 1.0
guitextscale | GUI text scale | 0.5
guidialogtextscale | dialog text scale | 0.6
guiborderscale | GUI border scale | 1.0
guilistscale | GUI list row scale | 0.5
cursorscale | pointer scale, above 0 and at most 8 | 0.5
musicvol | music volume in percents | 85
voicevol | voice volume in percents | 85
soundvol | sound volume in percents | 85
movievol | movie volume in percents | 85
voices2d | number of 2D voices, half for streams | 24
voices3d | number of 3D voices | 16
logsev | log levels, see below | info
logch | deprecated: an old channel mask, read onto the log levels | 0
renderdiag | log render diagnostics (once per problem) whatever the log levels | 1

Options can be passed on the command line, e.g. `engine --game GAME_DIR --dev 1`, or set as `name=value` in `reone.cfg` in the current working directory. Command-line values take precedence. GUI scale values must be finite and greater than zero.

### Developer Mode

Developer mode facilitates debugging of the engine. Enabling developer mode has the following consequences:

- Warp button is enabled in the main menu
- First person camera can be toggled using the V key
- Game speed can be changed using "+" and "-" keys
- OpenGL errors and warnings from the driver are logged, where it supports `KHR_debug`

### Full-Resolution World

On a high-density display, or in fullscreen on a desktop larger than the render size, the window has more pixels than the render width and height. The GUI always uses all of them, or those between the black bars (see Stretch). The world is drawn at the render size and stretched to fit, unless `fullresworld` is on: then it is drawn at those pixels, sharper but slower (on a display of double density, four times the pixels).

### Stretch

In fullscreen the window takes the desktop's size, or with a refresh rate the nearest display mode, whose shape can differ from the render width and height (a 4:3 resolution on a 16:9 display). By default the screen keeps its shape: it is drawn as large as fits, centred, with black bars beside it or above and below. With `stretch` on it fills the window instead, stretched out of shape.

### Texture Quality

- 0 - High
- 1 - Medium
- 2 - Low

### Anisotropic Filtering

- 0 - Off
- 1 - 2x
- 2 - 4x
- 3 - 8x
- 4 - 16x

### Log Levels

`logsev` sets how much each log channel writes, as entries separated by commas:

- A level on its own is the default for every channel, as in `logsev=debug`.
- `channel=level` gives one channel a level of its own, as in `logsev=info,script=trace`.
- A channel's level decides everything it writes, warnings and errors included, so `graphics=error` hides graphics warnings and `script=off` silences scripts.
- A channel on its own logs from trace. A later entry wins, and names match whatever their case.

Levels, from the most written to the least: `trace`, `debug`, `info`, `warn`, `error` and `off`. Without a level on its own, the default is `info`.

Channels: `global`, `resources`, `graphics`, `audio`, `gui`, `perception`, `conversation`, `combat`, `script` and `render`. The script channel logs script runs and the engine actions they call at debug, and every instruction at trace. The render channel logs render diagnostics, once per problem, and is on unless `renderdiag` is 0.

An entry the engine can't read is skipped, with a warning on the error stream and in the log saying why. Without a level on its own, and without a number, the default is `info`.

A command line written for the older options still works: a numeric `logsev` is read as the old minimum severity, 0 for debug through 4 for off, and `logch` puts the channels its mask names at that severity and the rest at warn, which is what the mask did. Both say on the error stream that their text is old. An old `logch` line in `reone.cfg` is read the same way, and `--logch` still parses.

`logsev` can be given only once in `reone.cfg`, so list every channel in that one value. A `--logsev` on the command line replaces the one in `reone.cfg`; the two aren't merged. On the command line, quote a spec that has spaces in it, as in `--logsev "warn, script=debug"`, or the part after the space is lost.
