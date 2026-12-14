<script setup lang="ts">
import { onBeforeUnmount, onMounted, ref, shallowRef, watch } from "vue";
import { useRoute } from "vue-router";
import { Graph } from "@antv/x6";
import { seedScreens } from "../scada/mine";
import { registerMineShapes } from "../scada/shapes";

const route = useRoute();
const el = ref<HTMLDivElement>();
const graph = shallowRef<Graph | null>(null);
const missing = ref("");

function load() {
  const g = graph.value;
  if (!g) return;
  const id = String(route.params.id || "");
  const screen = seedScreens().find((item) => item.id === id);
  g.clearCells();
  if (!screen) {
    missing.value = "没有这幅画面";
    return;
  }
  if (!screen.published) {
    missing.value = `${screen.name} 尚未发布，值班画面不加载草稿`;
    return;
  }
  missing.value = screen.name;
  g.fromJSON({ cells: screen.published as never });
  g.zoomToFit({ padding: 24, maxScale: 1 });
}

onMounted(() => {
  if (!el.value) return;
  registerMineShapes();
  const g = new Graph({
    container: el.value,
    background: { color: "#101418" },
    grid: { visible: false },
    panning: { enabled: true },
    mousewheel: { enabled: true, modifiers: null, minScale: 0.4, maxScale: 1.6 },
    interacting: { nodeMovable: false, edgeMovable: false },
  });
  graph.value = g;
  load();
});

watch(() => route.params.id, load);
onBeforeUnmount(() => graph.value?.dispose());
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>{{ missing || "场所画面" }}</h3>
      <span class="muted">只读运行态。草稿不会出现在这里。</span>
      <router-link to="/mine">返回目录</router-link>
    </div>
    <div ref="el" class="canvas"></div>
  </div>
</template>

<style scoped>
.panel { display: flex; flex-direction: column; flex: 1; min-height: 0; }
.toolbar { display: flex; align-items: center; gap: 12px; margin-bottom: 8px; }
.canvas { flex: 1; min-height: 560px; border: 1px solid var(--line); }
</style>
