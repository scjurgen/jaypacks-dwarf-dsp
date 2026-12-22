#pragma once

#include <cmath>

namespace jp
{

/**
 * @brief A smooth curve over t in [0, 1] through three values: start at 0, mid at 0.5 and end at 1.
 *
 * Two cubic Hermite segments with shared slope at the middle point, the slopes chosen so that each segment is
 * monotone between its end values: the curve passes through the three points and never leaves the range of the two
 * points of a segment. A plain cubic (Catmull-Rom, Lagrange) does not: for a curve that stays flat and then falls
 * it rises above the flat part first.
 *
 * Slopes, with d1 and d2 the slopes of the two chords: in the middle their harmonic mean 2 d1 d2 / (d1 + d2) if both
 * go the same way, else 0 (Fritsch and Butland 1984); at the ends the three-point slope (3 d1 - d2) / 2, set to 0 if
 * it points against its chord and limited to 3 d1 where the chords turn (Moler, Numerical Computing with MATLAB,
 * pchip). Both keep the segments inside the monotonicity region of Fritsch and Carlson 1980. Three points on a line
 * give the line.
 *
 * setPoints() computes the slopes; value() is a few multiplications. Real-time safe.
 */
class ThreePointCurve
{
  public:
    void setPoints(const float start, const float mid, const float end) noexcept
    {
        m_start = start;
        m_mid = mid;
        m_end = end;
        const float d1 = (mid - start) / c_halfWidth;
        const float d2 = (end - mid) / c_halfWidth;
        m_slopeMid = d1 * d2 > 0.0f ? 2.0f * d1 * d2 / (d1 + d2) : 0.0f;
        m_slopeStart = endSlope(d1, d2);
        m_slopeEnd = endSlope(d2, d1);
    }

    /// The curve at t; t below 0 gives start, above 1 gives end.
    [[nodiscard]] float value(const float t) const noexcept
    {
        if (t <= 0.0f)
        {
            return m_start;
        }
        if (t >= 1.0f)
        {
            return m_end;
        }
        if (t < c_halfWidth)
        {
            return segment(t / c_halfWidth, m_start, m_mid, m_slopeStart, m_slopeMid);
        }
        return segment((t - c_halfWidth) / c_halfWidth, m_mid, m_end, m_slopeMid, m_slopeEnd);
    }

  private:
    static constexpr float c_halfWidth{0.5f};

    /// Slope at an end point; chord is the slope of the segment at that end, other the one of the far segment.
    [[nodiscard]] static float endSlope(const float chord, const float other) noexcept
    {
        const float slope = 0.5f * (3.0f * chord - other);
        if (slope * chord <= 0.0f)
        {
            return 0.0f;
        }
        if (chord * other <= 0.0f && std::fabs(slope) > 3.0f * std::fabs(chord))
        {
            return 3.0f * chord;
        }
        return slope;
    }

    /// Cubic Hermite segment of width c_halfWidth at s in [0, 1].
    [[nodiscard]] static float segment(const float s, const float y0, const float y1, const float m0,
                                       const float m1) noexcept
    {
        const float s2 = s * s;
        const float s3 = s2 * s;
        return (2.0f * s3 - 3.0f * s2 + 1.0f) * y0 + (s3 - 2.0f * s2 + s) * c_halfWidth * m0 +
               (-2.0f * s3 + 3.0f * s2) * y1 + (s3 - s2) * c_halfWidth * m1;
    }

    float m_start{0.0f};
    float m_mid{0.0f};
    float m_end{0.0f};
    float m_slopeStart{0.0f};
    float m_slopeMid{0.0f};
    float m_slopeEnd{0.0f};
};

}
