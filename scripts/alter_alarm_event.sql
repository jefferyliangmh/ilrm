-- alarm_event 表补 FR-ALARM-08 首出 + FR-ALARM-04 搁置到期字段
ALTER TABLE alarm_event ADD COLUMN IF NOT EXISTS first_out BOOLEAN DEFAULT false;
ALTER TABLE alarm_event ADD COLUMN IF NOT EXISTS shelve_until_ns BIGINT;
