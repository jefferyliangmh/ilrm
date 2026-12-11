# ILRM 云端部署迁移方案（Docker 中间件迁云端，减轻本机负载）

## 一、云端环境探查结果（47.100.177.44）
| 项 | 结果 |
|---|---|
| 主机 | 阿里云 ECS `iZc515xxgw7daaZ` |
| 发行版 | AlmaLinux 9.8 (Olive Jaguar)，x86_64 |
| CPU / 内存 | 4 核 / 15 GiB（空闲 13 GiB） |
| 磁盘 | 240 GB，已用 8 GB，空闲 232 GB |
| Docker / Compose | **均未安装** |
| firewalld | inactive（未启用） |
| SELinux | Disabled |
| 公网 IP | 47.100.177.44 |
| OpenSSL | 3.5.8（可用，用于签证书） |

## 二、架构调整（什么搬、什么留）
**搬到云端（Docker 中间件，7 个容器）**
QuestDB 主库、QuestDB 备库、PostgreSQL 主库、PostgreSQL 备库、EMQX、Keycloak、nginx

**留在本机（C++ 采集/计算进程 + 前端）**
`uns-edge`、`hist-writer`、`gateway`、`alarm-engine`、`opcua-server/client`、`opcua_server_readonly`、`modbus-*`、前端 `dist`（gateway 托管）

> 依据 SRS §11.1 分区：采集节点/监督区必须贴近现场设备，只能留在本机；厂级代理/历史/身份源属「厂级服务器」，可迁云端。云端逻辑等价于「厂级服务器」，但**跨公网**，因此全程 TLS + 只允许本机 IP 入站（安全组白名单）。

## 三、实施步骤
### 步骤 1：云端安装 Docker + Compose
AlmaLinux 9 用 dnf 安装 Docker CE 仓库 → `docker-ce docker-ce-cli containerd.io docker-compose-plugin`。

### 步骤 2：重新签证书（SAN 增加公网 IP）
现有证书 SAN = `URI:urn:ilrm:opcua-*` + `DNS:localhost` + `IP:127.0.0.1`。
云端版证书需增加 `IP:47.100.177.44`，否则本机 C++ 进程连云端 TLS 会证书校验失败。
用本机 `cert_gen` 重新生成 CA/server/client + EMQX/nginx/PG 证书，SAN 覆盖 `IP:47.100.177.44`。

### 步骤 3：改造 docker-compose → 云端版
- 7 个容器部署到云端；端口监听 `0.0.0.0`（对外）+ 安全组白名单；
- 挂载新证书；PostgreSQL 备库、QuestDB 备库的复制链路改用云端内网地址。

### 步骤 4：改本机 C++ 进程连接串
`127.0.0.1:8883/5432/9000/9009/9011/8180/9443` → `47.100.177.44:...`（EMQX/PG/QuestDB/Keycloak）。
涉及文件：`gateway_main.cpp`、`hist_writer_main.cpp`、`alarm_engine_main.cpp`、`uns_edge.cpp`、`opcua_*`、`questdb_sync.py`、`startup.ps1`。

### 步骤 5：端口白名单（阿里云安全组）
| 端口 | 服务 | 用途 |
|---|---|---|
| 8883 | EMQX | MQTT TLS |
| 9000/9009 | QuestDB 主 | ILP / REST |
| 9010/9011 | QuestDB 备 | ILP / REST |
| 5432/5433 | PostgreSQL 主/备 | 线协议 |
| 8180 | Keycloak | OIDC |
| 9443 | nginx | HTTPS |

以上端口**只对本机公网出口 IP 开放**（不对外开放），其余默认拒绝。

### 步骤 6：数据迁移（A/B 待定）
- **A 迁移存量**：QuestDB 1600 万行 + PostgreSQL 全库导出/导入（耗时长，保留历史）。
- **B 空库开始**：只迁配置 + 证书，历史数据保留在本机（可回退），云端从空库开始。

## 四、风险与回退
1. **公网 TLS**：QuestDB/PG 走公网必须 TLS + 白名单；若链路抖动，QuestDB 双写 + spool 兜底（已实现）。
2. **回退**：本机 docker-compose 保留，随时 `docker compose up -d` 恢复本机中间件；C++ 连接串改回 `127.0.0.1` 即可。
3. **带宽**：1600 万行若走 A 迁移，建议用 ILP 回放/`pg_dump` 分批，避免一次打满带宽。

## 五、待你确认
1. **数据迁移**：选 **A（迁存量）** 还是 **B（空库开始）**？
2. **是否现在开始步骤 1（云端装 Docker）**？装完 Docker 我立即出 compose + 证书 + 连接串的具体改动清单。
