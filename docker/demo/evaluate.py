#!/usr/bin/env python3
"""Compare the raw output of physics_checks and sensor_checks with theory.

Usage: evaluate.py <output directory>. Prints one line per check and a summary.
Probes are reported but never change the result. The exit code leaves out the checks in
NOT_IN_EXIT_CODE, unless STRICT=1 is set in the environment.
"""
import csv
import json
import math
import os
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib
import numpy as np
from scipy import ndimage, optimize
from scipy.integrate import solve_ivp

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

G = 9.81
RHO = 1000.0
W, H = 320, 240
FRAME_DT = 0.02
RESULTS = []
# Known not to pass: the drag of version 1.6, and a body in the sun on NVIDIA (see docker/REPLICATION_LOG.md)
NOT_IN_EXIT_CODE = ("P3 hydrodynamics", "S5 thermal camera")


def report(kind, name, ok, text):
    """kind is CHECK (counts) or PROBE (information only)."""
    status = ("PASS" if ok else "FAIL") if kind == "CHECK" else ("as expected" if ok else "DEVIATES")
    RESULTS.append({"kind": kind, "name": name, "ok": bool(ok), "text": text})
    print(f"[{kind.lower()}] {name}: {status} - {text}", flush=True)


def guarded(kind, name, function, *args):
    """A missing file or a crash of one check is a FAIL of that check, not of the script."""
    try:
        function(*args)
    except (OSError, KeyError, ValueError, IndexError, ZeroDivisionError) as error:
        report(kind, name, False, f"no result ({type(error).__name__}: {error})")


def read_csv(path):
    with open(path, newline="", encoding="utf-8") as handle:
        return list(csv.DictReader(handle))


# ------------------------------------------------------------------ physics
def fluid_dynamics(omega, right):
    """Thrust and torque of the fluid dynamics model with an advance speed of 0.4 m/s."""
    kt_fwd, kt_rev, kq, diameter, advance = 0.88, 0.48, 0.05, 0.18, 0.4
    n = np.asarray(omega) / (2 * math.pi) * (1 if right else -1)
    kt = np.where(n < 0, kt_rev, kt_fwd)
    thrust = RHO * diameter**3 * np.abs(n) * (diameter * kt * n - kt_fwd * advance)
    torque = RHO * diameter**4 * np.abs(n) * (diameter * kq * n - kq * advance)
    return thrust, torque * (-1 if right else 1)


def thrust_model(kind, omega):
    omega = np.asarray(omega, float)
    square = omega * np.abs(omega)
    if kind == 0:
        return 0.02 * square, np.zeros_like(omega)
    if kind == 1:
        return np.where(square > 80, 0.02 * (square - 80), np.where(square < -50, 0.012 * (square + 50), 0)), np.zeros_like(omega)
    if kind == 2:
        return np.interp(omega, [-100, -20, 0, 20, 100], [-7, -1, 0, 2, 10]), np.zeros_like(omega)
    return fluid_dynamics(omega, right=kind == 3)


def rotor_reference(rotor, kind, times):
    """Integrate the rotor equations of Sec. V-A (Yoerger 1990, Bessa 2005) with an adaptive solver."""
    level = [60.0, 60.0, 400.0, 12.0, 60.0][rotor]

    def rate(t, y, setpoint):
        w = y[0]
        if rotor == 1:
            return [(setpoint - w) / 0.5, 0]
        if rotor == 2:
            return [0.5 * setpoint - 0.1 * w * abs(w), 0]
        if rotor == 3:
            return [(setpoint * 10.0 / 0.5 - 0.5 * w - 0.05 * w * abs(w)) / 1.0, 0]
        error = setpoint - w
        load = abs(float(thrust_model(kind, w)[1]))
        integral_rate = 0 if (y[1] >= 10 and error > 0) or (y[1] <= -10 and error < 0) else error
        return [8.0 * error + 5.0 * y[1] - math.copysign(load, w), integral_rate]

    omega = np.zeros_like(times)
    first = times <= 4.0
    if rotor == 0:
        omega[first], omega[~first] = level, -0.7 * level
        return omega
    a = solve_ivp(rate, (0, 4), [0, 0], t_eval=times[first], args=(level,), rtol=1e-8, atol=1e-8, max_step=0.01)
    b = solve_ivp(rate, (4, 8), a.y[:, -1], t_eval=times[~first], args=(-0.7 * level,), rtol=1e-8, atol=1e-8, max_step=0.01)
    omega[first], omega[~first] = a.y[0], b.y[0]
    return omega


