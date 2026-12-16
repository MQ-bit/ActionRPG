# Estimates GASP's `attach` bone for a traversal clip from its motion: the obstacle's front top edge, one fixed point in
# component space (cm, Z up). bake_traversal_attach.py keys it; Docs/features/parkour/decisions.md (ADR-32) holds the measured
# accuracy and the rules below. Standard library only: it also runs in Unreal's embedded Python.
import math

BONES = ('root', 'pelvis', 'hand_l', 'hand_r', 'foot_l', 'foot_r', 'ball_l', 'ball_r')
WRIST_ABOVE_TOP = 4.0  # cm: wrists resting on a ledge sit this far above its top
FALL_START = 100.0     # cm: a clip starting this far above a support is a catch while falling
LIMB_STOPPED = 60.0    # cm/s


def _distance(a, b):
    return math.sqrt(sum((x-y)**2 for x, y in zip(a, b)))


def _speed(frames, bone, i, fps):
    j, k = min(i+1, len(frames)-1), max(i-1, 0)
    return _distance(frames[j][bone], frames[k][bone])*fps/(j-k) if j > k else 0.0


def _validate(frames, fps):
    if not math.isfinite(fps) or fps <= 0 or not frames:
        raise ValueError('nonempty frames and positive finite fps required')
    for i, f in enumerate(frames):
        if not math.isfinite(f['t']) or (i and f['t'] <= frames[i-1]['t']):
            raise ValueError('frame times must be finite and strictly increasing')
        for b in BONES:
            if len(f[b]) != 3 or not all(math.isfinite(x) for x in f[b]):
                raise ValueError('invalid position for ' + b)


def _travel(roots):
    """Horizontal unit direction from the start to the farthest root sample, or None for an in-place clip."""
    end = max(roots, key=lambda p: math.hypot(p[0]-roots[0][0], p[1]-roots[0][1]))
    dx, dy = end[0]-roots[0][0], end[1]-roots[0][1]
    length = math.hypot(dx, dy)
    return (dx/length, dy/length) if length > 1 else None


def _on_travel_line(point, root, direction):
    """Keeps the point's distance along the travel but moves it sideways onto the root's line (one limb can lie off-centre)."""
    if not direction:
        return list(point)
    along = sum((point[k]-root[k])*direction[k] for k in range(2))
    return [root[0]+along*direction[0], root[1]+along*direction[1], point[2]]


