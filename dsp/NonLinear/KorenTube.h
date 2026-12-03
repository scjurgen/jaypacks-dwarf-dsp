#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

/**
 * @file
 * @brief Koren's vacuum-tube equations and the static solves of the usual guitar-amp stages.
 *
 * Plate current of a triode: E1 = (Vpk / KP) ln(1 + exp(KP (1 / MU + Vgk / sqrt(KVB + Vpk^2)))),
 * Ip = 2 E1^EX / KG1 for E1 > 0; of a pentode the same with the screen voltage in place of the plate
 * term and a factor atan(Vpk / KVB). Grid current is RGI behind an ideal diode. Everything here is
 * double precision, solves by bracketed root finding and is meant for building tables at construction,
 * not for per-sample use. Derivations and checks: AbacDsp documentation/NonLinear/TubeStages/README.md.
 * @see N. Koren, "Improved vacuum-tube models for SPICE simulations", Glass Audio 8(5), 1996,
 * https://www.normankoren.com/Audio/Tubemodspice_article.html
 */

namespace jp::Koren
{

/// Koren triode parameters (his SPICE library names: MU, EX, KG1, KP, KVB, RGI).
struct Triode
{
    double mu{};
    double ex{};
    double kg1{};
    double kp{};
    double kvb{};
    double rgi{}; ///< Grid-to-cathode resistance once the grid passes the cathode (ohm).
};

/// Koren pentode parameters (MU, EX, KG1, KG2, KP, KVB, RGI).
struct Pentode
{
    double mu{};
    double ex{};
    double kg1{};
    double kg2{};
    double kp{};
    double kvb{};
    double rgi{};
};

inline constexpr Triode c_12AX7{100.0, 1.4, 1060.0, 600.0, 300.0, 2000.0};
inline constexpr Triode c_12AT7{60.0, 1.35, 460.0, 300.0, 300.0, 2000.0};
inline constexpr Pentode c_6L6GC{8.7, 1.35, 1460.0, 4500.0, 48.0, 12.0, 1000.0};

/// ln(1 + exp(x)) without overflow.
[[nodiscard]] inline double softPlus(const double x) noexcept
{
    return x > 40.0 ? x : std::log1p(std::exp(x));
}

[[nodiscard]] inline double plateCurrent(const Triode& t, const double vpk, const double vgk) noexcept
{
    if (vpk <= 0.0)
    {
        return 0.0;
    }
    const double e1 = vpk / t.kp * softPlus(t.kp * (1.0 / t.mu + vgk / std::sqrt(t.kvb + vpk * vpk)));
    return e1 > 0.0 ? 2.0 * std::pow(e1, t.ex) / t.kg1 : 0.0;
}

[[nodiscard]] inline double plateCurrent(const Pentode& p, const double vpk, const double vgk,
                                         const double vg2k) noexcept
{
    if (vpk <= 0.0 || vg2k <= 0.0)
    {
        return 0.0;
    }
    const double e1 = vg2k / p.kp * softPlus(p.kp * (1.0 / p.mu + vgk / vg2k));
    return e1 > 0.0 ? 2.0 * std::pow(e1, p.ex) / p.kg1 * std::atan(vpk / p.kvb) : 0.0;
}

/// Root of an increasing f in [lo, hi] (Illinois variant of regula falsi); the nearer end if there is no sign change.
template <typename F>
[[nodiscard]] double solveIncreasing(F&& f, double lo, double hi, const double tolerance = 1e-12)
{
    double fLo = f(lo);
    double fHi = f(hi);
    if (fLo >= 0.0)
    {
        return lo;
    }
    if (fHi <= 0.0)
    {
        return hi;
    }
    int side{0};
    for (int i = 0; i < 200; ++i)
    {
        const double x = (lo * fHi - hi * fLo) / (fHi - fLo);
        const double fx = f(x);
        if (std::abs(fx) <= tolerance || hi - lo <= tolerance * (1.0 + std::abs(x)))
        {
            return x;
        }
        if (fx < 0.0)
        {
            lo = x;
            fLo = fx;
            if (side == -1)
            {
                fHi *= 0.5;
            }
            side = -1;
        }
        else
        {
            hi = x;
            fHi = fx;
            if (side == 1)
            {
                fLo *= 0.5;
            }
            side = 1;
        }
    }
    return 0.5 * (lo + hi);
}

/// Common-cathode triode stage with a bypassed cathode resistor, optionally shared by cathodeShare equal triodes.
struct CommonCathode
{
    Triode tube{c_12AX7};
    double supply{};
    double plateResistor{};
    double cathodeResistor{};
    size_t cathodeShare{1};
    double acLoad{}; ///< Plate resistor in parallel with whatever the next stage puts on it (ohm).
};

struct OperatingPoint
{
    double current{};
    double plate{};   ///< Plate voltage to ground.
    double cathode{}; ///< Cathode voltage to ground.
};

[[nodiscard]] inline OperatingPoint operatingPoint(const CommonCathode& s)
{
    const auto share = static_cast<double>(s.cathodeShare);
    const double i = solveIncreasing(
        [&s, share](const double ip)
        {
            const double vk = share * ip * s.cathodeResistor;
            return ip - plateCurrent(s.tube, s.supply - ip * s.plateResistor - vk, -vk);
        },
        0.0, s.supply / s.plateResistor);
    return {i, s.supply - i * s.plateResistor, share * i * s.cathodeResistor};
}

/// Plate voltage on the AC load line through the operating point, at a grid-cathode voltage (cathode held).
[[nodiscard]] inline double loadLinePlate(const CommonCathode& s, const OperatingPoint& op, const double vgk)
{
    return solveIncreasing(
        [&](const double vp)
        { return plateCurrent(s.tube, vp - op.cathode, vgk) - op.current - (op.plate - vp) / s.acLoad; }, op.cathode,
        op.plate + op.current * s.acLoad);
}

/// Plate current on that load line.
[[nodiscard]] inline double loadLineCurrent(const CommonCathode& s, const OperatingPoint& op, const double vgk)
{
    return op.current + (op.plate - loadLinePlate(s, op, vgk)) / s.acLoad;
}

/// Small-signal plate resistance rp = dVpk / dIp at the operating point.
[[nodiscard]] inline double plateResistance(const Triode& t, const double vpk, const double vgk)
{
    constexpr double h{1e-2};
    return 2.0 * h / (plateCurrent(t, vpk + h, vgk) - plateCurrent(t, vpk - h, vgk));
}

/// Long-tailed-pair phase inverter: grid A driven, grid B the reference, both grid leaks on the tail tap.
struct LongTailedPair
{
    Triode tube{c_12AT7};
    double supply{};
    double plateA{};
    double plateB{};
    double cathodeResistor{}; ///< Between the cathodes and the tail tap (sets the bias).
    double tailResistor{};    ///< From the tail tap down.
    double bottomResistor{};  ///< Below the tail (the feedback tail resistor), to ground.
    double gridASource{};     ///< Source resistance driving grid A (limits its grid current).
};

struct PairOperatingPoint
{
    double currentA{};
    double currentB{};
    double plateA{};
    double plateB{};
    double cathode{};
    double gridCathode{};
};

[[nodiscard]] inline PairOperatingPoint operatingPoint(const LongTailedPair& p)
{
    const double rTail = p.cathodeResistor + p.tailResistor + p.bottomResistor;
    const auto sides = [&p, rTail](const double sum, double& ia, double& ib)
    {
        const double vk = sum * rTail;
        const double vgk = -sum * p.cathodeResistor;
        ia =
            solveIncreasing([&](const double i) { return i - plateCurrent(p.tube, p.supply - i * p.plateA - vk, vgk); },
                            0.0, p.supply / p.plateA);
        ib =
            solveIncreasing([&](const double i) { return i - plateCurrent(p.tube, p.supply - i * p.plateB - vk, vgk); },
                            0.0, p.supply / p.plateB);
    };
    double ia{};
    double ib{};
    const double sum = solveIncreasing(
        [&](const double s)
        {
            sides(s, ia, ib);
            return s - ia - ib;
        },
        0.0, 2.0 * p.supply / std::min(p.plateA, p.plateB));
    sides(sum, ia, ib);
    return {ia, ib, p.supply - ia * p.plateA, p.supply - ib * p.plateB, sum * rTail, -sum * p.cathodeResistor};
}

struct PairSwing
{
    double a{};
    double b{};
};

/// Plate swings on the AC load lines (loadA, loadB: plate resistor in parallel with the next stage) for a difference
/// between grid A and grid B, with the tail current solved.
[[nodiscard]] inline PairSwing longTailedPairSwing(const LongTailedPair& p, const PairOperatingPoint& op,
                                                   const double difference, const double loadA, const double loadB)
{
    const double rTail = p.cathodeResistor + p.tailResistor + p.bottomResistor;
    const double sum0 = op.currentA + op.currentB;
    const auto plates = [&](const double sum, double& va, double& vb)
    {
        const double vk = sum * rTail;
        const double shift = (sum - sum0) * rTail;
        double vga = op.gridCathode + difference - shift;
        if (vga > 0.0)
        {
            vga *= p.tube.rgi / (p.tube.rgi + p.gridASource);
        }
        const double vgb = op.gridCathode - shift;
        va = solveIncreasing([&](const double v)
                             { return plateCurrent(p.tube, v - vk, vga) - op.currentA - (op.plateA - v) / loadA; }, vk,
                             op.plateA + op.currentA * loadA);
        vb = solveIncreasing([&](const double v)
                             { return plateCurrent(p.tube, v - vk, vgb) - op.currentB - (op.plateB - v) / loadB; }, vk,
                             op.plateB + op.currentB * loadB);
    };
    double va{};
    double vb{};
    const double sum = solveIncreasing(
        [&](const double s)
        {
            plates(s, va, vb);
            return s - op.currentA - (op.plateA - va) / loadA - op.currentB - (op.plateB - vb) / loadB;
        },
        0.0, 4.0 * sum0);
    plates(sum, va, vb);
    return {va - op.plateA, vb - op.plateB};
}

/// Push-pull pentode output stage on an ideal transformer (plate-to-plate load, secondary load).
struct PushPullOutput
{
    Pentode tube{c_6L6GC};
    double plateSupply{};
    double screenSupply{};
    double bias{};         ///< Grid bias to the cathodes (negative, V).
    double plateToPlate{}; ///< Reflected primary load, plate to plate (ohm).
    double load{};         ///< Secondary load (ohm).
    size_t tubesPerSide{2};
};

/// Current difference I1 - I2 of the two halves for their grid-cathode voltages (both halves on the transformer).
[[nodiscard]] inline double pushPullDifference(const PushPullOutput& o, const double vgk1, const double vgk2)
{
    const double rq = o.plateToPlate / 4.0;
    const auto n = static_cast<double>(o.tubesPerSide);
    const double limit = o.plateSupply / rq;
    return solveIncreasing(
        [&](const double x)
        {
            return x - n * plateCurrent(o.tube, o.plateSupply - rq * x, vgk1, o.screenSupply) +
                   n * plateCurrent(o.tube, o.plateSupply + rq * x, vgk2, o.screenSupply);
        },
        -limit, limit);
}

/// Current of one half driving a quarter of the plate-to-plate load alone (the class-B load line).
[[nodiscard]] inline double pushPullHalf(const PushPullOutput& o, const double vgk)
{
    const double rq = o.plateToPlate / 4.0;
    const auto n = static_cast<double>(o.tubesPerSide);
    return solveIncreasing([&](const double x)
                           { return x - n * plateCurrent(o.tube, o.plateSupply - rq * x, vgk, o.screenSupply); }, 0.0,
                           o.plateSupply / rq);
}

/// Secondary voltage per ampere of I1 - I2: sqrt(plateToPlate * load) / 2.
[[nodiscard]] inline double secondaryPerAmpere(const PushPullOutput& o) noexcept
{
    return std::sqrt(o.plateToPlate * o.load) / 2.0;
}

}