def check_thrusters(out):
    series = defaultdict(list)
    for row in read_csv(out / "physics/thrusters.csv"):
        series[int(row["rotor"]), int(row["thrust_model"])].append([float(row[k]) for k in ("step", "omega", "thrust", "torque")])
    names = ["zero order", "first order", "Yoerger", "Bessa", "mechanical PI"]
    models = ["quadratic", "deadband", "interpolation", "fluid dynamics", "fluid dynamics (left hand)"]
    worst_rotor, worst_thrust = {}, {}
    figure, axes = plt.subplots(1, 2, figsize=(11, 4))
    for (rotor, kind), values in sorted(series.items()):
        data = np.array(values)
        times = data[:, 0] * 1e-3
        omega = rotor_reference(rotor, kind, times)
        thrust, torque = thrust_model(kind, omega)
        worst_rotor[rotor] = max(worst_rotor.get(rotor, 0), np.abs(data[:, 1] - omega).max() / np.abs(omega).max())
        error = np.abs(data[:, 2] - thrust).max() / np.abs(thrust).max()
        if kind >= 3:
            error = max(error, np.abs(data[:, 3] - torque).max() / np.abs(torque).max())
        worst_thrust[kind] = max(worst_thrust.get(kind, 0), error)
        if kind == 0:
            axes[0].plot(times, data[:, 1], label=names[rotor])
            axes[0].plot(times, omega, "k:", lw=1)
        if rotor == 1:
            axes[1].plot(times, data[:, 2], label=models[kind])
            axes[1].plot(times, thrust, "k:", lw=1)
    axes[0].set(xlabel="time [s]", ylabel="rotor speed [rad/s]", title="Rotor models (dotted: own ODE solution)")
    axes[1].set(xlabel="time [s]", ylabel="thrust [N]", title="Thrust models with the first order rotor")
    for axis in axes:
        axis.legend(fontsize=7)
    figure.tight_layout()
    figure.savefig(out / "thrusters.png", dpi=110)
    plt.close(figure)
    report("CHECK", "P1 rotor models", len(worst_rotor) == 5 and max(worst_rotor.values()) <= 0.01,
           "max error of omega: " + ", ".join(f"{names[k]} {100 * v:.3f} %" for k, v in worst_rotor.items()))
    report("CHECK", "P2 thrust models", len(series) == 25 and max(worst_thrust.values()) <= 0.02,
           "max error of thrust/torque over all 5 rotors: " + ", ".join(f"{models[k]} {100 * v:.3f} %" for k, v in worst_thrust.items()))


def read_tracks(path):
    tracks = defaultdict(list)
    for row in read_csv(path):
        tracks[row["body"]].append([float(row[k]) for k in ("step", "x", "y", "z", "vx", "vy", "vz", "yaw", "mass")])
    return {k: np.array(v) for k, v in tracks.items()}


def check_bodies(out):
    tracks = read_tracks(out / "physics/bodies.csv")
    radius = 0.1
    area, weight = math.pi * radius**2, (1100 - RHO) * 4 / 3 * math.pi * radius**3 * G
    quadratic = math.sqrt(2 * weight / (RHO * 0.5 * area))
    a, b = 0.5 * RHO * 0.5 * area, RHO * 0.002 * 8 / 3 * math.pi * radius**2
    linear = (-b + math.sqrt(b * b + 4 * a * weight)) / (2 * a)
    speed = {k: tracks[k][-1, 6] for k in ("sphere_quadratic", "sphere_quadratic_linear", "sphere_diagonal")}
    heave = tracks["floating_box"][-200:, 3]  # last 10 s; the raft may still move up and down
    draft = heave.mean() + 0.2
    drift = tracks["drifter"][-1, 4]
    errors = [speed["sphere_quadratic"] / quadratic - 1, speed["sphere_quadratic_linear"] / linear - 1, draft / 0.24 - 1, drift / 0.5 - 1]
    report("CHECK", "P3 hydrodynamics", max(map(abs, errors)) <= 0.02,
           f"terminal velocity {speed['sphere_quadratic']:.4f} m/s (theory {quadratic:.4f}), with linear drag {speed['sphere_quadratic_linear']:.4f} "
           f"(theory {linear:.4f}); mean draft {draft:.4f} m (theory 0.2400); drift {drift:.4f} m/s in a current of 0.5")
    turn = {k: math.degrees(np.abs(np.unwrap(tracks[k][:, 7])).max()) for k in ("bar_half", "bar_uniform")}
    report("CHECK", "P4 local current", turn["bar_half"] > 10 and turn["bar_uniform"] < 1,
           f"largest yaw of a 4 m bar: {turn['bar_half']:.1f} deg with a current over one half, {turn['bar_uniform']:.3f} deg with a uniform current")
    exact = read_tracks(out / "physics/bodies_every_step.csv")["floating_box"][-200:, 3]
    swing = [100 * np.ptp(z) / 2 for z in (heave, exact)]
    report("PROBE", "raft at rest after 40 s", swing[0] < 0.5,
           f"heave amplitude {swing[0]:.2f} cm with the default update of the fluid forces at 50 Hz, {swing[1]:.2f} cm with an update in every step")
    ratio = speed["sphere_diagonal"] / quadratic
    report("PROBE", "sphere sinking along its body diagonal", abs(ratio - 1) < 0.02,
           f"terminal velocity {speed['sphere_diagonal']:.4f} m/s = {ratio:.3f} of theory with equal coefficients on all axes "
           f"(drag times {1 / ratio**2:.3f}; sqrt(3) = 1.732)")


