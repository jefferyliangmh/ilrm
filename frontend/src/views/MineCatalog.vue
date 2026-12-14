<script setup lang="ts">
import { computed, ref } from "vue";
import { RouterLink } from "vue-router";
import { AREAS, seedScreens } from "../scada/mine";

const screens = seedScreens();
const area = ref("全部");
const areas = ["全部", ...AREAS];
const visible = computed(() =>
  area.value === "全部" ? screens : screens.filter((screen) => screen.area === area.value),
);
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>煤矿场所组态</h3>
      <span class="muted">编辑草稿与已发布画面分开。主运二部皮带尚未发布。</span>
    </div>
    <div class="areas">
      <button v-for="name in areas" :key="name" :class="{ on: area === name }" @click="area = name">
        {{ name }}
      </button>
    </div>
    <div class="grid">
      <article v-for="screen in visible" :key="screen.id" class="card">
        <p class="muted">{{ screen.area }} · {{ screen.discipline }}</p>
        <h4>{{ screen.name }}</h4>
        <p>{{ screen.summary }}</p>
        <p class="muted">{{ screen.published ? `已发布 v${screen.version}` : "尚未发布" }}</p>
        <RouterLink :to="`/mine/${screen.id}`">打开画面</RouterLink>
      </article>
    </div>
  </div>
</template>

<style scoped>
.toolbar { display: flex; gap: 12px; align-items: baseline; margin-bottom: 8px; }
.areas { display: flex; gap: 8px; flex-wrap: wrap; margin-bottom: 12px; }
.areas button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
.areas button.on { background: #24303a; color: #fff; }
.grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(240px, 1fr)); gap: 12px; }
.card { border: 1px solid var(--line); border-radius: 8px; padding: 12px; display: flex; flex-direction: column; gap: 6px; }
.card h4 { margin: 0; }
.card a { color: inherit; }
</style>
