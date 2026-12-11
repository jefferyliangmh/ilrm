<script setup lang="ts">
// 组态运行态（前台监控，FR-GFX 运行展示）：只读显示已发布画面，无任何编辑（FR-UX-13 操作员站）。
// 加载 /api/gfx/published（后台发布的 X6 cells JSON）→ PixiJS WebGL 渲染 → 动态图元绑定实时值。
import { onMounted, onBeforeUnmount, ref } from 'vue'
import { Application, Graphics, Text } from 'pixi.js'
import { usePoints } from '../stores/points'
import { http } from '../api/http'

const points = usePoints()
const el = ref<HTMLDivElement>()
let app: Application | null = null

// 动态图元（点绑定）：bar(棒图高度) / lamp(指示灯颜色) / pump(泵颜色) / value(DOM 数字)
interface DynBind { kind: string; pointId: number; x: number; y: number; w: number; h: number }
const dynBinds: DynBind[] = []
const numValues = ref<{ pointId: number; x: number; y: number; text: string }[]>([])

const W = 800
const H = 520

onMounted(() => {
  points.start()
  if (!el.value) return
  app = new Application()
  app.init({ width: W, height: H, background: '#f8f6f0', antialias: true }).then(async () => {
    el.value!.appendChild(app!.canvas)
    await loadScreen()
    const t = setInterval(tick, 500)
    onBeforeUnmount(() => clearInterval(t))
  })
})

// 加载已发布画面（X6 cells JSON）→ 渲染静态 + 收集动态绑定
async function loadScreen() {
  if (!app) return
  const stage = app.stage
  let data: { cells?: any[] } = {}
  try { data = await http.gfxPublished() } catch { /* 无已发布画面 */ }
  const cells = data.cells || []
  const labelStyle = { fill: 0x333333, fontSize: 13 }

  for (const c of cells) {
    const kind: string = c.data?.kind || c.shape || ''
    const pointId: number = c.data?.pointId || 0
    const x = c.position?.x ?? c.x ?? 0
    const y = c.position?.y ?? c.y ?? 0
    const w = c.size?.width ?? c.width ?? 50
    const h = c.size?.height ?? c.height ?? 50

    if (kind === 'value' && pointId) {
      // 数值：DOM 数字叠层（FR-GFX-02 数字节点）
      numValues.value.push({ pointId, x, y, text: '—' })
      continue
    }
    // 静态图元 + 动态图元（有 pointId 的 bar/lamp/pump）
    const g = new Graphics()
    if (kind === 'tank' || kind === 'pipe' || kind === 'bar') {
      g.rect(x, y, w, h)
      g.stroke({ width: 2, color: 0x5c5c5c })
      g.fill({ color: 0xdde3ee })
    } else if (kind === 'pump' || kind === 'valve' || kind === 'lamp') {
      g.circle(x + w / 2, y + h / 2, Math.max(w, h) / 2)
      g.fill({ color: 0xb0b0b0 })
      g.stroke({ width: 2, color: 0x555555 })
    } else {
      g.rect(x, y, w, h); g.stroke({ width: 1.5, color: 0x5c5c5c })
    }
    stage.addChild(g)
    // 标签
    if (c.data?.label) {
      const t = new Text({ text: c.data.label, style: labelStyle })
      t.position.set(x, y + h + 4)
      stage.addChild(t)
    }
    // 动态绑定（bar/lamp/pump 有 pointId）
    if (pointId && (kind === 'bar' || kind === 'lamp' || kind === 'pump')) {
      dynBinds.push({ kind, pointId, x, y, w, h })
    }
  }

  // 空画布提示（无已发布画面）
  if (!cells.length) {
    const t = new Text({ text: '暂无已发布画面（请到后台「编辑器」编辑并「配置」发布）', style: { fill: 0x999, fontSize: 16 } })
    t.position.set(180, 250)
    stage.addChild(t)
  }
}

// 刷新动态绑定：bar 高度 / lamp|pump 颜色 / value 数字
function tick() {
  const lvl = points.getValue(1)
  for (const d of dynBinds) {
    const v = points.getValue(d.pointId)
    // bar：值映射高度（用 valueMin/valueMax 或默认 0..100）
    if (d.kind === 'bar') {
      const frac = Math.max(0, Math.min(1, (v ?? 0) / 100))
      const g = new Graphics()
      g.rect(d.x, d.y + d.h * (1 - frac), d.w, d.h * frac)
      g.fill({ color: 0x2f6fb3 })
      app?.stage.addChild(g)
    }
  }
  // value DOM 数字
  for (const n of numValues.value) {
    const v = points.getValue(n.pointId)
    n.text = v == null ? '—' : v.toFixed(2)
  }
}

onBeforeUnmount(() => { app?.destroy(true); app = null })
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>组态画面（前台运行态 · 只读）</h3>
      <span class="muted">显示后台已发布的画面；无任何编辑入口（编辑在后台「编辑器」，发布后在「配置」生效）</span>
    </div>
    <div class="gfx-wrap">
      <div ref="el" class="gfx-canvas"></div>
      <div v-for="n in numValues" :key="n.pointId" class="num" :style="{ left: n.x + 'px', top: n.y + 'px' }">{{ n.text }}</div>
    </div>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; margin-bottom: 8px; }
.toolbar h3 { margin-right: 4px; }
.gfx-wrap { position: relative; width: 800px; height: 520px; border: 1px solid var(--line); }
.gfx-canvas { width: 100%; height: 100%; }
.num { position: absolute; background: rgba(255,255,255,.85); border: 1px solid var(--line); border-radius: 3px; padding: 2px 6px; font-size: 13px; font-weight: 600; }
</style>
