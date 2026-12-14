-- 示例资产（ISA-95 六级：企业/站点/区域/工作中心/单元/设备）
INSERT INTO asset(name, level) VALUES
  ('集团', 'enterprise'),
  ('主厂区', 'site'),
  ('工艺区', 'area'),
  ('反应工作中心', 'work_center'),
  ('反应器单元', 'unit'),
  ('反应器设备', 'equipment')
ON CONFLICT (name) DO NOTHING;
