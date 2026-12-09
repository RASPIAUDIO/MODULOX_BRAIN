"""Build exact signed interpolation segments from Felucca's generated Q15 curve."""
import re
import sys
from pathlib import Path


def segments(curve):
    for index in range(-256, 256):
        a, b = curve[abs(index)], curve[abs(index + 1)]
        if index < 0:
            # ceil(delta * fraction / 256) reproduces the negated upstream floor.
            yield -256 * a + 255, a - b
        else:
            yield 256 * a, b - a


def generate(source, output):
    match = re.search(r"TANH_Q15\[257\]\s*=\s*\{([^}]+)\}", source.read_text())
    if not match:
        raise ValueError("Missing Felucca TANH_Q15 table")
    curve = [int(x) for x in match[1].split(",") if x.strip()]
    if len(curve) != 257:
        raise ValueError("Expected 257 TANH_Q15 values")
    rows = list(segments(curve))
    for x in range(-65536, 65536):
        a = abs(x)
        i = a >> 8
        expected = curve[i]
        if i < 256:
            expected += ((curve[i + 1] - curve[i]) * (a & 255)) >> 8
        intercept, slope = rows[(x + 65536) >> 8]
        if (intercept + slope * (x & 255)) >> 8 != (-expected if x < 0 else expected):
            raise ValueError(f"Incorrect interpolation at {x}")
    output.write_text("".join(f"    {{{base}, {delta}}},\n" for base, delta in rows))


if __name__ == "__main__":
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
