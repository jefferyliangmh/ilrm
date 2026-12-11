import { defineStore } from 'pinia'
import { ref, computed } from 'vue'
import type { AlarmSummary } from '../types'

// 报警列表（窗口虚拟化由 AlarmList 组件承担；FR-HMI-05）。
export const useAlarms = defineStore('alarms', () => {
  const items = ref<AlarmSummary[]>([])

  const active = computed(() => items.value.filter((a) => a.active))
  const unackHigh = computed(() => active.value.filter((a) => a.ackRequired && a.priority <= 2))
  const byPriority = computed(() =>
    [...active.value].sort((a, b) => a.priority - b.priority),
  )

  function upsert(alarms: AlarmSummary[]) {
    for (const a of alarms) {
      const i = items.value.findIndex((x) => x.id === a.id)
      if (i >= 0) items.value[i] = a
      else items.value.push(a)
    }
  }

  // 全量替换（/api/alarms 返回当前活跃报警全量，已闭环的报警应移除）
  function replace(alarms: AlarmSummary[]) {
    items.value = alarms
  }

  return { items, active, unackHigh, byPriority, upsert, replace }
})
