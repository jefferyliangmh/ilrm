<script setup lang="ts">
// 组态运行时（FR-GFX 运行时）：PixiJS 8 WebGL 渲染图元（罐/泵/液位棒图）+ DOM 数字叠层，
// 动态图元绑定点 ID，实时值驱动改色/改高度（FR-GFX-02/05）。
// 编辑态在 WP6 组态编辑器交付；本页为「运行态」最小可行：由组态 JSON 驱动绘制 + 绑定。
import { onMounted, onBeforeUnmount, ref } from 'vue'
import { Application, Graphics, Text } from 'pixi.js'
import { usePoints } from '../stores/points'

const points = usePoints()
const el = ref<HTMLDivElement>()

let app: Application | null = null
let barG: Graphics | null = null   // 液位棒图（point 1）
let pumpG: Graphics | null = null  // 泵状态圆（point 5）

// DOM 数字叠层绑定（数值显示在 HTML，不在 WebGL 里逐字渲染）
const v1 = ref('—')   // 液位 point 1
const v2 = ref('—')   // 压力 point 2
const v5 = ref('—')   // 泵状态 point 5

// 组态画面尺寸（1920×1080 基准，按容器缩放；此处固定 800×520 画布）
const W = 800
const H = 520

onMounted(() => {
  points.start()
  if (!el.value) return
  app = new Application()
  app.init({ width: W, height: H, background: '#f4f0e8', antialias: true })
    .then(() => {
      el.value!.appendChild(app!.canvas)
      buildScene()
      // 每 500ms 刷新动态绑定（FR-GFX-02 改值/改色/改高度）
      const t = setInterval(tick, 500)
      onBeforeUnmount(() => clearInterval(t))
    })
})

function buildScene() {
  if (!app) return
  const stage = app.stage

  // 罐体（静态图元：矩形描边）
  const tank = new Graphics()
  tank.rect(90, 90, 140, 220)
  tank.stroke({ width: 2, color: 0x5c5c5c })
  stage.addChild(tank)

  // 液位棒图（动态：高度随 point 1 值 0..60 映射到 0..200）
  barG = new Graphics()
  barG.position.set(100, 300)
  stage.addChild(barG)

  // 泵（动态：圆，point 5 true=绿色/运行，false=灰）
  pumpG = new Graphics()
  pumpG.position.set(320, 180)
  stage.addChild(pumpG)

  // 管道（静态：连接罐与泵的线）
  const pipe = new Graphics()
  pipe.moveTo(230, 200).lineTo(320, 200)
  pipe.stroke({ width: 6, color: 0x9a9a9a })
  stage.addChild(pipe)

  // 标签（静态文本）
  const labelStyle = { fill: 0x333333, fontSize: 14 }
  const t1 = new Text({ text: 'T-101 液位罐', style: labelStyle })
  t1.position.set(90, 320)
  stage.addChild(t1)
  const t2 = new Text({ text: 'P-201 进料泵', style: labelStyle })
  t2.position.set(300, 230)
  stage.addChild(t2)
}

// 每 500ms 从扁平缓冲读实时值，更新图元 + DOM 数字
function tick() {
  const lvl = points.getValue(1)   // 液位（模拟量，0..60 范围）
  const pump = points.getValue(5)  // 泵（数字量 0/1）

  // 液位棒图：值映射高度（0..60 → 0..200）
  if (barG) {
    barG.clear()
    const h = Math.max(0, Math.min(200, ((lvl ?? 0) / 60) * 200))
    barG.rect(0, 0, 120, h)
    barG.fill({ color: 0x2f6fb3 })
  }

  // 泵：运行=绿，停止=灰
  if (pumpG) {
    pumpG.clear()
    const running = (pump ?? 0) >= 1
    pumpG.circle(0, 0, 22)
    pumpG.fill({ color: running ? 0x1a7f37 : 0xb0b0b0 })
    pumpG.circle(0, 0, 22)
    pumpG.stroke({ width: 2, color: 0x555555 })
  }

  // DOM 数字叠层（FR-GFX-02 数字节点：值/单位/质量）
  v1.value = lvl == null ? '—' : lvl.toFixed(2) + ' ℃'
  const p2 = points.getValue(2)
  v2.value = p2 == null ? '—' : p2.toFixed(2) + ' kPa'
  v5.value = (pump ?? 0) >= 1 ? '运行' : '停止'
}

onBeforeUnmount(() => {
  app?.destroy(true)
  app = null
})
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>组态画面（运行态）</h3>
      <span class="muted">PixiJS 8 WebGL 渲染 + DOM 数字叠层；动态图元绑定实时值（FR-GFX-02）</span>
    </div>
    <div class="gfx-wrap">
      <div ref="el" class="gfx-canvas"></div>
      <!-- DOM 数字叠层（绝对定位，覆盖在画布上方对应图元位置） -->
      <div class="num num-1">{{ v1 }}</div>
      <div class="num num-2">{{ v2 }}</div>
      <div class="num num-5">{{ v5 }}</div>
    </div>
    <p class="muted">
      图元：罐体（液位棒图随 p0001 值变高）+ 进料泵（运行绿/停止灰，随 p0005）+ 数字叠层（p0001/p0002/p0005）。
      完整图元库（阀/管道/指示灯/按钮/趋势容器/点面板）与编辑器在 WP6 交付。
    </p>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 12px; margin-bottom: 8px; }
.toolbar h3 { margin-right: 4px; }
.gfx-wrap { position: relative; width: 800px; height: 520px; border: 1px solid var(--line); }
.gfx-canvas { width: 100%; height: 100%; }
.num { position: absolute; background: rgba(255,255,255,.85); border: 1px solid var(--line); border-radius: 3px; padding: 2px 6px; font-size: 13px; font-weight: 600; }
.num-1 { left: 130px; top: 110px; }
.num-2 { left: 250px; top: 160px; }
.num-5 { left: 350px; top: 160px; }
</style>
