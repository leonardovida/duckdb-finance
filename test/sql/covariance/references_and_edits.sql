SELECT covariance_assert(count(*) = 16 AND count(*) FILTER (WHERE n_obs < 2) = 7
  AND count(*) FILTER (WHERE n_obs < 2 AND covariance IS NOT NULL) = 0)
FROM pairwise_covariance;

SELECT covariance_assert(n_obs = 3 AND abs(covariance - 0.0001) < 1e-15)
FROM pairwise_covariance WHERE asset_i = 'AAA' AND asset_j = 'CCC';

SELECT covariance_assert(NOT fin_matrix_is_psd(m.matrix, 1e-10))
FROM (SELECT fin_cov_matrix(date, asset_id, return_decimal) AS m FROM selected_finite_returns);

-- Independent sample-moment references for every core pair, including diagonal
-- and coverage counts; also cross-check the native aggregate against the SQL.
WITH expected AS (
  SELECT [[1.0/6000, 1.0/5000, 1.0/10000], [1.0/5000, 1.0/2500, -1.0/5000],
          [1.0/10000, -1.0/5000, 1.0/2500]] AS m,
         [[4, 3, 3], [3, 3, 2], [3, 2, 3]] AS n
), native AS (
  SELECT fin_cov_matrix(date, asset_id, return_decimal) AS estimate FROM selected_finite_returns
)
SELECT covariance_assert(count(*) = 9 AND max(abs(c.covariance - m[i][j])) < 1e-15
  AND max(abs(estimate.matrix[i][j] - m[i][j])) < 1e-15
  AND bool_and(c.n_obs = n[i][j]))
FROM pairwise_covariance c, expected, native,
     (VALUES ('AAA', 1), ('BBB', 2), ('CCC', 3)) a(asset_i, i),
     (VALUES ('AAA', 1), ('BBB', 2), ('CCC', 3)) b(asset_j, j)
WHERE c.asset_i = a.asset_i AND c.asset_j = b.asset_j;

-- A negative determinant independently proves that the symmetric pairwise
-- matrix is not PSD. This oracle uses SQL covariance rows, not fin_matrix_is_psd.
WITH rows AS (
  SELECT asset_i, list(covariance ORDER BY asset_j) AS r FROM pairwise_covariance
  WHERE asset_i <> 'DDD' AND asset_j <> 'DDD' GROUP BY asset_i
), matrix AS (
  SELECT list(r ORDER BY asset_i) AS m FROM rows
), determinant AS (
  SELECT m[1][1] * (m[2][2]*m[3][3] - m[2][3]*m[3][2])
       - m[1][2] * (m[2][1]*m[3][3] - m[2][3]*m[3][1])
       + m[1][3] * (m[2][1]*m[3][2] - m[2][2]*m[3][1]) AS d FROM matrix
)
SELECT covariance_assert(d < 0 AND abs(d + 1.0/125000000000) < 1e-24) FROM determinant;

-- Independent exact reference: the two complete return vectors differ by
-- [0.01, 0.02, -0.02]; sample covariance is their outer product divided by 2.
WITH expected AS (
  SELECT [[0.00005, 0.0001, -0.0001], [0.0001, 0.0002, -0.0002],
          [-0.0001, -0.0002, 0.0002]] AS m
)
SELECT covariance_assert(count(*) = 9 AND max(abs(c.covariance - m[i][j])) < 1e-15
  AND min(n_obs) = 2 AND max(n_obs) = 2)
FROM complete_covariance c, expected,
     (VALUES ('AAA', 1), ('BBB', 2), ('CCC', 3)) a(asset_i, i),
     (VALUES ('AAA', 1), ('BBB', 2), ('CCC', 3)) b(asset_j, j)
WHERE c.asset_i = a.asset_i AND c.asset_j = b.asset_j;

SELECT covariance_assert(ready AND candidate_dates = 4 AND complete_dates = 2
  AND discarded_dates = 2 AND is_psd AND unusable_pairs = 0) FROM covariance_gate;
SELECT covariance_assert(ready AND abs(portfolio_variance - 0.0000245) < 1e-15)
FROM complete_portfolio_risk;
SELECT covariance_assert(abs(var_samp(r) - 0.0000245) < 1e-15)
FROM (SELECT date, sum(return_decimal * weight) r FROM complete_returns
      JOIN sample_weights USING (asset_id) GROUP BY date);

-- Views must track edits, including empty and all-invalid histories.
INSERT INTO sample_weights VALUES ('MISSING', 0.1);
SELECT covariance_assert(NOT ready AND complete_dates = 0 AND NOT labels_match
  AND unusable_pairs = 16) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
DELETE FROM sample_weights WHERE asset_id = 'MISSING';

INSERT INTO sample_weights VALUES ('AAA', 0.1);
SELECT covariance_assert(NOT ready AND duplicate_weights = 1) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
DELETE FROM sample_weights;
INSERT INTO sample_weights FROM saved_weights;

INSERT INTO sample_returns SELECT * FROM saved_returns WHERE date = DATE '2026-01-02' AND asset_id = 'AAA';
SELECT covariance_assert(NOT ready AND duplicate_keys = 1) FROM covariance_gate;
SELECT covariance_assert(NOT ready AND portfolio_variance IS NULL) FROM complete_portfolio_risk;
DELETE FROM sample_returns;
INSERT INTO sample_returns FROM saved_returns;
