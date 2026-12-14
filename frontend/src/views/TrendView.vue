<script setup lang="ts">
// 趋势/历史工作台（FR-TREND）：多 Y 轴 + 模拟量/数字量同屏 + 点号选取器（搜索/责任区/键盘）+ 笔增删 + 实时跟随/历史回放。
import { onMounted, onBeforeUnmount, ref, computed } from 'vue'
import TrendChart from '../components/TrendChart.vue'
import { usePoints } from '../stores/points'
import { http } from '../api/http'
import type { SeriesDef, HistoryRow, PointMeta } from '../types'

const points = usePoints()
const chart = ref<InstanceType<typeof TrendChart>>()

// 调色板（笔颜色循环分配）
const PALETTE = ['#b3261e', '#1d5fa8', '#3c6e47', '#7a5c00', '#8c4ec2', '#00767a', '#d05a00', '#5c6bc0']

// 系列（笔）——响应式，可经点号选取器增删（FR-TREND-06）
const series = ref<SeriesDef[]>([
  { id: '1', label: 'p0001', color: PALETTE[0], kind: 'analog', axisId: 'a1' },
  { id: '2', label: 'p0002', color: PALETTE[1], kind: 'analog', axisId: 'a2' },
  { id: '5', label: 'p0005', color: PALETTE[2], kind: 'digital', axisId: 'd' },
])

// ---- 点号选取器（FR-TREND-05）----
const allPoints = ref<PointMeta[]>([])
const search = ref('')
const showPicker = ref(false)
const selectedIdx = ref(0)

// 搜索过滤：按点名（p0001）或点号（1/0001）匹配
const filtered = computed(() => {
  const q = search.value.trim().toLowerCase()
  const list = allPoints.value.filter((p) => {
    if (!q) return true
    return p.name.toLowerCase().includes(q) || String(p.id).includes(q)
  })
  return list.slice(0, 50) // 最多显示 50 条（窗口虚拟化的简化）
})

// 加入笔（去重；FR-TREND-06 笔上限 16）
function addPoint(p: PointMeta) {
  if (series.value.length >= 16) return
  if (series.value.some((s) => s.id === String(p.id))) return
  const color = PALETTE[series.value.length % PALETTE.length]
  const isDigital = p.type === 'digital'
  series.value.push({
    id: String(p.id),
    label: p.name + (p.unit ? ` (${p.unit})` : ''),
    color,
    kind: isDigital ? 'digital' : 'analog',
    axisId: isDigital ? 'd' : 'a' + p.id,  // 数字量共享 0/1 轴；模拟量各占一轴（FR-TREND-02）
  })
  search.value = ''
  showPicker.value = false
}

// 移除笔（至少保留 1 支）
function removePoint(id: string) {
  if (series.value.length <= 1) return
  series.value = series.value.filter((s) => s.id !== id)
}

// 键盘：↑↓ 选择，Enter 加入，Esc 关闭（FR-TREND-05/FR-HMI-10）
function onPickerKey(e: KeyboardEvent) {
  if (!showPicker.value) return
  if (e.key === 'ArrowDown') { selectedIdx.value = Math.min(selectedIdx.value + 1, filtered.value.length - 1); e.preventDefault() }
  else if (e.key === 'ArrowUp') { selectedIdx.value = Math.max(selectedIdx.value - 1, 0); e.preventDefault() }
  else if (e.key === 'Enter' && filtered.value[selectedIdx.value]) { addPoint(filtered.value[selectedIdx.value]) }
  else if (e.key === 'Escape') showPicker.value = false
}

const replaying = ref(false)
const following = ref(true)
const lookbackMin = ref(5)

let timer: ReturnType<typeof setInterval> | null = null
let lastAppendedTs = 0

function valueOf(s: SeriesDef): number | null {
  return points.getValue(Number(s.id))
}
const snapshotTs = computed(() => (points.hasPoint[1] ? points.sourceTsMs[1] * 1e6 : 0))

onMounted(() => {
  points.start()
  // 加载点表（点号选取器数据源）
  http.points().then((r) => { allPoints.value = r.points }).catch(() => {})
  timer = setInterval(() => {
    if (replaying.value) return
    const t = snapshotTs.value
    if (!t || t === lastAppendedTs) return
    lastAppendedTs = t
    chart.value?.append(t / 1e6, series.value.map((s) => valueOf(s)))
  }, 1000)
})

onBeforeUnmount(() => { if (timer) clearInterval(timer) })

async function queryHistory() {
  const now = snapshotTs.value || Date.now() * 1e6
  const from = now - lookbackMin.value * 60 * 1e9
  const r = await http.history(series.value.map((s) => Number(s.id)), from, now)
  const rows: HistoryRow[] = r.rows.map((row) => ({ t: row.t, values: row.v }))
  chart.value?.load(rows)
  replaying.value = true
  following.value = false
}

function resumeLive() {
  lastAppendedTs = 0
  replaying.value = false
  following.value = true
  chart.value?.reset()
}

function toggleFollow() {
  if (following.value) { chart.value?.pause(); following.value = false }
  else { chart.value?.resume(); following.value = true }
}

