<script setup lang="ts">
// 组态图形编辑器（FR-GFX-04）：基于 AntV X6 图编辑引擎（成熟底座），全部交互用 X6 自身能力，不手动造底座。
// X6 3.x 插件（Snapline/History/Keyboard/Selection/Clipboard）均从主包 @antv/x6 导入。
// 已启用：连线(端口+吸附+箭头)/对齐吸附线/撤销重做/快捷键/多选框选/复制粘贴/滚轮缩放/拖拽平移。
import { onMounted, onBeforeUnmount, ref, shallowRef } from 'vue'
import { Graph, Shape, Snapline, History, Keyboard, Selection, Clipboard } from '@antv/x6'
import { http } from '../api/http'

const el = ref<HTMLDivElement>()
const graph = shallowRef<Graph | null>(null)
const selectedNode = ref<any>(null)
const saved = ref(false)
const saving = ref(false)

// ILRM 图元（X6 节点：含左右端口 magnet 供连线）
const GFX_TYPES = [
  { kind: 'tank', label: '罐', shape: 'rect', w: 140, h: 200, fill: '#eef3ee' },
  { kind: 'pump', label: '泵', shape: 'circle', w: 50, h: 50, fill: '#b0b0b0' },
  { kind: 'valve', label: '阀', shape: 'circle', w: 30, h: 30, fill: '#d9a441' },
  { kind: 'pipe', label: '管道', shape: 'rect', w: 120, h: 8, fill: '#9a9a9a' },
  { kind: 'value', label: '数值', shape: 'rect', w: 80, h: 36, fill: '#ffffff' },
  { kind: 'bar', label: '棒图', shape: 'rect', w: 100, h: 60, fill: '#2f6fb3' },
  { kind: 'lamp', label: '指示灯', shape: 'circle', w: 30, h: 30, fill: '#d33' },
]

let seq = 1

onMounted(() => {
  if (!el.value) return
  const g = new Graph({
    container: el.value,
    grid: { visible: true, size: 10 },
    panning: { enabled: true, eventTypes: ['leftMouseDown', 'mouseWheel'] },
    mousewheel: { enabled: true, modifiers: ['ctrl', 'meta'], factor: 1.1, minScale: 0.2, maxScale: 4 },
    connecting: {
      snap: { radius: 50 },   // 连线吸附（距目标 50px 触发）
      allowBlank: false,
      allowMulti: true,
      allowLoop: false,
      allowNode: true,
      allowEdge: false,
      allowPort: true,
      highlight: true,
      createEdge() {           // 连线箭头
        return new Shape.Edge({
          attrs: { line: { stroke: '#5c5c5c', strokeWidth: 1.5, targetMarker: { name: 'block', width: 10, height: 6 } } },
        })
      },
    },
    background: { color: '#f8f6f0' },
  })
  graph.value = g

  // X6 交互插件（主包导入，开箱即用，不手动实现底座）
  g.use(new Snapline({ enabled: true, sharp: true }))            // 对齐吸附线
  g.use(new History({ enabled: true }))                          // 撤销重做
  g.use(new Keyboard({ enabled: true }))                         // 快捷键
  g.use(new Selection({ enabled: true, multiple: true, rubberband: true })) // 多选框选
  g.use(new Clipboard({ enabled: true }))                        // 复制粘贴

  // 快捷键（Keyboard 插件注入 graph.bindKey）
  g.bindKey(['delete', 'backspace'], () => { g.removeCells(g.getSelectedCells()); return false })
  g.bindKey(['ctrl+z', 'meta+z'], () => { g.undo(); return false })
  g.bindKey(['ctrl+shift+z', 'meta+shift+z'], () => { g.redo(); return false })
  g.bindKey(['ctrl+c', 'meta+c'], () => { g.copy(g.getSelectedCells()); return false })
  g.bindKey(['ctrl+v', 'meta+v'], () => { g.paste(); return false })
  g.bindKey(['ctrl+a', 'meta+a'], () => { g.select(g.getCells()); return false })
  g.bindKey(['ctrl+0', 'meta+0'], () => { g.zoomToFit({ padding: 20 }); return false })
  g.bindKey(['ctrl+1', 'meta+1'], () => { g.zoom(0.1); return false })
  g.bindKey(['ctrl+2', 'meta+2'], () => { g.zoom(-0.1); return false })

  // 选中节点 → 属性面板
  g.on('node:click', ({ node }) => { selectedNode.value = node })
  g.on('blank:click', () => { selectedNode.value = null })

  // 注册 ILRM 图元（含左右端口 magnet）
  for (const t of GFX_TYPES) {
    Graph.registerNode('ilrm-' + t.kind, {
      inherit: t.shape,
      width: t.w,
      height: t.h,
      ports: {
        groups: {
          in: { position: 'left', attrs: { circle: { r: 4, magnet: true, fill: '#fff', stroke: '#5c5c5c', strokeWidth: 1.5 } } },
          out: { position: 'right', attrs: { circle: { r: 4, magnet: true, fill: '#fff', stroke: '#5c5c5c', strokeWidth: 1.5 } } },
        },
        items: [{ id: 'in', group: 'in' }, { id: 'out', group: 'out' }],
      },
      attrs: {
        body: { fill: t.fill, stroke: '#5c5c5c', strokeWidth: 1.5 },
        label: { text: t.label, fontSize: 13, fill: '#333' },
      },
    }, true)
  }
})

