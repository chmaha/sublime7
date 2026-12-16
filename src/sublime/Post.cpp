// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Post.h"
#include <algorithm>

namespace sublime
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kEqInterval = 32;
double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

double mixCurveDry (double m) { return m <= 0.5 ? 1.0 : std::pow (2.0 * (1.0 - m), 1.5); }
double mixCurveWet (double m) { return m >= 0.5 ? 1.0 : std::pow (2.0 * m, 1.5); }
}

double mixDry (double m) { return mixCurveDry (m); }
double mixWet (double m) { return mixCurveWet (m); }

void rbjDesign (int type, double f, double q, double db, double fs, double c[5])
{
    const double w = 2.0 * kPi * std::min (f, 0.49 * fs) / fs, cw = std::cos (w), sw = std::sin (w);
    const double al = sw / (2.0 * std::max (0.05, q)), A = std::pow (10.0, db / 40.0);
    double b0, b1, b2, a0, a1, a2;
    switch (type)
    {
        case kFiltHighpass: b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;
        case kFiltLowpass: b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;
        case kFiltPeak: b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A; break;
        case kFiltLowShelf:
        {
            const double sa = 2 * std::sqrt (A) * al;
            b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa;
            break;
        }
        default:
        {
            const double sa = 2 * std::sqrt (A) * al;
            b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa;
            break;
        }
    }
    c[0] = b0 / a0; c[1] = b1 / a0; c[2] = b2 / a0; c[3] = a1 / a0; c[4] = a2 / a0;
}

void EqStage::reset()
{
    std::fill (&z[0][0], &z[0][0] + 8, 0.0);
    mix = 0; count = 0; live = false;
}

void EqStage::process (double& l, double& r, int type, double f, double q, double db, bool on, double fs, double rampCoef)
{
    const double target = on ? 1.0 : 0.0;
    if (! live && ! on) return;
    if (! live)
    {
        rbjDesign (type, f, q, db, fs, to);
        std::copy (to, to + 5, from); std::copy (to, to + 5, cur);
        std::fill (&z[0][0], &z[0][0] + 8, 0.0);
        count = 0; live = true;
    }
    if (count == 0)
    {
        std::copy (to, to + 5, from);
        rbjDesign (type, f, q, db, fs, to);
    }
    const double t = (double) (count + 1) / kEqInterval;
    for (int i = 0; i < 5; ++i) cur[i] = from[i] + t * (to[i] - from[i]);
    count = count + 1 == kEqInterval ? 0 : count + 1;
    mix = target + rampCoef * (mix - target);
    if (! on && mix < 1e-6) { mix = 0; live = false; return; }
    double* x[2] = { &l, &r };
    for (int c = 0; c < 2; ++c)
    {
        double* zz = z[c];
        const double in = *x[c];
        const double y = cur[0] * in + cur[1] * zz[0] + cur[2] * zz[1] - cur[3] * zz[2] - cur[4] * zz[3];
        zz[1] = zz[0]; zz[0] = in; zz[3] = zz[2]; zz[2] = y;
        *x[c] = in + mix * (y - in);
    }
}

void Post::prepare (double rate, int variant)
{
    fs = rate;
    const size_t pre = (size_t) std::ceil ((kMaxPredelayMs / 1000.0 + 0.02) * fs) + 8;
    preL.assign (pre, 0.0);
    preR.assign (pre, 0.0);
    prePos = 0;
    alpha = 1.0 - std::exp (-(double) kBlock / (0.03 * fs));
    preAlpha = 1.0 - std::exp (-1.0 / (0.03 * fs));
    gainAlpha = 1.0 - std::exp (-1.0 / (0.01 * fs));
    eqRamp = std::exp (-1.0 / (0.015 * fs));
    static const double vlfMs[4] = { 41.3, 57.1, 73.9, 93.7 };
    for (int i = 0; i < 4; ++i)
    {
        vlfLen[i] = std::floor (vlfMs[i] * (1.0 + 0.043 * variant * (1.0 + 0.31 * i)) * fs / 1000.0);
        vlfBuf[i].assign ((size_t) vlfLen[i] + 1, 0.0);
    }
    rbjDesign (kFiltLowpass, 76.0, 0.7071067811865476, 0.0, fs, vlfLp);
}

void Post::reset (const PostSettings& s)
{
    for (auto* b : { &preL, &preR }) std::fill (b->begin(), b->end(), 0.0);
    std::fill (&vlfShare[0][0][0], &vlfShare[0][0][0] + 16, 0.0);
    preDelay = s.predelayMs * fs / 1000.0;
    for (int i = 0; i < 4; ++i) { std::fill (vlfBuf[i].begin(), vlfBuf[i].end(), 0.0); vlfPos[i] = 0; }
    std::fill (&vlfIn[0][0], &vlfIn[0][0] + 8, 0.0);
    std::fill (&vlfOut[0][0], &vlfOut[0][0] + 8, 0.0);
    for (auto& e : eq) e.reset();
    eqMasterMix = s.eqOn ? 1.0 : 0.0;
    updateBlock (s, true);
    vlfGain = vlfTarget;
}

