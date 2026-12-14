-- ILRM meta schema (SRS 6.2: asset/point/user/audit/alarm -> PostgreSQL)
CREATE TABLE IF NOT EXISTS asset (
  id BIGSERIAL PRIMARY KEY,
  name TEXT NOT NULL UNIQUE,
  level TEXT NOT NULL DEFAULT 'site',  -- ISA-95 六级：enterprise/site/area/work_center/unit/equipment
  parent_id BIGINT REFERENCES asset(id) ON DELETE CASCADE,
  version INT NOT NULL DEFAULT 1,
  area TEXT,
  created_at TIMESTAMPTZ DEFAULT now()
);

-- 资产改名生成新版本（FR-ASSET-01：改名不覆盖，INSERT 一条版本记录）
CREATE TABLE IF NOT EXISTS asset_version (
  id BIGSERIAL PRIMARY KEY,
  asset_id BIGINT NOT NULL,
  version INT NOT NULL,
  old_name TEXT,
  new_name TEXT,
  changed_by TEXT,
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
  interpolation TEXT NOT NULL DEFAULT 'none',  -- FR-QUAL-04/FR-HIST-04 插值策略：none/step/linear（查询时）
  status TEXT NOT NULL DEFAULT 'active',  -- active 启用 / retired 作废（FR-CFG-01）
  created_at TIMESTAMPTZ DEFAULT now()
);

-- 点表不可变版本（FR-ASSET-04）：每次点表修改 INSERT 一条版本快照，画面显示版本号
CREATE TABLE IF NOT EXISTS point_version (
  id BIGSERIAL PRIMARY KEY,
  point_id BIGINT NOT NULL,
  version INT NOT NULL,
  snapshot_json TEXT NOT NULL,       -- 变更时的点字段快照
  changed_by TEXT,                   -- 发布人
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
  first_out BOOLEAN DEFAULT false,      -- FR-ALARM-08 首出标记（时间窗口内最早）
  shelve_until_ns BIGINT,                -- FR-ALARM-04 搁置到期时间（NULL=不搁置）
  suppress_reason TEXT,                  -- FR-ALARM-05 设备/运行抑制原因（可见）
  created_at TIMESTAMPTZ DEFAULT now()
);

CREATE INDEX IF NOT EXISTS idx_audit_ts ON audit_event (ts_ns);
CREATE INDEX IF NOT EXISTS idx_alarm_point_ts ON alarm_event (point_id, occurred_at_ns);

-- 组态画面（FR-GFX / FR-CFG：画面配置版本化，编辑/运行共享同一份 JSON）
CREATE TABLE IF NOT EXISTS gfx_screen (
  id BIGSERIAL PRIMARY KEY,
  name TEXT NOT NULL UNIQUE,
  version INT NOT NULL DEFAULT 1,
  screen_json TEXT NOT NULL,
  status TEXT NOT NULL DEFAULT 'draft',  -- draft 草稿 / published 已发布 / retired 作废（FR-CFG-01 作废非物理删除）
  published_by TEXT,                     -- FR-CFG-07 发布人
  published_at TIMESTAMPTZ,              -- FR-CFG-07 发布时间
  created_at TIMESTAMPTZ DEFAULT now(),
  updated_at TIMESTAMPTZ DEFAULT now()
);

-- 数据字典（FR-CFG 字典域）：统一管理单位/责任区/报警类型/图元类型/采集模式/死区类型等
CREATE TABLE IF NOT EXISTS dict (
  id BIGSERIAL PRIMARY KEY,
  dict_type TEXT NOT NULL,       -- 字典类型：unit/area/alarm_type/gfx_type/acq_mode/deadband_type
  code TEXT NOT NULL,            -- 编码（类型内唯一，如 degC/工艺/high/cycle）
  name TEXT NOT NULL,            -- 显示名
  extra TEXT,                    -- 扩展信息（UCUM 映射、颜色等 JSON）
  status TEXT NOT NULL DEFAULT 'active',  -- active 启用 / retired 作废
  created_at TIMESTAMPTZ DEFAULT now(),
  UNIQUE(dict_type, code)
);

-- 报警规则（FR-CFG 报警域 + FR-ALARM-02：优先级/延时/死区/责任区/需确认）
CREATE TABLE IF NOT EXISTS alarm_rule (
  id BIGSERIAL PRIMARY KEY,
  point_id BIGINT NOT NULL,
  kind TEXT NOT NULL,            -- high/highhigh/low/lowlow/discrete
  setpoint DOUBLE PRECISION,     -- 模拟量限值
  deadband DOUBLE PRECISION DEFAULT 0,
  on_delay_ms INT DEFAULT 0,     -- 开延时
  off_delay_ms INT DEFAULT 0,    -- 关延时
  priority SMALLINT DEFAULT 0,
  requires_ack BOOLEAN DEFAULT true,
  area TEXT,                     -- 责任区（SR-03 RBAC）
  target_state INT,              -- 离散量目标状态
  deviation_limit DOUBLE PRECISION DEFAULT 0,  -- 偏差限（deviation 检测）
  rate_limit DOUBLE PRECISION DEFAULT 0,       -- 变化率限（rate 检测，单位/秒）
  status TEXT NOT NULL DEFAULT 'active',  -- active 启用 / retired 作废
  created_at TIMESTAMPTZ DEFAULT now()
);

-- 动态样式报表（FR-RPT：模板版本化，含标题/点列表/条件样式）
CREATE TABLE IF NOT EXISTS report (
  id BIGSERIAL PRIMARY KEY,
  name TEXT NOT NULL UNIQUE,
  template_json TEXT NOT NULL,   -- {"title","points":[...],"conditions":[...]}
  version INT NOT NULL DEFAULT 1,
  status TEXT NOT NULL DEFAULT 'active',
  created_at TIMESTAMPTZ DEFAULT now()
);
