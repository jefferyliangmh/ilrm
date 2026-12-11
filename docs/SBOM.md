# ILRM SBOM（软件物料清单，SR-07）

> 交付物：依赖项 + 版本 + 许可证 + 链接方式。发布前由 Syft/Grype 自动化扫描复核；本文件为基线清单。

## 一、后端 C++ 依赖（vcpkg x64-windows）
| 组件 | 版本 | 许可证 | 链接方式 | 用途 |
|---|---|---|---|---|
| drogon | vcpkg 锁定 | MIT | 动态 | 北向 HTTP/WS 框架 |
| eclipse-paho-mqtt-c | 1.3.x | EPL-2.0 | 动态（SSL 变体 paho-mqtt3cs） | MQTT 客户端 |
| open62541 | 1.5.10 | MPL-2.0 | 静态 | OPC UA 客户端/服务器 |
| libmodbus | 3.1.x | LGPL | 动态/独立进程 | Modbus TCP/RTU |
| jsoncpp | 1.9.x | MIT | 静态 | JSON 解析 |
| libpq (PostgreSQL) | 16 | PostgreSQL | 动态 | PG 事务/审计/报警 |
| protobuf | 36.2 | BSD-3 | 静态 | 实时帧/Sparkplug 序列化 |
| OpenSSL | 3.x | Apache-2.0 | 动态 | TLS 全链路 |
| iceoryx2 | 锁定 | Apache-2.0 | 动态 | 本机零拷贝数据面 |
| mimalloc（可选） | 锁定 | MIT | 静态 | 热进程分配器（附录 B 定夺） |

## 二、前端 npm 依赖
| 组件 | 版本 | 许可证 | 用途 |
|---|---|---|---|
| vue | 3.5.x | MIT | 框架 |
| pinia | 3.x | MIT | 状态 |
| vue-router | 4.x | MIT | 路由 |
| uplot | 1.6.x | MIT | 趋势图 |
| echarts | 5.x | Apache-2.0 | 低频图（帕累托等） |
| pixi.js | 8.23 | MIT | 组态 WebGL 运行时 |
| protobufjs | 8.8 | BSD-3 | 前端二进制帧解码 |
| typescript / vite / vue-tsc | 锁定 | MIT | 构建/类型 |

## 三、服务端镜像（独立进程，不链接）
| 组件 | 版本 | 许可证 |
|---|---|---|
| questdb/questdb | 10.2.0 | Apache-2.0 |
| postgres | 16 | PostgreSQL |
| emqx/emqx | 5.8 | Apache-2.0 |
| quay.io/keycloak/keycloak | 26.0 | Apache-2.0 |
| nginx | 1.27 | BSD-2 |

## 四、许可证边界（附录 C）
- **MPL-2.0（open62541）**：静态链接，修改须按 MPL 提供；本项目未修改 open62541 源码。
- **LGPL（libmodbus）**：动态链接/独立进程，满足静态链接义务边界。
- **GPL 隔离（lib60870/Snap7）**：不进入主进程；默认不交付（阶段 6 需法务书面意见）。
- **前端打包**：锁定版本，禁止运行时远程拉脚本。

## 五、发布物签名（SR-07）
- 发布包由 `publish.ps1` 生成 `ilrm-<版本>.zip + .sha256 + .sig`（RSA 私钥签名，密钥不在 Web 根目录）。
- SLSA 目标等级：先达 **SLSA L1**（构建可追溯：锁定版本 + 发布包签名 + 哈希）；L2+（受控构建环境）作为供应链改进目标。

## 六、漏洞扫描
- 发布门禁用 Syft（SBOM）+ Grype（漏洞）扫描，扫描结果附在发布包外（阶段 5 交付）。
