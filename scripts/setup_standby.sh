#!/bin/bash
# 云端 PG 主备复制配置：追加 replication 的 pg_hba 条目 + reload + 重启从库
set -e
docker exec ilrm-postgres sh -c 'echo "host replication replica all scram-sha-256" >> /var/lib/postgresql/data/pg_hba.conf'
docker exec ilrm-postgres psql -U ilrm -d postgres -c 'SELECT pg_reload_conf()'
cd /root/ilrm
docker compose rm -f postgres-standby >/dev/null 2>&1 || true
docker volume rm ilrm_pg_standby_data >/dev/null 2>&1 || true
docker compose up -d postgres-standby
sleep 12
echo "=== standby 日志 ==="
docker logs ilrm-postgres-standby 2>&1 | tail -6
