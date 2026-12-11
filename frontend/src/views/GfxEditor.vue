<script setup lang="ts">
// 组态图形编辑器（FR-GFX-04）：SVG 画布 + 图元增删拖拽 + 属性面板 + 点绑定 + 撤销重做（≥50 步）+ 保存/发布。
// 编辑与运行共享同一份 GfxScreen JSON；运行态由 GfxView（PixiJS WebGL）渲染。
import { ref, computed } from 'vue'
import type { GfxScreen, GfxElement, GfxType } from '../types'
import { http } from '../api/http'

// 初始画面（空画布，含两个示例图元）
const screen = ref<GfxScreen>({
  version: 1,
  name: '过程概览',
  width: 800,
  height: 520,
  elements: [
    { id: 'e1', type: 'rect', x: 90, y: 90, w: 140, h: 220, label: 'T-101 液位罐', fill: '#eef3ee', stroke: '#5c5c5c' },
    { id: 'e2', type: 'circle', x: 300, y: 160, w: 46, h: 46, label: 'P-201 进料泵', fill: '#b0b0b0' },
  ],
})

const selectedId = ref<string | null>(null)
const selected = computed(() => screen.value.elements.find((e) => e.id === selectedId.value) || null)

// ---- 撤销/重做（FR-UX-05：≥50 步，命令栈保存快照）----
const undoStack = ref<GfxScreen[]>([])
const redoStack = ref<GfxScreen[]>([])
const MAX_HISTORY = 50

function snapshot() {
  undoStack.value.push(JSON.parse(JSON.stringify(screen.value)))
  if (undoStack.value.length > MAX_HISTORY) undoStack.value.shift()
  redoStack.value = []
}
function undo() {
  const prev = undoStack.value.pop()
  if (!prev) return
  redoStack.value.push(JSON.parse(JSON.stringify(screen.value)))
  screen.value = prev
  selectedId.value = null
}
function redo() {
  const next = redoStack.value.pop()
  if (!next) return
  undoStack.value.push(JSON.parse(JSON.stringify(screen.value)))
  screen.value = next
}

// ---- 图元增删 ----
const PALETTE: { type: GfxType; label: string }[] = [
  { type: 'rect', label: '矩形/罐' },
  { type: 'circle', label: '圆/泵' },
  { type: 'text', label: '文本' },
  { type: 'value', label: '数值' },
  { type: 'bar', label: '棒图' },
  { type: 'lamp', label: '指示灯' },
  { type: 'pipe', label: '管道' },
]
let seq = 3
function addElement(type: GfxType) {
  snapshot()
  const e: GfxElement = { id: 'e' + seq++, type, x: 200, y: 120, w: 100, h: 60, label: '新图元', fill: '#dbe7f5' }
  if (type === 'circle') { e.w = 40; e.h = 40 }
  if (type === 'pipe') { e.w = 120; e.h = 6 }
  screen.value.elements.push(e)
  selectedId.value = e.id
}
function removeSelected() {
  if (!selectedId.value) return
  snapshot()
  screen.value.elements = screen.value.elements.filter((e) => e.id !== selectedId.value)
  selectedId.value = null
}

// ---- 拖拽移动（mousedown → mousemove → mouseup）----
const dragging = ref<string | null>(null)
const dragStart = ref({ x: 0, y: 0, ex: 0, ey: 0 })

function onDragStart(e: MouseEvent, el: GfxElement) {
  if (el.locked) return
  selectedId.value = el.id
  dragging.value = el.id
  dragStart.value = { x: e.clientX, y: e.clientY, ex: el.x, ey: el.y }
}
function onDragMove(e: MouseEvent) {
  if (!dragging.value) return
  const el = screen.value.elements.find((x) => x.id === dragging.value)
  if (!el) return
  el.x = dragStart.value.ex + (e.clientX - dragStart.value.x)
  el.y = dragStart.value.ey + (e.clientY - dragStart.value.y)
}
function onDragEnd() {
  if (dragging.value) { snapshot(); dragging.value = null }
}

