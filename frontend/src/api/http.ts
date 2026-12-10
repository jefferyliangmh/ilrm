// REST 客户端（对应概要设计 §12.2；生产经 OIDC 令牌认证）。
const BASE = '/api'

async function getJson<T>(path: string): Promise<T> {
  const res = await fetch(`${BASE}${path}`)
  if (!res.ok) throw new Error(`${path} -> ${res.status}`)
  return (await res.json()) as T
}

export interface Health { status: string }
export interface PointsResponse { points: number }

// 历史查询响应（后端 /api/history）
export interface HistoryResponse {
  points: number[]
  rows: { t: number; v: (number | null)[] }[] // t 为源时间 ms
}

export const http = {
  health: () => getJson<Health>('/health'),
  points: () => getJson<PointsResponse>('/points'),
  alarms: () => getJson<{ alarms: unknown[] }>('/alarms'),
  history: (pointIds: number[], fromNs: number, toNs: number) =>
    getJson<HistoryResponse>(`/history?points=${pointIds.join(',')}&from=${fromNs}&to=${toNs}`),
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
