// WebSocket 实时通道客户端（FR-RT-02）：二进制 Protobuf 帧（Frame{kind,payload}），
// 用 protobufjs 动态加载 realtime.proto 解码；断线指数退避 + 抖动 + 最大间隔，退避期间暴露 staleness。
import protobuf from 'protobufjs'
import type { Sample } from '../types'

export type FrameHandler = (frame: { kind: string; samples?: Sample[] }) => void

// 运行时 Protobuf 类型（loadProto 异步加载后填充）
let rt: { Frame: protobuf.Type; Snapshot: protobuf.Type; Delta: protobuf.Type } | null = null

const QUALITY = ['BAD', 'UNCERTAIN', 'GOOD'] // ilrm.rt.Quality 枚举：0=BAD 1=UNCERTAIN 2=GOOD

// 异步加载 realtime.proto（public 目录），完成后才允许连接
async function loadProto(): Promise<void> {
  if (rt) return
  const root = await protobuf.load('/realtime.proto')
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
    value: (s.boolValue ?? s.intValue ?? s.doubleValue ?? s.enumValue) as number | boolean,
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