def check_drag(out):
    last = {row["body"]: (float(row["mass"]), float(row["vz"])) for row in read_csv(out / "physics/drag.csv")}
    volume, area = 4 / 3 * math.pi * 0.1**3, math.pi * 0.1**2
    pairs = [(last[f"water{i}"][1], math.sqrt(2 * d * volume * G / (RHO * 0.5 * area))) for i, d in enumerate((47.78, 191.13, 764.53))]
    report("PROBE", "drag in water at three speeds", all(abs(v / t - 1) <= 0.02 for v, t in pairs),
           "terminal velocity of a sphere " + ", ".join(f"{v:.3f} (theory {t:.3f})" for v, t in pairs) + " m/s")
    (light, slow), (heavy, fast) = last["air0"], last["air1"]
    power = math.log(heavy / light) / math.log(fast / slow)
    report("PROBE", "drag in air", abs(power - 2) < 0.05,
           f"cubes of {light:.1f} and {heavy:.1f} kg fall at {slow:.1f} and {fast:.1f} m/s: the drag grows with the speed to the power {power:.2f} (expected 2)")


def check_comms(out):
    rows = [row for water in ("0.0", "0.2", "0.5") for row in read_csv(out / f"physics/comms_graphical_{water}.csv")]
    clear = {(r["kind"], r["name"]): r for r in rows if float(r["water_type"]) == 0}
    texts, ok = [], True
    for name in ("d100", "d500", "d900"):
        row = clear["acoustic", name]
        expected = float(row["distance"]) / 1531.0 * 1000
        delay = int(row["delay_steps"])
        ok &= int(row["messages"]) == 1 and abs(delay - expected) <= 2
        texts.append(f"{float(row['distance']):.0f} m: {delay} ms (theory {expected:.1f})")
    blocked = {n: int(clear["acoustic", n]["messages"]) for n in ("too_far", "wall", "outside_fov")}
    report("CHECK", "P5 acoustic modem", ok and not any(blocked.values()), "; ".join(texts) + f"; messages when blocked {blocked}")

    received = {n: int(clear["optical", n]["messages"]) for n in
                ("d10", "d40", "d47", "inside_fov", "too_far", "wall", "receiver_35deg", "receiver_away")}
    gates = all(received[n] == 20 for n in ("d10", "d40", "d47", "inside_fov")) and not any(
        received[n] for n in ("too_far", "wall", "receiver_35deg", "receiver_away"))
    optical = [r for r in rows if r["kind"] == "optical"]
    quality = {(r["name"], float(r["water_type"])): float(r["quality"]) for r in optical}
    falls = all(quality[n, 0.0] >= quality[n, 0.2] >= quality[n, 0.5] for n in ("d10", "d40", "d47")) and quality["d40", 0.0] > quality["d40", 0.5]
    rates, consistent = [], True
    for row in optical:
        total, q = int(row["bytes"]), float(row["quality"])
        if total == 0 or q <= 0 or q > 0.999:
            continue
        expected = (1 - q) * 255 / 256  # a replaced byte is the same with probability 1/256
        sigma = math.sqrt(expected * (1 - expected) / total)
        rate = int(row["wrong_bytes"]) / total
        consistent &= abs(rate - expected) <= 4 * sigma
        rates.append(f"{row['name']}/water {float(row['water_type']):.1f}: {rate:.4f} (1-q {1 - q:.4f})")
    report("CHECK", "P6 optical modem", gates and falls and consistent and len(rates) > 0,
           f"messages of 20 in clear water {received}; quality at 40 m for water 0/0.2/0.5: "
           + "/".join(f"{quality['d40', w]:.3f}" for w in (0.0, 0.2, 0.5)) + "; wrong bytes " + ", ".join(rates))
    console = {r["name"]: float(r["quality"]) for r in read_csv(out / "physics/comms_console_0.5.csv")}
    report("PROBE", "water type in console mode", abs(console["d10"] - quality["d10", 0.5]) < 1e-6,
           f"quality at 10 m in water type 0.5: {console['d10']:.4f} in console mode, {quality['d10', 0.5]:.4f} in graphical mode")
    away = clear["optical", "sender_away"]
    report("PROBE", "optical modem with the sender looking away", int(away["messages"]) == 0,
           f"{away['messages']} of 20 messages arrive although the sender faces the other way (docs/comms.rst: both directions are used)")


def catenary(end, length, count):
    """Nodes of a chain of massless segments with equal point loads, both ends fixed; z is down."""
    step = length / count

    def nodes(params):
        horizontal, vertical = params
        forces = vertical - np.arange(count)
        tension = np.hypot(horizontal, forces)
        return np.cumsum(step * horizontal / tension), np.cumsum(step * forces / tension)

    def closure(params):
        x, z = nodes(params)
        return [x[-1] - end[0], z[-1] - end[1]]

    solution = optimize.fsolve(closure, [count / 4, (count - 1) / 2], full_output=True)
    if solution[2] != 1:
        raise ValueError("catenary did not converge")
    return np.stack(nodes(solution[0]), axis=1)


