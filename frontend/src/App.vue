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
</script>

<template>
  <div class="app-shell">
    <div v-if="maintenance" class="maint-banner">⚠ 维护模式已开启 —— 报警确认/搁置可能暂停，请关注运维公告</div>
    <header class="topbar">
      <span class="brand">ILRM 工业实时监控</span>
      <nav>
        <!-- 前台监控（操作员站：只读运行态，无编辑，FR-UX-13） -->
        <span class="grp">监控</span>
        <RouterLink to="/">概览</RouterLink>
        <RouterLink to="/realtime">实时值</RouterLink>
        <RouterLink to="/trend">趋势</RouterLink>
        <RouterLink to="/gfx">组态</RouterLink>
        <RouterLink to="/workspace">同屏</RouterLink>
        <RouterLink to="/alarms">报警</RouterLink>
        <!-- 后台管理（工程师站：编辑/配置/运维） -->
        <span class="grp">后台</span>
        <RouterLink to="/gfx-editor">编辑器</RouterLink>
        <RouterLink to="/config">配置</RouterLink>
        <RouterLink to="/audit">审计</RouterLink>
        <RouterLink to="/health">系统健康</RouterLink>
        <RouterLink to="/ops">运维台</RouterLink>
      </nav>
      <span class="conn" :class="{ stale: staleMs > 0 && !connected }">
        {{ connected ? '已连接' : `数据停滞 ${(staleMs / 1000).toFixed(1)} s` }}
      </span>
    </header>
    <main><RouterView /></main>
  </div>
</template>

<style scoped>
.maint-banner {
  background: #f6d9a0; color: #6b4a00; font-weight: 600;
  padding: 6px 16px; text-align: center; font-size: 14px;
}
</style>
