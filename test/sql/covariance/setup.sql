-- Runs after examples/pairwise_covariance.sql and before one of the other files here, in one connection.
CREATE OR REPLACE TEMP MACRO covariance_assert(ok) AS
  CASE WHEN coalesce(ok, false) THEN true ELSE error('covariance workflow assertion failed') END;

CREATE TEMP TABLE saved_returns AS FROM sample_returns;
CREATE TEMP TABLE saved_weights AS FROM sample_weights;
