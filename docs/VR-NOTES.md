# Fix common VR problems in this project

You are a coding session and this file was given to you to fix VR problems in the project you are working in. It covers:

1. Jerking: things move forward, back, forward
2. Close objects shaking, tearing or distorting
3. A pixelated picture in the headset
4. The headset picture mirrored onto the desktop monitor

## How to work

- First find the code: the frame loop, where the headset frame is waited for and submitted, where the simulation is stepped, where the view
  and projection matrices are built, the eye render target size, and every place that draws or presents to the desktop window.
- Check each cause below against that code. Fix only what is really there, and say which causes you ruled out.
- The snippets use OpenXR and GLSL. Translate them to the project's API and shader language. If an engine (Unity, Unreal, Godot and the
  like) already owns a step, use its setting and do not write your own.
- You probably cannot see through the headset. Build, check that desktop or non-VR output is unchanged, and tell the user exactly what to
  try in the headset. Do not report a headset fix as verified until the user confirms it.

## 1. Jerking: forward, back, forward

**Looks like:** moving objects and stick turning advance, step back a little, and advance again, at a steady frame rate too.

**Likely cause:** the simulation is stepped by the wall-clock time between loop iterations. That time wanders by a millisecond or two per
frame, while the headset shows each frame at a fixed, predicted display time.

**Fix:** while in VR, step the world by the difference between successive predicted display times.

```cpp
XrFrameState frame{XR_TYPE_FRAME_STATE};
xrWaitFrame(session, &waitInfo, &frame);

double dt = frame.predictedDisplayPeriod * 1e-9;          // first frame, or time did not advance
if (lastShown > 0 && frame.predictedDisplayTime > lastShown)
    dt = (frame.predictedDisplayTime - lastShown) * 1e-9;
lastShown = frame.predictedDisplayTime;
dt = std::min(dt, 0.1);                                   // a long pause must not leap
```

- Use this one `dt` for everything that moves: simulation, animation, stick turning, locomotion.
- Locate head and controller poses at that same `predictedDisplayTime`.
- Reset `lastShown` to 0 on leaving VR, and keep the old timing outside VR.
- With a fixed-step simulation, feed this `dt` to the accumulator and interpolate between the last two states when drawing.

## 2. Close objects shake, tear or distort

**Looks like:** anything near the camera (walls, leaves, the vehicle you ride) trembles or breaks apart with tiny head movements. Distant
things look fine. The desktop view hides it.

**Likely cause:** float precision far from the world origin. A 32-bit float near 5000 m moves in steps of about 0.5 mm. If the eye position,
or `-R * eye` in the view matrix, is computed there, near geometry jumps by several headset pixels, differently in each eye.

**Fix:** render relative to the camera. Never combine the large camera position and the small head offset into one float.

On the CPU:

```cpp
// anchor: the camera/rig position in the world. It does not include the head pose.
// head:   the eye's offset from the anchor (tracking pose, turned by the rig), a few metres at most.
Mat4 viewProj = projection * viewMatrix(eyeRotation, Vec3{0, 0, 0});   // NO translation
setUniform("uViewProj", viewProj);
setUniform("uAnchor", anchor);
setUniform("uHead", head);
```

In every vertex shader:

```glsl
uniform mat4 uViewProj;           // rotation and projection only
uniform vec3 uAnchor, uHead;
...
gl_Position = uViewProj * vec4((worldPos - uAnchor) - uHead, 1.0);
```

- The brackets matter: subtract the anchor first, then the head.
- Route **every** vertex shader through one shared function. One shader left using the old matrix will draw in the wrong place.
- Keep the full world-space matrix for frustum culling.
- Mirrored or reflected passes: with a reflection matrix `F` about a plane through the origin, use `viewProj * F` and
  `uAnchor = F * eye`, `uHead = 0`.
- Camera shake and other offsets added to the eye must be added to `head` too.
- For moving objects far from the origin, keep their positions in `double` on the CPU and subtract the anchor before converting to float.
- Also check the near plane. A very small near value with a very large far value, without reversed or logarithmic depth, causes flickering
  surfaces. That is a different fault from this one.

## 3. Pixelated picture

Check all of these. Each one causes it alone.

| Check | Fix |
|---|---|
| Dynamic resolution or an automatic scaler shrinks the eye images when a view is heavy | Disable it in VR. Draw the eyes at render scale 1.0 |
| Eye render targets are smaller than the runtime's recommended size (`recommendedImageRectWidth` / `Height`), or sized from the desktop window | Size them from the runtime's recommendation |
| Level of detail is chosen from the render height, so a smaller image also gets coarser geometry | Compute level of detail from the full recommended size |
| Effects drawn at half resolution (clouds, fog, light shafts) show blocky edges against geometry | Upsample with regard to depth: each full-size pixel takes only low-resolution samples that saw the same surface |

If frame time then gets too long, measure per pass before changing anything, and make the expensive pass cheaper (fewer ray-march steps,
for instance). Do not shrink the whole picture without telling the user what it costs in sharpness.

## 4. No mirroring onto the desktop monitor

While the headset is worn, draw and present nothing to the desktop window. A mirror costs headset frame time and can tear.

```cpp
if (worn) {                         // session running, even on frames with shouldRender == false
    setSwapInterval(0);             // the desktop must never pace the headset
    if (shouldRender) {
        drawEyes();
        if (!blanked) { clearWindowBlack(); swapWindow(); blanked = true; }   // once only
    }
    submitHeadsetFrame();
} else {
    blanked = false;
    setSwapInterval(1);
    drawDesktop();
    swapWindow();
}
```

- The usual leftover: frames where the headset is worn but asks for no picture (loading, tracking pause) fall into the desktop branch and
  draw the scene on the monitor. Branch on "worn", not on "should render".
- Remove every mirror blit and every per-frame window swap in the VR path, including ones in loading screens and overlays.
- Keep pumping window events so the system does not mark the program as hung.
- In an engine, turn the mirror off with its setting: Unity `XRSettings.gameViewRenderMode = GameViewRenderMode.None`, Unreal spectator
  screen mode `Disabled`. Check the current documentation for the project's version.

## What to tell the user afterwards

- Which of the four problems had a cause in this code, what you changed, and what you ruled out.
- That the user should check in the headset: move the head slowly next to a wall (it must hold still), turn with the stick while watching a
  moving object (no steps back), look at the most detailed distant view (no blocks), and watch the monitor (black, no picture).
- What you could not verify.
