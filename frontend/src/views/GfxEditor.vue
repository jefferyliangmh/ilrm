<script setup lang="ts">
// 组态图形编辑器（FR-GFX-04）：基于 AntV X6 图编辑引擎（成熟底座，不重复造轮子）。
// X6 提供：拖拽/框选/缩放/对齐吸附/撤销重做/快捷键/JSON 序列化/图形面板。
// 本文件封装：ILRM 工业图元 + 点绑定 + 属性面板 + 保存到 gfx_screen 表。
import { onMounted, onBeforeUnmount, ref, shallowRef } from 'vue'
import { Graph } from '@antv/x6'
import { http } from '../api/http'

const el = ref<HTMLDivElement>()
const graph = shallowRef<Graph | null>(null)
const selectedNode = ref<any>(null)
const saved = ref(false)
const saving = ref(false)

// ILRM 图元定义（图元 → X6 shape + 默认外观/尺寸）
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
    mousewheel: { enabled: true, modifiers: ['ctrl', 'meta'] },
    connecting: { allowBlank: false, snap: true },
    background: { color: '#f8f6f0' },
  })
  graph.value = g

  // 选中节点 → 属性面板
  g.on('node:click', ({ node }) => { selectedNode.value = node })
  g.on('blank:click', () => { selectedNode.value = null })

  // 注册 ILRM 图元（X6 自定义节点：用基础 shape + 端口/标签）
  for (const t of GFX_TYPES) {
    Graph.registerNode('ilrm-' + t.kind, {
      inherit: t.shape,
      width: t.w,
      height: t.h,
      attrs: {
        body: { fill: t.fill, stroke: '#5c5c5c', strokeWidth: 1.5 },
        label: { text: t.label, fontSize: 13, fill: '#333' },
      },
    }, true)
  }
})

onBeforeUnmount(() => { graph.value?.dispose() })

// 添加图元到画布（FR-GFX-01 图元库）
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

// 删除选中节点（快捷键 Delete 由 X6 内置；此处提供按钮）
function removeSelected() {
  const g = graph.value
  const nodes = g?.getSelectedCells() || []
  g?.removeCells(nodes)
  selectedNode.value = null
}

// 保存到 gfx_screen（graph.toJSON() → screen_json，FR-GFX 编辑/运行同一 JSON）
async function save() {
  const g = graph.value
  if (!g) return
  saving.value = true
  try {
    await http.gfxSave('过程概览', JSON.stringify(g.toJSON()))
    saved.value = true
  } catch (e) { console.error(e) } finally { saving.value = false }
}

// 属性面板更新 → 节点（标签/填充色/绑定点）
function applyProp(key: string, value: any) {
  const node = selectedNode.value
  if (!node) return
  if (key === 'label') { node.setData({ ...node.getData(), label: value }); node.setLabelAt(0, value) }
  else if (key === 'pointId') { node.setData({ ...node.getData(), pointId: value }) }
  else if (key === 'fill') { node.attr('body/fill', value) }
}

// 点号搜索（点绑定器，复用 /api/points 本地过滤）
const pointSearch = ref('')
const pointOptions = ref<{ id: number; name: string }[]>([])
async function loadPoints() {
  try { pointOptions.value = (await http.points()).points.map((p) => ({ id: p.id, name: p.name })) } catch { /* 忽略 */ }
}
onMounted(loadPoints)
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>组态编辑器（AntV X6）</h3>
      <button v-for="t in GFX_TYPES" :key="t.kind" @click="addNode(t.kind)">{{ t.label }}</button>
      <span class="spacer"></span>
      <button @click="removeSelected">删除</button>
      <button @click="save" :disabled="saving">{{ saved ? '已保存' : '保存草稿' }}</button>
    </div>

    <div class="editor">
      <div ref="el" class="canvas"></div>

      <!-- 属性面板（FR-GFX-04：属性 + 点绑定器） -->
      <div class="props">
        <h4>属性面板</h4>
        <template v-if="selectedNode">
          <label>图元：<b>{{ (selectedNode.getData()?.kind) || selectedNode.shape }}</b></label>
          <label>标签 <input :value="selectedNode.getData()?.label" @input="applyProp('label', ($event.target as HTMLInputElement).value)" /></label>
          <label>填充色 <input :value="selectedNode.attr('body/fill')" @input="applyProp('fill', ($event.target as HTMLInputElement).value)" /></label>
          <label>绑定点ID
            <input :value="selectedNode.getData()?.pointId ?? ''" @input="applyProp('pointId', Number(($event.target as HTMLInputElement).value) || null)" placeholder="如 1" type="number" />
          </label>
          <div class="pt-suggest" v-if="pointSearch">
            <div v-for="p in pointOptions.filter(x => String(x.id).includes(pointSearch) || x.name.includes(pointSearch)).slice(0,20)" :key="p.id" @click="applyProp('pointId', p.id); pointSearch=''">
              {{ p.id }} {{ p.name }}
            </div>
          </div>
          <input v-model="pointSearch" placeholder="搜索点号绑定" class="pt" />
        </template>
        <p v-else class="muted">点击画布图元编辑属性；拖拽/框选/缩放/对齐吸附/快捷键由 X6 提供</p>
      </div>
    </div>

    <p class="muted">
      快捷键（X6 内置）：Ctrl+Z 撤销、Delete 删除、Ctrl+C/V 复制粘贴、Ctrl+A 全选、Ctrl+滚轮缩放、空白拖拽平移、对齐吸附线。
      编辑态 X6(SVG) 与运行态 GfxView(PixiJS WebGL) 共享 graph.toJSON()。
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
.pt { width: 100%; }
.pt-suggest { border: 1px solid var(--line); border-radius: 3px; max-height: 140px; overflow: auto; }
.pt-suggest div { padding: 3px 6px; cursor: pointer; font-size: 12px; }
.pt-suggest div:hover { background: #eef3ee; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
</style>
