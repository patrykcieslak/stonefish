# Acoustic ranging with a sound-speed profile

In an ocean scenario, add a sound_speed_profile element inside environment/ocean. Each point gives world NED z in metres (positive down from mean sea level) and acoustic speed in m/s. The profile is horizontally uniform and does not follow individual surface waves. Points must have finite nonnegative depths in strictly increasing order and finite positive speeds. One point specifies constant speed. An empty profile is rejected. Between points speed varies linearly. Above and below the supplied interval the nearest endpoint speed is held constant, including for moving devices.

The complete runnable scene is [acoustic_profile.scn](Data/acoustic_profile.scn). Its receiver uses the optional receiver_sound_speed attribute on its specs element. A scene with neither option retains the original 1531 m/s propagation and geometric ranging. Receiver calibration alone scales that geometric range. With a profile, SimpleUSBL uses the configured receiver speed (default 1531 m/s) times half the modeled round-trip propagation time. Range noise and resolution follow this calculation. The position projection uses the reported range and the usual angles.

## Run locally

With Stonefish's Linux build dependencies and Python 3 installed, from the checkout root:

~~~sh
cmake -S . -B build -DBUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --target AcousticProfile SimpleUSBLCalibration EmptyAcousticProfile -j4
ctest --test-dir build -R 'SimpleUSBLCalibration|AcousticProfileRanging|EmptyAcousticProfile' -V
build/Tests/AcousticProfile Tests/Data/acoustic_profile.scn 0.001
~~~

The RESULT line gives reported range (m), timestamp offset from transmission (s), and elapsed exchange time on the harness clock (s). The scene has an 80 m horizontal offset and 60 m depth difference, hence a 100 m slant. With receiver speed 1500, changing the shallow point from 1450 to 1500 changes the reported range from 101.704655 to 100 m. No external data or acoustic solver is required.

## Timing model

At each modem update the pulse points from its current location toward the destination pose sampled at that update. The solver integrates ds/c along the straight segment, splitting at profile knots. Within a layer it uses log1p for travel time and expm1 for the distance advanced in a partial layer. Only physical time spent traversing the segment enters the frame. The ACK carries outbound time and distance; turnaround and queue delays do not enter the range. With a profile, beacon time is the original request enqueue timestamp plus outbound physical transit time. It excludes queue delay even when emission is delayed. Without a profile the original timestamp convention is retained.

In the stationary headless fixture each leg is launched during one update and needs ceil(one_way_time / dt) subsequent propagation updates. The complete exchange therefore takes two launch ticks plus twice the rounded-up leg duration. The measured physical duration does not include that rounding. For moving endpoints this is a discrete pursuit approximation; it converges as the simulation step shrinks. There is no refraction, reflection, attenuation change, current advection, or multipath propagation here.

All acoustic modem consumers share the changed arrival timing. RealUSBL keeps its geometric range and existing phase/position model. Only its profiled timestamp uses outbound physical time. No profile-dependent phase solver or new RealUSBL receiver calibration is provided.

## Use an existing depth/sound-speed table

Enable the ocean profile once for the scene when testing travel-time or receiver bias in stratified water. Every acoustic modem shares the same propagation profile. Choose **simple_usbl** for time-based range; **real_usbl** keeps geometric range and its existing phase model even when profile-dependent delivery is enabled.

For a headerless, whitespace-separated table already in metres and m/s, the optional example converter replaces the profile in one operation. It leaves receiver settings and coordinates in place. Use a new output filename. No NOAA, GSW or BELLHOP installation is needed. Python is required only for this converter and the Python regression checks.

~~~sh
python3 Tests/profile_from_table.py Tests/Data/acoustic_profile.scn depth-speed.tsv > measured.scn
build/Tests/AcousticProfile measured.scn 0.001
~~~
