# 发布纪律（FR-ENG-01/02/03/05）现状与差距

> 生成：2026-12-14。对照审核说明「发布纪律没有落到运行时」。

## 已落实
| 项 | 状态 |
|---|---|
| 画面草稿/发布分离 | gfx_screen.status = draft/published；保存写 draft，发布显式切 published ✅ |
| 发布包哈希+签名 | scripts/publish.ps1 生成 zip + SHA256 + RSA 签名 + current.json/history.json ✅ |
| 回滚一条命令 | scripts/rollback.ps1 从备份恢复 ✅ |
| 运行中不改生产正本 | 前台只读 published，编辑器改 draft ✅（画面域） |

## 未完成（诚实）
| 项 | 差距 |
|---|---|
| 点表保存写草稿 | point 表无 draft/published 状态，meta_point_save 直接改正本（审核指出「点表和画面保存接口直接写 PostgreSQL 正本」） |
| 采集进程加载发布包 | uns-edge/opcua/modbus 仍硬编码地址+模拟器，不加载签名发布包（publish.ps1 只是脚本，采集进程不消费） |
| 发布前校验 | 仅查画面绑定点存在，未校验单位/死区/限值 |

## 结论与路径
- 「点表草稿 + 采集进程加载发布包」是发布纪律的核心缺口，属管道稳定后的 4B 改造（审核建议顺序：先收管道再做 4B）。
- 当前诚实标注：FR-ENG-01「先编辑→签名→加载」在画面域成立，点表域与采集进程尚未闭环。
