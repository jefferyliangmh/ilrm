<script setup lang="ts">
// 组态运行态（前台监控，FR-GFX 运行展示）：只读显示已发布画面，无任何编辑（FR-UX-13 操作员站）。
// 与编辑器统一用 AntV X6（同一组件，编辑/运行不混用）：加载 published 的 X6 cells JSON → 渲染 → 动态绑定实时值。
import { onMounted, onBeforeUnmount, ref, shallowRef } from 'vue'
import { Graph } from '@antv/x6'
import { usePoints } from '../stores/points'
import { http } from '../api/http'

const points = usePoints()
const el = ref<HTMLDivElement>()
const graph = shallowRef<Graph | null>(null)

onMounted(() => {
  points.start()
  if (!el.value) return
  const g = new Graph({
    container: el.value,
    grid: { visible: true, size: 10 },
    panning: { enabled: true, eventTypes: ['leftMouseDown', 'mouseWheel'] },
    mousewheel: { enabled: true, modifiers: ['ctrl', 'meta'] },
    // 只读运行态：禁止一切编辑交互（连线/拖拽/框选/键盘），仅保留缩放平移
    interacting: { nodeMovable: false, edgeMovable: false, edgeLabelMovable: false, arrowheadMovable: false, vertexMovable: false, magnetConnectable: false, stopDelegateOnDragging: false },
    background: { color: '#f8f6f0' },
  })
  graph.value = g

  // 加载已发布画面（X6 cells JSON）
  loadScreen(g)
  const t = setInterval(() => tick(g), 500)
  onBeforeUnmount(() => clearInterval(t))
})

async function loadScreen(g: Graph) {
  try {
    const data = await http.gfxPublished()
    const cells = data.cells || []
    if (cells.length) {
      // fromJSON 容错：损坏/旧格式 cells 不导致页面卡死，回退到空画面提示
      try { g.fromJSON({ cells } as any) }
      catch (e) { console.error('[gfx] fromJSON 失败', e); g.addNode({ shape: 'rect', x: 180, y: 240, width: 400, height: 40, label: '画面数据格式错误', attrs: { body: { fill: '#f0f0f0', stroke: '#ccc' }, label: { fill: '#999' } } }) }
    } else {
      g.addNode({ shape: 'rect', x: 180, y: 240, width: 400, height: 40, label: '暂无已发布画面（后台编辑器编辑 → 配置发布）', attrs: { body: { fill: '#f0f0f0', stroke: '#ccc' }, label: { fill: '#999' } } })
    }
  } catch {
    g.addNode({ shape: 'rect', x: 180, y: 240, width: 400, height: 40, label: '画面加载失败', attrs: { body: { fill: '#f0f0f0', stroke: '#ccc' } } })
  }
}

// 动态绑定：pointId 驱动数值标签/指示灯与泵颜色（FR-GFX-02）
// 注意：不用 node.resize 更新棒图（会触发 X6 事件循环导致卡死），改为颜色深浅表达
function tick(g: Graph) {
  for (const node of g.getNodes()) {
    const d = node.getData() as { kind?: string; pointId?: number } | undefined
    if (!d?.pointId) continue
    const v = points.getValue(d.pointId)
    const kind = d.kind || ''
    if (kind === 'value') {
      node.attr('label/text', v == null ? '—' : v.toFixed(2))
    } else if (kind === 'bar') {
      node.attr('body/fill', v == null ? '#cccccc' : '#2f6fb3')
    } else if (kind === 'lamp' || kind === 'pump' || kind === 'valve') {
      const on = (v ?? 0) >= 1
      node.attr('body/fill', on ? '#1a7f37' : '#b0b0b0')
    }
  }
}

onBeforeUnmount(() => { graph.value?.dispose() })
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>组态画面（前台运行态 · 只读）</h3>
      <span class="muted">与编辑器统一用 AntV X6；显示后台已发布画面，无编辑入口</span>
    </div>
    <div ref="el" class="canvas"></div>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; margin-bottom: 8px; }
.toolbar h3 { margin-right: 4px; }
.canvas { width: 100%; height: 560px; border: 1px solid var(--line); }
</style>