def check_tether(out):
    rows = read_csv(out / "physics/tether.csv")
    last = max(int(r["step"]) for r in rows)

    def shape(name, step):
        data = [[float(r[k]) for k in ("x", "y", "z")] for r in rows if r["tether"] == name and int(r["step"]) == step]
        data = np.array(data)
        return data[1:, [0, 2]] - data[0, [0, 2]]

    length, count = 4.0, 20
    simulated = shape("closed", last)
    theory = catenary(simulated[-1], length, count)
    error = np.linalg.norm(simulated - theory, axis=1).max()
    rest = np.linalg.norm(simulated - shape("closed", last - 2000), axis=1).max()
    report("CHECK", "P7 tether", error <= 0.02 * length,
           f"20 spheres, 4 m, end at {simulated[-1, 0]:.3f} m: largest distance to the catenary {1000 * error:.1f} mm = {100 * error / length:.2f} % of the length "
           f"(sag {simulated[:, 1].max():.3f} m, theory {theory[:, 1].max():.3f} m, motion in the last 2 s {1000 * rest:.2f} mm)")
    current = shape("current", last)
    sphere = next(r for r in rows if r["tether"] == "current" and r["index"] == "1")
    mass = float(sphere["mass"])
    load = (mass - RHO * mass / 1500.0) * G
    drag = 0.5 * RHO * math.pi * 0.03**2 * 0.3**2
    angle, expected = math.degrees(math.atan2(current[-1, 0], current[-1, 1])), math.degrees(math.atan2(drag, load))
    report("PROBE", "tether in a current of 0.3 m/s", abs(angle - expected) < 0.5,
           f"angle from the vertical {angle:.2f} deg, theory with Cd = 1 {expected:.2f} deg")
    figure, axis = plt.subplots(figsize=(5, 4))
    axis.plot(simulated[:, 0], simulated[:, 1], "o", label="Stonefish")
    axis.plot(theory[:, 0], theory[:, 1], "k-", lw=1, label="discrete catenary")
    axis.invert_yaxis()
    axis.set(xlabel="x [m]", ylabel="depth below the anchor [m]", title="Tether of 20 spheres", aspect="equal")
    axis.legend()
    figure.tight_layout()
    figure.savefig(out / "tether.png", dpi=110)
    plt.close(figure)


# ------------------------------------------------------------------ sensors
MOUNT = np.array([[0.0, 0, 1], [1, 0, 0], [0, 1, 0]])  # camera (x right, y down, z forward) to vehicle


def load(folder, name, index, dtype, shape):
    return np.fromfile(folder / f"{name}_{index:04d}.raw", dtype=dtype).reshape(shape)


def indices(folder, name):
    return sorted(int(p.stem.rsplit("_", 1)[1]) for p in folder.glob(f"{name}_[0-9][0-9][0-9][0-9].raw"))


def rotation(vector):
    angle = np.linalg.norm(vector)
    if angle == 0:
        return np.eye(3)
    x, y, z = vector / angle
    cross = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + math.sin(angle) * cross + (1 - math.cos(angle)) * cross @ cross


def pixel_rays(width, height, fov):
    focal = width / 2 / math.tan(math.radians(fov) / 2)
    u, v = np.meshgrid(np.arange(width) + 0.5 - width / 2, np.arange(height) + 0.5 - height / 2)
    return np.stack([u / focal, v / focal, np.ones_like(u)], axis=-1), focal


def hit_box(origin, rays, centre, basis, size):
    local, start = rays @ basis, (origin - centre) @ basis
    with np.errstate(divide="ignore", invalid="ignore"):
        t1, t2 = (-np.array(size) / 2 - start) / local, (np.array(size) / 2 - start) / local
    near, far = np.minimum(t1, t2).max(axis=-1), np.maximum(t1, t2).min(axis=-1)
    return np.where((near <= far) & (near > 0), near, np.inf)


def hit_sphere(origin, rays, centre, radius):
    offset = origin - np.array(centre)
    a, b, c = (rays**2).sum(-1), rays @ offset, offset @ offset - radius**2
    root = b * b - a * c
    return np.where(root > 0, (-b - np.sqrt(np.maximum(root, 0))) / a, np.inf)


OBJECTS = ["floor", "sphere", "box", "mover"]


def cast(rig, mover, offset=(0, 0, 0)):
    """Own ray casting of the scene "ideal": depth along the optical axis, object number, points."""
    rays, focal = pixel_rays(W, H, 80)
    basis = rig["r"] @ MOUNT
    origin = rig["p"] + rig["r"] @ np.array(offset, float)
    world = rays @ basis.T
    with np.errstate(divide="ignore", invalid="ignore"):
        floor = (1.5 - origin[2]) / world[..., 2]
    distances = np.stack([
        np.where(floor > 0, floor, np.inf),
        hit_sphere(origin, world, (6, -2, 0.5), 0.7),
        hit_box(origin, world, np.array([7, 1.5, 0.6]), rotation(np.array([0, 0, 0.5])), (1.0, 1.4, 1.2)),
        hit_box(origin, world, mover["p"], mover["r"], (0.6, 0.6, 0.6)),
    ])
    nearest = distances.argmin(axis=0)
    depth = distances.min(axis=0)
    with np.errstate(invalid="ignore"):
        points = origin + world * depth[..., None]
    return depth, nearest, points, origin, basis, focal


def read_poses(folder):
    poses = {}
    for row in read_csv(folder / "poses.csv"):
        value = {k: float(v) for k, v in row.items() if k not in ("image", "body")}
        poses[int(row["image"]), row["body"]] = {
            "p": np.array([value[k] for k in "xyz"]),
            "r": np.array([[value[f"r{i}{j}"] for j in range(3)] for i in range(3)]),
            "v": np.array([value[f"v{k}"] for k in "xyz"]),
            "w": np.array([value[f"w{k}"] for k in "xyz"]),
        }
    return poses


def bounding_box(mask):
    rows, cols = np.where(mask)
    return np.array([cols.min(), rows.min(), cols.max() + 1, rows.max() + 1], float)


