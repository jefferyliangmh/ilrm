<script setup lang="ts">
// 动态值显示（FR-HMI-02）：一次交互内可见 值/单位/质量/时间/点ID/报警状态。
import { computed } from 'vue'
import type { Sample } from '../types'

const props = defineProps<{ sample: Sample; name: string; unit?: string }>()

const qClass = computed(() => `q-${props.sample.quality.toLowerCase()}`)
const sourceTime = computed(() =>
  props.sample.sourceTsNs ? new Date(props.sample.sourceTsNs / 1e6).toLocaleTimeString() : '—',
)
</script>

<template>
  <div class="value" :title="`点ID=${sample.pointId} 入口=${new Date(sample.ingressTsNs / 1e6).toLocaleTimeString()}`">
    <div class="name">{{ name }}</div>
    <div class="num">
      <span :class="qClass">{{ sample.value ?? '—' }}</span>
      <span class="unit">{{ unit }}</span>
    </div>
    <div class="meta">
      <span :class="qClass">{{ sample.quality }}</span>
      <span>源 {{ sourceTime }}</span>
    </div>
  </div>
</template>

<style scoped>
.value { border: 1px solid var(--line); padding: 8px 10px; border-radius: 4px; background: var(--panel); }
.name { color: var(--muted); font-size: 12px; }
.num { font-size: 24px; font-weight: 600; }
.unit { font-size: 13px; color: var(--muted); margin-left: 4px; }
.meta { display: flex; gap: 10px; font-size: 12px; color: var(--muted); }
</style>
