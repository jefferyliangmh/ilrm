#!/bin/bash
# PostgreSQL 流复制从库入口：首次启动 pg_basebackup 拉取主库基线并进入持续恢复。
set -e
if [ ! -s /var/lib/postgresql/data/PG_VERSION ]; then
  echo "[standby] pg_basebackup 从 ilrm-postgres 拉取基线..."
  gosu postgres pg_basebackup -h ilrm-postgres -U replica -D /var/lib/postgresql/data -R -P -X stream
fi
chown -R postgres:postgres /var/lib/postgresql/data
chmod 700 /var/lib/postgresql/data
exec gosu postgres postgres
