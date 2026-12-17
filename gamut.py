"""Generate the Rec.709 cusp and Rec.709/2020 Oklab saturation limits."""
from math import cos, sin, pi


def rgb(a, b, s):
    l = (1 + .3963377774*s*a + .2158037573*s*b)**3
    m = (1 - .1055613458*s*a - .0638541728*s*b)**3
    t = (1 - .0894841775*s*a - 1.291485548*s*b)**3
    return (4.0767416621*l - 3.3077115913*m + .2309699292*t,
            -1.2684380046*l + 2.6097574011*m - .3413193965*t,
            -.0041960863*l - .7034186147*m + 1.707614701*t)


def limit(a, b, wide):
    lo, hi = 0., 1.
    for _ in range(32):
        s = (lo + hi) / 2
        r, g, t = rgb(a, b, s)
        if wide:
            r, g, t = (.627403896*r+.329283038*g+.043313066*t,
                       .069097289*r+.919540395*g+.011362316*t,
                       .016391439*r+.088013308*g+.895595253*t)
        if min(r, g, t) < 0:
            hi = s
        else:
            lo = s
    return lo


# Near the blue primary the limiting RGB channel changes and the cubic
# has multiple positive roots. Match the measured 10.8 transition at
# these half-degree samples instead of jumping between the two roots.
BLUE_709 = {527: .537469, 528: .621563, 529: .692024, 530: .686604}
BLUE_2020 = {489: .741363, 490: .908852, 491: .902133, 492: .893091}


def write_table(path):
    with path.open("w") as dst:
        print("static const float4 Gamut[720] = {", file=dst)
        for i in range(720):
            a, b = cos(i*pi/360), sin(i*pi/360)
            s = BLUE_709.get(i, limit(a, b, False))
            wide = BLUE_2020.get(i, limit(a, b, True))
            light = max(rgb(a, b, s))**(-1/3)
            print(f"float4({light:.10f},{light*s:.10f},{s:.10f},{wide:.10f}),", file=dst)
        print("};", file=dst)
