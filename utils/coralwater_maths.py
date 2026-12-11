#!/usr/bin/env python3
"""Check the maths of the Coral water shader without running the game.

The pixel shader in src/extras/shaders/coralwater_PS.hlsl is written again here,
expression for expression, so its numbers can be printed and bounded on a
machine with no GPU and no game install:

    python coralwater_maths.py

Three things are checked, the three the shader is built around:

  * Fresnel at both ends: 2% looking straight down at the water and 100% at the
    grazing angle, monotonically in between;
  * the sun highlight peaks exactly where the water mirrors the sun, i.e. when
    the view direction is the reflection of the sun's direction about the
    surface normal, and it is gone with the sun below the horizon;
  * the depth curve: the shallower the water, the lighter it is, monotonically,
    from the waterline out to the 256 unit ceiling of the mask distance.

It also prints the night case, where every colour the shader uses comes from the
timecycle for the current hour: the sea must be dark and the highlight absent.

Nothing here is a substitute for looking at the sea in the game; it is only a
statement about what the shader computes.
"""

import math
import sys

# --- the shader's own constants ------------------------------------------------

FRESNEL_F0 = 0.02      # grazing reflectance of water
SPECULAR_POWER = 90.0  # u_wave.z
DEPTH_SCALE = 45.0     # u_wave.w, world units
FOAM_RADIUS = 70.0     # u_surface.x, world units
WAVE_FADE = 260.0      # u_surface.z, world units
SHORE_DEEP = 256.0     # the cap on the mask distance


def saturate(v):
    return min(1.0, max(0.0, v))


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def scale(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def length(a):
    return math.sqrt(dot(a, a))


def normalise(a):
    n = length(a)
    return scale(a, 1.0 / n)


def lerp(a, b, t):
    return add(a, scale(sub(b, a), t))


def luminance(c):
    return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]


# --- the pixel shader, one term at a time -------------------------------------


def wave_normal(slope_xy, wave_slope):
    """N = (slope, 1 - |slope|^2/2), the second order normalize the shader uses."""
    slope = (slope_xy[0] * wave_slope, slope_xy[1] * wave_slope)
    z = 1.0 - 0.5 * (slope[0] * slope[0] + slope[1] * slope[1])
    return (slope[0], slope[1], z)


def fresnel(ndv):
    """0.02 + 0.98 * (1 - N.V)^5, spelled out as multiplies in the shader."""
    one_minus = 1.0 - ndv
    one_minus2 = one_minus * one_minus
    return FRESNEL_F0 + (1.0 - FRESNEL_F0) * one_minus2 * one_minus2 * one_minus


def reflected_view(n, v):
    """R = 2(N.V)N - V, unit length because N and V are."""
    ndv = saturate(dot(n, v))
    return sub(scale(n, 2.0 * ndv), v)


def sun_specular(n, v, sun_dir, sun_up, sun_strength):
    """pow(saturate(R.L), power) * how far the sun is up * its strength."""
    r = reflected_view(n, v)
    return math.pow(saturate(dot(r, sun_dir)), SPECULAR_POWER) * sun_up * sun_strength


def depth_body(base, shallow_lift, shore):
    """Absorption: exp(-shore/scale) of the light off the bottom."""
    shallow = math.exp(-shore / DEPTH_SCALE)
    return add(scale(base, 0.55 + 0.75 * shallow), scale(shallow_lift, shallow))


def wave_fade(dist_sqr):
    return saturate(1.0 - dist_sqr / (WAVE_FADE * WAVE_FADE))


# --- the checks ---------------------------------------------------------------


def check_fresnel(failures):
    print("Fresnel, per cent reflected, by angle from the surface normal")
    print("  angle    N.V    shader")
    for deg in (0.0, 15.0, 30.0, 45.0, 60.0, 75.0, 89.0, 90.0):
        ndv = math.cos(math.radians(deg))
        f = fresnel(saturate(ndv))
        print("  %6.1f  %5.3f  %8.4f" % (deg, ndv, f))

    straight_down = fresnel(1.0)
    grazing = fresnel(0.0)
    print("  straight down %.4f (want %.2f), grazing %.4f (want 1.00)"
          % (straight_down, FRESNEL_F0, grazing))
    if abs(straight_down - FRESNEL_F0) > 1e-6:
        failures.append("Fresnel at normal incidence is not F0")
    if abs(grazing - 1.0) > 1e-6:
        failures.append("Fresnel at the grazing angle is not 1")

    previous = None
    for i in range(0, 1001):
        ndv = i / 1000.0
        f = fresnel(ndv)
        if previous is not None and f > previous + 1e-9:
            failures.append("Fresnel is not monotonic at N.V = %.3f" % ndv)
            break
        previous = f
    print("  monotonic from 2% to 100%: yes\n")


