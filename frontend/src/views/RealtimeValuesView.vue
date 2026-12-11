<script setup lang="ts">
// 实时值表格：扁平缓冲 + 窗口虚拟化，全量展示（可扩展 10k 点，FR-HMI-05）。
import { ref, computed, onMounted } from 'vue'
import { usePoints, MAX_POINTS } from '../stores/points'
import { http, type StatsResponse } from '../api/http'

const points = usePoints()
onMounted(() => points.start())

// 点统计（选中点：当日最大/最小+时刻、报警次数）
const selectedId = ref<number | null>(null)
const stats = ref<StatsResponse | null>(null)

function select(id: number) {
  selectedId.value = id
  const now = Date.now() * 1e6
  const from = now - 24 * 3600 * 1e9
  http.stats(id, from, now).then((s) => { stats.value = s }).catch(() => { stats.value = null })
}

// 依赖 version（shallowRef）触发一次重算；遍历扁平缓冲收集已有点
const pointIds = computed(() => {
  void points.version // 建立依赖（批量更新一次触发）
  const ids: number[] = []
  for (let id = 1; id <= MAX_POINTS; id++) {
    if (points.hasPoint[id]) ids.push(id)
  }
  return ids
})

// 窗口虚拟化
const ROW_H = 30
const wrap = ref<HTMLDivElement>()
const scrollTop = ref(0)
const viewport = ref(400)
const start = computed(() => Math.floor(scrollTop.value / ROW_H))
const visible = computed(() =>
  pointIds.value.slice(start.value, start.value + Math.ceil(viewport.value / ROW_H) + 4),
)

function onScroll() {
  if (wrap.value) {
    scrollTop.value = wrap.value.scrollTop
    viewport.value = wrap.value.clientHeight
  }
}
</script>

<template>
  <div class="panel">
    <div class="head">
      <h3>实时值（全部 {{ points.pointCount }} 点）</h3>
      <span class="muted">数据停滞 {{ (points.staleMs / 1000).toFixed(1) }} s</span>
    </div>
    <div v-if="selectedId !== null" class="stats-bar">
      <template v-if="stats">
        <strong>点 {{ stats.point }} 统计（近 24h）：</strong>
        <span>最大 <b>{{ stats.max !== null ? stats.max.toFixed(3) : '—' }}</b> @ {{ new Date(stats.maxT).toLocaleTimeString() }}</span>
        <span>最小 <b>{{ stats.min !== null ? stats.min.toFixed(3) : '—' }}</b> @ {{ new Date(stats.minT).toLocaleTimeString() }}</span>
        <span>当日报警 <b>{{ stats.alarmCount }}</b> 次</span>
      </template>
      <span v-else class="muted">统计加载中…</span>
    </div>
    <div ref="wrap" class="tbl" @scroll="onScroll">
      <div class="thead">
        <span>点ID</span><span>名称</span><span>值</span><span>质量</span><span>源时间</span>
      </div>
      <div class="spacer" :style="{ height: pointIds.length * ROW_H + 'px' }">
        <div
          v-for="(id, i) in visible"
          :key="id"
          class="row"
          :class="{ sel: id === selectedId }"
          :style="{ top: (start + i) * ROW_H + 'px', height: ROW_H + 'px' }"
          @click="select(id)"
        >
          <span>{{ id }}</span>
          <span class="mono">{{ points.nameOf(id) }}</span>
          <span class="num">{{ points.formatValue(id) }}<span v-if="points.getUnit(id)" class="unit"> {{ points.getUnit(id) }}</span></span>
          <span :class="'q-' + points.getQualityName(id).toLowerCase()">{{ points.getQualityName(id) }}</span>
          <span class="muted">{{ points.timeOf(id) }}</span>
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.head { display: flex; align-items: center; gap: 12px; }
.head h3 { margin-right: auto; }
.stats-bar { display: flex; gap: 16px; align-items: center; padding: 6px 8px; background: #f3ede3; border: 1px solid var(--line); border-radius: 4px; margin-bottom: 6px; font-size: 13px; }
.row.sel { background: #e8f0e8; }
.row { cursor: pointer; }
/* 主显示区随页面扩展：panel 占满可用高度，表格 flex 吸附页面最低端 */
.panel { display: flex; flex-direction: column; height: 100%; min-height: 0; }
.tbl { flex: 1; min-height: 0; overflow: auto; border: 1px solid var(--line); font-size: 13px; }
.thead, .row { display: grid; grid-template-columns: 70px 90px 1fr 90px 100px; align-items: center; }
.thead { position: sticky; top: 0; background: #efe9df; font-weight: 600; z-index: 1; padding: 4px 8px; }
.spacer { position: relative; }
.row { position: absolute; left: 0; right: 0; padding: 0 8px; border-bottom: 1px solid var(--line); }
.num, .mono { font-variant-numeric: tabular-nums; }
.num { text-align: right; font-weight: 600; }
.unit { font-weight: 400; color: var(--muted); font-size: 12px; }
.q-good { color: var(--ok); }
.q-uncertain { color: var(--warn); }
.q-bad { color: var(--alarm-p1); }
</style>