void Post::updateBlock (const PostSettings& s, bool snap)
{
    vlfTime += (snap ? 1.0 : alpha) * (s.vlfTime - vlfTime);
    for (int i = 0; i < 4; ++i) vlfG[i] = std::pow (10.0, -3.0 * vlfLen[i] / (fs * vlfTime));
    vlfTarget = s.vlfOn ? dbToGain (s.vlfDb) : 0.0;
}

void Post::process (float* wetL, float* wetR, const float* sendL, const float* sendR, int n,
                    const PostSettings& s, const float* vlfDuck)
{
    const int preSize = (int) preL.size();
    const double preTarget = std::min (kMaxPredelayMs, std::max (0.0, s.predelayMs)) * fs / 1000.0;
    for (int start = 0; start < n; start += kBlock)
    {
        const int m = std::min (kBlock, n - start);
        updateBlock (s, false);
        const bool vlfRun = vlfTarget > 0.0 || vlfGain > 1e-9;
        for (int k = start; k < start + m; ++k)
        {
            double wl = wetL[k], wr = wetR[k];

            preDelay += preAlpha * (preTarget - preDelay);
            preL[(size_t) prePos] = sendL[k];
            preR[(size_t) prePos] = sendR[k];
            if (vlfRun)
            {
                double rp = prePos - preDelay;
                while (rp < 0) rp += preSize;
                const int ri = (int) rp;
                const double rf = rp - ri;
                const int rj = ri + 1 == preSize ? 0 : ri + 1;
                double in2[2] = { preL[(size_t) ri] + (preL[(size_t) rj] - preL[(size_t) ri]) * rf,
                                  preR[(size_t) ri] + (preR[(size_t) rj] - preR[(size_t) ri]) * rf };
                vlfGain += gainAlpha * (vlfTarget - vlfGain);
                double o[4];
                for (int c = 0; c < 2; ++c)
                {
                    double* zz = vlfIn[c];
                    const double y0 = vlfLp[0] * in2[c] + vlfLp[1] * zz[0] + vlfLp[2] * zz[1] - vlfLp[3] * zz[2] - vlfLp[4] * zz[3];
                    zz[1] = zz[0]; zz[0] = in2[c]; zz[3] = zz[2]; zz[2] = y0;
                    in2[c] = y0;
                }
                for (int i = 0; i < 4; ++i) o[i] = vlfBuf[i][(size_t) vlfPos[i]];
                const double hs = 0.5 * (o[0] + o[1] + o[2] + o[3]);
                for (int i = 0; i < 4; ++i)
                {
                    vlfBuf[i][(size_t) vlfPos[i]] = vlfG[i] * (o[i] - hs) + in2[i & 1];
                    vlfPos[i] = vlfPos[i] + 1 == (int) vlfBuf[i].size() ? 0 : vlfPos[i] + 1;
                }
                double vo[2] = { o[0] + o[2], o[1] + o[3] };
                for (int c = 0; c < 2; ++c)
                {
                    double* zz = vlfOut[c];
                    const double y0 = vlfLp[0] * vo[c] + vlfLp[1] * zz[0] + vlfLp[2] * zz[1] - vlfLp[3] * zz[2] - vlfLp[4] * zz[3];
                    zz[1] = zz[0]; zz[0] = vo[c]; zz[3] = zz[2]; zz[2] = y0;
                    vo[c] = y0;
                }
                const double vg = vlfDuck != nullptr ? vlfGain * vlfDuck[k] : vlfGain;
                pkVlf = std::max (pkVlf, vg * std::max (std::abs (vo[0]), std::abs (vo[1])));
                wl += vg * vo[0];
                wr += vg * vo[1];
            }
            prePos = prePos + 1 == preSize ? 0 : prePos + 1;

            // VLF meter: how much of the reverb lies below 76 Hz (the band Very Low Freq sets), 4th-order low-pass
            {
                double v[2] = { wl, wr };
                for (int c = 0; c < 2; ++c)
                    for (int st = 0; st < 2; ++st)
                    {
                        double* zz = vlfShare[c][st];
                        const double y0 = vlfLp[0] * v[c] + vlfLp[1] * zz[0] + vlfLp[2] * zz[1] - vlfLp[3] * zz[2] - vlfLp[4] * zz[3];
                        zz[1] = zz[0]; zz[0] = v[c]; zz[3] = zz[2]; zz[2] = y0;
                        v[c] = y0;
                    }
                pkVlf = std::max (pkVlf, std::max (std::abs (v[0]), std::abs (v[1])));
            }

            if (s.eqOn || eqMasterMix > 1e-6)
            {
                eqMasterMix = (s.eqOn ? 1.0 : 0.0) + eqRamp * (eqMasterMix - (s.eqOn ? 1.0 : 0.0));
                double a = wl, b = wr;
                for (int st = 0; st < 5; ++st)
                    eq[st].process (a, b, s.stageType[(size_t) st], s.stageHz[(size_t) st], s.stageQ[(size_t) st],
                                    s.stageDb[(size_t) st], s.stageOn[(size_t) st], fs, eqRamp);
                wl += eqMasterMix * (a - wl);
                wr += eqMasterMix * (b - wr);
                if (! s.eqOn && eqMasterMix < 1e-6) { eqMasterMix = 0; for (auto& st : eq) st.reset(); }
            }

            wetL[k] = (float) wl;
            wetR[k] = (float) wr;
        }
    }
}
}
