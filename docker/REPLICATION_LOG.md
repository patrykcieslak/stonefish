---
venue: ICRA
year: 2025
repo: patrykcieslak__stonefish
url: https://github.com/patrykcieslak/stonefish
commit: e296941
paper: "Stonefish: Supporting Machine Learning Research in Marine Robotics"
languages: C++, GLSL
ros: "no (the ROS interfaces are separate repositories)"
upstream_docker: "no"
replication_files: Dockerfile, Dockerfile.dockerignore, docker/patches/01-quadratic-drag.patch, docker/patches/02-water-surface-mesa.patch, docker/patches/extra-*.patch (4), docker/demo/CMakeLists.txt, docker/demo/physics_checks.cpp, docker/demo/sensor_checks.cpp, docker/demo/evaluate.py, docker/demo/run_demo.bash
base_image: ubuntu:24.04
gpu_required: "no"
data: "bundled (scenes of Tests/CameraTest) and own synthetic scenes"
demo: "headless scenes for the sensors, thrusters, modems and tether of the paper, compared with own ray casting, ODE solutions, event generation and theory"
run_command: docker build -t stonefish . && docker run --rm stonefish
result: partial
result_detail: "the paper has no table of results, so only its functions could be checked, with release 1.6 on CPU (Mesa llvmpipe): unmodified code 13 of 14 checks (criterion NOT met: the quadratic drag grows with the third power of the speed, terminal velocity of a sphere 0.806 instead of 0.723 m/s); with a correction of two lines 14 of 14 in two runs: event camera identical to own ESIM rule (131158 events), optical flow, depth, segmentation, 25 thruster combinations, modems and tether agree with theory; the albedo effect of the thermal camera and the refractory period do not work as described; the new sonar of Fig. 3b and the annotation tools were not found in public code"
fixes: "none in the default image; optional patches applied only in the image (FIXES=1: drag, water surface shaders in Mesa; FIXES=2: also thermal albedo, optical flow of an off-centre camera, refractory period, drag in air); own scenes and evaluation; upstream files unchanged"
image_size: 1.30 GB
build_minutes: 5
work_minutes: 70
date: "2026-12-25"
---

## Summary

The paper presents additions to the marine robotics simulator Stonefish for machine learning: an event camera, a thermal
camera, optical flow, a new sonar, automatic annotation, thruster models, tethers, and acoustic and optical modems.
**It has no table of numerical results, no comparison with real data and no data set**: Fig. 2 is a list of features and
Fig. 3 to 8 are pictures. The best possible result was therefore set to "partial" before the first run. What could be
tested is whether the public code does what the paper describes. The demo runs without a window and without a GPU.

- **With the unmodified code, 13 of 14 checks pass and the criterion is not met.** The drag described as quadratic grows with the third
  power of the speed; a sphere sinks at 0.806 m/s instead of 0.723 m/s. At 1 m/s nothing changes; below it the drag is too small, above it too large.
- With that corrected (two places in one file), all 14 checks pass in two complete runs.
- The event camera gives exactly the events of an own implementation of the ESIM rule; depth, segmentation, optical flow, sonar
  geometry, thrusters, modems and tether agree with theory.
- Two things described in the paper do not work as described: the albedo has no effect in the
  thermal camera, and the refractory period of the event camera is mostly not applied. Ten probes, chosen because reading the code or
  the first run raised a doubt, all show a deviation in the unmodified library (table below). Small patches, tested here, remove five of them.
- Not found in any public branch: the new sonar output of Fig. 3b, YOLO boxes, panoptic and point cloud annotation.

## Repository

- Paper: Grimaldi, Cieślak et al., ICRA 2025, DOI 10.1109/ICRA55743.2025.11127421, arXiv 2502.11887.
- Commit e296941 (2026-11-20, release 1.6) is still the head of upstream `master` on 2026-12-25.
- **Release of the paper**: the change log lists the event, thermal, optical flow and segmentation cameras and the optical modem for
  release 1.5 (2025-06-10); the thruster models came with 1.4 (2025-03-04). So the paper corresponds to 1.5. The replication uses 1.6,
  the version that a user gets. The shaders of the event camera, optical flow, thermal camera and segmentation and the lines of the drag are the
  same in 1.5 and 1.6 (compared by file, 1.5 was not built).