// ---- 渲染（SVG）----
function renderElement(e: GfxElement) {
  const sel = e.id === selectedId.value
  const common = { 'stroke-width': sel ? 3 : 1.5, 'stroke': sel ? '#b3261e' : (e.stroke || '#5c5c5c') }
  switch (e.type) {
    case 'rect': return { tag: 'rect', attrs: { x: e.x, y: e.y, width: e.w, height: e.h, fill: e.fill || '#eee', ...common } }
    case 'circle': return { tag: 'circle', attrs: { cx: e.x + e.w / 2, cy: e.y + e.h / 2, r: e.w / 2, fill: e.fill || '#b0b0b0', ...common } }
    case 'bar': return { tag: 'rect', attrs: { x: e.x, y: e.y, width: e.w, height: e.h, fill: e.fill || '#2f6fb3', ...common } }
    case 'lamp': return { tag: 'circle', attrs: { cx: e.x + e.w / 2, cy: e.y + e.h / 2, r: e.w / 2, fill: e.fill || '#d33', ...common } }
    case 'pipe': return { tag: 'rect', attrs: { x: e.x, y: e.y, width: e.w, height: e.h, fill: e.fill || '#9a9a9a' } }
    case 'text':
    case 'value':
      return { tag: 'text', attrs: { x: e.x, y: e.y + 16, fill: e.fill || '#333', 'font-size': 14 }, text: e.label || (e.type === 'value' ? '0.00' : '文本') }
  }
}

// ---- 保存/发布（FR-ENG-05：编辑 → 保存草稿 → 发布）----
const saved = ref(false)
const saving = ref(false)
async function save() {
  // 保存草稿到后端（gfx_screen 表，按 name upsert 版本+1；FR-CFG-01）
  saving.value = true
  try {
    await http.gfxSave(screen.value.name, JSON.stringify(screen.value))
    saved.value = true
  } catch (e) {
    console.error(e)
  } finally {
    saving.value = false
  }
}
function publish() {
  save()
  // 发布：生产经 publish.ps1 生成签名发布包（FR-ENG-02）；此处保存草稿供发布流程打包
}
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>组态图形编辑器</h3>
      <button v-for="p in PALETTE" :key="p.type" @click="addElement(p.type)">{{ p.label }}</button>
      <span class="spacer"></span>
      <button @click="undo" :disabled="!undoStack.length">撤销</button>
      <button @click="redo" :disabled="!redoStack.length">重做</button>
      <button @click="removeSelected" :disabled="!selectedId">删除</button>
      <button @click="save">{{ saved ? '已保存' : '保存草稿' }}</button>
      <button @click="publish">发布</button>
    </div>

    <div class="editor">
      <!-- SVG 画布 -->
      <svg
        :width="screen.width" :height="screen.height" class="canvas"
        @mousemove="onDragMove" @mouseup="onDragEnd" @mouseleave="onDragEnd"
      >
        <rect x="0" y="0" :width="screen.width" :height="screen.height" fill="#f8f6f0" />
        <template v-for="e in screen.elements" :key="e.id">
          <g
            @mousedown="onDragStart($event, e)"
            @click="selectedId = e.id"
            :class="{ sel: e.id === selectedId }"
            style="cursor: move"
          >
            <component
              v-if="renderElement(e).tag === 'rect' || renderElement(e).tag === 'circle'"
              :is="renderElement(e).tag"
              v-bind="renderElement(e).attrs"
            />
            <text v-else v-bind="renderElement(e).attrs">{{ renderElement(e).text }}</text>
          </g>
        </template>
      </svg>

      <!-- 属性面板（FR-GFX-04 属性面板 + 点绑定器） -->
      <div class="props">
        <h4>属性面板</h4>
        <template v-if="selected">
          <label>类型：<b>{{ selected.type }}</b></label>
          <label>X <input v-model.number="selected.x" type="number" /></label>
          <label>Y <input v-model.number="selected.y" type="number" /></label>
          <label>宽 <input v-model.number="selected.w" type="number" /></label>
          <label>高 <input v-model.number="selected.h" type="number" /></label>
          <label>标签 <input v-model="selected.label" /></label>
          <label>填充色 <input v-model="selected.fill" /></label>
          <label>绑定点ID <input v-model.number="selected.pointId" type="number" placeholder="如 1" /></label>
          <label><input v-model="selected.locked" type="checkbox" /> 锁定</label>
        </template>
        <p v-else class="muted">点击画布图元以编辑属性</p>
      </div>
    </div>

    <p class="muted">
      FR-GFX-04：图元增删/拖拽/属性编辑/点绑定/撤销重做（≤50 步）；对齐/吸附/多选/图层/差异在后续补齐。
      编辑与运行（GfxView）共享同一份 JSON 结构。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; margin-bottom: 8px; }
.toolbar h3 { margin-right: 8px; }
.spacer { flex: 1; }
.editor { display: flex; gap: 12px; }
.canvas { border: 1px solid var(--line); flex-shrink: 0; }
.props { border: 1px solid var(--line); border-radius: 4px; padding: 12px; width: 220px; display: flex; flex-direction: column; gap: 6px; }
.props label { display: flex; align-items: center; gap: 6px; font-size: 13px; }
.props input { flex: 1; padding: 3px 6px; border: 1px solid var(--line); border-radius: 3px; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
button:disabled { opacity: .4; }
</style>
