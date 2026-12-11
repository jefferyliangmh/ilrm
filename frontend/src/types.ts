// 实时数据类型：与 proto/realtime.proto 对应（浏览器侧用 Protobuf 生成代码时替换为生成类型）。
export type Quality = 'BAD' | 'UNCERTAIN' | 'GOOD'

export interface Sample {
  pointId: number
  ingressTsNs: number
  sourceTsNs: number
  quality: Quality
  statusCode: number
  sequence: number
  value?: number | boolean
}

export type FrameKind = 'SNAPSHOT' | 'DELTA' | 'HEARTBEAT' | 'SUBACK' | 'ERROR'

export interface Frame {
  kind: FrameKind
  tsNs: number
  samples?: Sample[]
  errorReason?: string
}

export interface AlarmSummary {
  id: number
  pointId: number
  name: string
  kind: string
  priority: 1 | 2 | 3 | 4
  state: 'NORM' | 'UNACK' | 'ACKED' | 'RTNUN' | 'SHELVED' | 'DSUPPR' | 'RUNSUPP' | 'OOS'
  active: boolean
  ackRequired: boolean
  occurredAtNs: number
}

// 趋势图系列定义（多 Y 轴 + 模拟量/数字量同屏）
export interface SeriesDef {
  id: string
  label: string
  color: string
  unit?: string
  kind?: 'analog' | 'digital' // 模拟量=连续线；数字量=0/1 阶梯
  axisId?: string             // Y 轴分组：相同 axisId 共享一个 Y 轴；缺省=id
  min?: number                // 数字量/固定量程轴的显式下界（可选）
  max?: number                // 数字量/固定量程轴的显式上界（可选）
}

// 历史查询结果单点（多系列对齐到同一时间戳）
export interface HistoryRow {
  t: number          // 源时间（ms）
  values: (number | null)[]
}

// 点元数据（后端 /api/points，含单位）
export interface PointMeta {
  id: number
  name: string
  unit: string
  type: 'analog' | 'digital'
}

// 审计事件（后端 /api/audit，FR-SEC-01）
export interface AuditEvent {
  ts_ns: number
  seq: number
  actor_id: number
  action: number
  resource: number
  result: number
}

// ---- 组态画面（FR-GFX：编辑与运行共享同一份 JSON）----
export type GfxType = 'rect' | 'circle' | 'text' | 'value' | 'bar' | 'lamp' | 'pipe'

export interface GfxElement {
  id: string            // 图元唯一 ID
  type: GfxType
  x: number; y: number  // 左上角坐标（画布坐标系）
  w: number; h: number  // 尺寸（circle 用 w 作直径）
  label?: string        // 文本标签
  fill?: string         // 填充色
  stroke?: string       // 描边色
  pointId?: number      // 动态绑定（改值/改色/改高度）
  valueMin?: number     // 模拟量映射下界（bar 高度/value 阈值）
  valueMax?: number     // 模拟量映射上界
  locked?: boolean      // 锁定（不可拖动/编辑）
}

export interface GfxScreen {
  version: number       // 不可变版本（FR-ASSET-04 / FR-HMI-06）
  name: string
  width: number
  height: number
  elements: GfxElement[]
}