onBeforeUnmount(() => { graph.value?.dispose() })

// 添加图元
function addNode(kind: string) {
  const t = GFX_TYPES.find((x) => x.kind === kind)!
  const g = graph.value
  if (!g) return
  const node = g.addNode({
    shape: 'ilrm-' + kind,
    x: 120 + seq * 20, y: 100 + seq * 20,
    label: t.label,
    data: { kind, pointId: null, label: t.label },
  })
  seq++
  selectedNode.value = node
}

// 保存草稿到 gfx_screen（graph.toJSON()）
async function save() {
  const g = graph.value
  if (!g) return
  saving.value = true
  try {
    await http.gfxSave('过程概览', JSON.stringify(g.toJSON()))
    saved.value = true
  } catch (e) { console.error(e) } finally { saving.value = false }
}

// 属性面板更新
function applyProp(key: string, value: any) {
  const node = selectedNode.value
  if (!node) return
  if (key === 'label') { node.setData({ ...node.getData(), label: value }); node.attr('label/text', value) }
  else if (key === 'pointId') { node.setData({ ...node.getData(), pointId: value }) }
  else if (key === 'fill') { node.attr('body/fill', value) }
}

onMounted(async () => {
  try { await http.points() } catch { /* 忽略 */ }
})
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>组态编辑器</h3>
      <button v-for="t in GFX_TYPES" :key="t.kind" @click="addNode(t.kind)">{{ t.label }}</button>
      <span class="spacer"></span>
      <button @click="graph?.zoomToFit({ padding: 20 })">适应</button>
      <button @click="graph?.zoom(0.1)">放大</button>
      <button @click="graph?.zoom(-0.1)">缩小</button>
      <button @click="graph?.undo()">撤销</button>
      <button @click="graph?.redo()">重做</button>
      <button @click="save" :disabled="saving">{{ saved ? '已保存' : '保存草稿' }}</button>
    </div>

    <div class="editor">
      <div ref="el" class="canvas"></div>
      <div class="props">
        <h4>属性面板</h4>
        <template v-if="selectedNode">
          <label>图元：<b>{{ selectedNode.getData()?.kind }}</b></label>
          <label>标签 <input :value="selectedNode.getData()?.label" @input="applyProp('label', ($event.target as HTMLInputElement).value)" /></label>
          <label>填充色 <input :value="selectedNode.attr('body/fill')" @input="applyProp('fill', ($event.target as HTMLInputElement).value)" /></label>
          <label>绑定点ID <input :value="selectedNode.getData()?.pointId ?? ''" @input="applyProp('pointId', Number(($event.target as HTMLInputElement).value) || null)" type="number" placeholder="如 1" /></label>
        </template>
        <p v-else class="muted">点击图元编辑；从节点左右端口拖出连线</p>
      </div>
    </div>

    <p class="muted">
      X6 交互（全部 X6 自带）：拖拽 / 多选框选 / 连线(端口+吸附+箭头) / 对齐吸附线 / Ctrl+Z撤销 Ctrl+Shift+Z重做 /
      Delete删除 / Ctrl+C复制 Ctrl+V粘贴 / Ctrl+A全选 / Ctrl+滚轮缩放 / 空白拖拽平移 / Ctrl+0适应 / Ctrl+1放大 Ctrl+2缩小。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; margin-bottom: 8px; }
.toolbar h3 { margin-right: 8px; }
.spacer { flex: 1; }
.editor { display: flex; gap: 12px; }
.canvas { flex: 1; height: 560px; border: 1px solid var(--line); }
.props { border: 1px solid var(--line); border-radius: 4px; padding: 12px; width: 240px; display: flex; flex-direction: column; gap: 6px; }
.props label { display: flex; align-items: center; gap: 6px; font-size: 13px; }
.props input { flex: 1; padding: 3px 6px; border: 1px solid var(--line); border-radius: 3px; min-width: 0; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
</style>
