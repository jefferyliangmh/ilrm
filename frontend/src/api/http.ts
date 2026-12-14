// REST 客户端（对应概要设计 §12.2；生产经 OIDC 令牌认证）。
import type { PointMeta, AuditEvent } from '../types'

const BASE = '/api'

// 认证令牌：存 localStorage（审计页输入后共享给报警确认/搁置；生产走 OIDC 完整登录流程）
const TOKEN_KEY = 'ilrm_token'
export function setToken(t: string) { localStorage.setItem(TOKEN_KEY, t) }
function authHeader(): HeadersInit {
  const t = localStorage.getItem(TOKEN_KEY) || ''
  return t ? { Authorization: `Bearer ${t}` } : {}
}

async function getJson<T>(path: string): Promise<T> {
  const res = await fetch(`${BASE}${path}`)
  if (!res.ok) throw new Error(`${path} -> ${res.status}`)
  return (await res.json()) as T
}

async function getJsonAuth<T>(path: string, token: string): Promise<T> {
  const res = await fetch(`${BASE}${path}`, { headers: { Authorization: `Bearer ${token}` } })
  if (!res.ok) throw new Error(`${path} -> ${res.status}`)
  return (await res.json()) as T
}

export interface Health { status: string }
export interface PointsResponse { count: number; points: PointMeta[] }

// 运维台/自监控（后端 /api/ops，FR-OBS-01 指标集 + FR-OPS 服务状态）
export interface OpsResponse {
  gateway: string
  version: string
  maintenance: boolean
  certDays: number
  timeDriftMs: number
  diskFreeGB: number
  msgRate: number
  queueDepth: number
  dropCount: number
  restartCount: number
  points: number
  wsClients: number
  sessions: { peer: string; connectedAtNs: number }[]
  auditEvents: number
  alarmEvents: number
  services: { name: string; up: boolean }[]
}

// 报警（后端 /api/alarms 返回的事件日志最新状态；DISTINCT ON (point_id,kind)）
export interface AlarmDto {
  id: number
  pointId: number
  kind: string
  priority: number
  state: string
  occurredAtNs: number
}

// 历史查询响应（后端 /api/history）
export interface HistoryResponse {
  points: number[]
  rows: { t: number; v: (number | null)[] }[] // t 为源时间 ms
}

// 点统计响应（后端 /api/stats）
export interface StatsResponse {
  point: number
  max: number | null
  maxT: number
  min: number | null
  minT: number
  alarmCount: number
}

