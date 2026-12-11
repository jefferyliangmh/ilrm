<script setup lang="ts">
import { onMounted, computed, ref } from 'vue'
import { useAlarms } from '../stores/alarms'
import AlarmList from '../components/AlarmList.vue'
import { http } from '../api/http'
import type { AlarmSummary } from '../types'

const alarms = useAlarms()
const onlyUnackHigh = ref(false)   // FR-ALARM-06：只看未确认高优先级固定入口

// 活跃态（后端 /api/alarms 已过滤，这里再推导 active/ackRequired）
const ACTIVE = new Set(['UNACK', 'ACKED', 'SHELVED', 'RTNUN'])

async function refresh() {
  try {
    const r = await http.alarms()
    // 后端 AlarmDto → 前端 AlarmSummary（name 由 pointId 推导，active/ackRequired 由 state 推导）
    const mapped: AlarmSummary[] = r.alarms.map((a) => ({
      id: a.id,
      pointId: a.pointId,
      name: 'p' + String(a.pointId).padStart(4, '0'),
      kind: a.kind,
      priority: (a.priority as 1 | 2 | 3 | 4) || 4,
      state: a.state as AlarmSummary['state'],
      active: ACTIVE.has(a.state),
      ackRequired: a.state === 'UNACK' || a.state === 'RTNUN',
      occurredAtNs: a.occurredAtNs,
    }))
    alarms.replace(mapped)   // 全量替换（已闭环的报警移除）
  } catch (e) { console.error(e) }
}

onMounted(refresh)

// 洪水过滤：只看未确认且高优先级（priority ≤ 2）
const visibleAlarms = computed(() =>
  onlyUnackHigh.value ? alarms.byPriority.filter((a) => a.ackRequired && a.priority <= 2) : alarms.byPriority,
)
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>报警列表</h3>
      <button @click="refresh">刷新</button>
      <label><input v-model="onlyUnackHigh" type="checkbox" /> 只看未确认高优先级</label>
      <span class="muted">{{ visibleAlarms.length }} 条</span>
    </div>
    <AlarmList :alarms="visibleAlarms" @refresh="refresh" />
    <p class="muted">
      键盘：Enter 确认选中，S 搁置（FR-HMI-10）。颜色非唯一编码，同时有文本与图标（FR-ALARM-10）。
      确认/搁置需先在「审计」页输入 OIDC 令牌。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; }
.toolbar h3 { margin-right: auto; }
</style>
