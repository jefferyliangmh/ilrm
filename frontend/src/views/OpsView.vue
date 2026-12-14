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

// 日志过滤（FR-OPS-03）：按进程 + 关键字查询
const LOG_FILES = ['gateway', 'uns_edge', 'hist_writer', 'alarm_engine']
const logFile = ref('gateway')
const logQuery = ref('')
const logText = ref('')
async function loadLogs() {
  try { logText.value = await http.opsLogs(logFile.value, logQuery.value) } catch (e) { logText.value = '加载失败：' + (e as Error).message }
}

onMounted(() => { refresh(); loadLogs() })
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
          <tr><td>磁盘剩余（FR-OPS-10）</td><td>{{ ops.diskFreeGB >= 0 ? ops.diskFreeGB + ' GB' : '—' }}</td></tr>
          <tr><td>消息到达率（FR-OBS-01）</td><td>{{ ops.msgRate }} 条/周期</td></tr>
          <tr><td>广播队列深度</td><td>{{ ops.queueDepth }}</td></tr>
          <tr><td>丢弃计数（FR-FLOW-03）</td><td :class="ops.dropCount > 0 ? 'down' : ''">{{ ops.dropCount }}</td></tr>
        </table>
      </div>

      <!-- 在线会话（FR-OPS-09） -->
      <div class="panel">
        <h4>在线会话（{{ ops.sessions?.length || 0 }}）</h4>
        <table class="kv">
          <tr v-for="(s, i) in ops.sessions" :key="i">
            <td>{{ s.peer }}</td>
            <td>{{ new Date(s.connectedAtNs / 1e6).toLocaleString() }}</td>
          </tr>
          <tr v-if="!ops.sessions?.length"><td colspan="2" class="muted">无在线会话</td></tr>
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

    <!-- 日志过滤（FR-OPS-03：按进程 + 关键字） -->
    <div class="panel log-panel">
      <h4>日志过滤</h4>
      <div class="log-toolbar">
        <select v-model="logFile" @change="loadLogs">
          <option v-for="f in LOG_FILES" :key="f" :value="f">{{ f }}</option>
        </select>
        <input v-model="logQuery" placeholder="关键字过滤（如 error/点/订阅）" @keyup.enter="loadLogs" />
        <button @click="loadLogs">查询</button>
      </div>
      <pre class="log-box">{{ logText }}</pre>
    </div>

    <!-- 升级回滚（FR-OPS-07） -->
    <div class="panel log-panel">
      <h4>升级回滚</h4>
      <p class="muted">
        当前版本：<b>{{ ops?.version || '—' }}</b>。
        升级：运行 publish.ps1 生成签名发布包 → 网关加载新版本（/config/version）。
        回滚：运行 scripts/rollback.ps1 从备份目录恢复旧发布包并重启网关。
      </p>
    </div>

    <p class="muted">
      运维台已实现：总览/指标/诊断包/维护模式/备份/日志过滤/时间偏差；证书更换、升级回滚、在线会话、容量预测后续补齐。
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
.log-panel { margin-top: 12px; }
.log-toolbar { display: flex; gap: 8px; margin-bottom: 6px; }
.log-toolbar input { flex: 1; padding: 4px 8px; border: 1px solid var(--line); border-radius: 4px; }
.log-toolbar select { padding: 4px 8px; }
.log-box { background: #f5f2ea; padding: 10px; border-radius: 4px; font-size: 12px; max-height: 260px; overflow: auto; white-space: pre-wrap; }
</style>