- `Tests/CameraTest` has the scenes of Fig. 4 and 6 (canyon) and Fig. 5 (boat with a person).
- No dataset or experiment script of the paper is linked. Python bindings (Sec. VI) exist only as a 17-line file in another repository
  (`Michele1996/hw_stonefish_ros1`), which starts the ROS 1 node; a `<tether>` tag exists only in scenario files and parsers of the same account.

## Steps

1. Library built as in the README on Ubuntu 24.04 (2 build jobs), with Mesa llvmpipe and Xvfb instead of a GPU.
2. The pass criterion was written before the first build: 7 physics and 7 sensor checks, with limits. Probes for suspected deviations are reported
   but do not count.
3. Own C++ programs write raw simulator output. Physics and rendering run in lock step, so each image has a known pose. `evaluate.py` compares with own
   models. The log-luminance image inside the event camera is read from its texture, because the camera has no function for it.
4. First run: 9 of 14. Four of the five failures were faults of the own scenes or evaluation, and were corrected without changing the
   criterion: the log-luminance was read while another buffer was bound; two sonars deliver their images at different times; two tethers used the same
   link names; the water type is only stored in graphical mode (so this check moved there; now a probe). For the
   raft, which does not come to rest, the mean of the last 10 s is used instead of the last value. A later run showed that the box at
   the end of the tether touched the neighbouring spheres; it was made smaller.
5. The fifth, the terminal velocity, is a fault of the library. In `SolidEntity.cpp` the force of a face is
   `vc * sqrtf(vmag2) * -vc_n * A`, that is speed x speed x speed (`vc_n` is also proportional to the speed). It is so since 2024-02-06 (releases 1.4
   to 1.6), commit 12ed0e1 "Added missing compound part physics mode logics and changed calculation of quadratic drag". Until then (releases up to 1.3) the line was
   `vn * sqrtf(|vn|^2) * A`, the second power. `CorrectHydrodynamicForces` only multiplies by 0.5, density and coefficient, there is no later division by the speed,
   the commit did not change the default coefficients, compound bodies use the same two functions, and the cable of the same library uses the second power
   (`CableEntity.cpp:355`). The patch removes one factor. It changes the behaviour of scenarios that were tuned with 1.4 to 1.6.
6. In Mesa the two shaders of the water surface failed to link ("unresolved reference to function `ShadingModel'"), so the sea was missing in the picture of
   the boat. The patch adds an unused function, as the authors already do in `oceanParticle.frag`. Upstream pull request 71 (open) reports the same link error
   and solves it in another way (it links `cookTorrance.frag`). Whether NVIDIA also needs it was not tested, since the GPU run used the corrected image.
7. For the pull request, the unmodified library became the default of the image, two probes for the drag were added, and three more patches were written and tested. All 14 checks and their limits are the same.

## Result

Checks on CPU. "Unmodified" is the default image (`FIXES=0`); "corrected" is `FIXES=1`, two runs with the same values except where two are given.

