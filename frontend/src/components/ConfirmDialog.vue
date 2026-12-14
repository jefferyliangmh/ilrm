<script setup lang="ts">
// 破坏性操作确认（FR-UX-06）：要求重复输入对象名才允许执行（作废/删除等）
// 用法：父组件 v-model:show + props.message/expected + @confirm/@cancel
import { ref, watch } from 'vue'

const props = defineProps<{ show: boolean; message: string; expected: string }>()
const emit = defineEmits<{ (e: 'update:show', v: boolean): void; (e: 'confirm'): void; (e: 'cancel'): void }>()

const input = ref('')
watch(() => props.show, (v) => { if (v) input.value = '' })

const canConfirm = () => input.value === props.expected
function submit() {
  if (!canConfirm()) return
  emit('confirm')
  emit('update:show', false)
}
function cancel() {
  emit('cancel')
  emit('update:show', false)
}
</script>

<template>
  <div v-if="show" class="overlay" @click.self="cancel">
    <div class="box" role="dialog" aria-label="确认操作">
      <h4>确认破坏性操作</h4>
      <p>{{ message }}</p>
      <p class="muted">请输入 <b>{{ expected }}</b> 以确认</p>
      <input v-model="input" :placeholder="'输入 ' + expected" @keyup.enter="submit" />
      <div class="btns">
        <button class="danger" :disabled="!canConfirm()" @click="submit">确认执行</button>
        <button @click="cancel">取消</button>
      </div>
    </div>
  </div>
</template>

<style scoped>
.overlay { position: fixed; inset: 0; background: rgba(0,0,0,0.35); display: flex; align-items: center; justify-content: center; z-index: 100; }
.box { background: var(--panel); padding: 20px; border-radius: 8px; min-width: 320px; }
.box input { width: 100%; padding: 6px 8px; border: 1px solid var(--line); border-radius: 4px; margin: 6px 0; }
.btns { display: flex; gap: 8px; justify-content: flex-end; margin-top: 10px; }
.btns button { padding: 6px 12px; border: 1px solid var(--line); border-radius: 4px; background: var(--panel); }
.btns .danger { background: #b3261e; color: #fff; border-color: #b3261e; }
.btns .danger:disabled { opacity: 0.4; }
</style>
