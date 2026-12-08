"""Headless XML integration checks. Run with Python 3, the runner and the example path."""
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

def execute(exe, template, folder, points, a, b, x, dt, *, speed=1500, velocity=0, repeats=1, invalid=False, vertical_velocity=0):
    tree = ET.parse(template)
    profile = tree.find(".//sound_speed_profile")
    profile.clear()
    if points is None:
        tree.find(".//ocean").remove(profile)
    else:
        for depth, c in points:
            ET.SubElement(profile, "point", depth=str(depth), speed=str(c))
    rx, beacon = tree.findall("comm")
    attr = rx.find("specs").attrib
    if speed is None:
        del attr["receiver_sound_speed"]
    else:
        attr["receiver_sound_speed"] = str(speed)
    rx.find("world_transform").set("xyz", f"0 0 {a}")
    beacon.find("world_transform").set("xyz", f"{x} 0 {b}")
    scene = Path(folder)/"example.scn"
    tree.write(scene)
    proc = subprocess.run([exe,str(scene),str(dt),str(repeats),str(velocity),str(vertical_velocity)],capture_output=True,text=True)
    if invalid:
        assert proc.returncode == 2 and "sound_speed_profile" in proc.stderr, (points,proc.returncode,proc.stderr)
        if points:
            assert f"point {len(points)}" in proc.stderr
        return
    if proc.returncode:
        raise RuntimeError((proc.returncode,proc.stdout,proc.stderr))
    values = [line for line in proc.stdout.splitlines() if line.startswith("RESULT ")][0]
    runtime = [line for line in proc.stdout.splitlines() if line.startswith("runtime_s ")][0]
    return (*map(float,values.split()[1:]),float(runtime.split()[1]))

def checks(exe, template, folder):
    gradient = [(20,1450),(80,1500)]
    gtime = 100*math.log(1500/1450)/50
    cases = [
        ("constant",[(20,1500)],20,80,80,100/1500),
        ("gradient",gradient,20,80,80,gtime),
        ("reverse",gradient,80,20,80,gtime),
        ("horizontal",gradient,50,50,100,100/1475),
        ("cross-boundary",gradient,50,110,80,50*math.log(1500/1475)/25 + 50/1500),
        ("outside",gradient,90,90,100,100/1500),
        ("vertical",gradient,20,80,0,.6*gtime),
        ("near-constant",[(20,1500),(80,1500.000000001)],20,80,80,100/1500),
        ("knot",[(20,1400),(50,1600),(80,1500)],20,80,80,
          50*math.log(1600/1400)/200+50*math.log(1600/1500)/100)]
    for dt in (.001,.0001):
        deliveries = {}
        for label,points,a,b,x,t in cases:
            r,one,elapsed,_ = execute(exe,template,folder,points,a,b,x,dt)
            # First update launches each leg, then each leg requires ceil(t/dt) advances.
            ticks = 2 + 2*math.ceil(t/dt-1e-10)
            assert abs(r-1500*t)<1e-7 and abs(one-t)<1e-10 and abs(elapsed-ticks*dt)<1e-9,(label,r,one,elapsed,t,ticks)
            deliveries[label]=elapsed
            print(label,dt,r,one,elapsed)
        assert deliveries["gradient"]>deliveries["constant"]
    for invalid in [[],[(20,0)],[(20,-1)],[(20,"nan")],[(20,"inf")],[(-1,1500)],[(20,1500),(20,1501)],[(20,1500),(10,1500)]]:
        execute(exe,template,folder,invalid,20,80,80,.001,invalid=True)
    # Horizontal receding target intercepted at t=x/(c-v); return from interception to fixed origin.
    c,v,x=1475,12,100
    ref=x/(c-v)
    for dt in (.001,.0001):
        r,t,elapsed,_=execute(exe,template,folder,gradient,50,50,x,dt,velocity=v)
        assert abs(t-ref)<=2*v*dt/(c-v) and abs(r-1500*ref)<=3000*v*dt/(c-v)
        print("moving",dt,r,t,elapsed,ref)
    # The beacon starts at 79 m, crosses the 80 m knot, then leaves the profile.
    # A constant SSP isolates boundary handling from the moving intercept calculation.
    for dt in (.001,.0001):
        r,t,_,_=execute(exe,template,folder,[(20,1500),(80,1500)],20,79,0,dt,vertical_velocity=40)
        expected=59/(1500-40)
        assert 79+40*t>80 and abs(t-expected)<2*40*dt/(1500-40)
    r,t,_,_=execute(exe,template,folder,gradient,20,80,80,.001,speed=None)
    assert abs(r-1531*gtime)<1e-7
if __name__=="__main__":
    with tempfile.TemporaryDirectory() as folder:
        checks(sys.argv[1],sys.argv[2],folder)
