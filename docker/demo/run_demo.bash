#!/usr/bin/env bash
# Runs all scenes and compares the raw output with theory. The exit code covers the working parts;
# STRICT=1 asks for all 14 checks.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="${OUT_DIR:-$(mktemp -d)}"
renderer="${RENDERER:-cpu}"
author_images="${AUTHOR_IMAGES:-61}"
export MPLCONFIGDIR="${out}/.matplotlib"
mkdir -p "${out}"/{physics,ideal,thermal,sonar,canyon,boat} "${MPLCONFIGDIR}"

render() { # <program> <scene> <folder> <images>
    if [[ "${renderer}" == "gpu" ]]; then
        SDL_VIDEODRIVER=offscreen timeout 600 "$1" "$2" "${out}/$3" "$4"
    else
        timeout 1500 "${software[@]}" "$1" "$2" "${out}/$3" "$4"
    fi > "${out}/$3/log.txt" 2>&1 || { echo "[demo] scene $3 failed"; tail -n 20 "${out}/$3/log.txt"; }
}

software=(env LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a -s "-screen 0 1280x1024x24")

physics() { # <log name> <program and arguments...>
    local log="${out}/physics/$1.txt"
    shift
    timeout 900 "$@" > "${log}" 2>&1 || { echo "[demo] $* failed"; tail -n 20 "${log}"; }
}

for scene in thrusters bodies bodies_every_step drag tether; do
    physics "${scene}" physics_checks "${scene}" "${out}/physics"
done
for water in 0.0 0.2 0.5; do # the water type needs an OpenGL context
    physics "comms_graphical_${water}" "${software[@]}" physics_checks comms "${out}/physics" "${water}" graphical
done
physics comms_console physics_checks comms "${out}/physics" 0.5 console
render sensor_checks_canyon ideal ideal 42
render sensor_checks_canyon thermal thermal 4
render sensor_checks_canyon sonar sonar 14
render sensor_checks_canyon authors canyon "${author_images}"
render sensor_checks_thermal authors boat 21
python3 "${here}/evaluate.py" "${out}"
