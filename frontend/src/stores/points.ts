import { defineStore } from 'pinia'
import { ref, shallowRef, computed } from 'vue'
import type { Sample } from '../types'
import { RealtimeClient } from '../api/ws'
import { http } from '../api/http'

// 最新值扁平缓冲（10k 点扩展）：类型数组按 point_id 索引，禁止深度响应式。
// 批量更新后 version++（shallowRef）触发一次重渲染，而非逐点触发（SRS FR-HMI-06 / 高频数据禁进深度响应式）。
export const MAX_POINTS = 10000

const values = new Float64Array(MAX_POINTS + 1)   // 值（bool 转 0/1）
const quality = new Uint8Array(MAX_POINTS + 1)    // 0=BAD 1=UNCERTAIN 2=GOOD
const isBool = new Uint8Array(MAX_POINTS + 1)     // 1=数字量
const sourceTsMs = new Float64Array(MAX_POINTS + 1) // 源时间 ms
const hasPoint = new Uint8Array(MAX_POINTS + 1)   // 1=该点已有值
const unitOf = new Array<string>(MAX_POINTS + 1).fill('') // 单位（元数据，一次性加载）

const QUALITY_NAMES = ['BAD', 'UNCERTAIN', 'GOOD']

export const usePoints = defineStore('points', () => {
  const version = shallowRef(0)       // 批量更新版本号
  const pointCount = shallowRef(0)    // 已有点数
  const connected = ref(false)
  const lastFrameAt = ref(0)
  const now = ref(Date.now())

  const client = new RealtimeClient(
    '/ws',
    (frame) => {
      const f = frame as { kind: string; samples?: Sample[] }
      const samples = f.samples
      if ((f.kind === 'SNAPSHOT' || f.kind === 'DELTA') && samples) {
        for (const s of samples) {
          const id = s.pointId
          if (id <= 0 || id > MAX_POINTS) continue
          values[id] = typeof s.value === 'number' ? s.value : (s.value ? 1 : 0)
          quality[id] = s.quality === 'GOOD' ? 2 : s.quality === 'UNCERTAIN' ? 1 : 0
          isBool[id] = typeof s.value === 'boolean' ? 1 : 0
          sourceTsMs[id] = s.sourceTsNs / 1e6
          if (!hasPoint[id]) { hasPoint[id] = 1; pointCount.value++ }
        }
        version.value++ // 批量一次触发
      }
    },
    (ok) => {
      connected.value = ok
      if (ok) lastFrameAt.value = Date.now()
    },
  )

  const staleMs = computed(() => (connected.value ? 0 : Math.max(0, now.value - lastFrameAt.value)))

  function start() {
    client.connect()
    setInterval(() => (now.value = Date.now()), 1000)
    // 加载点元数据（单位）
    http.points()
      .then((r) => { for (const p of r.points) { if (p.id <= MAX_POINTS) unitOf[p.id] = p.unit } })
      .catch(() => { /* 元数据加载失败不阻塞实时 */ })
  }

  // ---- 访问器 ----
  function nameOf(id: number): string {
    return 'p' + String(id).padStart(4, '0')
  }
  function getUnit(id: number): string {
    return unitOf[id] || ''
  }
  function getValue(id: number): number | null {
    return hasPoint[id] ? values[id] : null
  }
  function getQualityName(id: number): string {
    return QUALITY_NAMES[quality[id]]
  }
  function formatValue(id: number): string {
    if (!hasPoint[id]) return '—'
    // FR-QUAL-03：Bad 质量值显示占位（画面层不展示坏值），Uncertain/Good 正常显示
    if (quality[id] === 0) return '——'
    return isBool[id] ? (values[id] >= 1 ? '开' : '关') : values[id].toFixed(3)
  }
  function timeOf(id: number): string {
    return sourceTsMs[id] ? new Date(sourceTsMs[id]).toLocaleTimeString() : '—'
  }

  return {
    version, pointCount, connected, staleMs,
    values, quality, isBool, hasPoint, sourceTsMs,
    nameOf, getUnit, getValue, getQualityName, formatValue, timeOf,
    start,
  }
})
