#pragma once

#include "dsp/Numbers/FastExp.h"

namespace jp
{

/**
 * @brief The Wright omega function, the w with w + ln w = y, for real y; omega(y) = W(e^y), W the Lambert function.
 *
 * Below -3 the power series of W at e^y to the seventh term: relative error below 1e-7. Above, a start value by the
 * range of y (e^y (1 - e^y) below -2, a cubic up to 3 (documentation/JaysDrive/fit_approximations.py), y - ln y + ln y
 * / y above; each within 3 %), then one step of the iteration of Fritsch, Shafer and Crowley, which converges with the
 * fourth power and leaves about 1e-8. With fastLog() and fastExp() inside, the relative error stays below 2e-7.
 * Real-time safe, no loop.
 * @see https://en.wikipedia.org/wiki/Wright_omega_function
 * @see https://en.wikipedia.org/wiki/Lambert_W_function (the series at 0)
 * @see F. N. Fritsch, R. E. Shafer, W. P. Crowley, Solution of the transcendental equation w e^w = x, Communications
 *      of the ACM 16 (1973), https://doi.org/10.1145/361952.361970
 */
[[nodiscard]] inline double wrightOmega(const double y) noexcept
{
    if (y < -3.0)
    {
        // W(t) = sum (-n)^(n-1) t^n / n!
        const double t = fastExp(y);
        return t * (1.0 +
                    t * (-1.0 + t * (3.0 / 2.0 + t * (-8.0 / 3.0 + t * (125.0 / 24.0 +
                                                                        t * (-54.0 / 5.0 + t * (16807.0 / 720.0)))))));
    }
    double w = 0.0;
    if (y < -2.0)
    {
        const double e = fastExp(y);
        w = e * (1.0 - e);
    }
    else if (y < 3.0)
    {
        w = 0.57019016361275487 + y * (0.35853210672491853 + y * (0.066637656444003907 - y * 0.00038522597006552731));
    }
    else
    {
        const double l = fastLog(y);
        w = y - l + l / y;
    }
    const double z = y - fastLog(w) - w;
    const double u = 1.0 + w;
    const double q = 2.0 * u * (u + 2.0 / 3.0 * z);
    return w + w * z * (q - z) / (u * (q - 2.0 * z));
}

}