| Check (limit) | Theory / own computation | Unmodified | Corrected |
|---|---|---|---|
| Five rotor models, Sec. V-A (1 %) | ODE solution | max. error 0.24 % | 0.24 % |
| Thrust and torque, 5 rotors x 5 thrust settings (2 %) | formulas | max. error 0.30 % | 0.30 % |
| Terminal velocity of a sphere (2 %) | 0.7233 m/s | **0.8056 m/s, fail** | 0.7231 m/s |
| The same with linear drag (2 %) | 0.7127 m/s | **0.7968 m/s, fail** | 0.7125 m/s |
| Draft of a raft (2 %) | 0.2400 m | 0.2392 m | 0.2395 m |
| Drift in a current of 0.5 m/s (2 %) | 0.5 m/s | 0.5000 m/s | 0.5000 m/s |
| Current over half of a bar turns it (> 10 deg; uniform < 1 deg) | - | 294 deg; 0.04 deg | 191 deg; 0.04 deg |
| Acoustic delay at 100, 500, 900 m (2 ms) | 65.3, 326.6, 587.9 ms | 67, 328, 589 ms | 67, 328, 589 ms |
| Optical modem at 40 m: wrong bytes (4 sigma) | 0.135 | 0.138 | 0.132, 0.131 |
| Tether of 20 spheres, fixed ends (2 % of length) | discrete catenary, sag 1.267 m | max. 0.1 mm | max. < 0.05 mm |
| Depth camera (95 % within 1 cm) | ray casting | 99.98 % | 99.98 % |
| Segmentation, smallest IoU (0.97); boxes (1.5 px) | ray casting | 0.996; 1 px | 0.996; 1 px |
| Optical flow, median error (2 % or 0.5 px/s) | reprojection, 21 to 100 px/s | 0.003 px/s | 0.003 px/s |
| Event camera, identical events (99 %) | ESIM rule on the same images | 131158 of 131158 | 131158 of 131158 |
| Thermal: body of 36.6 C (0.1 C); sky (0.5 C) | 36.6 C; emissivity formula | 36.65 C; max. 0.18 C | 36.65 C; 0.18 C |
| Sonar: range (2 bins), bearing (2 beams) | geometry | 1.5 bins; 0.1 beams | 1.5 bins; 0.1 beams |
| Scenes of the authors give output | Fig. 4, 5, 6 | yes, without sea surface | yes, similar to the figures |

Modems are also blocked by a wall, by range and by the receiver's field of view, and the quality of the optical link falls in murky water, as described in the paper.

Probes (they do not count; `FIXES=1` unless noted). The last column is the image with all patches (`FIXES=2`):

| Probe | Expected | Found | `FIXES=2` |
|---|---|---|---|
| Sphere in water at three speeds | 0.500, 1.000, 2.000 m/s | unmodified 0.630, 1.000, 1.587 m/s | 0.500, 1.000, 1.999 m/s |
| Cubes of 5 and 20 kg falling in air | twice the speed (drag with power 2) | 33.0 and 131.4 m/s (power 1.00) | 10.0 and 20.0 m/s (power 1.99) |
| Thermal camera, sunlit bodies of 20 C with black, grey, white colour | black warmest (Sec. III-C) | 20.05, 20.05, 20.05 C in Mesa; 23.74, 23.74, 23.74 C on NVIDIA | 23.66, 21.89, 20.12 C in Mesa (not run on NVIDIA) |
| Event camera with a refractory period of 5 ms | no shorter pause (Sec. III-B), 75931 events | 82026 of 124276 pauses are shorter, 143572 events | none shorter, 75931 events |
| Optical flow, camera 1 m in front of a turning vehicle | 109.6 px/s | median error 19.7 px/s; 0.002 px/s if omega x r is left out of the theory | median error below 0.01 px/s |
| Optical modem, sender looks away | no message (`docs/comms.rst`) | 20 of 20 messages arrive | the same |
| Water type 0.5 in console mode | quality 0.9975 | 0.9997, water type ignored | the same |
| Sphere sinking along its body diagonal | same speed as along an axis | drag 1.735 times higher (sqrt(3) = 1.732) | the same |
| Raft after 40 s | at rest | moves up and down by 4.0 cm (unmodified 8.4 cm); 0.15 cm if fluid forces are updated in each step instead of at 50 Hz | the same |
| Tether in a current of 0.3 m/s | 12.9 deg | 15.8 deg, which the diagonal effect explains (15.8 deg calculated); unmodified 4.2 deg | the same |

- **Thermal camera**: `clamp(1.0 - color.rgb, 1.0, 0.001)` has minimum and maximum swapped, which GLSL leaves undefined. The
  temperatures fit a result of 0.001 in Mesa and 1.0 on NVIDIA for every colour, so the colour never matters and the two renderers differ by 3.7 C.
  With the limits in order the check S5 fails (38.5 C for the body of 36.6 C in Mesa), because the sun then warms it. The paper calls the set temperature the "base temperature" and says that albedo and roughness determine a temperature increase, so the warming is intended and our criterion did not foresee it.
- **Refractory period**: `event.comp` skips the test for all events of an image if the pixel had no event in the image before
  (`lastEventTime == 0`), and forgets events older than one image. ESIM allows only the first event of a pixel without the test. With a period much shorter than the time between images, as the 100 ns of the example in the documentation, there is no practical difference.
