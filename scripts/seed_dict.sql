-- 数据字典种子数据（FR-CFG 字典域：单位 UCUM/责任区/报警类型/图元类型/采集模式/死区类型）
INSERT INTO dict(dict_type, code, name, extra) VALUES
-- 单位（FR-ASSET-03 UCUM 映射；无法映射的标"本地单位"）
('unit','degC','摄氏度','UCUM:Cel'),
('unit','kPa','千帕','UCUM:kPa'),
('unit','bar','巴','UCUM:bar'),
('unit','MPa','兆帕','UCUM:MPa'),
('unit','percent','百分比','UCUM:%'),
('unit','rpm','转每分','UCUM:rpm'),
('unit','m3h','立方米每小时','本地单位'),
('unit','A','安培','UCUM:A'),
('unit','V','伏特','UCUM:V'),
('unit','Hz','赫兹','UCUM:Hz'),
-- 责任区（SR-03 RBAC）
('area','process','工艺','过程责任区'),
('area','equipment','设备','设备责任区'),
('area','utility','公用工程','公用工程责任区'),
-- 报警类型（FR-ALARM-01 检测类型）
('alarm_type','high','高限',''),
('alarm_type','highhigh','高高限',''),
('alarm_type','low','低限',''),
('alarm_type','lowlow','低低限',''),
('alarm_type','discrete','离散状态',''),
('alarm_type','deviation','偏差',''),
('alarm_type','rate','变化率',''),
-- 图元类型（FR-GFX-01 图元库）
('gfx_type','tank','罐',''),
('gfx_type','pump','泵',''),
('gfx_type','valve','阀',''),
('gfx_type','pipe','管道',''),
('gfx_type','value','数值',''),
('gfx_type','bar','棒图',''),
('gfx_type','lamp','指示灯',''),
-- 采集模式（FR-ACQ-06）
('acq_mode','cycle','周期',''),
('acq_mode','change','变化订阅',''),
('acq_mode','exception','例外报告',''),
('acq_mode','snapshot','启动快照',''),
-- 死区类型（FR-FLOW-01）
('deadband_type','absolute','绝对死区',''),
('deadband_type','relative','相对量程死区','')
ON CONFLICT (dict_type, code) DO NOTHING;
