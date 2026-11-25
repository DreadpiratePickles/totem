#pragma once

// Thermal strain estimator: an estimate of core body temperature from sequential heart-rate
// observations (USARIEM "ECTemp" extended Kalman filter, Buller et al.) plus the Moran
// Physiological Strain Index (PSI). The core temperature is an ESTIMATE derived from heart rate,
// not a measurement, and this is a wellness indicator only.
//
// ECTemp model (applied once per updateHr; the service decimates HR to roughly 1 sample/min)
//   observation  HR = a*CT^2 + b*CT + c      a = -4.5714, b = 384.4286, c = -7887.1
//   state init   CT = 37.0, variance v = 0.02   (de Korte et al. 2022 elite-athlete validation)
//   predict      CT_pred = CT;  v_pred = v + gamma             gamma  = 0.000484
//   linearize    H = 2*a*CT_pred + b
//   gain         K = (v_pred*H) / (H*H*v_pred + sigma2)        sigma2 = 18.88^2 = 356.4544
//   innovation   y = HR - (a*CT_pred^2 + b*CT_pred + c)
//   update       CT = CT_pred + K*y;  v = (1 - K*H) * v_pred
//
// Moran PSI
//   psi = 5*(CT - CT0)/(39.5 - CT0) + 5*(HR_last - HR0)/(180 - HR0), clamped to [0, 10].
//   CT0 defaults to 37.1 and HR0 to 60 bpm; setBaselines() overrides them.
//   Guards: a baseline that would make a denominator <= 0 (or is non-finite) is rejected and the
//   default is used for that reference instead, so there is never a division by zero and psi()
//   never returns NaN or Inf. Before any updateHr call HR_last is taken to be HR0.
//
// All math is done in double. No dependencies beyond the standard library.

namespace totem::wellness {

class ThermalStrain {
public:
    // One sequential HR observation (bpm).
    void updateHr(int hr_bpm);

    // Current ECTemp estimate in degrees C (an estimate, not a measurement).
    double coreTempC() const { return ct_; }

    // Optional PSI references: core temperature reference and resting HR.
    // Invalid values (non-finite, ct0 >= 39.5, restingHr <= 0 or >= 180) fall back to defaults.
    void setBaselines(double ct0, int restingHr);

    // Moran PSI, clamped to [0, 10].
    double psi() const;

    static constexpr double kDefaultCt0 = 37.1;  // PSI resting core-temp reference
    static constexpr int kDefaultRestingHr = 60;
    // EKF initial state, per the de Korte et al. 2022 elite-athlete validation (distinct from the
    // PSI resting reference kDefaultCt0 above). The previous 37.1 / v=0 made the filter trust its
    // prior absolutely at start; 37.0 / v=0.02 is the validated initialisation.
    static constexpr double kInitCt = 37.0;
    static constexpr double kInitVar = 0.02;

private:
    double ct_ = kInitCt;
    double v_ = kInitVar;
    double ct0_ = kDefaultCt0;
    int hr0_ = kDefaultRestingHr;
    int hrLast_ = kDefaultRestingHr;
};

}  // namespace totem::wellness