def check_depth_segmentation(folder, out):
    poses, frames = read_poses(folder), indices(folder, "depth")
    good, total, worst_iou, worst_box = 0, 0, {}, 0.0
    labels = []
    ids = {}
    for k in frames:
        depth, nearest, *_ = cast(poses[k, "rig"], poses[k, "mover"])
        image = load(folder, "depth", k, np.float32, (H, W))
        valid = depth < 20
        good += (np.abs(image - depth)[valid] < 0.01).sum()
        total += valid.sum()
        seg = load(folder, "seg", k, np.uint16, (H, W))
        for number, name in enumerate(OBJECTS):
            mask = (nearest == number) & np.isfinite(depth)
            if number == 0:
                mask &= depth < 100  # the floor is a finite 200 m x 200 m plane
            if mask.sum() < 50:
                continue
            ids.setdefault(name, int(np.bincount(seg[mask]).argmax()))
            found = seg == ids[name]
            if number == 0:
                found &= depth < 100
            iou = (mask & found).sum() / (mask | found).sum()
            worst_iou[name] = min(worst_iou.get(name, 1), iou)
            if number > 0:
                box = bounding_box(found)
                worst_box = max(worst_box, np.abs(box - bounding_box(mask)).max())
                centre, size = (box[:2] + box[2:]) / 2, box[2:] - box[:2]
                labels.append(f"{k} {number} {centre[0] / W:.6f} {centre[1] / H:.6f} {size[0] / W:.6f} {size[1] / H:.6f}")
    (out / "yolo_labels.txt").write_text("# image class x_centre y_centre width height\n" + "\n".join(labels) + "\n", encoding="utf-8")
    report("CHECK", "S1 depth camera", good / total >= 0.95, f"{100 * good / total:.2f} % of {total} pixels in {len(frames)} images within 1 cm of own ray casting")
    report("CHECK", "S2 segmentation camera", len(worst_iou) == 4 and len(set(ids.values())) == 4 and min(worst_iou.values()) >= 0.97 and worst_box <= 1.5,
           "smallest IoU " + ", ".join(f"{n} {v:.4f}" for n, v in worst_iou.items()) + f"; YOLO boxes ({len(labels)}) at most {worst_box:.0f} px off")


def true_flow(poses, k, offset):
    """Image velocity [px/s] of the points seen in the pixels, from two projections of moved points."""
    rig, mover = poses[k, "rig"], poses[k, "mover"]
    depth, nearest, points, origin, basis, focal = cast(rig, mover, offset)
    delta = 1e-4
    points = np.where(np.isfinite(points), points, 1e6)  # pixels of the sky are not evaluated
    moved = np.where((nearest == 3)[..., None], mover["p"] + mover["v"] * delta + (points - mover["p"]) @ rotation(mover["w"] * delta).T, points)
    turn = rotation(rig["w"] * delta)
    new_origin = rig["p"] + rig["v"] * delta + turn @ (origin - rig["p"])
    new_basis = turn @ basis

    def project(p, o, b):
        local = (p - o) @ b
        return focal * local[..., :2] / local[..., 2:]

    with np.errstate(invalid="ignore"):
        flow = (project(moved, new_origin, new_basis) - project(points, origin, basis)) / delta
    return flow, nearest, depth < 20


def check_flow(folder):
    poses, frames = read_poses(folder), indices(folder, "flow")
    phases = {"camera translation": (0, 10, None), "camera rotation": (10, 20, None), "moving object": (20, 30, 3), "all together": (30, 1000, None)}
    texts, ok = [], True
    for name, (first, last, number) in phases.items():
        errors, sizes = [], []
        for k in [k for k in frames if first <= k < last]:
            flow, nearest, valid = true_flow(poses, k, (0, 0, 0))
            if number is not None:
                valid = valid & (nearest == number)
            image = load(folder, "flow", k, np.float32, (H, W, 2))
            errors.append(np.linalg.norm(image - flow, axis=-1)[valid])
            sizes.append(np.linalg.norm(flow, axis=-1)[valid])
        error, size = np.median(np.concatenate(errors)), np.median(np.concatenate(sizes))
        ok &= error <= max(0.02 * size, 0.5)
        texts.append(f"{name} {error:.3f} of {size:.1f} px/s")
    report("CHECK", "S3 optical flow camera", ok, "median error: " + "; ".join(texts))
    errors, sizes = [], []
    for k in [k for k in frames if 10 <= k < 20]:
        flow, _, valid = true_flow(poses, k, (1, 0, 0))
        image = load(folder, "flow_offset", k, np.float32, (H, W, 2))
        errors.append(np.linalg.norm(image - flow, axis=-1)[valid])
        sizes.append(np.linalg.norm(flow, axis=-1)[valid])
    error, size = np.median(np.concatenate(errors)), np.median(np.concatenate(sizes))
    report("PROBE", "optical flow camera 1 m in front of a rotating vehicle", error <= 0.02 * size,
           f"median error {error:.2f} of {size:.1f} px/s (the velocity of the lever arm, omega x r, is missing if this is large)")


