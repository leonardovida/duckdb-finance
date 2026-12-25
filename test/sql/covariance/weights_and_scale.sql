-- Finite inputs can overflow computed risk. Coverage readiness alone is not
-- risk readiness, and the final view must suppress non-finite/negative results.
UPDATE sample_weights SET weight = CASE WHEN asset_id = 'AAA' THEN 1e308 ELSE 0 END;
SELECT covariance_assert(ready) FROM covariance_gate;
SELECT covariance_assert(coverage_ready AND NOT ready AND portfolio_variance IS NULL)
FROM complete_portfolio_risk;
DELETE FROM sample_weights;
INSERT INTO sample_weights FROM saved_weights;

UPDATE sample_weights SET weight = NULL WHERE asset_id = 'AAA';
SELECT covariance_assert(NOT ready AND invalid_weights = 1) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
UPDATE sample_weights SET weight = 'Infinity'::DOUBLE WHERE asset_id = 'AAA';
SELECT covariance_assert(NOT ready AND invalid_weights = 1) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
UPDATE sample_weights SET weight = 'NaN'::DOUBLE WHERE asset_id = 'AAA';
SELECT covariance_assert(NOT ready AND invalid_weights = 1) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
DELETE FROM sample_weights;
SELECT covariance_assert(NOT ready AND n_assets = 0) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
INSERT INTO sample_weights FROM saved_weights;

-- Common scaling preserves PSD and changes covariance by the square of scale.
UPDATE sample_returns SET return_decimal = return_decimal * 1e-6;
SELECT covariance_assert(ready AND abs(portfolio_variance / 2.45e-17 - 1) < 1e-12)
FROM complete_portfolio_risk;
DELETE FROM sample_returns;
INSERT INTO sample_returns FROM saved_returns;
