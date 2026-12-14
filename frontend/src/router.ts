import { createRouter, createWebHistory } from 'vue-router'

export const router = createRouter({
  history: createWebHistory(),
  routes: [
    { path: '/', name: 'overview', component: () => import('./views/OverviewView.vue'), meta: { title: '概览' } },
    { path: '/realtime', name: 'realtime', component: () => import('./views/RealtimeValuesView.vue'), meta: { title: '实时值' } },
    { path: '/trend', name: 'trend', component: () => import('./views/TrendView.vue'), meta: { title: '趋势' } },
    { path: '/gfx', name: 'gfx', component: () => import('./views/GfxView.vue'), meta: { title: '组态' } },
    { path: '/mine', name: 'mine', component: () => import('./views/MineCatalog.vue'), meta: { title: '场所组态' } },
    { path: '/mine/:id', name: 'mine-run', component: () => import('./views/MineRun.vue'), meta: { title: '场所画面' } },
    { path: '/glyphs', name: 'glyphs', component: () => import('./views/GlyphLibrary.vue'), meta: { title: '图元库' } },
    { path: '/workspace', name: 'workspace', component: () => import('./views/WorkspaceView.vue'), meta: { title: '同屏' } },
    { path: '/gfx-editor', name: 'gfx-editor', component: () => import('./views/GfxEditor.vue'), meta: { title: '组态编辑器' } },
    { path: '/config', name: 'config', component: () => import('./views/ConfigView.vue'), meta: { title: '后台配置' } },
    { path: '/alarms', name: 'alarms', component: () => import('./views/AlarmsView.vue'), meta: { title: '报警' } },
    { path: '/audit', name: 'audit', component: () => import('./views/AuditView.vue'), meta: { title: '审计' } },
    { path: '/health', name: 'health', component: () => import('./views/HealthView.vue'), meta: { title: '系统健康' } },
    { path: '/ops', name: 'ops', component: () => import('./views/OpsView.vue'), meta: { title: '运维台' } },
    { path: '/reports', name: 'reports', component: () => import('./views/ReportsView.vue'), meta: { title: '报表' } },
  ],
})
