<script setup lang="ts">
// 报警列表：窗口虚拟化（FR-HMI-05），万级活动报警只渲染可视行。
// 键盘可确认/搁置（FR-HMI-10）：Enter 确认当前选中，S 搁置。
import { ref, computed, onMounted, onBeforeUnmount } from 'vue'
import type { AlarmSummary } from '../types'
import { http } from '../api/http'

const props = defineProps<{ alarms: AlarmSummary[] }>()
const emit = defineEmits<{ (e: 'refresh'): void }>()

const ROW_H = 32
const viewport = ref(400)
const scrollTop = ref(0)
const selected = ref<number>(-1)
const wrap = ref<HTMLDivElement>()

const sorted = computed(() => [...props.alarms].sort((a, b) => a.priority - b.priority))
const start = computed(() => Math.floor(scrollTop.value / ROW_H))
const visible = computed(() =>
  sorted.value.slice(start.value, start.value + Math.ceil(viewport.value / ROW_H) + 2),
)

function onScroll() {
  if (wrap.value) {
    scrollTop.value = wrap.value.scrollTop
    viewport.value = wrap.value.clientHeight
  }
}

async function ack(a: AlarmSummary) {
  try { await http.ack(a.id); emit('refresh') } catch (e) { console.error(e) }
}

async function shelve(a: AlarmSummary) {
  try { await http.shelve(a.id, '操作员搁置'); emit('refresh') } catch (e) { console.error(e) }
}

function onKey(e: KeyboardEvent) {
  if (e.key === 'Enter' && selected.value >= 0) {
    ack(sorted.value[selected.value])
  } else if (e.key === 's' || e.key === 'S') {
    if (selected.value >= 0) shelve(sorted.value[selected.value])
  }
}

onMounted(() => window.addEventListener('keydown', onKey))
onBeforeUnmount(() => window.removeEventListener('keydown', onKey))

const stateLabel: Record<string, string> = {
  NORM: '正常', UNACK: '未确认', ACKED: '已确认', RTNUN: '恢复未确认',
  SHELVED: '搁置', DSUPPR: '设计抑制', RUNSUPP: '运行抑制', OOS: '退出服务',
}
</script>

<template>
  <div ref="wrap" class="alarm-list" @scroll="onScroll">
    <div class="head">
      <span>优先级</span><span>状态</span><span>报警</span><span>时间</span><span></span>
    </div>
    <div class="spacer" :style="{ height: sorted.length * ROW_H + 'px' }">
      <div
        v-for="(a, i) in visible"
        :key="a.id"
        class="row"
        :class="{ sel: start + i === selected }"
        :style="{ top: (start + i) * ROW_H + 'px', height: ROW_H + 'px' }"
        @click="selected = start + i"
      >
        <span class="pill" :class="'P' + a.priority">P{{ a.priority }}</span>
        <span>{{ stateLabel[a.state] }}</span>
        <span>{{ a.name }}</span>
        <span>{{ new Date(a.occurredAtNs / 1e6).toLocaleTimeString() }}</span>
        <span>
          <button v-if="a.ackRequired" @click.stop="ack(a)">确认</button>
          <button @click.stop="shelve(a)">搁置</button>
        </span>
      </div>
    </div>
  </div>
</template>

<style scoped>
.alarm-list { height: 420px; overflow: auto; border: 1px solid var(--line); }
.head, .row { display: grid; grid-template-columns: 70px 110px 1fr 110px 120px; align-items: center; }
.head { position: sticky; top: 0; background: #efe9df; font-weight: 600; z-index: 1; padding: 4px 8px; }
.spacer { position: relative; }
.row { position: absolute; left: 0; right: 0; padding: 0 8px; border-bottom: 1px solid var(--line); }
.row.sel { background: #eef3ee; }
</style>
