<script setup lang="ts">
// 审计日志视图（FR-SEC-01）：需 OIDC 令牌（RBAC 保护 /api/audit）。
import { ref } from 'vue'
import { http, setToken } from '../api/http'
import type { AuditEvent } from '../types'

const token = ref('')
const events = ref<AuditEvent[]>([])
const error = ref('')
const loading = ref(false)

const ACTION_NAMES = ['', '登录', '登出', '报警确认', '报警搁置', '取消搁置', '置检修', '配置变更', '查询', '导出']
const RESULT_NAMES = ['成功', '拒绝', '失败']

async function query() {
  loading.value = true
  error.value = ''
  setToken(token.value)   // 保存令牌，供报警确认/搁置等受保护端点共享（生产走 OIDC 完整登录）
  try {
    const r = await http.audit(token.value)
    events.value = r.audit
  } catch (e) {
    error.value = '查询失败（需有效 OIDC 令牌）：' + (e as Error).message
    events.value = []
  } finally {
    loading.value = false
  }
}
</script>

<template>
  <div class="panel">
    <h3>审计日志</h3>
    <div class="bar">
      <input v-model="token" type="password" placeholder="粘贴 Keycloak access_token" class="tok" />
      <button @click="query" :disabled="loading">{{ loading ? '查询中…' : '查询' }}</button>
    </div>
    <p class="muted">
      令牌获取（密码模式）：
      <code>curl -X POST http://127.0.0.1:8180/realms/master/protocol/openid-connect/token
        -d "grant_type=password&amp;client_id=admin-cli&amp;username=admin&amp;password=admin"</code>
    </p>
    <p v-if="error" class="err">{{ error }}</p>
    <table v-if="events.length">
      <thead><tr><th>序号</th><th>时间</th><th>动作</th><th>资源</th><th>结果</th></tr></thead>
      <tbody>
        <tr v-for="e in events" :key="e.seq">
          <td>{{ e.seq }}</td>
          <td>{{ new Date(e.ts_ns / 1e6).toLocaleTimeString() }}</td>
          <td>{{ ACTION_NAMES[e.action] || e.action }}</td>
          <td>{{ e.resource }}</td>
          <td :class="'r-' + e.result">{{ RESULT_NAMES[e.result] || e.result }}</td>
        </tr>
      </tbody>
    </table>
    <p v-else-if="!loading && !error" class="muted">输入令牌后点击「查询」。</p>
  </div>
</template>

<style scoped>
.bar { display: flex; gap: 8px; margin-bottom: 8px; }
.tok { flex: 1; padding: 6px 8px; }
code { font-size: 12px; }
table { font-size: 13px; }
.err { color: var(--alarm-p1); }
.r-1 { color: var(--warn); }
</style>
