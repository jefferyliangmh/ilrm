<script setup lang="ts">
// 趋势/历史视图：多 Y 轴 + 模拟量/数字量同屏；实时跟随 + 历史查询回放。
import { onMounted, onBeforeUnmount, ref, computed } from 'vue'
import TrendChart from '../components/TrendChart.vue'
import { usePoints } from '../stores/points'
import { http } from '../api/http'
import type { SeriesDef, HistoryRow } from '../types'

const points = usePoints()
const chart = ref<InstanceType<typeof TrendChart>>()

// 系列定义：两条模拟量（各占一轴）+ 一条数字量（共享一轴）
const series: SeriesDef[] = [
  { id: '1', label: 'p0001', color: '#b3261e', kind: 'analog', axisId: 'a1' },
  { id: '2', label: 'p0002', color: '#1d5fa8', kind: 'analog', axisId: 'a2' },
  { id: '5', label: 'p0005', color: '#3c6e47', kind: 'digital', axisId: 'd' },
]

const replaying = ref(false)       // 回放中（FR-HMI-07）
const following = ref(true)        // 实时跟随
const lookbackMin = ref(5)         // 历史查询回看窗口（分钟）

let timer: ReturnType<typeof setInterval> | null = null
let lastAppendedTs = 0

// 从扁平缓冲取某系列当前值
function valueOf(s: SeriesDef): number | null {
  return points.getValue(Number(s.id))
}

// 当前快照时间戳（各点同一步相同，取 p0001 的源时间）
const snapshotTs = computed(() => (points.hasPoint[1] ? points.sourceTsMs[1] * 1e6 : 0))

onMounted(() => {
  points.start()
  // 实时：1 Hz 追加对齐行（三点同时间戳），去重
  timer = setInterval(() => {
    if (replaying.value) return
    const t = snapshotTs.value
    if (!t || t === lastAppendedTs) return
    lastAppendedTs = t
    chart.value?.append(t / 1e6, series.map((s) => valueOf(s)))
  }, 1000)
})

onBeforeUnmount(() => { if (timer) clearInterval(timer) })

// 查询历史（回放模式）
async function queryHistory() {
  const now = snapshotTs.value || Date.now() * 1e6
  const from = now - lookbackMin.value * 60 * 1e9
  const r = await http.history(series.map((s) => Number(s.id)), from, now)
  const rows: HistoryRow[] = r.rows.map((row) => ({ t: row.t, values: row.v }))
  chart.value?.load(rows)
  replaying.value = true
  following.value = false
}

// 恢复实时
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
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>趋势 / 历史</h3>
      <span class="legend">
        <span v-for="s in series" :key="s.id" class="lg" :style="{ color: s.color }">
          <span class="dot" :style="{ background: s.color }"></span>{{ s.label }}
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
      <button v-if="replaying" @click="resumeLive">恢复实时</button>
      <button v-else @click="toggleFollow">{{ following ? '暂停跟随' : '跟随' }}</button>
      <span v-if="replaying" class="replay-badge">回放中</span>
    </div>
    <TrendChart ref="chart" :series="series" :window-sec="60" :height="380" />
    <p class="muted">
      左/右多 Y 轴：温度、压力各一轴，数字量（进料泵）独立 0/1 轴；滚轮缩放、拖拽平移；回放时实时订阅暂停（FR-HMI-07）。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; }
.toolbar h3 { margin-right: 4px; }
.spacer { flex: 1; }
.legend { display: flex; gap: 12px; font-size: 13px; }
.lg { display: inline-flex; align-items: center; gap: 4px; color: var(--ink); }
.dot { width: 10px; height: 10px; border-radius: 2px; display: inline-block; }
.replay-badge { color: var(--alarm-p1); font-weight: 600; font-size: 13px; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
select { padding: 3px 6px; }
</style>
