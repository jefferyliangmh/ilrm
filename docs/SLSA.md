# ILRM 供应链安全声明（SR-07 / SLSA）

## 一、SBOM
- 见 [docs/SBOM.md](SBOM.md)：组件清单（C++/前端依赖 + 版本 + 许可证）。

## 二、发布物签名（FR-ENG-02）
- `scripts/publish.ps1` 生成发布包 `ilrm-<版本>.zip` + `SHA256` + `RSA 签名(.sig)`（私钥在 `config/certs/`，不在 Web 根）。
- `current.json` 指向当前生效版本；`history.json` 记录历史（回滚用，`rollback.ps1` 一条命令回退）。

## 三、SLSA 级别（当前 L1/L2 对齐）
| SLSA 要求 | 现状 |
|---|---|
| 来源标识（L1） | Git 提交 + 版本号（UTC 时间戳） |
| 构建产物哈希（L1） | SHA256 记录于 .sha256 |
| 签名（L2） | RSA 私钥签名 .sig |
| 防篡改构建（L3） | 未实现（需 CI 隔离构建环境 + 双人评审） |
| 可复现构建（L4） | 未实现 |

## 四、结论
- **已满足 L2**（来源+哈希+签名）；**L3/L4 未满足**（需 CI/CD 隔离构建 + 可复现构建，属部署期增强）。
- 不宣称 SLSA L3/L4 合规（SR-09 不宣称认证）。