// 导出 CSV（FR-TREND-12）：含时间戳/各笔值/质量，UTF-8 BOM 便于 Excel
async function exportCsv() {
  try {
    const now = snapshotTs.value || Date.now() * 1e6
    const from = now - lookbackMin.value * 60 * 1e9
    const r = await http.history(series.value.map((s) => Number(s.id)), from, now)
    // 按时间戳归并
    const byTs = new Map<number, Record<string, string>>()
    for (const row of r.rows) {
      let rec = byTs.get(row.t)
      if (!rec) { rec = {}; byTs.set(row.t, rec) }
      for (let i = 0; i < series.value.length; i++) {
        const s = series.value[i]
        const v = row.v[i]
        rec[s.id] = v == null ? '' : String(v)
      }
    }
    let csv = '\uFEFFtimestamp'
    for (const s of series.value) csv += ',' + s.label
    csv += '\n'
    const tsSorted = [...byTs.keys()].sort((a, b) => a - b)
    for (const t of tsSorted) {
      const rec = byTs.get(t)!
      csv += new Date(t / 1e6).toISOString()
      for (const s of series.value) csv += ',' + (rec[s.id] ?? '')
      csv += '\n'
    }
    const blob = new Blob([csv], { type: 'text/csv;charset=utf-8' })
    const url = URL.createObjectURL(blob)
    const a = document.createElement('a')
    a.href = url; a.download = 'trend-' + Date.now() + '.csv'; a.click()
    URL.revokeObjectURL(url)
  } catch (e) { console.error(e) }
}
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>趋势 / 历史</h3>
      <!-- 点号选取器（FR-TREND-05） -->
      <div class="picker">
        <input
          v-model="search"
          placeholder="搜索点号加入（p0001 或 1）"
          @focus="showPicker = true"
          @keydown="onPickerKey"
        />
        <div v-if="showPicker" class="picker-list">
          <div
            v-for="(p, i) in filtered"
            :key="p.id"
            class="picker-item"
            :class="{ sel: i === selectedIdx }"
            @mousedown.prevent="addPoint(p)"
            @mouseenter="selectedIdx = i"
          >
            <span>{{ p.name }}</span>
            <span class="muted">{{ p.unit || p.type }}</span>
          </div>
          <div v-if="!filtered.length" class="muted pad">无匹配点</div>
        </div>
      </div>
      <!-- 笔列表（可移除） -->
      <span class="legend">
        <span v-for="s in series" :key="s.id" class="lg" :style="{ color: s.color }">
          <span class="dot" :style="{ background: s.color }"></span>{{ s.label }}
          <button v-if="series.length > 1" class="x" title="移除" @click="removePoint(s.id)">×</button>
        </span>
      </span>
      <span class="spacer"></span>
      <label>
        回看
        <select v-model.number="lookbackMin">
          <option :value="1">1 分钟</option>
          <option :value="5">5 分钟</option>
          <option :value="10">10 分钟</option>
          <option :value="30">30 分钟</option>
        </select>
      </label>
      <button @click="queryHistory">查询历史</button>
      <button @click="exportCsv">导出 CSV</button>
      <button @click="chart?.exportPng()">导出 PNG</button>
      <button v-if="replaying" @click="resumeLive">恢复实时</button>
      <button v-else @click="toggleFollow">{{ following ? '暂停跟随' : '跟随' }}</button>
      <span v-if="replaying" class="replay-badge">回放中</span>
    </div>
    <TrendChart ref="chart" :series="series" :window-sec="60" :height="380" />
    <p class="muted">
      点号选取：搜索框输入点号/点名 → ↑↓ 选择 → Enter 加入；笔上 × 移除；滚轮缩放、拖拽平移；回放时实时订阅暂停（FR-HMI-07）。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; position: relative; }
.toolbar h3 { margin-right: 4px; }
.spacer { flex: 1; }
.legend { display: flex; gap: 10px; font-size: 12px; flex-wrap: wrap; }
.lg { display: inline-flex; align-items: center; gap: 4px; color: var(--ink); }
.dot { width: 10px; height: 10px; border-radius: 2px; display: inline-block; }
.x { border: none; background: none; color: #888; cursor: pointer; padding: 0 2px; font-size: 14px; }
.x:hover { color: var(--alarm-p1); }
.picker { position: relative; }
.picker input { padding: 4px 8px; border: 1px solid var(--line); border-radius: 4px; width: 180px; }
.picker-list {
  position: absolute; top: 100%; left: 0; z-index: 10; margin-top: 2px;
  background: var(--panel); border: 1px solid var(--line); border-radius: 4px;
  max-height: 280px; overflow: auto; width: 240px; box-shadow: 0 4px 12px rgba(0,0,0,.12);
}
.picker-item { padding: 4px 8px; display: flex; justify-content: space-between; cursor: pointer; font-size: 13px; }
.picker-item.sel { background: #eef3ee; }
.pad { padding: 8px; }
.replay-badge { color: var(--alarm-p1); font-weight: 600; font-size: 13px; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
select { padding: 3px 6px; }
</style>
