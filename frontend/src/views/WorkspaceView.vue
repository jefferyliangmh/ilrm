<script setup lang="ts">
// 同屏工作区（FR-HMI-11）：组态图（X6）+ 点面板 + 趋势曲线停靠一屏，三者共用「选中点」。
// 与编辑器/运行态统一用 AntV X6（不混用组件）；选中点驱动点面板值/棒图 + 趋势曲线。
import { onMounted, onBeforeUnmount, ref, shallowRef, computed } from 'vue'
import { Graph } from '@antv/x6'
import TrendChart from '../components/TrendChart.vue'
import { usePoints } from '../stores/points'
import { http } from '../api/http'
import type { SeriesDef } from '../types'

const points = usePoints()
const el = ref<HTMLDivElement>()
const graph = shallowRef<Graph | null>(null)
const selectedId = ref(1)

// 点面板：选中点的实时值/质量/单位
const panelVal = computed(() => points.getValue(selectedId.value))
const panelQuality = computed(() => points.getQualityName(selectedId.value))
const panelUnit = computed(() => points.getUnit(selectedId.value))
const panelName = computed(() => 'p' + String(selectedId.value).padStart(4, '0'))

// 趋势系列：仅当前选中点（单笔）
const trendSeries = computed<SeriesDef[]>(() => [{
  id: String(selectedId.value),
  label: panelName.value + (panelUnit.value ? ` (${panelUnit.value})` : ''),
  color: '#b3261e',
  kind: 'analog',
  axisId: 'a',
}])

onMounted(() => {
  points.start()
  if (!el.value) return
  const g = new Graph({
    container: el.value,
    grid: { visible: true, size: 10 },
    panning: { enabled: true, eventTypes: ['leftMouseDown', 'mouseWheel'] },
    mousewheel: { enabled: true, modifiers: ['ctrl', 'meta'] },
    interacting: { nodeMovable: false },  // 运行态只读
    background: { color: '#f8f6f0' },
  })
  graph.value = g

  // 加载已发布画面（X6 cells），点击图元 → 选中点
  g.on('node:click', ({ node }) => {
    const pid = (node.getData() as any)?.pointId
    if (pid) selectedId.value = pid
  })
  loadScreen(g)

  const t = setInterval(() => tick(g), 500)
  onBeforeUnmount(() => clearInterval(t))
})

async function loadScreen(g: Graph) {
  try {
    const data = await http.gfxPublished()
    const cells = data.cells || []
    if (cells.length) g.fromJSON({ cells } as any)
  } catch { /* 忽略 */ }
}

// 动态绑定（pointId 驱动数值/颜色）
function tick(g: Graph) {
  for (const node of g.getNodes()) {
    const d = node.getData() as { kind?: string; pointId?: number } | undefined
    if (!d?.pointId) continue
    const v = points.getValue(d.pointId)
    if (d.kind === 'value') node.attr('label/text', v == null ? '—' : v.toFixed(2))
    else if (d.kind === 'lamp' || d.kind === 'pump' || d.kind === 'valve') node.attr('body/fill', (v ?? 0) >= 1 ? '#1a7f37' : '#b0b0b0')
  }
}

onBeforeUnmount(() => { graph.value?.dispose() })
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>同屏工作区</h3>
      <span class="muted">组态图(X6) / 点面板 / 趋势共用「选中点」；点击组态图元切换选中点（FR-HMI-11）</span>
    </div>

    <div class="workspace">
      <div class="col">
        <h4>组态图</h4>
        <div ref="el" class="gfx"></div>
      </div>
      <div class="col">
        <h4>点面板</h4>
        <div class="point-panel">
          <div class="pv">
            <span class="name">{{ panelName }}</span>
            <span class="val">{{ panelVal == null ? '—' : panelVal.toFixed(2) }}</span>
            <span class="unit">{{ panelUnit }}</span>
            <span class="q" :class="'q-' + panelQuality">{{ panelQuality }}</span>
          </div>
          <div class="bar-track">
            <div class="bar-fill" :style="{ width: Math.min(100, Math.max(0, ((panelVal ?? 0) / 60) * 100)) + '%' }"></div>
          </div>
        </div>
      </div>
    </div>

    <div class="trend-row">
      <h4>趋势（{{ panelName }}）</h4>
      <TrendChart :series="trendSeries" :window-sec="60" :height="200" />
    </div>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; margin-bottom: 8px; }
.toolbar h3 { margin-right: 4px; }
.workspace { display: grid; grid-template-columns: 560px 1fr; gap: 12px; }
.col h4, .trend-row h4 { margin: 4px 0; }
.gfx { width: 520px; height: 420px; border: 1px solid var(--line); }
.point-panel { border: 1px solid var(--line); border-radius: 4px; padding: 12px; }
.pv { display: flex; align-items: baseline; gap: 8px; margin-bottom: 8px; }
.pv .name { font-weight: 600; }
.pv .val { font-size: 28px; font-weight: 700; }
.pv .unit { color: var(--muted); }
.q { padding: 1px 6px; border-radius: 3px; font-size: 12px; font-weight: 600; }
.q-GOOD { background: #dff0e2; color: #1a7f37; }
.q-UNCERTAIN { background: #fff3d6; color: #8a6d00; }
.q-BAD { background: #fbe0e0; color: #b3261e; }
.bar-track { height: 14px; background: #eee; border-radius: 7px; overflow: hidden; }
.bar-fill { height: 100%; background: #2f6fb3; transition: width .3s; }
.trend-row { margin-top: 12px; }
</style>
