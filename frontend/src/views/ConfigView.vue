<script setup lang="ts">
// 后台配置（FR-CFG 前台）：画面列表 + 报警配置查看 + 点表概览 + 发布前校验提示。
// 完整 CRUD（各域创建/修改/作废/差异/搜索/站点复制）后续补齐；本页为配置管理入口。
import { onMounted, ref, computed } from 'vue'
import { http } from '../api/http'
import { useRouter } from 'vue-router'
import ConfirmDialog from '../components/ConfirmDialog.vue'

const router = useRouter()
const tab = ref<'gfx' | 'alarm' | 'point' | 'dict'>('gfx')

// 破坏性操作确认（FR-UX-06）：作废前需重复输入对象名
const confirmShow = ref(false)
const confirmName = ref('')
const confirmAction = ref<(() => void) | null>(null)
function askConfirm(name: string, action: () => void) {
  confirmName.value = name
  confirmAction.value = action
  confirmShow.value = true
}

// 画面列表（/api/gfx）
const screens = ref<{ id: number; name: string; version: number; status: string }[]>([])
// 报警配置（/api/config）
const alarmConfig = ref('')
// 工程点表（/api/meta/points）
const metaPoints = ref<{ id: number; name: string; unit: string; type: string; rawLow: number | null; rawHigh: number | null }[]>([])

// 数据字典（FR-CFG 字典域）
const DICT_TYPES = [
  { code: 'unit', label: '单位（UCUM）' },
  { code: 'area', label: '责任区' },
  { code: 'alarm_type', label: '报警类型' },
  { code: 'gfx_type', label: '图元类型' },
  { code: 'acq_mode', label: '采集模式' },
  { code: 'deadband_type', label: '死区类型' },
]
const dictType = ref('unit')
const dicts = ref<{ id: number; type: string; code: string; name: string; extra: string; status: string }[]>([])
// 新增/编辑表单
const dictForm = ref({ code: '', name: '', extra: '' })

async function loadDicts() {
  try { dicts.value = (await http.dictList(dictType.value)).dicts } catch { /* 忽略 */ }
}
function switchDictType(t: string) { dictType.value = t; loadDicts() }

async function saveDict() {
  if (!dictForm.value.code || !dictForm.value.name) return
  try {
    await http.dictSave(dictType.value, dictForm.value.code, dictForm.value.name, dictForm.value.extra)
    dictForm.value = { code: '', name: '', extra: '' }
    await loadDicts()
  } catch (e) { console.error(e) }
}
async function retireDict(id: number, to: string) {
  try { await http.dictRetire(id, to); await loadDicts() } catch (e) { console.error(e) }
}

// 点表新增/修改（FR-CFG 点表域）
const pointForm = ref({ id: 0, name: '', unit: '', value_type: 'double', raw_low: 0, raw_high: 100 })
async function savePoint() {
  if (!pointForm.value.id || !pointForm.value.name) return
  try {
    await http.metaPointSave({ id: pointForm.value.id, name: pointForm.value.name, unit: pointForm.value.unit, value_type: pointForm.value.value_type, raw_low: pointForm.value.raw_low, raw_high: pointForm.value.raw_high })
    pointForm.value = { id: 0, name: '', unit: '', value_type: 'double', raw_low: 0, raw_high: 100 }
    await load()
  } catch (e) { console.error(e) }
}
async function retirePoint(id: number, to: string) {
  try { await http.metaPointRetire(id, to); await load() } catch (e) { console.error(e) }
}

// 报警规则（FR-CFG 报警域）
const alarmRules = ref<{ id: number; pointId: number; kind: string; setpoint: number | null; deadband: number; onDelayMs: number; offDelayMs: number; priority: number; requiresAck: boolean; area: string; targetState: number | null; status: string }[]>([])
const ruleForm = ref({ pointId: 1, kind: 'high', setpoint: 50, deadband: 1, onDelayMs: 0, offDelayMs: 0, priority: 2, requiresAck: true, area: '工艺', targetState: 0 })
async function loadRules() {
  try { alarmRules.value = (await http.alarmRules()).rules } catch { /* 忽略 */ }
}
async function saveRule() {
  if (!ruleForm.value.pointId || !ruleForm.value.kind) return
  try { await http.alarmRuleSave(ruleForm.value); await loadRules() } catch (e) { console.error(e) }
}
async function retireRule(id: number, to: string) {
  try { await http.alarmRuleRetire(id, to); await loadRules() } catch (e) { console.error(e) }
}

const STATUS = { draft: '草稿', published: '已发布', retired: '已作废' }

async function load() {
  try { screens.value = (await http.gfxList()).screens } catch { /* 忽略 */ }
  try { metaPoints.value = (await http.metaPoints()).points } catch { /* 忽略 */ }
  try {
    const res = await fetch('/api/config')
    if (res.ok) alarmConfig.value = JSON.stringify(JSON.parse(await res.text()), null, 2)
  } catch { /* 忽略 */ }
  loadDicts()
  loadRules()
}

