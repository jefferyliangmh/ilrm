# QuestDB 主备增量同步（自研补齐程序）：备库停机再上线后，从主库按时间戳游标补齐遗漏数据。
# 原理：备库游标 = 备库已有 max(ts)；从主库按 (ts, point_id) 复合游标增量拉取 → 组装 ILP → 写备库（幂等覆盖）。
# 用法：python questdb_sync.py [主库REST] [备库REST] [备库ILP主机] [备库ILP端口]
import json
import socket
import sys
import urllib.parse
import urllib.request

def exec_query(base, query):
    url = base + "/exec?" + urllib.parse.urlencode({"query": query})
    with urllib.request.urlopen(url, timeout=120) as r:
        return json.loads(r.read())

class IlpWriter:
    """长连接 ILP 写入器：全程保持一个 TCP 连接，避免每批 close 导致 QuestDB 处理未完成就断开（此前 0.14% 丢失的根因）。"""
    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=120)

    def send(self, lines):
        if not lines:
            return
        payload = ("\n".join(lines) + "\n").encode()
        self.sock.sendall(payload)

    def close(self):
        try:
            self.sock.shutdown(socket.SHUT_WR)  # 半关闭写方向，告知对端不再发送
        except OSError:
            pass
        self.sock.close()

def fmt_double(v):
    return repr(float(v))  # 最短往返表示，与 ilp.hpp %.17g 精度一致

def sync(main="http://47.100.177.44:9000", standby="http://47.100.177.44:9010",
         sb_host="47.100.177.44", sb_port=9011, batch=100000):
    # 0. 目标 ts = 主库当前 max ts 快照（只同步 ≤ 该 ts 的历史，避免与 hist-writer 实时双写重叠）
    r = exec_query(main, "SELECT max(CAST(ts AS LONG)) FROM samples")
    target_ts = r["dataset"][0][0] or 0

    # 1. 备库游标：最后一行 (ts, point_id)，避免重放最后一批
    r = exec_query(standby, "SELECT CAST(ts AS LONG), point_id FROM samples ORDER BY ts DESC, point_id DESC LIMIT 1")
    if r["dataset"]:
        cur_ts, cur_pid = r["dataset"][0]
    else:
        cur_ts, cur_pid = 0, 0
    total = 0
    print(f"[sync] 备库游标 ts={cur_ts}，目标 ts={target_ts}，开始增量同步", flush=True)

    # 长连接 ILP 写入器
    writer = IlpWriter(sb_host, sb_port)

    while True:
        # 2. 主库增量：复合游标 (ts, point_id)，且 ts ≤ 目标 ts（不碰实时），按 ts,point_id 排序分批
        q = ("SELECT quality, point_id, sequence, status_code, value_double, value_bool, "
             "value_long, value_enum, source_ts, CAST(ts AS LONG) ts "
             "FROM samples "
             f"WHERE ((CAST(ts AS LONG) > {cur_ts}) OR (CAST(ts AS LONG) = {cur_ts} AND point_id > {cur_pid})) "
             f"AND CAST(ts AS LONG) <= {target_ts} "
             f"ORDER BY ts, point_id LIMIT {batch}")
        r = exec_query(main, q)
        rows = r["dataset"]
        if not rows:
            break

        # 3. 组装 ILP 行
        lines = []
        for row in rows:
            quality, pid, seq, sc, vd, vb, vl, ve, st, ts_us = row
            ts_ns = ts_us * 1000  # QuestDB 存 µs → ILP 纳秒
            fields = [f"point_id={pid}i", f"sequence={seq}i", f"status_code={sc}i"]
            if vd is not None:
                fields.append(f"value_double={fmt_double(vd)}")
            if vb is not None:
                fields.append(f"value_bool={'true' if vb else 'false'}")
            if vl is not None:
                fields.append(f"value_long={vl}i")
            if ve is not None:
                fields.append(f"value_enum={ve}i")
            if st is not None and st != 0:
                fields.append(f"source_ts={st}i")
            lines.append(f"samples,quality={quality} {','.join(fields)} {ts_ns}")

        # 4. 写备库 ILP（长连接）
        writer.send(lines)
        total += len(lines)
        cur_ts = rows[-1][-1]   # 本批最后行 ts
        cur_pid = rows[-1][1]   # 本批最后行 point_id
        print(f"[sync] 已同步 {total} 行，游标 ts={cur_ts} pid={cur_pid}", flush=True)

    writer.close()
    print(f"[sync] 完成，共同步 {total} 行", flush=True)

if __name__ == "__main__":
    sync(*sys.argv[1:])