export const http = {
  health: () => getJson<Health>('/health'),
  points: () => getJson<PointsResponse>('/points'),
  ops: () => getJson<OpsResponse>('/ops'),
  opsLogs: async (file: string, q: string) => {
    const res = await fetch(`${BASE}/ops/logs?file=${file}&q=${encodeURIComponent(q)}`)
    if (!res.ok) throw new Error(`logs -> ${res.status}`)
    return await res.text()
  },
  alarms: () => getJson<{ alarms: AlarmDto[] }>('/alarms'),
  history: (pointIds: number[], fromNs: number, toNs: number) =>
    getJson<HistoryResponse>(`/history?points=${pointIds.join(',')}&from=${fromNs}&to=${toNs}`),
  stats: (pointId: number, fromNs: number, toNs: number) =>
    getJson<StatsResponse>(`/stats?point=${pointId}&from=${fromNs}&to=${toNs}`),
  audit: (token: string) => getJsonAuth<{ audit: AuditEvent[] }>('/audit', token),
  gfxList: () => getJson<{ screens: { id: number; name: string; version: number; status: string }[] }>('/gfx'),
  metaPoints: () => getJson<{ points: { id: number; name: string; unit: string; type: string; rawLow: number | null; rawHigh: number | null }[] }>('/meta/points'),
  metaPointSave: async (p: { id: number; name: string; unit: string; value_type: string; raw_low: number | null; raw_high: number | null }) => {
    const res = await fetch(`${BASE}/meta/points`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(p) })
    if (!res.ok) throw new Error(`point save -> ${res.status}`)
  },
  metaPointRetire: async (id: number, status: string) => {
    const res = await fetch(`${BASE}/meta/points/${id}/retire`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ status }) })
    if (!res.ok) throw new Error(`point retire -> ${res.status}`)
  },
  dictList: (type: string) => getJson<{ dicts: { id: number; type: string; code: string; name: string; extra: string; status: string }[] }>(`/dict?type=${type}`),
  dictSave: async (type: string, code: string, name: string, extra: string) => {
    const res = await fetch(`${BASE}/dict`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ type, code, name, extra }) })
    if (!res.ok) throw new Error(`dict save -> ${res.status}`)
  },
  dictRetire: async (id: number, status: string) => {
    const res = await fetch(`${BASE}/dict/${id}/retire`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ status }) })
    if (!res.ok) throw new Error(`dict retire -> ${res.status}`)
  },
  alarmRules: () => getJson<{ rules: { id: number; pointId: number; kind: string; setpoint: number | null; deadband: number; onDelayMs: number; offDelayMs: number; priority: number; requiresAck: boolean; area: string; targetState: number | null; status: string }[] }>('/alarms/rules'),
  alarmRuleSave: async (r: { id?: number; pointId: number; kind: string; setpoint: number; deadband: number; onDelayMs: number; offDelayMs: number; priority: number; requiresAck: boolean; area: string; targetState: number }) => {
    const res = await fetch(`${BASE}/alarms/rules`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(r) })
    if (!res.ok) throw new Error(`alarm rule save -> ${res.status}`)
  },
  alarmRuleRetire: async (id: number, status: string) => {
    const res = await fetch(`${BASE}/alarms/rules/${id}/retire`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ status }) })
    if (!res.ok) throw new Error(`alarm rule retire -> ${res.status}`)
  },
  reports: () => getJson<{ reports: { id: number; name: string; version: number; status: string }[] }>('/reports'),
  reportSave: async (name: string, template: unknown) => {
    const res = await fetch(`${BASE}/reports`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ name, template }) })
    if (!res.ok) throw new Error(`report save -> ${res.status}`)
  },
  reportRun: async (id: number) => {
    const res = await fetch(`${BASE}/reports/${id}/run`, { method: 'POST' })
    if (!res.ok) throw new Error(`report run -> ${res.status}`)
    return await res.json() as { title: string; rows: { pointId: number; name: string; value: number | null; unit: string; style: string }[] }
  },
  gfxSave: async (name: string, screenJson: string) => {
    const res = await fetch(`${BASE}/gfx`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ name, screen_json: screenJson }),
    })
    if (!res.ok) throw new Error(`gfx save -> ${res.status}`)
  },
  gfxPublish: async (id: number) => {
    const res = await fetch(`${BASE}/gfx/${id}/publish`, { method: 'POST' })
    if (!res.ok) throw new Error(`gfx publish -> ${res.status}`)
  },
  gfxRetire: async (id: number, status: string) => {
    const res = await fetch(`${BASE}/gfx/${id}/retire`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ status }) })
    if (!res.ok) throw new Error(`gfx retire -> ${res.status}`)
  },
  gfxCopy: async (id: number) => {
    const res = await fetch(`${BASE}/gfx/${id}/copy`, { method: 'POST' })
    if (!res.ok) throw new Error(`gfx copy -> ${res.status}`)
  },
  gfxPublished: () => getJson<{ cells?: unknown[] }>('/gfx/published'),
  ack: async (id: number) => {
    const res = await fetch(`${BASE}/alarms/${id}/ack`, { method: 'POST', headers: authHeader() })
    if (!res.ok) throw new Error(`ack ${id} -> ${res.status}`)
  },
  shelve: async (id: number, reason: string) => {
    const res = await fetch(`${BASE}/alarms/${id}/shelve`, {
      method: 'POST',
      headers: { ...authHeader(), 'Content-Type': 'application/json' },
      body: JSON.stringify({ reason }),
    })
    if (!res.ok) throw new Error(`shelve ${id} -> ${res.status}`)
  },
}
