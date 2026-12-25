//! Hagan's lognormal SABR volatility; shared by fin_sabr_vol and fin_sabr_fit.
static double SABRVol(double forward, double strike, double ttm, double alpha, double beta, double rho, double nu,
                      double shift) {
	forward += shift;
	strike += shift;
	if (!std::isfinite(forward) || !std::isfinite(strike) || !std::isfinite(ttm) || !std::isfinite(alpha) || !std::isfinite(beta) ||
	    !std::isfinite(rho) || !std::isfinite(nu) || !(forward > 0.0) || !(strike > 0.0) || !(alpha > 0.0) || beta < 0.0 ||
	    beta > 1.0 || std::fabs(rho) >= 1.0 || nu < 0.0 || ttm < 0.0) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	double one_minus_beta = 1.0 - beta;
	if (std::fabs(forward - strike) < 1e-12) {
		double fk_beta = std::pow(forward, one_minus_beta);
		double correction = ((one_minus_beta * one_minus_beta * alpha * alpha) / (24.0 * fk_beta * fk_beta) +
		                     (rho * beta * nu * alpha) / (4.0 * fk_beta) + (2.0 - 3.0 * rho * rho) * nu * nu / 24.0) *
		                    ttm;
		return alpha / fk_beta * (1.0 + correction);
	}
	double fk = forward * strike;
	double log_fk = std::log(forward / strike);
	double fk_beta = std::pow(fk, 0.5 * one_minus_beta);
	double z = (nu / alpha) * fk_beta * log_fk;
	double z_over_xz;
	if (std::fabs(z) < 1e-4) {
		// Taylor-expand the removable z/x(z) singularity to avoid cancellation near zero.
		z_over_xz = 1.0 - 0.5 * rho * z + (2.0 - 3.0 * rho * rho) * z * z / 12.0;
	} else {
		double xz = std::log((std::sqrt(1.0 - 2.0 * rho * z + z * z) + z - rho) / (1.0 - rho));
		z_over_xz = z / xz;
	}
	double denom = fk_beta * (1.0 + one_minus_beta * one_minus_beta * log_fk * log_fk / 24.0 +
	                          std::pow(one_minus_beta, 4) * std::pow(log_fk, 4) / 1920.0);
	double correction = ((one_minus_beta * one_minus_beta * alpha * alpha) / (24.0 * fk_beta * fk_beta) +
	                     (rho * beta * nu * alpha) / (4.0 * fk_beta) + (2.0 - 3.0 * rho * rho) * nu * nu / 24.0) *
	                    ttm;
	return (alpha / denom) * z_over_xz * (1.0 + correction);
}
