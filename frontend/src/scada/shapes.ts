import { Graph } from "@antv/x6";

let done = false;

export function registerMineShapes() {
  if (done) return;
  done = true;
  const body = {
    refWidth: "100%",
    refHeight: "100%",
    fill: "#1a222a",
    stroke: "#3c4b58",
    strokeWidth: 1.5,
    rx: 8,
    ry: 8,
  };
  const label = {
    refX: "50%",
    refY: "100%",
    y: -8,
    textAnchor: "middle",
    textVerticalAnchor: "bottom",
    fontSize: 12,
    fill: "#93a0ab",
  };
  const value = {
    refX: "50%",
    y: 20,
    textAnchor: "middle",
    fontSize: 14,
    fill: "#e7ecef",
    text: "—",
  };
  const specs: { name: string; w: number; h: number }[] = [
    { name: "mine-pump", w: 136, h: 100 },
    { name: "mine-valve", w: 92, h: 76 },
    { name: "mine-tank", w: 116, h: 190 },
    { name: "mine-sensor", w: 156, h: 78 },
    { name: "mine-fan", w: 128, h: 100 },
    { name: "mine-meter", w: 148, h: 82 },
    { name: "mine-belt", w: 240, h: 84 },
    { name: "mine-bin", w: 110, h: 150 },
    { name: "mine-hoist", w: 168, h: 100 },
    { name: "mine-breaker", w: 108, h: 76 },
  ];
  for (const spec of specs) {
    Graph.registerNode(
      spec.name,
      {
        inherit: "rect",
        width: spec.w,
        height: spec.h,
        markup: [
          { tagName: "rect", selector: "body" },
          { tagName: "text", selector: "value" },
          { tagName: "text", selector: "label" },
        ],
        attrs: { body, value, label },
      },
      true,
    );
  }
}
