export type LineStyle = {
  id: string;
  name: string;
  group: "静态" | "动态";
  stroke: string;
  strokeWidth: number;
  dash?: string;
  motion?: "flow" | "fast" | "slow";
  marker?: boolean;
  hint: string;
};

export const LINES: LineStyle[] = [
  { id: "pipe", name: "管路", group: "静态", stroke: "#8ea0ae", strokeWidth: 2.6, hint: "固定管路，不表示流动" },
  { id: "spare", name: "备用", group: "静态", stroke: "#6d7b86", strokeWidth: 2, dash: "7 5", hint: "未投运或备用管路" },
  { id: "cable", name: "电缆", group: "静态", stroke: "#d2a15a", strokeWidth: 2.2, hint: "动力电缆" },
  { id: "signal", name: "信号", group: "静态", stroke: "#7f93a3", strokeWidth: 1.4, dash: "1.2 3.2", hint: "测量或控制信号" },
  { id: "note", name: "标注", group: "静态", stroke: "#93a0ab", strokeWidth: 1, dash: "2 3", hint: "说明线，不表示工艺" },
  { id: "flow", name: "流动", group: "动态", stroke: "#7eb8c9", strokeWidth: 2.4, dash: "8 6", motion: "flow", marker: true, hint: "介质正在流动" },
  { id: "direction", name: "流向", group: "动态", stroke: "#e7ecef", strokeWidth: 2, dash: "10 4", motion: "slow", marker: true, hint: "只表示方向" },
  { id: "water", name: "水流", group: "动态", stroke: "#3d8eb5", strokeWidth: 2.8, dash: "11 6", motion: "flow", marker: true, hint: "水沿箭头流动" },
  { id: "air", name: "气流", group: "动态", stroke: "#c5d4de", strokeWidth: 2, dash: "4 7", motion: "fast", marker: true, hint: "风流" },
  { id: "coal", name: "煤流", group: "动态", stroke: "#c4a574", strokeWidth: 2.8, dash: "12 5", motion: "flow", marker: true, hint: "煤沿箭头移动" },
  { id: "trend", name: "趋势", group: "动态", stroke: "#d2a15a", strokeWidth: 2.2, dash: "3 4", motion: "slow", marker: true, hint: "状态变化方向" },
  { id: "fault", name: "故障", group: "动态", stroke: "#d26b62", strokeWidth: 2.2, dash: "3 3", motion: "fast", marker: true, hint: "故障或联锁关联" },
];

const BY_ID = new Map(LINES.map((line) => [line.id, line]));

export function lineById(id: string | undefined) {
  return (id && BY_ID.get(id)) || LINES[0];
}
