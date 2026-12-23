"""The fitted constants of dsp/Numbers/FastExp.h and WrightOmega.h, printed with their errors.

Run with the project's .venv python (numpy). The exp polynomial is a near minimax fit of 2^f on [-1/2, 1/2] by
iteratively reweighted least squares (Lawson), with p(0) = 1 and p(1/2) = 2 p(-1/2) held; the omega start value on
[-2, 3] is a cubic fitted to the relative error.
"""

import numpy as np
from numpy.polynomial import polynomial


def exp_coefficients(degree):
    f = np.linspace(-0.5, 0.5, 4001)
    target = 2.0**f
    powers = np.array([f**k for k in range(1, degree + 1)]).T
    continuity = np.array([0.5**k - 2.0 * (-0.5) ** k for k in range(1, degree + 1)])
    weight = np.ones_like(f)
    for _ in range(400):
        scale = np.sqrt(weight) / target
        rows = powers * scale[:, None]
        right = (target - 1.0) * scale
        system = np.block([[2.0 * rows.T @ rows, continuity[:, None]], [continuity[None, :], np.zeros((1, 1))]])
        coefficients = np.linalg.solve(system, np.concatenate([2.0 * rows.T @ right, [1.0]]))[:degree]
        error = np.abs((1.0 + powers @ coefficients) / target - 1.0)
        weight = weight * error
        weight /= weight.sum()
    return coefficients, error.max()


def omega(y):
    w = np.where(y > 1.0, y - np.log(np.maximum(y, 1.0)), np.exp(np.minimum(y, 1.0)))
    for _ in range(80):
        w = w * (1.0 + y - np.log(w)) / (1.0 + w)
    return w


def main():
    coefficients, worst = exp_coefficients(5)
    print("2^f, degree 5, f^1 to f^5:", ", ".join("%.17g" % c for c in coefficients))
    print("largest relative error %.2g" % worst)
    y = np.linspace(-2.0, 3.0, 2001)
    cubic = polynomial.polyfit(y, omega(y), 3, w=1.0 / omega(y))
    print("omega start, y^0 to y^3:", ", ".join("%.17g" % c for c in cubic))
    print("largest relative error %.2g" % np.abs(polynomial.polyval(y, cubic) / omega(y) - 1.0).max())


if __name__ == "__main__":
    main()