def esim(images, thresholds, refractory, step_ns):
    """Event generation of ESIM (Rebecq et al., CoRL 2018) with linear interpolation between images."""
    crossing, last = images[0].copy(), np.full(images[0].shape, -np.inf)
    result = []
    for number, (before, after) in enumerate(zip(images[:-1], images[1:]), start=1):
        up = after >= before
        step = np.where(up, np.float32(thresholds[0]), np.float32(-thresholds[1]))
        active = np.abs(before - after) > 1e-6
        events = []
        while active.any():
            level = (crossing + step).astype(np.float32)
            hit = active & np.where(up, (level > before) & (level <= after), (level < before) & (level >= after))
            with np.errstate(divide="ignore", invalid="ignore"):
                time = np.round((level - before) / (after - before) * step_ns)
            now = (number - 1) * step_ns + time
            emit = hit & (now - last >= refractory)
            rows, cols = np.where(emit)
            events.append(np.stack([cols, rows, np.where(up, 1, -1)[emit], time[emit]], axis=1))
            last = np.where(emit, now, last)
            crossing = np.where(hit, level, crossing)
            active = hit
        result.append(np.concatenate(events) if events else np.zeros((0, 4)))
    return result


def read_events(folder, name, k):
    raw = np.fromfile(folder / f"{name}_{k:04d}.raw", dtype=np.int32).reshape(-1, 2)
    return np.stack([raw[:, 0] >> 16, raw[:, 0] & 0xFFFF, np.sign(raw[:, 1]), np.abs(raw[:, 1]) - 1], axis=1).astype(float)


def match_events(ours, theirs):
    """Number of events with the same pixel, polarity and order, and their time differences [ns]."""
    def key(events):
        order = np.lexsort((events[:, 3], events[:, 2], events[:, 0], events[:, 1]))
        table = defaultdict(list)
        for x, y, p, t in events[order]:
            table[x, y, p].append(t)
        return table
    a, b = key(ours), key(theirs)
    common, differences = 0, []
    for pixel, times in a.items():
        other = b.get(pixel, [])
        common += min(len(times), len(other))
        if len(times) == len(other):
            differences.extend(np.abs(np.array(times) - np.array(other)))
    return common, np.array(differences)


def event_images(folder, name, width, height):
    """Log-luminance images inside the event camera, recognised as own log luminance of one of its colour images."""
    def names(kind):
        return sorted({p.name.rsplit("_", 1)[0] for p in folder.glob(f"{name}_{kind}[0-9]_*.raw")})

    best = None
    for grey in names("r32f"):
        frames = indices(folder, grey)
        images = [load(folder, grey, k, np.float32, (height, width)) for k in frames]
        for colour in names("rgba"):
            for step in (1, -1):
                error = 0.0
                for k, image in list(zip(frames, images))[::8]:
                    rgb = load(folder, colour, k, np.float32, (height, width, 4))[::step, :, :3]
                    own = np.log(np.maximum(0.001 + rgb @ np.array([0.2125, 0.7154, 0.0721]), 1e-6))
                    error = max(error, float(np.abs(own - image).max()))
                if best is None or error < best[2]:
                    best = (frames, images, error)
    return best


def check_events(folder, out):
    frames, images, colour_error = event_images(folder, "events", 160, 120)
    own = esim(images, (0.1, 0.15), 1000, FRAME_DT * 1e9)
    common = n_own = n_sim = 0
    differences = []
    for k, reference in zip(frames[1:], own):
        events = read_events(folder, "events", k)
        same, delta = match_events(reference, events)
        common, n_own, n_sim = common + same, n_own + len(reference), n_sim + len(events)
        differences.extend(delta)
    within = np.mean(np.array(differences) <= 1000) if differences else 0
    report("CHECK", "S4 event camera", n_sim > 1000 and common / max(n_own, n_sim) >= 0.99 and within >= 0.99,
           f"{n_sim} events in {len(own)} images, own ESIM rule {n_own}, identical {100 * common / max(n_own, n_sim, 1):.3f} %, "
           f"time within 1 us for {100 * within:.2f} %; log luminance vs own formula: max difference {colour_error:.1e}")

    frames, images, _ = event_images(folder, "events_slow", 176, 128)
    own = esim(images, (0.1, 0.15), 5e6, FRAME_DT * 1e9)
    free = esim(images, (0.1, 0.15), 0, FRAME_DT * 1e9)
    last, short, n_sim, repeated = {}, 0, 0, 0
    for number, k in enumerate(frames[1:]):
        events = read_events(folder, "events_slow", k)
        n_sim += len(events)
        for x, y, _, t in events[np.argsort(events[:, 3], kind="stable")]:
            now = number * FRAME_DT * 1e9 + t
            if (x, y) in last:
                repeated += 1
                short += now - last[x, y] < 5e6 - 2
            last[x, y] = now
    report("PROBE", "refractory period of 5 ms", short == 0,
           f"{short} of {repeated} time steps between events of one pixel are shorter than 5 ms; {n_sim} events, "
           f"own ESIM rule {sum(map(len, own))} with and {sum(map(len, free))} without refractory period")

    k = frames[-1]
    figure, axes = plt.subplots(2, 3, figsize=(12, 6.4))
    axes[0, 0].imshow(load(folder, "color", k, np.uint8, (H, W, 3)))
    axes[0, 0].set_title("colour")
    axes[0, 1].imshow(load(folder, "depth", k, np.float32, (H, W)), vmin=0, vmax=15)
    axes[0, 1].set_title("depth [m]")
    axes[0, 2].imshow(load(folder, "seg", k, np.uint16, (H, W)) % 20, cmap="tab20", interpolation="nearest")
    axes[0, 2].set_title("segmentation")
    flow = load(folder, "flow", k, np.float32, (H, W, 2))
    axes[1, 0].imshow(np.linalg.norm(flow, axis=-1), vmin=0, vmax=300)
    axes[1, 0].quiver(np.arange(8, W, 16), np.arange(8, H, 16), flow[8::16, 8::16, 0], flow[8::16, 8::16, 1], color="w", angles="xy")
    axes[1, 0].set_title("optical flow [px/s]")
    for axis, events, title in ((axes[1, 1], read_events(folder, "events", indices(folder, "events")[-1]), "events (Stonefish)"),
                                (axes[1, 2], esim(event_images(folder, "events", 160, 120)[1], (0.1, 0.15), 1000, FRAME_DT * 1e9)[-1], "events (own ESIM rule)")):
        canvas = np.full((120, 160, 3), 255, np.uint8)
        for x, y, polarity, _ in events.astype(int):
            canvas[y, x] = (0, 0, 255) if polarity > 0 else (255, 0, 0)
        axis.imshow(canvas, interpolation="nearest")
        axis.set_title(title)
    for axis in axes.flat:
        axis.set_axis_off()
    figure.tight_layout()
    figure.savefig(out / "ideal.png", dpi=110)
    plt.close(figure)


