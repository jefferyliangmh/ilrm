<script setup lang="ts">
import { computed } from 'vue'
import { usePoints } from './stores/points'

// 数据停滞时长（FR-RT-04）：断线/退避期间显示，而非静默停在最后一帧。
const points = usePoints()
const staleMs = computed(() => points.staleMs)
const connected = computed(() => points.connected)
document.title = 'ILRM 工业实时监控'
</script>

<template>
  <div class="app-shell">
    <header class="topbar">
      <span class="brand">ILRM 工业实时监控</span>
      <nav>
        <RouterLink to="/">概览</RouterLink>
        <RouterLink to="/realtime">实时值</RouterLink>
        <RouterLink to="/trend">趋势</RouterLink>
        <RouterLink to="/gfx">组态</RouterLink>
        <RouterLink to="/workspace">同屏</RouterLink>
        <RouterLink to="/alarms">报警</RouterLink>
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
