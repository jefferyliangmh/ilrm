<script setup lang="ts">
// 报警列表：窗口虚拟化（FR-HMI-05），万级活动报警只渲染可视行。
// 键盘可确认/搁置（FR-HMI-10）：Enter 确认当前选中，S 搁置。
import { ref, computed, onMounted, onBeforeUnmount, watch } from 'vue'
import type { AlarmSummary } from '../types'
import { http } from '../api/http'

const props = defineProps<{ alarms: AlarmSummary[] }>()
const emit = defineEmits<{ (e: 'refresh'): void }>()

// FR-ALARM-10 声音：新未确认报警出现时发声（按优先级，可班次静音）
const silent = ref(false)          // 班次静音
let audioCtx: AudioContext | null = null
let prevIds = new Set<number>()
function beep(priority: number) {
  if (silent.value) return
  try {
    if (!audioCtx) audioCtx = new AudioContext()
    const o = audioCtx.createOscillator()
    const g = audioCtx.createGain()
    // 优先级越高音调越高（P1 紧急 1320Hz，P4 低 660Hz）
    o.frequency.value = 1320 - (priority - 1) * 220
    o.connect(g); g.connect(audioCtx.destination)
    g.gain.value = 0.08
    o.start(); o.stop(audioCtx.currentTime + 0.25)
  } catch { /* 浏览器禁用音频则忽略 */ }
}
watch(() => props.alarms, (list) => {
  const ids = new Set<number>()
  for (const a of list) {
    ids.add(a.id)
    if (a.ackRequired && !prevIds.has(a.id)) beep(a.priority)
  }
  prevIds = ids
}, { immediate: true })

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

// FR-ALARM-10：优先级用「图标 + 文本」双重编码（非纯颜色，色盲可辨）
const PRIO_ICON: Record<number, string> = { 1: '▲', 2: '◆', 3: '●', 4: '▫' }
const PRIO_TEXT: Record<number, string> = { 1: '紧急', 2: '高', 3: '中', 4: '低' }
</script>

<template>
  <div ref="wrap" class="alarm-list" @scroll="onScroll">
    <div class="head">
      <span>优先级</span><span>状态</span><span>报警</span><span>时间</span><span>
        <button class="silent" :class="{ on: silent }" @click="silent = !silent" :title="silent ? '解除静音' : '班次静音'">{{ silent ? '🔇' : '🔊' }}</button>
      </span>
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
        <span class="prio" :class="'P' + a.priority">
          <span class="ico">{{ PRIO_ICON[a.priority] || '●' }}</span>
          <span class="pill" :class="'P' + a.priority">{{ PRIO_TEXT[a.priority] || 'P' + a.priority }}</span>
        </span>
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
.prio { display: inline-flex; align-items: center; gap: 4px; }
.prio .ico { font-size: 12px; }
button.silent { border: none; background: none; cursor: pointer; font-size: 14px; }
button.silent.on { opacity: 0.4; }
</style>
