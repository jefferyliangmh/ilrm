<script setup lang="ts">
// 运维台（FR-OPS）：展示自监控指标（FR-OBS-01）+ 中间件服务状态。
// 数据源 /api/ops：网关健康、证书剩余、实时点数、WebSocket 客户端、审计/报警计数、中间件端口状态。
import { onMounted, ref } from 'vue'
import { http } from '../api/http'
import type { OpsResponse } from '../api/http'

const ops = ref<OpsResponse | null>(null)
const error = ref('')

async function refresh() {
  error.value = ''
  try {
    ops.value = await http.ops()
  } catch (e) {
    error.value = '加载失败：' + (e as Error).message
  }
}

// 一键诊断包（FR-OPS-04）：导出当前指标/服务/版本为 JSON 文件
function downloadDiag() {
  if (!ops.value) return
  const blob = new Blob([JSON.stringify(ops.value, null, 2)], { type: 'application/json' })
  const url = URL.createObjectURL(blob)
  const a = document.createElement('a')
  a.href = url
  a.download = 'ilrm-diagnose-' + Date.now() + '.json'
  a.click()
  URL.revokeObjectURL(url)
}

onMounted(refresh)
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>运维台</h3>
      <button @click="refresh">刷新</button>
      <button @click="downloadDiag" :disabled="!ops">下载诊断包</button>
    </div>
    <p v-if="error" class="err">{{ error }}</p>

    <div v-if="ops" class="grid cols-2">
      <!-- 核心指标（FR-OBS-01） -->
      <div class="panel">
        <h4>系统指标</h4>
        <table class="kv">
          <tr><td>网关状态</td><td><span :class="ops.gateway === 'ok' ? 'up' : 'down'">{{ ops.gateway }}</span></td></tr>
          <tr><td>发布包版本</td><td>{{ ops.version }}</td></tr>
          <tr><td>实时点数</td><td>{{ ops.points }}</td></tr>
          <tr><td>WebSocket 客户端</td><td>{{ ops.wsClients }}</td></tr>
          <tr><td>活跃报警</td><td>{{ ops.alarmEvents }}</td></tr>
          <tr><td>审计事件</td><td>{{ ops.auditEvents }}</td></tr>
          <tr><td>证书剩余天数</td><td>{{ ops.certDays }} 天</td></tr>
          <tr><td>时间偏差（FR-TIME-04）</td><td>{{ ops.timeDriftMs }} ms</td></tr>
        </table>
      </div>

      <!-- 中间件服务状态（FR-OPS-01 进程/代理总览） -->
      <div class="panel">
        <h4>中间件服务</h4>
        <table class="kv">
          <tr v-for="s in ops.services" :key="s.name">
            <td>{{ s.name }}</td>
            <td><span :class="s.up ? 'up' : 'down'">{{ s.up ? '运行中' : '停止' }}</span></td>
          </tr>
        </table>
      </div>
    </div>

    <p class="muted">
      完整运维台（FR-OPS-02..12：日志过滤、诊断包、证书更换、备份恢复、升级回滚、维护模式、在线会话、容量预测、时间源）
      在 WP7 后续步骤补齐；本页当前展示 FR-OBS-01 指标集 + FR-OPS-01 服务总览。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; margin-bottom: 8px; }
.toolbar h3 { margin-right: auto; }
.kv td { padding: 4px 8px; }
.kv td:first-child { color: var(--muted); width: 160px; }
.up { color: #1a7f37; font-weight: 600; }
.down { color: var(--alarm-p1); font-weight: 600; }
.err { color: var(--alarm-p1); }
</style>
