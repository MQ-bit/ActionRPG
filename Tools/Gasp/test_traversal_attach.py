# Self-check for traversal_attach.estimate_attach on synthetic clips: python -I Tools/Gasp/test_traversal_attach.py
import copy
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import traversal_attach as est


def clip(fps=30):
    """Runs onto a 100 cm ledge at x=0; both wrists rest on it from 0.25 to 0.6 s."""
    frames = []
    for i in range(fps+1):
        t = i/fps
        z = min(100, t*200)
        x = 200*t-100
        hand_x = (t-0.25)*200 if t < 0.25 else ((t-0.6)*200 if t > 0.6 else 0)
        frames.append(dict(t=t, root=[x, 0, z], pelvis=[x, 0, z+85], hand_l=[hand_x, -22, 104], hand_r=[hand_x, 22, 104],
                           foot_l=[x, -10, z+10], foot_r=[x, 10, z+10], ball_l=[x, -10, z+3], ball_r=[x, 10, z+3]))
    return frames


def near(a, b, eps=1e-6):
    assert math.dist(a, b) < eps, (a, b)


def transform(v, angle=1.17):
    c, s = math.cos(angle), math.sin(angle)
    return [c*v[0]-s*v[1]+137, s*v[0]+c*v[1]-49, v[2]+23]


def moved(frames):
    f = copy.deepcopy(frames)
    for v in f:
        for b in est.BONES:
            v[b] = transform(v[b])
    return f


# Two resting wrists give their midpoint and the surface under them.
frames = clip()
r = est.estimate_attach(frames, 30)
near(r['location'], [0, 0, 100])
assert r['source'] == 'hands' and r['warn'] is None and r['contact'][1] > r['contact'][0]

# One hand: centred on the travel line, with a warning.
f = copy.deepcopy(frames)
for v in f:
    v['hand_r'] = [v['root'][0]+50, 22, 180]
r = est.estimate_attach(f, 30)
near(r['location'], [0, 0, 100])
assert r['source'] == 'hands' and r['warn']

# No hand contact: the root's crest, with a warning.
f = copy.deepcopy(frames)
for v in f:
    for b in ('hand_l', 'hand_r'):
        v[b] = [v['root'][0], 0, 200]
r = est.estimate_attach(f, 30)
near(r['location'], [0, 0, 100])
assert r['source'] == 'root' and r['warn']

# A flat root as well: only the feet's clearance, weak.
for v in f:
    v['root'][2] = 0
r = est.estimate_attach(f, 30)
assert r['source'] == 'feet' and r['warn'] and r['contact'] is None
assert est.estimate_attach([frames[0]], 30)['warn']

# Moving and turning the whole clip moves the answer with it; tolerances hold across sample rates.
near(est.estimate_attach(moved(frames), 30)['location'], transform([0, 0, 100]))
near(est.estimate_attach(clip(60), 60)['location'], [0, 0, 100])
near(est.estimate_attach(clip(15), 15)['location'], [0, 0, 100])

# Bad input fails loudly.
for values, fps in (([], 30), (frames, 0), (frames, float('nan'))):
    try:
        est.estimate_attach(values, fps)
    except ValueError:
        pass
    else:
        raise AssertionError('invalid input accepted')
f = copy.deepcopy(frames)
f[2]['hand_l'][0] = float('inf')
try:
    est.estimate_attach(f, 30)
except ValueError:
    pass
else:
    raise AssertionError('nonfinite bone accepted')


def falling_clip(fps, climb, feet_on_top=False):
    """Falls from 13 m and catches a 200 cm ledge at x=0 from 0.7 to 1.3 s, then climbs up or drops away.
    With feet_on_top the feet land on the ledge (balls 3 cm above it) and the hands only reach for it later."""
    result = []
    for i in range(2*fps+1):
        t = i/fps
        if t < 0.7:
            z, x = 1300-1250*t/0.7, -140+100*t/0.7
        elif t <= 1.3:
            z, x = 50, -40
        else:
            z, x = 50+(150 if climb else -250)*(t-1.3)/0.7, -40+(100 if climb else -30)*(t-1.3)/0.7
        planted = 0.7 <= t <= 1.3
        hx, hz = (0, 204) if planted else (x, z+154)
        bz = z+3
        if feet_on_top:
            bz = 203 if planted else z+3
            hx, hz = (x+30*math.sin(9*t), z+154+40*math.sin(7*t)) if planted else (x, z+154)
        result.append(dict(t=t, root=[x, 0, z], pelvis=[x, 0, z+85], hand_l=[hx, -22, hz], hand_r=[hx, 22, hz],
                           foot_l=[x, -10, bz+7], foot_r=[x, 10, bz+7], ball_l=[0 if planted and feet_on_top else x, -10, bz],
                           ball_r=[0 if planted and feet_on_top else x, 10, bz]))
    return result


# Caught while falling. The still hanging feet are far below the hands, so the hands win (as with feet braced on a wall).
for fps in (15, 30, 60):
    for climb in (False, True):
        f = falling_clip(fps, climb)
        r = est.estimate_attach(f, fps)
        near(r['location'], [0, 0, 200])
        assert r['source'] == 'hands' and 0.7 <= r['contact'][0] <= 1.3, r
        near(est.estimate_attach(moved(f), fps)['location'], transform([0, 0, 200]))

# Caught with the feet on the top: the balls give the height.
r = est.estimate_attach(falling_clip(30, True, feet_on_top=True), 30)
assert r['source'] == 'feet' and abs(r['location'][2]-200) < 1e-6, r
print('ok')
