<script setup lang="ts">
import { onMounted, computed } from 'vue'
import { useAlarms } from '../stores/alarms'
import AlarmList from '../components/AlarmList.vue'
import { http } from '../api/http'

const alarms = useAlarms()

async function refresh() {
  try {
    const r = await http.alarms()
    // 生产：将 r.alarms 映射为 AlarmSummary[] 后 upsert
    void r
  } catch (e) { console.error(e) }
}

onMounted(refresh)

const unackHighOnly = computed(() => alarms.unackHigh)
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>报警列表</h3>
      <button @click="refresh">刷新</button>
      <label><input type="checkbox" /> 只看未确认高优先级</label>
    </div>
    <AlarmList :alarms="alarms.byPriority" @refresh="refresh" />
    <p class="muted">
      键盘：Enter 确认选中，S 搁置（FR-HMI-10）。颜色非唯一编码，同时有文本与图标（FR-ALARM-10）。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; }
.toolbar h3 { margin-right: auto; }
</style>
