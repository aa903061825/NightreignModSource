"""2D homing model of a multicast copy (still target ahead, target radius 0.5 m)."""
import math
TGT, CAP = 0.5, 720
GRID = [2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30]
f = lambda c, k: float(c[k])


def fly(c, off, w, d):
    v, vmax, vmin = f(c, 'initVellocity'), f(c, 'maxVellocity'), f(c, 'minVellocity')
    ain, aout, dist, at = f(c, 'accelInRange'), f(c, 'accelOutRange'), f(c, 'dist'), f(c, 'accelTime')
    life, stop, begin, hit = f(c, 'life'), f(c, 'hormingStopRange'), f(c, 'homingBeginDist'), f(c, 'hitRadius') + TGT
    if life <= 0: life = 3.0
    x = y = trav = t = 0.0; h = math.radians(off); dt = 1 / 240
    while t < life:
        r = math.hypot(d - x, y)
        if r <= hit: return t
        if r > stop and trav >= begin:
            e = (math.atan2(-y, d - x) - h + math.pi) % (2 * math.pi) - math.pi
            h += max(-math.radians(w) * dt, min(math.radians(w) * dt, e))
        if at <= 0 or t < at:
            v += (ain if trav < dist else aout) * dt
        v = max(vmin, min(vmax, v)) if vmax > 0 else v
        x += v * math.cos(h) * dt; y += v * math.sin(h) * dt; trav += v * dt; t += dt
    return None


def straight_len(c):
    v = f(c, 'initVellocity'); life = f(c, 'life') if f(c, 'life') > 0 else 3.0; L = t = 0.0; dt = 1 / 240
    while t < life:
        acc = (f(c, 'accelInRange') if L < f(c, 'dist') else f(c, 'accelOutRange')) * (1 if f(c, 'accelTime') <= 0 or t < f(c, 'accelTime') else 0)
        v = max(f(c, 'minVellocity'), min(f(c, 'maxVellocity'), v + acc * dt)); L += v * dt; t += dt
    return L


def nearest(c, off, w, L):
    ds = [d for d in GRID if d <= 0.85 * L] or [min(GRID)]
    ok = None
    for d in reversed(ds):
        if fly(c, off, w, d) is None: break
        ok = d
    return ok


def need(c, off, L, cur, design):
    d = min(design, 0.85 * L)
    if fly(c, off, cur, d) is not None: return cur
    lo, hi = cur, CAP
    if fly(c, off, hi, d) is None: return CAP
    while hi - lo > 1:
        mid = (lo + hi) // 2
        (hi, lo) = (mid, lo) if fly(c, off, mid, d) is not None else (hi, mid)
    return hi


def home_rule(c):
    """Generator plan() home kind: offsets +-30/+-55, arc turn rate onto d0."""
    speed = max(f(c, 'initVellocity'), f(c, 'maxVellocity')); d0 = min(12.0, max(4.0, 0.6 * speed * f(c, 'life')))
    return [(o, max(int(f(c, 'homingAngle')), int(round(min(720.0, max(90.0, math.degrees(2 * speed * math.sin(math.radians(abs(o))) / d0)))))))
            for o in (30, -30, 55, -55)]
