<script setup lang="ts">
import { onMounted, computed } from 'vue'
import { usePoints, MAX_POINTS } from '../stores/points'
import { useAlarms } from '../stores/alarms'
import TrendChart from '../components/TrendChart.vue'

const points = usePoints()
const alarms = useAlarms()

onMounted(() => points.start())

// 前 6 个已有点（扁平缓冲）
const firstPoints = computed(() => {
  void points.version
  const ids: number[] = []
  for (let id = 1; id <= MAX_POINTS && ids.length < 6; id++) {
    if (points.hasPoint[id]) ids.push(id)
  }
  return ids
})

const unackHigh = computed(() => alarms.unackHigh.length)
</script>

<template>
  <div class="grid">
    <div class="panel">
      <h3>关键过程值</h3>
      <div class="grid cols-2">
        <div v-for="id in firstPoints" :key="id" class="card">
          <div class="name">{{ points.nameOf(id) }}</div>
          <div class="num">
            <span :class="'q-' + points.getQualityName(id).toLowerCase()">{{ points.formatValue(id) }}</span>
            <span v-if="points.getUnit(id)" class="unit">{{ points.getUnit(id) }}</span>
          </div>
          <div class="meta">{{ points.getQualityName(id) }} · {{ points.timeOf(id) }}</div>
        </div>
        <div v-if="firstPoints.length === 0" class="muted">等待实时数据…</div>
      </div>
    </div>

    <div class="panel">
      <h3>报警汇总</h3>
      <p>未确认高优先级：<strong>{{ unackHigh }}</strong></p>
      <p class="muted">活动报警 {{ alarms.active.length }} 条（详情见“报警”页）</p>
    </div>

    <div class="panel">
      <h3>趋势</h3>
      <TrendChart :series="[{ id: '1', label: 'p0001', color: '#8c3a2f' }]" />
    </div>
  </div>
</template>

<style scoped>
.card { border: 1px solid var(--line); padding: 8px 10px; border-radius: 4px; }
.name { color: var(--muted); font-size: 12px; }
.num { font-size: 22px; font-weight: 600; }
.unit { font-size: 13px; font-weight: 400; color: var(--muted); margin-left: 4px; }
.meta { font-size: 12px; color: var(--muted); }
</style>