def _ball_lift(frames, fps):
    """Ball bone height above the sole: where a still ball rests on the root's floor; 3 cm (UE mannequins) when none does."""
    lifts = sorted(f[b][2]-f['root'][2] for i, f in enumerate(frames) for b in ('ball_l', 'ball_r')
                   if _speed(frames, b, i, fps) < 5 and abs(f[b][2]-f['root'][2]) < 10)
    return lifts[len(lifts)//2] if lifts else 3.0


def _falling_catch(frames, fps, direction):
    """The first hand or foot to stop far below the start marks the ledge top: the fall is caught there."""
    start = frames[0]['root'][2]
    lift = _ball_lift(frames, fps)
    stops = [(i, b, frames[i][b][2]-above_top)
             for i in range(len(frames))
             for b, above_top in (('ball_l', lift), ('ball_r', lift), ('hand_l', WRIST_ABOVE_TOP), ('hand_r', WRIST_ABOVE_TOP))
             if start-frames[i][b][2] > FALL_START and _speed(frames, b, i, fps) < LIMB_STOPPED]
    if not stops:
        return None
    i, b, top = stops[0]
    if b.startswith('ball'):
        # A foot that stops well below a hand stopping soon after is braced on the wall, not standing on the top.
        hands = [s for s in stops if s[1].startswith('hand') and frames[s[0]]['t']-frames[i]['t'] <= 0.3 and s[2]-top > 30]
        if hands:
            i, b, top = hands[0]
    loc = _on_travel_line(frames[i][b], frames[i]['root'], direction)
    loc[2] = top
    return dict(location=loc, source='feet' if b.startswith('ball') else 'hands',
                contact=[frames[i]['t'], frames[i]['t']], warn='caught while falling: one limb, the first to stop')


def estimate_attach(frames, fps):
    """frames: [{'t': s, bone: [x, y, z] for BONES}] in component space. Returns location, source, contact [t0, t1] and warn."""
    _validate(frames, fps)
    n = len(frames)
    roots = [f['root'] for f in frames]
    direction = _travel(roots)
    catch = _falling_catch(frames, fps, direction)
    if catch is not None:
        return catch
    ground = min(f[b][2] for f in frames for b in ('ball_l', 'ball_r'))
    base = min(p[2] for p in roots)
    top = max(p[2] for p in roots)
    raised = top-base > 30
    # First arrival at the upper root plateau: a character can keep walking along the top after reaching the front edge.
    crest = next(i for i, p in enumerate(roots) if p[2] >= top-1)
    radius = max(1, round(fps*0.067))
    candidates = []
    for b in ('hand_l', 'hand_r'):
        best = None
        for i in range(radius, n-radius):
            f = frames[i]
            h = f[b]
            if h[2] < ground+45:
                continue
            if raised:
                if abs(h[2]-(top+WRIST_ABOVE_TOP)) > 15:
                    continue
                if math.hypot(h[0]-roots[crest][0], h[1]-roots[crest][1]) > 120:
                    continue  # an arm swing far past the obstacle
            elif h[2] < f['pelvis'][2]+5:
                continue
            lo, hi = i-radius, i+radius
            dt = frames[hi]['t']-frames[lo]['t']
            speed = _distance(frames[lo][b], frames[hi][b])/dt
            spread = max(_distance(frames[j][b], h) for j in range(lo, hi+1))
            if speed > 90 or spread > 12:
                continue
            root_speed = _distance(roots[lo], roots[hi])/dt
            if root_speed < 15 or speed > max(25, root_speed*0.65):
                continue  # a still pose says nothing about contact
            score = speed+(abs(h[2]-top-WRIST_ABOVE_TOP) if raised else 0)
            if best is None or score < best[0]:
                best = (score, i, lo, hi, h)
        if best:
            candidates.append(best)
    if candidates:
        best = min(candidates)
        # Average two hands only when they rest on the same top edge.
        chosen = [v for v in candidates if abs(v[4][2]-best[4][2]) < 15 and abs(frames[v[1]]['t']-frames[best[1]]['t']) < 0.5]
        loc = [sum(v[4][k] for v in chosen)/len(chosen) for k in range(3)]
        loc[2] -= WRIST_ABOVE_TOP
        if raised and abs(loc[2]-top) <= 15:
            loc[2] = top
        if len(chosen) == 1:
            loc = _on_travel_line(loc, roots[best[1]], direction)
        return dict(location=loc, source='hands',
                    contact=[min(frames[v[2]]['t'] for v in chosen), max(frames[v[3]]['t'] for v in chosen)],
                    warn=None if len(chosen) == 2 else 'single-hand support; lateral centre inferred from root')
    if raised:
        last = crest
        while last+1 < n and roots[last+1][2] >= top-2:
            last += 1
        return dict(location=list(roots[crest]), source='root', contact=[frames[crest]['t'], frames[last]['t']],
                    warn='no reliable hand contact; root crest is an obstacle proxy')
    # No contact and no root rise: the feet's clearance at the jump's apex only bounds the height from above.
    i = max(range(n), key=lambda j: min(frames[j]['ball_l'][2], frames[j]['ball_r'][2]))
    loc = list(roots[i])
    loc[2] = max(ground, min(frames[i]['ball_l'][2], frames[i]['ball_r'][2])-5)
    return dict(location=loc, source='feet', contact=None,
                warn='no reliable contact or root rise; foot clearance only bounds obstacle height')
