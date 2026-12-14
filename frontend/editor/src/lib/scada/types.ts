export type Role = "operator" | "dispatcher" | "engineer" | "publisher";

export type Quality = "good" | "bad" | "stale";

export type Alarm = "normal" | "warn" | "alarm" | "trip" | "feed";

export type SymbolKind =
  | "pump"
  | "valve"
  | "tank"
  | "sensor"
  | "fan"
  | "meter"
  | "belt"
  | "bin"
  | "hoist"
  | "breaker"
  | "glyph"
  | "link"
  | "road"
  | "caption";

export type PointDef = {
  name: string;
  place: string;
  unit: string;
  kind: "analog" | "discrete";
  decimals?: number;
  min?: number;
  max?: number;
  warnHigh?: number;
  alarmHigh?: number;
  tripHigh?: number;
  onText?: string;
  offText?: string;
  alarmEq?: number;
  alarmLevel?: Alarm;
  controllable?: boolean;
  locked?: boolean;
  qualityFixed?: Quality;
};

export type Live = {
  value: number;
  quality: Quality;
  alarm: Alarm;
  at: number;
};

export type NodeData = {
  kind: SymbolKind;
  name: string;
  pointId?: string;
  symbolId?: string;
  requiresPoint?: boolean;
  line?: string;
};

export type CellJSON = {
  id?: string;
  shape?: string;
  x?: number;
  y?: number;
  width?: number;
  height?: number;
  data?: NodeData;
  source?: unknown;
  target?: unknown;
  attrs?: Record<string, Record<string, unknown>>;
  [key: string]: unknown;
};

export type Screen = {
  id: string;
  name: string;
  area: string;
  discipline: string;
  critical: boolean;
  summary: string;
  draft: CellJSON[];
  published: CellJSON[] | null;
  publishedAt: number | null;
  version: number;
};
