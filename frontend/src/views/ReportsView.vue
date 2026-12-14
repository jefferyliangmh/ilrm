<script setup lang="ts">
// 动态样式报表（FR-RPT）：报表列表 + 新建（模板：标题+点列表）+ 执行 + 导出 CSV。
import { onMounted, ref } from 'vue'
import { http } from '../api/http'
import ExcelJS from 'exceljs'

const reports = ref<{ id: number; name: string; version: number; status: string }[]>([])
const result = ref<{ title: string; rows: { pointId: number; name: string; value: number | null; unit: string; style: string }[] } | null>(null)

// 新建表单（FR-RPT-01 模板：标题 + 点列表）
const form = ref({ name: '', title: '', points: '1,2,3' })

async function load() {
  try { reports.value = (await http.reports()).reports } catch { /* 忽略 */ }
}

async function save() {
  if (!form.value.name) return
  const points = form.value.points.split(',').map((s) => Number(s.trim())).filter((n) => n > 0)
  try {
    await http.reportSave(form.value.name, { title: form.value.title || form.value.name, points })
    form.value = { name: '', title: '', points: '1,2,3' }
    await load()
  } catch (e) { console.error(e) }
}

async function run(id: number) {
  try { result.value = await http.reportRun(id) } catch (e) { console.error(e) }
}

// 导出 CSV（FR-RPT-03 预览导出一致）
function exportCsv() {
  if (!result.value) return
  let csv = '\uFEFF' + result.value.title + '\n点名,点ID,值,单位\n'
  for (const r of result.value.rows) {
    csv += `${r.name},${r.pointId},${r.value == null ? '' : r.value},${r.unit}\n`
  }
  const blob = new Blob([csv], { type: 'text/csv;charset=utf-8' })
  const url = URL.createObjectURL(blob)
  const a = document.createElement('a')
  a.href = url; a.download = 'report-' + Date.now() + '.csv'; a.click()
  URL.revokeObjectURL(url)
}

// 导出 xlsx（FR-RPT-03 要求 ExcelJS；条件样式 style 渲染为单元格填充）
async function exportXlsx() {
  if (!result.value) return
  const wb = new ExcelJS.Workbook()
  const ws = wb.addWorksheet(result.value.title || '报表')
  ws.columns = [
    { header: '点名', key: 'name', width: 20 },
    { header: '点ID', key: 'pointId', width: 10 },
    { header: '值', key: 'value', width: 14 },
    { header: '单位', key: 'unit', width: 10 },
  ]
  for (const r of result.value.rows) {
    const row = ws.addRow({ name: r.name, pointId: r.pointId, value: r.value == null ? '' : r.value, unit: r.unit })
    if (r.style === 'warning') row.getCell('value').fill = { type: 'pattern', pattern: 'solid', fgColor: { argb: 'FFF6D9A0' } }
  }
  const buf = await wb.xlsx.writeBuffer()
  const blob = new Blob([buf], { type: 'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet' })
  const url = URL.createObjectURL(blob)
  const a = document.createElement('a')
  a.href = url; a.download = 'report-' + Date.now() + '.xlsx'; a.click()
  URL.revokeObjectURL(url)
}

onMounted(load)
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>动态报表</h3>
      <button @click="load">刷新</button>
    </div>

    <!-- 报表列表 -->
    <table>
      <thead><tr><th>ID</th><th>名称</th><th>版本</th><th>状态</th><th></th></tr></thead>
      <tbody>
        <tr v-for="r in reports" :key="r.id">
          <td>{{ r.id }}</td>
          <td>{{ r.name }}</td>
          <td>v{{ r.version }}</td>
          <td>{{ r.status === 'active' ? '启用' : '作废' }}</td>
          <td><button @click="run(r.id)">执行</button></td>
        </tr>
        <tr v-if="!reports.length"><td colspan="5" class="muted">暂无报表，在下方新建</td></tr>
      </tbody>
    </table>

    <!-- 新建（FR-RPT-01 模板：标题+点列表） -->
    <div class="dict-form">
      <input v-model="form.name" placeholder="报表名（如 过程概览日报）" />
      <input v-model="form.title" placeholder="标题（默认同报表名）" />
      <input v-model="form.points" placeholder="点 ID 列表（逗号分隔，如 1,2,3）" />
      <button @click="save">新建/更新</button>
    </div>

    <!-- 执行结果（FR-RPT-03 预览） -->
    <div v-if="result" class="result">
      <div class="result-head">
        <h4>{{ result.title }}</h4>
        <button @click="exportCsv">导出 CSV</button>
        <button @click="exportXlsx">导出 xlsx</button>
      </div>
      <table>
        <thead><tr><th>点名</th><th>点ID</th><th>值</th><th>单位</th></tr></thead>
        <tbody>
          <tr v-for="r in result.rows" :key="r.pointId">
            <td>{{ r.name }}</td>
            <td>{{ r.pointId }}</td>
            <td>{{ r.value == null ? '—' : r.value.toFixed(3) }}</td>
            <td>{{ r.unit || '—' }}</td>
          </tr>
        </tbody>
      </table>
    </div>
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 8px; margin-bottom: 8px; }
.toolbar h3 { margin-right: auto; }
.dict-form { display: flex; gap: 8px; margin: 10px 0; }
.dict-form input { padding: 4px 8px; border: 1px solid var(--line); border-radius: 4px; flex: 1; }
.result { margin-top: 12px; }
.result-head { display: flex; align-items: center; gap: 12px; }
.result-head h4 { margin: 4px 0; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
</style>
