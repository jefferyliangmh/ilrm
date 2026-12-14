import { POINTS, seedScreens } from "./mine";
import type { Alarm, CellJSON, Live, PointDef, Quality, Screen, SymbolKind } from "./types";

export { POINTS, seedScreens };

export function judge(def: PointDef, value: number, quality: Quality): Alarm {
  if (quality !== "good") return "normal";
  if (def.kind === "discrete" && def.alarmEq != null && value === def.alarmEq) {
    return def.alarmLevel ?? "alarm";
  }
  if (def.kind === "analog") {
    if (def.tripHigh != null && value >= def.tripHigh) return "trip";
    if (def.alarmHigh != null && value >= def.alarmHigh) return "alarm";
    if (def.warnHigh != null && value >= def.warnHigh) return "warn";
  }
  return "normal";
}

export function deriveLive(id: string, value: number, at: number, quality?: Quality): Live {
  const def = POINTS[id];
  const q = quality ?? def?.qualityFixed ?? "good";
  return {
    value,
    quality: q,
    alarm: def ? judge(def, value, q) : "normal",
    at,
  };
}

export function formatLive(id: string, live: Live | undefined): string {
  const def = POINTS[id];
  if (!def || !live) return "—";
  if (live.quality === "bad") return "中断";
  if (live.quality === "stale") return "陈旧";
  if (def.kind === "discrete") return live.value ? (def.onText ?? "开") : (def.offText ?? "关");
  const n = live.value.toFixed(def.decimals ?? 1);
  return def.unit ? `${n} ${def.unit}` : n;
}

export function alarmLabel(alarm: Alarm, quality: Quality): string {
  if (quality === "bad") return "通信中断";
  if (quality === "stale") return "数据陈旧";
  if (alarm === "trip") return "断电";
  if (alarm === "feed") return "馈电异常";
  if (alarm === "alarm") return "报警";
  if (alarm === "warn") return "预警";
  return "正常";
}

export function pointIds(cells: CellJSON[] | null | undefined): string[] {
  if (!cells) return [];
  const ids: string[] = [];
  for (const cell of cells) {
    const id = cell.data?.pointId;
    if (id && !ids.includes(id)) ids.push(id);
  }
  return ids;
}

function endId(end: unknown): string {
  if (typeof end === "string") return end;
  if (end && typeof end === "object" && "cell" in end) return String((end as { cell: unknown }).cell);
  return "";
}

export function signature(cells: CellJSON[]): string {
  const nodes = cells
    .filter((c) => c.shape !== "edge")
    .map((c) => ({
      id: String(c.id ?? ""),
      x: Math.round(Number(c.x ?? 0)),
      y: Math.round(Number(c.y ?? 0)),
      shape: c.shape ?? "",
      name: c.data?.name ?? "",
      pointId: c.data?.pointId ?? "",
    }))
    .sort((a, b) => a.id.localeCompare(b.id));
  const edges = cells
    .filter((c) => c.shape === "edge")
    .map((c) => ({ id: String(c.id ?? ""), s: endId(c.source), t: endId(c.target) }))
    .sort((a, b) => a.id.localeCompare(b.id));
  return JSON.stringify({ nodes, edges });
}

export function screenStatus(screen: Screen): "unpublished" | "dirty" | "clean" {
  if (!screen.published) return "unpublished";
  if (signature(screen.draft) !== signature(screen.published)) return "dirty";
  return "clean";
}

export function validateCells(cells: CellJSON[]): string[] {
  const errors: string[] = [];
  const seen = new Set<string>();
  for (const cell of cells) {
    if (cell.shape === "edge") continue;
    const data = cell.data;
    const name = data?.name || String(cell.id ?? "图元");
    if (cell.id) {
      const id = String(cell.id);
      if (seen.has(id)) errors.push(`重复标识 ${id}`);
      seen.add(id);
    }
    if (!data?.requiresPoint) continue;
    if (!data.pointId) errors.push(`${name} 未绑定点`);
    else if (!POINTS[data.pointId]) errors.push(`${name} 的点不在目录中`);
  }
  return errors;
}

export const ROLE_LABEL: Record<string, string> = {
  operator: "值班监控员",
  dispatcher: "调度员",
  engineer: "专业工程师",
  publisher: "组态发布员",
};

export const PALETTE_ITEMS: { kind: SymbolKind; label: string }[] = [
  { kind: "sensor", label: "传感器" },
  { kind: "pump", label: "水泵" },
  { kind: "valve", label: "阀门" },
  { kind: "fan", label: "风机" },
  { kind: "hoist", label: "提升" },
  { kind: "breaker", label: "开关" },
  { kind: "tank", label: "水仓" },
  { kind: "meter", label: "仪表" },
  { kind: "belt", label: "皮带" },
  { kind: "bin", label: "煤仓" },
];
