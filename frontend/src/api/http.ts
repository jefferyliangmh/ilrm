// REST 客户端（对应概要设计 §12.2；生产经 OIDC 令牌认证）。
import type { PointMeta, AuditEvent } from '../types'

const BASE = '/api'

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
  alarms: () => getJson<{ alarms: unknown[] }>('/alarms'),
  history: (pointIds: number[], fromNs: number, toNs: number) =>
    getJson<HistoryResponse>(`/history?points=${pointIds.join(',')}&from=${fromNs}&to=${toNs}`),
  stats: (pointId: number, fromNs: number, toNs: number) =>
    getJson<StatsResponse>(`/stats?point=${pointId}&from=${fromNs}&to=${toNs}`),
  audit: (token: string) => getJsonAuth<{ audit: AuditEvent[] }>('/audit', token),
  ack: async (id: string) => {
    const res = await fetch(`${BASE}/alarms/${id}/ack`, { method: 'POST' })
    if (!res.ok) throw new Error(`ack ${id} -> ${res.status}`)
  },
  shelve: async (id: string, reason: string) => {
    const res = await fetch(`${BASE}/alarms/${id}/shelve`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ reason }),
    })
    if (!res.ok) throw new Error(`shelve ${id} -> ${res.status}`)
  },
}