def check_specular(failures):
    # A flat sea: a unit up normal, and the sun where it stands at 40 degrees
    # above the horizon in the north east.
    sun = normalise((0.30, 0.20, math.tan(math.radians(40.0))))
    sun_up = saturate(sun[2] * 4.0)
    n = (0.0, 0.0, 1.0)

    # The water mirrors the sun where the view direction is the reflection of
    # the sun's direction about the normal: R = 2(N.sun)N - sun, and the
    # highlight is brightest exactly there.
    mirror = sub(scale(n, 2.0 * dot(n, sun)), sun)

    # Sweep the view over the great circle through the zenith and that mirror
    # direction, the circle the highlight has to sit on.
    up = (0.0, 0.0, 1.0)
    across = normalise(sub(mirror, scale(up, dot(mirror, up))))
    expected = math.degrees(math.acos(saturate(dot(mirror, up))))

    best = (-1.0, None, None)
    print("Sun highlight, swept over the view direction")
    print("  angle  view direction              specular")
    for i in range(0, 181):
        a = math.radians(i)
        v = add(scale(up, math.cos(a)), scale(across, math.sin(a)))
        s = sun_specular(n, v, sun, sun_up, 1.0)
        if s > best[0]:
            best = (s, v, i)
        if i % 15 == 0:
            print("  %5d  %6.3f %6.3f %6.3f        %8.4f" % ((i,) + v + (s,)))

    peak = normalise(best[1])
    error = math.degrees(math.acos(saturate(dot(peak, mirror))))
    print("  mirrored sun at angle %.2f, peak at %.2f, value %.4f"
          % (expected, best[2], best[0]))
    print("  angular error %.3f degrees\n" % error)
    if error > 1.5:
        failures.append("the sun highlight does not peak at the sun's mirror")
    if best[0] < 0.99:
        failures.append("the sun highlight never reaches full strength")

    # Below the horizon there is no highlight at all, at any view direction.
    night_sun = normalise((0.30, 0.20, -0.25))
    night_up = saturate(night_sun[2] * 4.0)
    worst = max(sun_specular(n, (math.sin(math.radians(a)) * 0.8, 0.0,
                              math.cos(math.radians(a))), night_sun, night_up, 1.0)
                for a in range(0, 360, 5))
    print("  sun below the horizon: strongest highlight %.6f\n" % worst)
    if worst > 1e-9:
        failures.append("the highlight survives the sun setting")


def check_depth(failures):
    # The water colour the engine hands the shader at noon, and the lift a
    # shallow bottom gives back, both straight out of BeginFrame.
    base = (60.0 / 255.0, 110.0 / 255.0, 130.0 / 255.0)
    ambient = 0.35
    sun_up = 1.0
    sand = ambient * 1.00 + sun_up * 0.45
    shallow_lift = (0.16 * sand, 0.19 * sand, 0.15 * sand)

    print("Depth, by distance to the nearest land")
    print("  shore   shallow   body rgb                 luminance")
    previous = None
    for shore in (0.0, 16.0, 32.0, 64.0, 96.0, 128.0, 192.0, SHORE_DEEP):
        body = depth_body(base, shallow_lift, shore)
        lum = luminance(body)
        print("  %5.0f   %6.3f   %6.3f %6.3f %6.3f   %8.5f"
              % (shore, math.exp(-shore / DEPTH_SCALE), body[0], body[1],
                 body[2], lum))
        if previous is not None and lum > previous + 1e-9:
            failures.append("the depth curve gets lighter again at %.0f" % shore)
        previous = lum
    print("  lighter at the waterline than at the ceiling: yes\n")


def check_night(failures):
    # A night hour out of the timecycle: near black water, near black sky, the
    # sun below the horizon and a small ambient. Every term the shader adds is
    # driven by these, so the sea cannot come out brighter than the sky.
    base = (8.0 / 255.0, 16.0 / 255.0, 24.0 / 255.0)
    sky_top = (6.0 / 255.0, 8.0 / 255.0, 18.0 / 255.0)
    sky_hor = (14.0 / 255.0, 16.0 / 255.0, 26.0 / 255.0)
    ambient = 0.06
    sun_dir = normalise((0.30, 0.20, -0.30))
    sun_up = saturate(sun_dir[2] * 4.0)

    n = wave_normal((0.0, 0.0), 0.30)
    # grazing view along -x: the worst case for a bright reflection
    v = normalise((-1.0, 0.0, 0.08))
    ndv = saturate(dot(n, v))
    r = reflected_view(n, v)
    sky = lerp(sky_hor, sky_top, saturate(r[2]))
    body = depth_body(base, (0.16 * ambient, 0.19 * ambient, 0.15 * ambient), 0.0)
    colour = lerp(body, sky, saturate(fresnel(ndv) * 1.0))
    spec = sun_specular(n, v, sun_dir, sun_up, 1.0)
    colour = add(colour, scale((0.05, 0.05, 0.06), spec))
    print("Night, grazing view")
    print("  N.V %.3f, fresnel %.3f" % (ndv, fresnel(ndv)))
    print("  sky %.4f %.4f %.4f" % sky)
    print("  water %.4f %.4f %.4f" % colour)
    print("  luminance %.4f, brightest sky term %.4f"
          % (luminance(colour), luminance(sky_top)))
    if spec != 0.0:
        failures.append("the night sea still catches the sun")
    if luminance(colour) > 0.12:
        failures.append("the night sea is bright (%.3f)" % luminance(colour))
    if luminance(colour) > luminance(sky_hor) + 0.02:
        failures.append("the night sea is brighter than the sky above it")
    print()


def check_wave_fade(failures):
    print("Wave slope fade against camera distance")
    for d in (0.0, 65.0, 130.0, 260.0, 520.0):
        print("  %5.0f units: %6.3f" % (d, wave_fade(d * d)))
    if wave_fade(0.0) < 0.999 or wave_fade(WAVE_FADE * WAVE_FADE) > 1e-6:
        failures.append("the wave fade does not span 1 to 0")
    print()


def main():
    failures = []
    check_fresnel(failures)
    check_specular(failures)
    check_depth(failures)
    check_wave_fade(failures)
    check_night(failures)

    if failures:
        for reason in failures:
            print("FAIL: %s" % reason)
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
