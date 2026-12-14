# NCMD/DCMD 只读策略（FR-UNS-05）

## 一、命令主题（Sparkplug）
- `spBv1.0/<group>/NCMD/<edge>`：节点命令（只读订阅，不发布）。
- `spBv1.0/<group>/DCMD/<edge>/<device>`：设备命令（只读订阅，不发布）。

## 二、ACL 规则（EMQX authz，关过程写）
```hocon
# EMQX 授权：允许订阅一切、禁止发布 NCMD/DCMD（防止过程被写）
authorization {
  sources = [
    {
      type = file
      enable = true
      rules = "D:/RW/ilrm/config/emqx/acl.conf"
    }
  ]
}
```
`config/emqx/acl.conf`：
```
%% 禁止过程写：拒绝发布到 NCMD/DCMD 命令主题
{deny, publish, ["spBv1.0/+/NCMD/#"]}.
{deny, publish, ["spBv1.0/+/DCMD/#"]}.
%% 其余允许（读 + 数据发布）
{allow, all}.
```

## 三、本系统立场
- ILRM 各进程**只订阅** NDATA/DDATA，**从不发布** NCMD/DCMD（命令只读）。
- 过程写入口由 EMQX ACL 在代理层关闭，即使上游误发 NCMD 也会被拒绝。
