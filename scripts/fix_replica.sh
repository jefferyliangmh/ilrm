#!/bin/bash
# 创建 replica 复制角色 + 重启从库
set -e
docker exec ilrm-postgres psql -U ilrm -d postgres -c "CREATE ROLE replica LOGIN REPLICATION PASSWORD 'replica_password'" 2>&1 || true
docker exec ilrm-postgres psql -U ilrm -d postgres -c "SELECT rolname, rolreplication FROM pg_roles WHERE rolname='replica'"
cd /root/ilrm
docker compose rm -f postgres-standby >/dev/null 2>&1 || true
docker volume rm ilrm_pg_standby_data >/dev/null 2>&1 || true
docker compose up -d postgres-standby
sleep 12
echo "=== standby 日志 ==="
docker logs ilrm-postgres-standby 2>&1 | tail -6