def check_thermal(folder, out):
    k = indices(folder, "thermal")[-1]
    front = load(folder, "thermal", k, np.float32, (H, W))
    noisy = load(folder, "thermal_noise", k, np.float32, (H, W))
    sky = load(folder, "thermal_sky", k, np.float32, (H, W))
    rays, _ = pixel_rays(W, H, 80)
    world = rays @ MOUNT.T
    medians = {}
    for number, name in enumerate(("black", "grey", "white", "skin")):
        mask = np.isfinite(hit_box(np.zeros(3), world, np.array([6, -2.4 + 1.6 * number, 0]), np.eye(3), (1, 1, 1)))
        medians[name] = float(np.median(front[ndimage.binary_erosion(mask, iterations=2)]))
    sigma = float(np.std(noisy - front))
    tilt = math.radians(50)
    up = rays @ (np.array([[math.cos(tilt), 0, math.sin(tilt)], [0, 1, 0], [-math.sin(tilt), 0, math.cos(tilt)]]) @ MOUNT).T
    cosine = -up[..., 2] / np.linalg.norm(up, axis=-1)
    air = 20 + 273.15
    zenith = 0.787 + 0.767 * math.log((air - (100 - 70) / 5) / 273.15)
    visible = cosine > 0.05
    emissivity = 1 - (1 - zenith) ** (1 / (1.8 * np.maximum(cosine, 0.05)))
    theory = air * emissivity**0.25 - 273.15
    sky_error = float(np.abs(sky - theory)[visible].max())
    report("CHECK", "S5 thermal camera", abs(medians["skin"] - 36.6) <= 0.1 and abs(sigma - 0.5) <= 0.05 and sky_error <= 0.5,
           f"body set to 36.6 C reads {medians['skin']:.3f} C; noise {sigma:.3f} C (set 0.5); sky {theory[visible].min():.1f} to {theory[visible].max():.1f} C, "
           f"largest difference to the emissivity formula {sky_error:.3f} C")
    report("PROBE", "albedo in the thermal camera", medians["black"] - medians["white"] > 0.1,
           f"sunlit bodies of 20 C: black {medians['black']:.4f}, grey {medians['grey']:.4f}, white {medians['white']:.4f} C "
           "(paper: the albedo determines the temperature increase)")
    figure, axes = plt.subplots(1, 3, figsize=(13, 3.4))
    axes[0].imshow(load(folder, "color", k, np.uint8, (H, W, 3)))
    axes[0].set_title("colour")
    for axis, image, title in ((axes[1], front, "thermal [C]"), (axes[2], sky, "thermal, sky [C]")):
        figure.colorbar(axis.imshow(image, cmap="jet"), ax=axis)
        axis.set_title(title)
    figure.tight_layout()
    figure.savefig(out / "thermal.png", dpi=110)
    plt.close(figure)


