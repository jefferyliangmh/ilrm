<script setup lang="ts">
import { computed, ref } from "vue";
import { GLYPH_GROUPS, GLYPHS } from "../scada/glyphs";

const group = ref("全部");
const query = ref("");
const groups = ["全部", ...GLYPH_GROUPS];
const visible = computed(() => {
  const q = query.value.trim();
  return GLYPHS.filter((item) => {
    if (group.value !== "全部" && item.group !== group.value) return false;
    if (!q) return true;
    return item.name.includes(q) || item.code.includes(q);
  });
});
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>设备图元库</h3>
      <span class="muted">汉字标注，外形按设备区分。</span>
      <input v-model="query" placeholder="搜名称" />
    </div>
    <div class="areas">
      <button v-for="name in groups" :key="name" :class="{ on: group === name }" @click="group = name">
        {{ name }}
      </button>
    </div>
    <p class="muted">{{ visible.length }} 个图元</p>
    <div class="grid">
      <article v-for="item in visible" :key="item.id" class="card">
        <div class="svg" v-html="item.svg"></div>
        <h4>{{ item.name }}</h4>
        <p class="muted">{{ item.group }}</p>
      </article>
    </div>
  </div>
</template>

<style scoped>
.toolbar { display: flex; gap: 12px; align-items: center; flex-wrap: wrap; margin-bottom: 8px; }
.toolbar input { min-height: 32px; border: 1px solid var(--line); border-radius: 4px; padding: 0 8px; }
.areas { display: flex; gap: 8px; flex-wrap: wrap; margin-bottom: 8px; }
.areas button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
.areas button.on { background: #24303a; color: #fff; }
.grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(160px, 1fr)); gap: 12px; }
.card { border: 1px solid var(--line); border-radius: 8px; padding: 12px; }
.svg { height: 84px; }
.svg :deep(svg) { width: 100%; height: 100%; }
.card h4 { margin: 8px 0 0; }
</style>
