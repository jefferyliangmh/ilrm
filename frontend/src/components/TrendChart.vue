<script setup lang="ts">
// 趋势图（uPlot）：多 Y 轴 + 模拟量(连续线)/数字量(阶梯)同屏 + 动态时间轴（跟随/拖拽平移/滚轮缩放）。
// 高频数据用普通数组缓冲（uPlot AlignedData 元组形式支持 number[] + null 断点），绘制用 rAF 合并。
import { onMounted, onBeforeUnmount, ref, shallowRef, watch } from 'vue'
import uPlot from 'uplot'
import 'uplot/dist/uPlot.min.css'
import type { SeriesDef, HistoryRow } from '../types'

const props = withDefaults(defineProps<{
  series: SeriesDef[]
  windowSec?: number // 实时跟随窗口（秒）
  height?: number
}>(), { windowSec: 300, height: 340 })

const el = ref<HTMLDivElement>()
let plot: uPlot | null = null
const following = ref(true) // 是否跟随最新数据
const CAP = 50_000 // 视野内点数上限（超预算先减点，FR-HMI）

let xs: number[] = []
let ys: (number | null)[][] = []

// Y 轴分组：相同 axisId 共享一个轴
const axisIds: string[] = []
const scaleKeyOf: Record<string, string> = {}

function rebuildAxisMap() {
  axisIds.length = 0
  for (const k in scaleKeyOf) delete scaleKeyOf[k]
  for (const s of props.series) {
    const aid = s.axisId || s.id
    if (scaleKeyOf[aid] === undefined) {
      scaleKeyOf[aid] = axisIds.length === 0 ? 'y' : `y${axisIds.length + 1}`
      axisIds.push(aid)
    }
  }
}

function buildOpts(): uPlot.Options {
  const scales: Record<string, Record<string, unknown>> = { x: { time: true } }
  for (const aid of axisIds) {
    const key = scaleKeyOf[aid]
    const def = props.series.find((s) => (s.axisId || s.id) === aid)
    // 数字量轴固定量程（默认 0/1 加边距）；模拟量轴自动量程
    if (def?.kind === 'digital') {
      scales[key] = { range: [def.min ?? -0.2, def.max ?? 1.2] }
    } else {
      scales[key] = { auto: true }
    }
  }

  const series = [
    { label: '时间' },
    ...props.series.map((s) => {
      const cfg: Record<string, unknown> = {
        label: s.label + (s.unit ? ` (${s.unit})` : ''),
        stroke: s.color,
        scale: scaleKeyOf[s.axisId || s.id],
        width: 1.5,
      }
      if (s.kind === 'digital') cfg.paths = uPlot.paths.stepped!({ align: 1 }) // 阶梯（保持前值）
      return cfg
    }),
  ]

  // x 轴在底(2)，Y 轴左(3)/右(1)交替，首个 Y 轴显示网格
  const axes = [
    { stroke: '#c9c1b2', grid: { show: true }, scale: 'x', side: 2, size: 30 },
    ...axisIds.map((aid, i) => ({
      stroke: '#c9c1b2',
      scale: scaleKeyOf[aid],
      side: i % 2 === 0 ? 3 : 1,
      grid: { show: i === 0 },
      size: 56,
    })),
  ]

  return {
    width: el.value?.clientWidth ?? 800,
    height: props.height,
    scales,
    series,
    axes,
    cursor: { drag: { x: true, y: false } },
    legend: { show: false },
  } as unknown as uPlot.Options
}

function emptyData(): [number[], ...(number | null)[][]] {
  return [xs, ...props.series.map(() => [] as (number | null)[])]
}

function redraw() {
  if (!plot) return
  plot.setData(emptyData(), false)
}

onMounted(() => {
  rebuildAxisMap()
  if (!el.value) return
  plot = new uPlot(buildOpts(), emptyData(), el.value)

  // 滚轮缩放 x 轴（动态时间轴：缩放窗口）
  el.value.addEventListener('wheel', onWheel, { passive: false })
})

onBeforeUnmount(() => {
  el.value?.removeEventListener('wheel', onWheel)
  plot?.destroy()
  plot = null
})

// 系列（笔）增删时重建图表（FR-TREND-06 笔增删/显隐）：destroy 旧图 → 重建 → 数据从空重新追加
watch(() => props.series, () => {
  plot?.destroy()
  plot = null
  xs = []
  ys = []
  rebuildAxisMap()
  if (el.value) plot = new uPlot(buildOpts(), emptyData(), el.value)
}, { deep: true })

function onWheel(e: WheelEvent) {
  if (!plot) return
  e.preventDefault()
  following.value = false // 手动缩放即退出跟随
  const sc = plot.scales.x
  const [min, max] = sc.min != null && sc.max != null ? [sc.min, sc.max] : [xs[0] ?? Date.now() / 1000, Date.now() / 1000]
  const span = max - min
  const factor = e.deltaY > 0 ? 1.2 : 1 / 1.2
  const mid = min + span / 2
  const half = (span * factor) / 2
  plot.setScale('x', { min: mid - half, max: mid + half })
}

// 实时追加：values 与 props.series 顺序一一对应
function append(timeMs: number, values: (number | null)[]) {
  if (!plot) return
  xs.push(timeMs / 1000) // uPlot time 轴用秒
  values.forEach((v, i) => {
    while (ys.length <= i) ys.push([])
    ys[i].push(v)
  })
  if (xs.length > CAP) xs.splice(0, xs.length - CAP)
  for (const y of ys) if (y.length > CAP) y.splice(0, y.length - CAP)

  redraw()
  if (following.value && xs.length > 0) {
    const tMax = xs[xs.length - 1]
    plot.setScale('x', { min: tMax - props.windowSec, max: tMax })
  }
}

// 历史加载（回放模式）：rows 按时间升序，values 与 series 对齐
function load(rows: HistoryRow[]) {
  if (!plot) return
  xs = rows.map((r) => r.t / 1000)
  ys = props.series.map((_, i) => rows.map((r) => r.values[i] ?? null))
  following.value = false
  redraw()
  if (xs.length > 0) {
    const pad = (xs[xs.length - 1] - xs[0]) * 0.02 || 1
    plot.setScale('x', { min: xs[0] - pad, max: xs[xs.length - 1] + pad })
  }
}

function reset() {
  if (!plot) return
  xs = []
  ys = []
  following.value = true
  redraw()
}

function resume() {
  following.value = true
  if (plot && xs.length > 0) {
    const tMax = xs[xs.length - 1]
    plot.setScale('x', { min: tMax - props.windowSec, max: tMax })
  }
}

function pause() {
  following.value = false
}

// 导出 PNG（FR-TREND-12）：取 uPlot 内部 canvas 截图
function exportPng() {
  if (!plot) return
  const canvas = plot.root.querySelector('canvas') as HTMLCanvasElement | null
  if (!canvas) return
  const a = document.createElement('a')
  a.href = canvas.toDataURL('image/png')
  a.download = 'trend-' + Date.now() + '.png'
  a.click()
}

defineExpose({ append, load, reset, resume, pause, following, exportPng })
</script>

<template>
  <div ref="el" class="trend"></div>
</template>
