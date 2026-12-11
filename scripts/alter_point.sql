-- point 表补 status 字段（FR-CFG-01 作废非物理删除）
ALTER TABLE point ADD COLUMN IF NOT EXISTS status TEXT DEFAULT 'active';
