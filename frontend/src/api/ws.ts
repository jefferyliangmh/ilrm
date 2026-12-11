// WebSocket 实时通道客户端（FR-RT-02）：二进制 Protobuf 帧（Frame{kind,payload}），
// 用 protobufjs 动态加载 realtime.proto 解码；断线指数退避 + 抖动 + 最大间隔，退避期间暴露 staleness。
import protobuf from 'protobufjs'
import type { Sample } from '../types'

export type FrameHandler = (frame: { kind: string; samples?: Sample[] }) => void

// 运行时 Protobuf 类型（loadProto 异步加载后填充）
let rt: { Frame: protobuf.Type; Snapshot: protobuf.Type; Delta: protobuf.Type } | null = null

const QUALITY = ['BAD', 'UNCERTAIN', 'GOOD'] // ilrm.rt.Quality 枚举：0=BAD 1=UNCERTAIN 2=GOOD

// 内联 proto 定义（避免依赖后端静态文件 MIME；与 proto/realtime.proto 同步）
const PROTO = `
syntax = "proto3";
package ilrm.rt;
enum Quality { Q_BAD = 0; Q_UNCERTAIN = 1; Q_GOOD = 2; }
message Sample {
  uint64 point_id = 1; uint64 ingress_ts_ns = 2; uint64 source_ts_ns = 3;
  Quality quality = 4; uint32 status_code = 5; uint64 sequence = 6;
  oneof value { bool bool_value = 7; int64 int_value = 8; double double_value = 9; int32 enum_value = 10; }
}
message Snapshot { repeated Sample samples = 1; uint64 snap_version = 2; }
message Delta { repeated Sample samples = 1; }
message Frame {
  enum Kind { SNAPSHOT = 0; DELTA = 1; HEARTBEAT = 2; SUBACK = 3; ERROR = 4; }
  Kind kind = 1; uint64 ts_ns = 2; bytes payload = 3; string error_reason = 4;
}
message SubscribeRequest { repeated uint64 point_ids = 1; uint32 max_points = 2; }
message SubscribeAck { bool ok = 1; uint32 accepted = 2; string reject_reason = 3; }
`

// 解析内联 proto 定义（同步，不依赖网络），完成后才允许连接
async function loadProto(): Promise<void> {
  if (rt) return
  const root = protobuf.parse(PROTO).root
  rt = {
    Frame: root.lookupType('ilrm.rt.Frame'),
    Snapshot: root.lookupType('ilrm.rt.Snapshot'),
    Delta: root.lookupType('ilrm.rt.Delta'),
  }
}

// 解码二进制 Frame → { kind, samples }（decode 直接访问字段；enum/uint64 手动转换）
function decodeFrame(data: ArrayBuffer): { kind: string; samples: Sample[] } {
  if (!rt) return { kind: '', samples: [] }
  const frame = rt.Frame.decode(new Uint8Array(data))
  const kindNum = frame.kind as number  // 0=SNAPSHOT 1=DELTA 2=HEARTBEAT 3=SUBACK 4=ERROR
  const kind = kindNum === 0 ? 'SNAPSHOT' : kindNum === 1 ? 'DELTA' : 'HEARTBEAT'
  const innerType = kind === 'SNAPSHOT' ? rt.Snapshot : rt.Delta
  const inner = innerType.decode(frame.payload as Uint8Array)
  const samples: Sample[] = ((inner.samples || []) as any[]).map((s: any) => ({
    pointId: Number(s.pointId),          // uint64 → number
    ingressTsNs: Number(s.ingressTsNs),
    sourceTsNs: s.sourceTsNs ? Number(s.sourceTsNs) : 0,
    quality: (QUALITY[s.quality as number] || 'BAD') as Sample['quality'],  // 0=BAD 1=UNCERTAIN 2=GOOD
    statusCode: Number(s.statusCode || 0),
    sequence: Number(s.sequence),
    // oneof：s.value 是实际设置的字段名（doubleValue/boolValue/intValue/enumValue），据此取真实值
    value: (s.value ? s[s.value] : undefined) as number | boolean | undefined,
  }))
  return { kind, samples }
}

export class RealtimeClient {
  private ws: WebSocket | null = null
  private retry = 0
  private readonly baseDelayMs = 1000
  private readonly maxDelayMs = 30000
  private timer: ReturnType<typeof setTimeout> | null = null
  private closedByUser = false
  private lastFrameAt = 0
  private staleTimer: ReturnType<typeof setInterval> | null = null

  constructor(
    private readonly url: string,
    private readonly onFrame: FrameHandler,
    private readonly onConnChange: (connected: boolean) => void,
  ) {}

  async connect() {
    this.closedByUser = false
    await loadProto() // 先加载 proto 类型，再打开连接（避免收到帧却无法解码）
    this.open()
  }

  private open() {
    this.ws = new WebSocket(this.url)
    this.ws.binaryType = 'arraybuffer'  // 关键：二进制帧按 ArrayBuffer 接收（否则是 Blob 无法解码）
    this.ws.onopen = () => {
      this.retry = 0
      this.onConnChange(true)
    }
    this.ws.onmessage = (ev) => {
      this.lastFrameAt = Date.now()
      try {
        // 二进制 Protobuf 帧（FR-RT-02）；Text 帧兜底为 JSON（向后兼容演示）
        if (ev.data instanceof ArrayBuffer) this.onFrame(decodeFrame(ev.data))
        else this.onFrame(JSON.parse(ev.data as string))
      } catch { /* 忽略无法解析的帧 */ }
    }
    this.ws.onclose = () => {
      this.onConnChange(false)
      if (!this.closedByUser) this.scheduleReconnect()
    }
    this.ws.onerror = () => this.ws?.close()

    this.staleTimer = setInterval(() => {
      this.onConnChange(this.ws?.readyState === WebSocket.OPEN)
    }, 1000)
  }

  private scheduleReconnect() {
    const jitter = Math.random() * 0.3 + 0.85
    const delay = Math.min(this.maxDelayMs, this.baseDelayMs * 2 ** this.retry) * jitter
    this.retry += 1
    this.timer = setTimeout(() => this.open(), delay)
  }

  send(obj: unknown) {
    if (this.ws?.readyState === WebSocket.OPEN) this.ws.send(JSON.stringify(obj))
  }

  subscribe(pointIds: number[]) {
    this.send({ type: 'subscribe', pointIds })
  }

  close() {
    this.closedByUser = true
    if (this.timer) clearTimeout(this.timer)
    if (this.staleTimer) clearInterval(this.staleTimer)
    this.ws?.close()
  }
}
