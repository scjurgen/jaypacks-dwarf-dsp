#!/usr/bin/env python3
"""Derives the coefficients of the TMB tone stack with a source resistance and a load.

The circuit is the one of dsp/Filters/FenderToneStack.h (nodes as in nodalToneStack() of
tests/unit/Filters/FenderToneStack_test.cpp), with a resistor rIn between the ideal source and
the stack and a conductance gLoad from the output to ground:

    Vin - rIn - X;  X - C1 - A;  A - rA - O;  O - rO - B;  X - R4 - C;  C - C2 - B;
    B - rB - D;  C - C3 - W;  W - rMg - ground;  W - rMd - D;  O - gLoad - ground

with rA = (1 - t) R1, rO = t R1, rB = l R2, rMg = m R3, rMd = (1 - m) R3. The seven node
equations are solved symbolically for the output voltage, H(s) = N(s) / D(s) is brought to
H(s) = (b1 s + b2 s^2 + b3 s^3) / (1 + a1 s + a2 s^2 + a3 s^3), and the coefficients are printed
as C++ with common subexpressions (the body of toneStackAnalogLoaded()). The coefficients are
polynomials in the resistances (no division by a pot part, so a pot at its end stop is exact);
rIn = 0 and gLoad = 0 give back the unloaded stack of Yeh and Smith.

Usage: derive_tonestack.py            (needs sympy, not part of the project's .venv: pip install sympy)
"""
import sympy as sp

s = sp.symbols("s")
rIn, gLoad = sp.symbols("rIn gLoad", nonnegative=True)
r4 = sp.Symbol("r4", positive=True)
c1, c2, c3 = sp.symbols("c1 c2 c3", positive=True)
rA, rO, rB, rMg, rMd = sp.symbols("rA rO rB rMg rMd", nonnegative=True)
X, A, O, B, C, D, W = sp.symbols("X A O B C D W")

# nodal equations: sum of currents leaving each node = 0, Vin = 1
vin = 1
eqs = [
    # X: through rIn from the source, C1 to A, R4 to C
    (X - vin) / rIn + s * c1 * (X - A) + (X - C) / r4,
    # A: C1 from X, rA to O
    s * c1 * (A - X) + (A - O) / rA,
    # O: rA, rO to B, load
    (O - A) / rA + (O - B) / rO + gLoad * O,
    # B: rO, C2 from C, rB to D
    (B - O) / rO + s * c2 * (B - C) + (B - D) / rB,
    # C: R4, C2, C3
    (C - X) / r4 + s * c2 * (C - B) + s * c3 * (C - W),
    # D: rB, rMd
    (D - B) / rB + (D - W) / rMd,
    # W: C3, rMg to ground, rMd
    s * c3 * (W - C) + W / rMg + (W - D) / rMd,
]
# multiply each equation by the resistances it divides by, to stay polynomial
eqs = [sp.expand(sp.together(e)) for e in eqs]
eqs = [sp.numer(sp.together(e)) for e in eqs]
solution = sp.solve(eqs, [X, A, O, B, C, D, W], dict=True)[0]
vo = sp.together(solution[O])
num, den = sp.fraction(sp.cancel(vo))
num = sp.Poly(sp.expand(num), s)
den = sp.Poly(sp.expand(den), s)
n = [num.coeff_monomial(s ** k) for k in range(4)]
d = [den.coeff_monomial(s ** k) for k in range(4)]
d0 = sp.factor(d[0])
assert sp.simplify(n[0]) == 0, "the DC gain must be zero"
coeff = {
    "b1": n[1] / d0, "b2": n[2] / d0, "b3": n[3] / d0,
    "a1": d[1] / d0, "a2": d[2] / d0, "a3": d[3] / d0,
}
names = list(coeff)
replacements, reduced = sp.cse([sp.together(coeff[k]) for k in names], symbols=sp.numbered_symbols("t"))
for symbol, expression in replacements:
    print("const double %s = %s;" % (symbol, sp.ccode(expression)))
for k, expression in zip(names, reduced):
    print("h.%s = %s;" % (k, sp.ccode(expression)))