def check_sonar(folder, out):
    k = indices(folder, "fls")[-1]
    image = load(folder, "fls", k, np.float32, (500, 256))
    targets = [(3.0, -40.0), (5.0, -15.0), (7.0, 0.0), (8.0, 25.0), (9.0, 50.0)]
    blobs, count = ndimage.label(image > 0.1 * image.max())
    peaks = np.array(ndimage.maximum_position(image, blobs, range(1, count + 1)), float).reshape(-1, 2)
    centres = np.array(ndimage.center_of_mass(image, blobs, range(1, count + 1))).reshape(-1, 2)
    expected = np.array([[(r - 0.1 - 0.5) / 0.02 - 0.5, (b + 60) / 120 * 256 - 0.5] for r, b in targets])
    best = None
    for rows in (False, True):  # the documentation does not tell where row 0 and beam 0 are
        for beams in (False, True):
            goal = expected.copy()
            if rows:
                goal[:, 0] = 499 - goal[:, 0]
            if beams:
                goal[:, 1] = 255 - goal[:, 1]
            worst = [0.0, 0.0]
            for row, beam in goal:
                nearest = np.hypot(peaks[:, 0] - row, centres[:, 1] - beam).argmin()
                worst = [max(worst[0], abs(peaks[nearest, 0] - row)), max(worst[1], abs(centres[nearest, 1] - beam))]
            if best is None or sum(worst) < sum(best[0]):
                best = (worst, rows, beams)
    k_noise = indices(folder, "fls_noise")[-1]
    noise = load(folder, "fls_noise", k_noise, np.float32, (500, 256))
    report("CHECK", "S6 forward looking sonar", count == 5 and best[0][0] <= 2 and best[0][1] <= 2,
           f"{count} echoes for 5 targets; largest error {best[0][0]:.1f} bins of 2 cm and {best[0][1]:.1f} beams of 0.47 deg "
           f"(far range first: {best[1]}, beams from the right: {best[2]}); mean background with noise {noise[blobs == 0].mean():.4f}")
    figure, axes = plt.subplots(1, 2, figsize=(11, 3.4))
    for axis, name in zip(axes, ("fls", "fls_noise")):
        path = sorted(folder.glob(f"{name}_display_*x*_*.raw"))[-1]
        nx, ny = (int(v) for v in path.stem.split("_")[-2].split("x"))
        axis.imshow(np.fromfile(path, np.uint8).reshape(ny, nx, 3))
        axis.set_title("sonar" + (" with additive noise" if name == "fls_noise" else ""))
        axis.set_axis_off()
    figure.tight_layout()
    figure.savefig(out / "sonar.png", dpi=110)
    plt.close(figure)


def save_screens(folder, out, name):
    for k in indices(folder, "screen"):
        plt.imsave(out / f"{name}_{k:03d}.png", load(folder, "screen", k, np.uint8, (900, 1200, 3))[::-1])


def check_authors(out):
    canyon, boat = out / "canyon", out / "boat"
    save_screens(canyon, out, "canyon")
    save_screens(boat, out, "boat")
    events = [len(read_events(canyon, "events", k)) for k in indices(canyon, "events")]
    flows = [np.median(np.linalg.norm(load(canyon, "flow", k, np.float32, (300, 400, 2)), axis=-1)) for k in indices(canyon, "flow")]
    seg = [len(np.unique(load(canyon, "seg", k, np.uint16, (300, 400)))) for k in indices(canyon, "seg")]
    k = indices(boat, "thermal")[-1]
    ids = load(boat, "seg", k, np.uint16, (300, 400))
    thermal = load(boat, "thermal", k, np.float32, (300, 400))
    regions = {int(i): float(np.median(thermal[ids == i])) for i in np.unique(ids) if (ids == i).sum() > 200}
    human = min(regions.values(), key=lambda t: abs(t - 36.6))
    report("CHECK", "S7 scenes of the authors", max(events) > 0 and max(flows) > 0 and max(seg) > 1 and len(regions) >= 2,
           f"canyon: {len(events)} event images with up to {max(events)} events, median flow up to {max(flows):.0f} px/s, up to {max(seg)} segments; "
           f"boat: median temperature per segment " + ", ".join(f"{i}: {t:.1f} C" for i, t in regions.items()) + f" (human set to 36.6, closest {human:.2f})")


def main():
    out = Path(sys.argv[1])
    guarded("CHECK", "P1-P2 thrusters", check_thrusters, out)
    guarded("CHECK", "P3-P4 bodies", check_bodies, out)
    guarded("PROBE", "drag", check_drag, out)
    guarded("CHECK", "P5-P6 communication", check_comms, out)
    guarded("CHECK", "P7 tether", check_tether, out)
    guarded("CHECK", "S1-S2 depth and segmentation", check_depth_segmentation, out / "ideal", out)
    guarded("CHECK", "S3 optical flow", check_flow, out / "ideal")
    guarded("CHECK", "S4 events", check_events, out / "ideal", out)
    guarded("CHECK", "S5 thermal", check_thermal, out / "thermal", out)
    guarded("CHECK", "S6 sonar", check_sonar, out / "sonar", out)
    guarded("CHECK", "S7 scenes of the authors", check_authors, out)
    (out / "results.json").write_text(json.dumps(RESULTS, indent=1), encoding="utf-8")
    checks = [r for r in RESULTS if r["kind"] == "CHECK"]
    probes = [r for r in RESULTS if r["kind"] == "PROBE"]
    passed = sum(r["ok"] for r in checks)
    print(f"[demo] {passed} of {len(checks)} checks passed; {sum(not r['ok'] for r in probes)} of {len(probes)} probes deviate (they do not count)")
    everything = passed == len(checks) == 14
    failed = [r["name"] for r in checks if not r["ok"]]
    working = len(checks) == 14 and all(name in NOT_IN_EXIT_CODE for name in failed)
    print(f"[demo] all 14 checks: {'PASS' if everything else 'FAIL (' + ', '.join(failed) + ')'}")
    print(f"[demo] working parts (without {' and '.join(NOT_IN_EXIT_CODE)}): {'PASS' if working else 'FAIL'}")
    return 0 if (everything if os.environ.get("STRICT") == "1" else working) else 1


if __name__ == "__main__":
    sys.exit(main())
