-- 导入示例点表到 meta.point（FR-ASSET-02 点表：ID/名称/单位/类型/量程）
INSERT INTO point(id, name, unit, value_type, raw_low, raw_high) VALUES
(1, '反应器温度', 'degC', 'double', 0, 200),
(2, '反应器压力', 'bar', 'double', 0, 20),
(3, '进料泵运行状态', '', 'bool', 0, 1),
(4, '反应器液位', '%', 'double', 0, 100)
ON CONFLICT (id) DO UPDATE SET name = EXCLUDED.name, unit = EXCLUDED.unit;
