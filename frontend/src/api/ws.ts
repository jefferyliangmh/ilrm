// WebSocket 实时通道客户端（FR-RT-02/04）：二进制 Protobuf 帧在浏览器侧用生成代码解码；
// 此处以文本 JSON 帧作为演示降级，生产替换为 realtime.proto 生成代码。
// 断线指数退避 + 抖动 + 最大间隔；退避期间暴露 staleness。
export type FrameHandler = (frame: unknown) => void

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

  connect() {
    this.closedByUser = false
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
      try { this.onFrame(JSON.parse(ev.data as string)) } catch { /* 忽略非 JSON */ }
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