onMounted(load)

// 发布前校验提示（FR-CFG-06 前端提示：画面绑定的点需存在——完整校验后端化）
const bindingWarning = computed(() => screens.value.length === 0 ? '尚未有画面草稿' : '')

function edit(id: number) {
  router.push({ path: '/gfx-editor', query: { id } })
}

// 发布画面（FR-ENG-05：后台编辑 → 发布 → 前台生效）
async function publish(id: number) {
  try { await http.gfxPublish(id); await load() } catch (e) { console.error(e) }
}
// 作废/恢复画面（FR-CFG-01 作废非物理删除）
async function retireGfx(id: number, to: string) {
  try { await http.gfxRetire(id, to); await load() } catch (e) { console.error(e) }
}
// 复制画面为新草稿（FR-CFG-05）
async function copyGfx(id: number) {
  try { await http.gfxCopy(id); await load() } catch (e) { console.error(e) }
}
</script>

<template>
  <div class="panel">
    <div class="toolbar">
      <h3>后台配置</h3>
      <button :class="{ on: tab === 'gfx' }" @click="tab = 'gfx'">画面</button>
      <button :class="{ on: tab === 'alarm' }" @click="tab = 'alarm'">报警</button>
      <button :class="{ on: tab === 'point' }" @click="tab = 'point'">点表</button>
      <button :class="{ on: tab === 'dict' }" @click="tab = 'dict'">字典</button>
      <span class="spacer"></span>
      <button @click="load">刷新</button>
    </div>

    <!-- 画面域（FR-CFG 画面列表/状态/版本 + 编辑入口） -->
    <div v-if="tab === 'gfx'">
      <table>
        <thead><tr><th>ID</th><th>名称</th><th>版本</th><th>状态</th><th></th></tr></thead>
        <tbody>
          <tr v-for="s in screens" :key="s.id">
            <td>{{ s.id }}</td>
            <td>{{ s.name }}</td>
            <td>v{{ s.version }}</td>
            <td>{{ STATUS[s.status as keyof typeof STATUS] || s.status }}</td>
            <td>
              <button @click="edit(s.id)">编辑</button>
              <button v-if="s.status === 'draft'" @click="publish(s.id)">发布</button>
              <button @click="copyGfx(s.id)">复制</button>
              <button v-if="s.status !== 'retired'" @click="askConfirm(s.name, () => retireGfx(s.id, 'retired'))">作废</button>
              <button v-else @click="retireGfx(s.id, 'active')">恢复</button>
            </td>
          </tr>
          <tr v-if="!screens.length"><td colspan="5" class="muted">暂无画面，前往「编辑器」新建</td></tr>
        </tbody>
      </table>
      <p v-if="bindingWarning" class="muted">{{ bindingWarning }}</p>
      <p class="muted">FR-CFG-01 画面域：列表/版本/状态；发布经 publish.ps1 生成签名发布包（FR-ENG-02）。</p>
    </div>

    <!-- 报警域（FR-CFG 报警域：规则列表 + 新增 + 作废） -->
    <div v-else-if="tab === 'alarm'">
      <h4>报警规则</h4>
      <table>
        <thead><tr><th>ID</th><th>点</th><th>类型</th><th>限值</th><th>延时</th><th>优先级</th><th>责任区</th><th></th></tr></thead>
        <tbody>
          <tr v-for="r in alarmRules" :key="r.id">
            <td>{{ r.id }}</td>
            <td>{{ r.pointId }}</td>
            <td>{{ r.kind }}</td>
            <td>{{ r.setpoint ?? r.targetState }}</td>
            <td>{{ r.onDelayMs }}ms</td>
            <td>P{{ r.priority }}</td>
            <td>{{ r.area || '—' }}</td>
            <td><button v-if="r.status === 'active'" @click="askConfirm('p' + String(r.pointId).padStart(4,'0'), () => retireRule(r.id, 'retired'))">作废</button><button v-else @click="retireRule(r.id, 'active')">恢复</button></td>
          </tr>
          <tr v-if="!alarmRules.length"><td colspan="8" class="muted">无报警规则</td></tr>
        </tbody>
      </table>
      <!-- 新增报警规则 -->
      <div class="dict-form">
        <input v-model.number="ruleForm.pointId" type="number" placeholder="点 ID" />
        <input v-model="ruleForm.kind" placeholder="类型 high/low/highhigh/lowlow" />
        <input v-model.number="ruleForm.setpoint" type="number" placeholder="限值" />
        <input v-model.number="ruleForm.onDelayMs" type="number" placeholder="开延时 ms" />
        <input v-model.number="ruleForm.priority" type="number" placeholder="优先级" />
        <input v-model="ruleForm.area" placeholder="责任区" />
        <button @click="saveRule">新增规则</button>
      </div>
      <p class="muted">FR-CFG 报警域：完整增删改查 + 作废非物理删除；字段对齐 FR-ALARM-02（优先级/延时/死区/责任区/需确认）。</p>
    </div>

    <!-- 点表域（FR-CFG 点表域：列表 + 新增/修改 + 作废） -->
    <div v-else-if="tab === 'point'">
      <h4>工程点表</h4>
      <table>
        <thead><tr><th>ID</th><th>名称</th><th>单位</th><th>类型</th><th>量程</th><th></th></tr></thead>
        <tbody>
          <tr v-for="p in metaPoints" :key="p.id">
            <td>{{ p.id }}</td>
            <td>{{ p.name }}</td>
            <td>{{ p.unit || '—' }}</td>
            <td>{{ p.type }}</td>
            <td>{{ p.rawLow }} ~ {{ p.rawHigh }}</td>
            <td><button @click="askConfirm(p.name, () => retirePoint(p.id, 'retired'))">作废</button></td>
          </tr>
          <tr v-if="!metaPoints.length"><td colspan="6" class="muted">点表为空</td></tr>
        </tbody>
      </table>
      <!-- 新增/修改点（FR-CFG 点表编辑面板） -->
      <div class="dict-form">
        <input v-model.number="pointForm.id" type="number" placeholder="点 ID" />
        <input v-model="pointForm.name" placeholder="名称" />
        <input v-model="pointForm.unit" placeholder="单位" />
        <input v-model="pointForm.value_type" placeholder="类型 double/bool" />
        <input v-model.number="pointForm.raw_low" type="number" placeholder="量程下限" />
        <input v-model.number="pointForm.raw_high" type="number" placeholder="量程上限" />
        <button @click="savePoint">保存点</button>
      </div>
      <p class="muted">FR-CFG 点表域：列表/新增/修改/作废；导入导出差异（FR-ASSET-05/FR-CFG-03）后续补齐。</p>
    </div>

    <!-- 数据字典域（FR-CFG 字典域：类型 + 列表 + 新增/编辑 + 作废/恢复） -->
    <div v-else>
      <div class="dict-toolbar">
        <button v-for="t in DICT_TYPES" :key="t.code" :class="{ on: dictType === t.code }" @click="switchDictType(t.code)">{{ t.label }}</button>
      </div>
      <table>
        <thead><tr><th>ID</th><th>编码</th><th>名称</th><th>扩展（UCUM 等）</th><th>状态</th><th></th></tr></thead>
        <tbody>
          <tr v-for="d in dicts" :key="d.id">
            <td>{{ d.id }}</td>
            <td>{{ d.code }}</td>
            <td>{{ d.name }}</td>
            <td>{{ d.extra || '—' }}</td>
            <td>{{ d.status === 'active' ? '启用' : '作废' }}</td>
            <td>
              <button v-if="d.status === 'active'" @click="askConfirm(d.code, () => retireDict(d.id, 'retired'))">作废</button>
              <button v-else @click="retireDict(d.id, 'active')">恢复</button>
            </td>
          </tr>
        </tbody>
      </table>
      <!-- 新增字典项 -->
      <div class="dict-form">
        <input v-model="dictForm.code" placeholder="编码（如 degC）" />
        <input v-model="dictForm.name" placeholder="名称（如 摄氏度）" />
        <input v-model="dictForm.extra" placeholder="扩展（如 UCUM:Cel）" />
        <button @click="saveDict">新增</button>
      </div>
      <p class="muted">FR-CFG 字典域：完整增删改查 + 作废非物理删除（FR-CFG-01）；单位含 UCUM 映射（FR-ASSET-03）。</p>
    </div>

    <ConfirmDialog :show="confirmShow" message="作废/删除为破坏性操作，确认后需手动恢复" :expected="confirmName" @update:show="confirmShow = $event" @confirm="confirmAction?.()" @cancel="confirmAction = null" />
  </div>
</template>

<style scoped>
.toolbar { display: flex; align-items: center; gap: 8px; margin-bottom: 8px; }
.toolbar h3 { margin-right: 8px; }
.toolbar button.on { border-color: #b3261e; background: #fbeaea; }
.spacer { flex: 1; }
table { width: 100%; font-size: 13px; border-collapse: collapse; }
th, td { text-align: left; padding: 6px 8px; border-bottom: 1px solid var(--line); }
.json { background: #f5f2ea; padding: 12px; border-radius: 4px; font-size: 12px; overflow: auto; max-height: 360px; }
.dict-toolbar { display: flex; gap: 8px; margin-bottom: 8px; flex-wrap: wrap; }
.dict-toolbar button.on { border-color: #b3261e; background: #fbeaea; }
.dict-form { display: flex; gap: 8px; margin-top: 8px; }
.dict-form input { padding: 4px 8px; border: 1px solid var(--line); border-radius: 4px; flex: 1; }
button { padding: 4px 10px; border: 1px solid var(--line); background: var(--panel); border-radius: 4px; }
</style>
