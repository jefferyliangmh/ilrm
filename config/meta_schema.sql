-- ILRM meta schema (SRS 6.2: asset/point/user/audit/alarm -> PostgreSQL)
CREATE TABLE IF NOT EXISTS asset (
  id BIGSERIAL PRIMARY KEY,
  name TEXT NOT NULL UNIQUE,
  area TEXT,
  created_at TIMESTAMPTZ DEFAULT now()
);

CREATE TABLE IF NOT EXISTS point (
  id BIGINT PRIMARY KEY,
  asset_id BIGINT REFERENCES asset(id) ON DELETE SET NULL,
  name TEXT NOT NULL,
  unit TEXT,
  value_type TEXT NOT NULL,
  raw_low DOUBLE PRECISION,
  raw_high DOUBLE PRECISION,
  eng_low DOUBLE PRECISION,
  eng_high DOUBLE PRECISION,
  created_at TIMESTAMPTZ DEFAULT now()
);

CREATE TABLE IF NOT EXISTS app_user (
  id BIGSERIAL PRIMARY KEY,
  username TEXT NOT NULL UNIQUE,
  roles TEXT[],
  created_at TIMESTAMPTZ DEFAULT now()
);

CREATE TABLE IF NOT EXISTS audit_event (
  seq BIGINT PRIMARY KEY,
  ts_ns BIGINT NOT NULL,
  actor_id BIGINT,
  action_id SMALLINT NOT NULL,
  resource_id BIGINT,
  result_code SMALLINT NOT NULL,
  created_at TIMESTAMPTZ DEFAULT now()
);

CREATE TABLE IF NOT EXISTS alarm_event (
  id BIGSERIAL PRIMARY KEY,
  point_id BIGINT NOT NULL,
  kind TEXT NOT NULL,
  priority SMALLINT NOT NULL,
  occurred_at_ns BIGINT NOT NULL,
  state TEXT NOT NULL,
  ack_at_ns BIGINT,
  ack_by BIGINT,
  area TEXT,
  created_at TIMESTAMPTZ DEFAULT now()
);

CREATE INDEX IF NOT EXISTS idx_audit_ts ON audit_event (ts_ns);
CREATE INDEX IF NOT EXISTS idx_alarm_point_ts ON alarm_event (point_id, occurred_at_ns);