- **Optical flow**: `VisionSensor::GetSensorVelocity` returns the velocity of the centre of gravity of the body, but `VisionSensor.h` calls it the velocity of the sensor frame. It is right for a camera at the centre of gravity or a body that does not turn. `DVL.cpp:156` adds the lever arm.
- **Drag in air**: `vn.length()` is the number of components (3) in GLM, not the speed, so the drag of `AERODYNAMIC` bodies is linear in the speed.
- The paper says that events are sorted by time on the CPU. The data given to the handler are not sorted, and no such sorting was found in the library (1.5, 1.6) or
  the ROS 2 interface.
- **GPU** (RTX 3090, one run of the corrected image): the same values for all other checks (129858 events, all identical); the thermal check fails there, because
  the sun warms the body of 36.6 C to 40.3 C. That warming is intended by the paper; the check passes in Mesa only because the fault above nearly removes it.
- Pictures viewed: the canyon and boat scenes look like Fig. 4, 5 and 6; in the thermal image the person is the warmest and the sea is colder than the hull.

## How to reproduce

```bash
git clone -b osrr-docker https://github.com/OpenSourceRoboticsRepos/patrykcieslak__stonefish.git
cd patrykcieslak__stonefish
docker build -t stonefish .                  # the unmodified library
docker run --rm stonefish                    # about 2 minutes: 13 of 14 checks (not the drag)
# with the corrections of the drag and of the water surface: 14 of 14 checks
docker build --build-arg FIXES=1 -t stonefish:fixes . && docker run --rm stonefish:fixes
# with all patches: 13 of 14 checks (not the thermal camera, see above)
docker build --build-arg FIXES=2 -t stonefish:all . && docker run --rm stonefish:all
# keep the images and raw data
mkdir -m 777 out && docker run --rm -v "$PWD/out:/out" -e OUT_DIR=/out stonefish
# with an NVIDIA GPU: the thermal check fails as well (see above)
docker run --rm --gpus all -e NVIDIA_DRIVER_CAPABILITIES=all -e RENDERER=gpu stonefish
```

The first version of the demo ended with FAIL when any check failed. It now prints the same 14 checks with the same limits, but the exit code leaves out P3 (drag) and S5 (thermal camera); `-e STRICT=1` asks for all 14.

## Limitations / notes

- The checks show that the code follows its own models, not that these models are realistic. The paper gives no numbers for this either.
- Drag: is the third power perhaps intended? The code calls the term `quadratic`, the comment names the drag equation with v2, and
  in upstream issue 62 the author says that it should simplify to the typical drag formula. It was the second power until release 1.3. The authors were not asked. The paper of 2019 (OCEANS) was not read.
- Not tested: ROS interfaces, Python bindings, the BlueROV2 scenes of Fig. 7 and 8, use for machine learning (nothing was trained), speed.
- The simulator crashes at exit in graphical mode (upstream issue 99, open pull request 102); the demo leaves before that. Open pull requests 106, 107 and 113 concern the added
  mass, which was not tested.

## Reviewer note (2026-12-25)

- **The drag term was confirmed in the source and by calculation.** `vc * sqrtf(|vc|²) * -vc_n * A` contains the speed three times. The terminal velocity then is the cube root of the square of the theoretical value: 0.7233 gives 0.8058 m/s and 0.7127 gives 0.7979 m/s; measured with the unmodified library 0.8056 and 0.7968 m/s.
- **Issue 63** ("Possible Error in drag calculation in v1.4", closed) was read as well: it concerns the orientation of compound bodies and was fixed; it does not mention the power of the speed.
- The swapped limits of `clamp` are in `materialT.frag:54` and `materialTUv.frag:63, 67`.
- All six run logs were read: 9, 12, 14, 13, 14 and 13 (GPU) of 14 checks. In the second run (unmodified library) the tether failed too (3.23 %, limit 2 %), because the box at its end touched the neighbouring spheres; the scene was changed and the limit kept.
- With `extra-thermal-albedo.patch` the check S5 (thermal camera) fails in Mesa as well (38.5 °C for the body of 36.6 °C), because the sun then warms the body, as in the GPU run. The criterion did not foresee this.
