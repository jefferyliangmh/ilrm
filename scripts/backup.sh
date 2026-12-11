#!/bin/bash
# ILRM 云端备份（FR-OPS-06）：pg_dump PostgreSQL + QuestDB 样本计数快照 → 打包 tar.gz + 记录最近备份时间。
# 用法：bash backup.sh（在云端 /root/ilrm 执行）
set -e
D=/root/ilrm/backup
mkdir -p $D
STAMP=$(date +%Y%m%d-%H%M%S)

# 1. PostgreSQL 备份（事务库：资产/点表/用户/审计/报警）
docker exec ilrm-postgres pg_dump -U ilrm ilrm > $D/pg-$STAMP.sql 2>/dev/null

# 2. QuestDB 样本计数快照（时序库：样本数 + 时间范围）
curl -s --max-time 15 --get --data-urlencode "query=SELECT count() c, min(CAST(ts AS LONG)) mn, max(CAST(ts AS LONG)) mx FROM samples" \
  "http://127.0.0.1:9000/exec" > $D/questdb-$STAMP.json 2>/dev/null

# 3. 打包 + 清理中间文件
tar -czf $D/backup-$STAMP.tar.gz -C $D pg-$STAMP.sql questdb-$STAMP.json
rm -f $D/pg-$STAMP.sql $D/questdb-$STAMP.json

# 4. 记录最近备份时间（供运维台显示）
echo "$STAMP" > $D/last_backup.txt
echo "备份完成：backup-$STAMP.tar.gz"
ls -la $D/backup-$STAMP.tar.gz | awk '{print $5, $9}'
