<script setup lang="ts">
import { onMounted, ref } from 'vue'
import { http } from '../api/http'

// 系统自监控（FR-OBS-01）：与过程报警责任区分开，避免互相淹没。
const health = ref<{ status?: string }>({})
const metrics = [
  { key: '每会话到达率', v: '—' },
  { key: '队列深度', v: '—' },
  { key: '丢弃数', v: '—' },
  { key: '补传积压', v: '—' },
  { key: '磁盘剩余', v: '—' },
  { key: '证书到期剩余天数', v: '—' },
  { key: '时间偏差', v: '—' },
  { key: '历史写入延迟', v: '—' },
  { key: 'WebSocket 客户端数', v: '—' },
  { key: '进程重启次数', v: '—' },
]

onMounted(async () => {
  try { health.value = await http.health() } catch (e) { console.error(e) }
})
</script>

<template>
  <div class="grid cols-2">
    <div class="panel">
      <h3>服务健康</h3>
      <p>rt-gateway：<strong>{{ health.status ?? '未知' }}</strong></p>
      <p class="muted">遥测经 OTLP 导出（OpenTelemetry），此处为网关内探针的只读视图。</p>
    </div>
    <div class="panel">
      <h3>自监控指标</h3>
      <table>
        <thead><tr><th>指标</th><th>值</th></tr></thead>
        <tbody>
          <tr v-for="m in metrics" :key="m.key"><td>{{ m.key }}</td><td>{{ m.v }}</td></tr>
        </tbody>
      </table>
    </div>
  </div>
</template>
