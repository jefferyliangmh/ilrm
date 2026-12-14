<script setup lang="ts">
import { computed, ref, onMounted, onBeforeUnmount } from 'vue'
import { usePoints } from './stores/points'
import { http } from './api/http'

// 数据停滞时长（FR-RT-04）：断线/退避期间显示，而非静默停在最后一帧。
const points = usePoints()
const staleMs = computed(() => points.staleMs)
const connected = computed(() => points.connected)
document.title = 'ILRM 工业实时监控'

// 维护模式横幅（FR-OPS-08）：轮询 /api/ops 检查，开启时全局显示
const maintenance = ref(false)
let maintTimer: ReturnType<typeof setInterval> | null = null
onMounted(() => {
  const check = async () => {
    try { maintenance.value = (await http.ops()).maintenance === true } catch { /* 忽略 */ }
  }
  check()
  maintTimer = setInterval(check, 10000)  // 10s 轮询
})
onBeforeUnmount(() => { if (maintTimer) clearInterval(maintTimer) })

// 快捷键帮助（FR-UX-08：快捷键界面内可查；Ctrl+K 或 ? 打开，Esc 关闭）
const showHelp = ref(false)
function onKey(e: KeyboardEvent) {
  if (e.key === '?' || (e.ctrlKey && (e.key === 'k' || e.key === 'K'))) {
    e.preventDefault()
    showHelp.value = !showHelp.value
  } else if (e.key === 'Escape') {
    showHelp.value = false
  }
}
onMounted(() => window.addEventListener('keydown', onKey))
onBeforeUnmount(() => window.removeEventListener('keydown', onKey))

// FR-UX-13 操作员/工程师同前端两种导航密度
const mode = ref<'operator' | 'engineer'>('operator')
const navLinks = [
  { to: '/', label: '概览', engineerOnly: false },
  { to: '/realtime', label: '实时值', engineerOnly: false },
  { to: '/trend', label: '趋势', engineerOnly: false },
  { to: '/gfx', label: '组态', engineerOnly: false },
  { to: '/mine', label: '场所', engineerOnly: false },
  { to: '/glyphs', label: '图元', engineerOnly: false },
  { to: '/workspace', label: '同屏', engineerOnly: false },
  { to: '/alarms', label: '报警', engineerOnly: false },
  { to: '/gfx-editor', label: '编辑器', engineerOnly: true },
  { to: '/config', label: '配置', engineerOnly: true },
  { to: '/audit', label: '审计', engineerOnly: true },
  { to: '/health', label: '系统健康', engineerOnly: true },
  { to: '/ops', label: '运维台', engineerOnly: true },
  { to: '/reports', label: '报表', engineerOnly: true },
]
const visibleLinks = computed(() => mode.value === 'engineer' ? navLinks : navLinks.filter((l) => !l.engineerOnly))
</script>

<template>
  <div class="app-shell">
    <div v-if="maintenance" class="maint-banner">⚠ 维护模式已开启 —— 报警确认/搁置可能暂停，请关注运维公告</div>
    <header class="topbar">
      <span class="brand">ILRM 工业实时监控</span>
      <nav>
        <RouterLink v-for="l in visibleLinks" :key="l.to" :to="l.to">{{ l.label }}</RouterLink>
      </nav>
      <span class="conn" :class="{ stale: staleMs > 0 && !connected }">
        {{ connected ? '已连接' : `数据停滞 ${(staleMs / 1000).toFixed(1)} s` }}
      </span>
      <select v-model="mode" class="mode" title="导航密度（FR-UX-13）">
        <option value="operator">操作员</option>
        <option value="engineer">工程师</option>
      </select>
      <button class="help-btn" @click="showHelp = !showHelp" title="快捷键帮助（Ctrl+K 或 ?）">?</button>
    </header>
    <main><RouterView /></main>

    <!-- 快捷键帮助（FR-UX-08） -->
    <div v-if="showHelp" class="help-overlay" @click.self="showHelp = false">
      <div class="help-panel" role="dialog" aria-label="快捷键帮助">
        <h4>快捷键帮助</h4>
        <table>
          <tr><td>?</td><td>打开/关闭本帮助</td></tr>
          <tr><td>Enter</td><td>确认选中报警</td></tr>
          <tr><td>S</td><td>搁置选中报警</td></tr>
          <tr><td>Ctrl+0</td><td>组态编辑器适应画面</td></tr>
          <tr><td>Ctrl+Z / Ctrl+Shift+Z</td><td>组态编辑器撤销/重做</td></tr>
          <tr><td>Esc</td><td>关闭</td></tr>
        </table>
        <button @click="showHelp = false">关闭</button>
      </div>
    </div>
  </div>
</template>

<style scoped>
.maint-banner {
  background: #f6d9a0; color: #6b4a00; font-weight: 600;
  padding: 6px 16px; text-align: center; font-size: 14px;
}
.help-btn { border: 1px solid var(--line); background: var(--panel); border-radius: 4px; width: 28px; height: 28px; }
.mode { padding: 3px 6px; border: 1px solid var(--line); border-radius: 4px; background: var(--panel); }
.help-overlay { position: fixed; inset: 0; background: rgba(0,0,0,0.3); display: flex; align-items: center; justify-content: center; z-index: 100; }
.help-panel { background: var(--panel); padding: 20px; border-radius: 8px; min-width: 360px; }
.help-panel table { margin: 10px 0; }
.help-panel td { padding: 4px 10px; }
</style>
