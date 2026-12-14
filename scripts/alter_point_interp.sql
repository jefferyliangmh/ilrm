-- point 表补插值策略字段（FR-QUAL-04/FR-HIST-04）
ALTER TABLE point ADD COLUMN IF NOT EXISTS interpolation TEXT DEFAULT 'none';
