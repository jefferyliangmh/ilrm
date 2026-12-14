import { Dnd, Graph, History, Keyboard, Selection, Snapline, Transform, type Edge, type Node } from "@antv/x6";
import { POINTS, formatLive } from "./catalog";
import { glyphById, glyphUri } from "./glyphs";
import { lineById, type LineStyle } from "./lines";
import { useScada } from "./store";
import type { CellJSON, Live } from "./types";

const INK = "#e7ecef";
const MUTED = "#93a0ab";
const LINE = "#3c4b58";
const FILL = "#1a222a";
const OK = "#7dba8a";
const WARN = "#d2a15a";
const ALARM = "#d26b62";
const STALE = "#7f93a3";
const WATER = "#2f6f8f";

const FONT = '"Noto Sans SC","PingFang SC","Microsoft YaHei",sans-serif';
const MONO = 'ui-monospace,"Sarasa Mono SC",menlo,monospace';

const PORTS = {
  groups: {
    pin: {
      position: { name: "absolute" },
      attrs: {
        circle: {
          r: 4.5,
          magnet: true,
          stroke: "#f4f7f8",
          strokeWidth: 1.6,
          fill: "#101418",
        },
      },
    },
  },
  items: [
    { id: "c", group: "pin", args: { x: "50%", y: "50%" } },
    { id: "t", group: "pin", args: { x: "50%", y: "0%" } },
    { id: "b", group: "pin", args: { x: "50%", y: "100%" } },
    { id: "l", group: "pin", args: { x: "0%", y: "50%" } },
    { id: "r", group: "pin", args: { x: "100%", y: "50%" } },
    { id: "tl", group: "pin", args: { x: "0%", y: "0%" } },
    { id: "tr", group: "pin", args: { x: "100%", y: "0%" } },
    { id: "bl", group: "pin", args: { x: "0%", y: "100%" } },
    { id: "br", group: "pin", args: { x: "100%", y: "100%" } },
  ],
};

function ensurePorts(node: Node) {
  const data = node.getData() as { kind?: string } | undefined;
  if (!data || data.kind === "caption" || data.kind === "road") return;
  if (node.getPorts().length >= 9) return;
  node.prop("ports", PORTS);
}

function lineAttrs(spec: LineStyle, stroke = spec.stroke) {
  const motion =
    spec.motion === "fast" ? "scada-flow-fast" : spec.motion === "slow" ? "scada-flow-slow" : spec.motion ? "scada-flow" : "";
  return {
    stroke,
    strokeWidth: spec.strokeWidth,
    strokeDasharray: spec.dash ?? "",
    strokeLinecap: "round",
    strokeLinejoin: "round",
    class: motion,
    sourceMarker: null,
    targetMarker: spec.marker ? { name: "classic", size: 8, fill: stroke } : null,
  };
}

function applyLine(edge: Edge, stroke?: string) {
  const data = edge.getData() as { line?: string } | undefined;
  const spec = lineById(data?.line);
  edge.attr("line", lineAttrs(spec, stroke ?? spec.stroke));
}

let registered = false;

export function registerShapes() {
  if (registered) return;
  registered = true;

  const body = {
    refWidth: "100%",
    refHeight: "100%",
    fill: FILL,
    stroke: LINE,
    strokeWidth: 1.5,
    rx: 8,
    ry: 8,
  };
  const label = {
    refX: "50%",
    refY: "100%",
    y: -10,
    textAnchor: "middle",
    textVerticalAnchor: "bottom",
    fontSize: 13,
    fontFamily: FONT,
    fill: MUTED,
  };
  const value = {
    refX: "50%",
    y: 22,
    textAnchor: "middle",
    textVerticalAnchor: "middle",
    fontSize: 15,
    fontFamily: MONO,
    fill: INK,
    text: "—",
  };

  Graph.registerNode(
    "mine-pump",
    {
      inherit: "rect",
      width: 136,
      height: 100,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "circle", selector: "housing" },
        { tagName: "path", selector: "blade" },
        { tagName: "circle", selector: "lamp" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        housing: { cx: 36, cy: 40, r: 16, fill: "none", stroke: MUTED, strokeWidth: 1.6 },
        blade: {
          d: "M36 28 L42 46 L30 46 Z",
          fill: MUTED,
        },
        lamp: { cx: 118, cy: 18, r: 4, fill: STALE },
        value,
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-valve",
    {
      inherit: "rect",
      width: 88,
      height: 76,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "path", selector: "bow" },
        { tagName: "circle", selector: "lamp" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        bow: {
          d: "M18 28 L40 40 L18 52 Z M70 28 L48 40 L70 52 Z",
          fill: MUTED,
        },
        lamp: { cx: 74, cy: 14, r: 3.5, fill: STALE },
        value: { ...value, y: 18, fontSize: 13 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-tank",
    {
      inherit: "rect",
      width: 120,
      height: 230,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "rect", selector: "water" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        water: { x: 14, y: 120, width: 92, height: 80, fill: WATER, rx: 2 },
        value: { ...value, y: 36, fontSize: 16 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-sensor",
    {
      inherit: "rect",
      width: 156,
      height: 78,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "circle", selector: "lamp" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        lamp: { cx: 16, cy: 22, r: 4, fill: STALE },
        value: { ...value, refX: 28, textAnchor: "start", y: 22 },
        label: { ...label, refX: 12, textAnchor: "start" },
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-fan",
    {
      inherit: "rect",
      width: 124,
      height: 100,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "circle", selector: "housing" },
        { tagName: "path", selector: "blade" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        housing: { cx: 36, cy: 42, r: 16, fill: "none", stroke: MUTED, strokeWidth: 1.6 },
        blade: {
          d: "M36 28 V56 M22 42 H50 M26 32 L46 52 M46 32 L26 52",
          fill: "none",
          stroke: MUTED,
          strokeWidth: 1.4,
        },
        value: { ...value, refX: 64, textAnchor: "start", y: 36, fontSize: 13 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-meter",
    {
      inherit: "rect",
      width: 150,
      height: 84,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        value: { ...value, y: 30, fontSize: 18 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-belt",
    {
      inherit: "rect",
      width: 640,
      height: 84,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "path", selector: "chev" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        chev: {
          d: "M40 42 H560 M540 32 L560 42 L540 52",
          fill: "none",
          stroke: MUTED,
          strokeWidth: 1.6,
        },
        value: { ...value, y: 24 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-bin",
    {
      inherit: "rect",
      width: 120,
      height: 160,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "path", selector: "hopper" },
        { tagName: "rect", selector: "water" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        hopper: { d: "M24 90 H96 L78 132 H42 Z", fill: "none", stroke: MUTED, strokeWidth: 1.4 },
        water: { x: 28, y: 70, width: 64, height: 24, fill: "#5c5346" },
        value: { ...value, y: 28 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-hoist",
    {
      inherit: "rect",
      width: 168,
      height: 100,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "circle", selector: "housing" },
        { tagName: "path", selector: "blade" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        housing: { cx: 36, cy: 42, r: 14, fill: "none", stroke: MUTED, strokeWidth: 1.6 },
        blade: { d: "M36 28 V56 M22 42 H120", fill: "none", stroke: MUTED, strokeWidth: 1.5 },
        value: { ...value, refX: 62, textAnchor: "start", y: 36, fontSize: 13 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-breaker",
    {
      inherit: "rect",
      width: 108,
      height: 76,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "path", selector: "bow" },
        { tagName: "circle", selector: "lamp" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        bow: { d: "M22 48 H48 L70 26", fill: "none", stroke: MUTED, strokeWidth: 2 },
        lamp: { cx: 90, cy: 16, r: 3.5, fill: STALE },
        value: { ...value, y: 18, fontSize: 13 },
        label,
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-road",
    {
      inherit: "rect",
      width: 980,
      height: 168,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body: { ...body, fill: "#141b21", stroke: "#2c3a46", rx: 4 },
        label: {
          ...label,
          refY: 18,
          y: 0,
          textVerticalAnchor: "top",
          fill: "#6d7b86",
          fontSize: 12,
        },
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-caption",
    {
      inherit: "rect",
      width: 120,
      height: 28,
      markup: [{ tagName: "text", selector: "label" }],
      attrs: {
        label: {
          refX: 0,
          refY: "50%",
          textAnchor: "start",
          textVerticalAnchor: "middle",
          fontSize: 12,
          fontFamily: FONT,
          fill: MUTED,
        },
      },
    },
    true,
  );

  Graph.registerNode(
    "mine-glyph",
    {
      inherit: "rect",
      width: 120,
      height: 92,
      markup: [
        { tagName: "rect", selector: "body" },
        { tagName: "image", selector: "glyph" },
        { tagName: "text", selector: "value" },
        { tagName: "text", selector: "label" },
      ],
      attrs: {
        body,
        glyph: { x: 28, y: 4, width: 64, height: 48 },
        value: { ...value, y: 58, fontSize: 12 },
        label,
      },
    },
    true,
  );
}

export function makeGlyph(graph: Graph, symbolId: string) {
  const glyph = glyphById(symbolId);
  const name = glyph?.name ?? "未命名设备";
  const uri = glyph ? glyphUri(glyph.svg) : "";
  return graph.createNode({
    id: `n-${Math.random().toString(36).slice(2, 9)}`,
    shape: "mine-glyph",
    width: 120,
    height: 92,
    data: { kind: "glyph", symbolId, name, requiresPoint: true },
    attrs: {
      label: { text: name },
      glyph: { "xlink:href": uri, href: uri },
    },
  });
}

function tone(live: Live | undefined): { stroke: string; dash: string } {
  if (!live || live.quality === "bad" || live.quality === "stale") {
    return { stroke: STALE, dash: "4 3" };
  }
  if (live.alarm === "trip" || live.alarm === "alarm" || live.alarm === "feed") {
    return { stroke: ALARM, dash: "0" };
  }
  if (live.alarm === "warn") return { stroke: WARN, dash: "0" };
  return { stroke: OK, dash: "0" };
}

const paintKey = new WeakMap<object, string>();

function paintNode(
  node: Node,
  live: Record<string, Live>,
  selectedId: string | null,
  prevLive?: Record<string, Live> | null,
) {
  const data = node.getData() as { kind?: string; pointId?: string; name?: string } | undefined;
  if (!data || data.kind === "caption" || data.kind === "road") return;
  if (prevLive && node.id !== selectedId) {
    const same = data.pointId ? prevLive[data.pointId] === live[data.pointId] : true;
    if (same) return;
  }
  const sample = data.pointId ? live[data.pointId] : undefined;
  const color = tone(sample);
  const alarm =
    !!sample &&
    sample.quality === "good" &&
    (sample.alarm === "alarm" || sample.alarm === "trip" || sample.alarm === "feed");
  const selected = node.id === selectedId;
  const stroke = selected ? "#f7fafc" : color.stroke;
  const text = data.pointId ? formatLive(data.pointId, sample) : "未绑定";
  let water = "";
  if (data.kind === "tank" || data.kind === "bin") {
    const def = data.pointId ? POINTS[data.pointId] : undefined;
    const size = node.size();
    const min = def?.min ?? 0;
    const max = def?.max ?? 1;
    const ratio =
      sample && sample.quality === "good"
        ? Math.min(1, Math.max(0, (sample.value - min) / (max - min || 1)))
        : 0.15;
    const inner = data.kind === "tank" ? size.height - 78 : 70;
    water = String(Math.round(Math.max(8, inner * ratio)));
  }
  const key = `${text}|${stroke}|${selected ? 1 : 0}|${data.name ?? ""}|${water}|${alarm ? 1 : 0}`;
  if (paintKey.get(node) === key) return;
  paintKey.set(node, key);
  const attrs: Record<string, Record<string, unknown>> = {
    body: {
      stroke,
      strokeWidth: selected ? 3.2 : 1.5,
      strokeDasharray: selected ? "0" : color.dash,
      class: alarm ? "scada-alarm" : "",
    },
    value: { text, fill: sample?.quality === "good" ? INK : STALE },
    label: { text: data.name ?? "" },
  };
  if (data.kind === "pump" || data.kind === "valve" || data.kind === "sensor" || data.kind === "breaker") {
    attrs.lamp = { fill: alarm ? ALARM : color.stroke };
  }
  node.attr(attrs as never);
  if (water) {
    const size = node.size();
    const h = Number(water);
    const y = data.kind === "tank" ? size.height - 28 - h : 96 - h;
    node.attr({
      water: {
        y,
        height: h,
        width: data.kind === "tank" ? size.width - 28 : 64,
        fill: data.kind === "bin" ? "#5c5346" : WATER,
      },
    });
  }
}

function paintEdge(
  edge: Edge,
  live: Record<string, Live>,
  selectedId: string | null,
  prevLive?: Record<string, Live> | null,
) {
  const data = edge.getData() as { line?: string; pointId?: string } | undefined;
  if (prevLive && edge.id !== selectedId) {
    const same = data?.pointId ? prevLive[data.pointId] === live[data.pointId] : true;
    if (same) return;
  }
  const spec = lineById(data?.line);
  const sample = data?.pointId ? live[data.pointId] : undefined;
  const follow = sample ? tone(sample).stroke : spec.stroke;
  const selected = edge.id === selectedId;
  const stroke = selected ? "#f7fafc" : follow;
  const width = selected ? spec.strokeWidth + 1.2 : spec.strokeWidth;
  const key = `${spec.id}|${stroke}|${width}`;
  if (paintKey.get(edge) === key) return;
  paintKey.set(edge, key);
  applyLine(edge, stroke);
  if (width !== spec.strokeWidth) edge.attr("line/strokeWidth", width);
}

export function paintGraph(
  graph: Graph,
  live: Record<string, Live>,
  selectedId: string | null,
  prevLive?: Record<string, Live> | null,
) {
  for (const node of graph.getNodes()) paintNode(node, live, selectedId, prevLive);
  for (const edge of graph.getEdges()) paintEdge(edge, live, selectedId, prevLive);
}

function currentLive() {
  const state = useScada.getState();
  return state.replay && state.replayFrame ? state.replayFrame : state.live;
}

function hydrateCells(cells: CellJSON[]): CellJSON[] {
  return cells.map((cell) => {
    const symbolId = cell.data?.symbolId;
    if (!symbolId) return cell;
    const glyph = glyphById(symbolId);
    if (!glyph) return cell;
    const uri = glyphUri(glyph.svg);
    return {
      ...cell,
      attrs: {
        ...cell.attrs,
        glyph: { ...(cell.attrs?.glyph ?? {}), href: uri, "xlink:href": uri },
      },
    };
  });
}

export function readCells(graph: Graph): CellJSON[] {
  const json = graph.toJSON() as { cells?: CellJSON[] };
  return (json.cells ?? []).map((cell) => {
    const glyph = cell.attrs?.glyph;
    if (!glyph) return cell;
    const next = { ...glyph };
    delete next.href;
    delete next["xlink:href"];
    return { ...cell, attrs: { ...cell.attrs, glyph: next } };
  });
}

export type CanvasApi = {
  drag: (symbolId: string, ev: MouseEvent) => void;
  undo: () => void;
  redo: () => void;
  removeSelected: () => void;
  zoomFit: () => void;
  focus: (id: string) => void;
  updateSelected: (patch: { name?: string; pointId?: string }) => void;
  addGlyphAt: (symbolId: string, x: number, y: number) => string;
  dropGlyph: (symbolId: string, clientX: number, clientY: number) => boolean;
  setLine: (lineId: string) => void;
  setEdgePoint: (pointId: string) => void;
  align: (how: "left" | "hcenter" | "right" | "top" | "vcenter" | "bottom") => void;
  distribute: (axis: "x" | "y") => void;
  setRouter: (name: "manhattan" | "orth" | "normal") => void;
  showGrid: (on: boolean) => void;
  snapGrid: () => void;
};

export function mountGraph(options: {
  container: HTMLElement;
  mode: "edit" | "run";
  cells: CellJSON[];
  onSelect: (id: string | null) => void;
  onDraft: (cells: CellJSON[]) => void;
  onPlace?: (x: number, y: number) => boolean;
  getLine?: () => string;
  getRouter?: () => string;
  onView?: (view: { tx: number; ty: number; scale: number }) => void;
}): { graph: Graph; api: CanvasApi; dispose: () => void } {
  registerShapes();
  const edgeFactory: { graph?: Graph } = {};
  const graph = new Graph({
    container: options.container,
    async: false,
    autoResize: true,
    background: { color: "#101418" },
    grid:
      options.mode === "edit"
        ? {
            visible: true,
            size: 10,
            type: "doubleMesh",
            args: [
              { color: "#314352", thickness: 1 },
              { color: "#7f97a8", thickness: 1.4, factor: 5 },
            ],
          }
        : { visible: false },
    panning: { enabled: true },
    mousewheel: {
      enabled: true,
      modifiers: null,
      minScale: 0.35,
      maxScale: 1.8,
      zoomAtMousePosition: true,
    },
    interacting:
      options.mode === "edit"
        ? { nodeMovable: true, edgeMovable: true, vertexMovable: true, arrowheadMovable: true, magnetConnectable: true }
        : {
            nodeMovable: false,
            edgeMovable: false,
            vertexMovable: false,
            arrowheadMovable: false,
            edgeLabelMovable: false,
            magnetConnectable: false,
          },
    connecting:
      options.mode === "edit"
        ? {
            snap: { radius: 28 },
            allowBlank: false,
            allowLoop: false,
            allowNode: false,
            allowEdge: false,
            allowPort: true,
            highlight: true,
            anchor: "center",
            connectionPoint: "anchor",
            router: { name: "manhattan" },
            connector: { name: "rounded" },
            createEdge(): Edge {
              const spec = lineById(edgeFactory.graph ? options.getLine?.() : "pipe");
              return edgeFactory.graph!.createEdge({
                data: { kind: "link", line: spec.id, name: spec.name },
                attrs: { line: lineAttrs(spec) },
                router: { name: options.getRouter?.() || "manhattan" },
                connector: { name: "rounded" },
                zIndex: 0,
              });
            },
          }
        : undefined,
    highlighting: {
      magnetAvailable: { name: "stroke", args: { attrs: { fill: "#7dba8a", stroke: "#f7fafc" } } },
      magnetAdsorbed: { name: "stroke", args: { attrs: { fill: "#d2a15a", stroke: "#f7fafc" } } },
    },
  });
  edgeFactory.graph = graph;

  let history: History | null = null;
  let dnd: Dnd | null = null;
  let suppress = true;

  if (options.mode === "edit") {
    graph.use(
      new Snapline({
        enabled: true,
        tolerance: 6,
        sharp: true,
        resizing: true,
        clean: 800,
      }),
    );
    graph.use(
      new Selection({
        enabled: true,
        multiple: true,
        multipleSelectionModifiers: ["shift", "ctrl", "meta"],
        rubberband: true,
        modifiers: "shift",
        showNodeSelectionBox: true,
        showEdgeSelectionBox: true,
        movable: true,
      }),
    );
    graph.use(
      new Transform({
        resizing: { enabled: true, minWidth: 48, minHeight: 36, orthogonal: false },
        rotating: false,
      }),
    );
    history = new History({ enabled: true });
    graph.use(history);
    graph.use(new Keyboard({ enabled: true }));
    dnd = new Dnd({
      target: graph,
      scaled: false,
      getDragNode: (node) => node.clone(),
      getDropNode: (node) => node.clone(),
    });
  }

  graph.fromJSON({ cells: hydrateCells(options.cells) as never });
  for (const node of graph.getNodes()) ensurePorts(node);
  const fit = () => graph.zoomToFit({ padding: 36, maxScale: 1 });
  fit();
  requestAnimationFrame(() => {
    fit();
    const t = graph.translate();
    options.onView?.({ tx: t.tx, ty: t.ty, scale: graph.zoom() });
  });
  const emitView = () => {
    const t = graph.translate();
    options.onView?.({ tx: t.tx, ty: t.ty, scale: graph.zoom() });
  };
  graph.on("scale", emitView);
  graph.on("translate", emitView);

  const onPlaceRef = { current: options.onPlace };
  onPlaceRef.current = options.onPlace;

  const emit = () => {
    if (suppress) return;
    options.onDraft(readCells(graph));
  };
  let draftTimer: ReturnType<typeof setTimeout> | null = null;
  const schedule = () => {
    if (draftTimer) clearTimeout(draftTimer);
    draftTimer = setTimeout(emit, 180);
  };

  let currentId: string | null = null;
  const picker = graph as Graph & {
    select?: (cell: unknown) => void;
    cleanSelection?: () => void;
    resetSelection?: (cells: unknown) => void;
  };
  const focusCell = (id: string) => {
    currentId = id;
    const cell = graph.getCellById(id);
    if (cell) picker.resetSelection?.(cell);
    graph.getEdges().forEach((edge) => {
      if (edge.id !== id) edge.removeTools();
    });
    options.onSelect(id);
  };
  graph.on("node:click", ({ node }) => {
    currentId = node.id;
    options.onSelect(node.id);
  });
  graph.on("edge:click", ({ edge }) => {
    currentId = edge.id;
    graph.getEdges().forEach((item) => {
      if (item.id !== edge.id) item.removeTools();
    });
    edge.addTools([
      { name: "vertices", args: { attrs: { r: 5, fill: "#f7fafc", stroke: "#101418" } } },
      { name: "segments", args: { attrs: { fill: "#b7c6d2" } } },
      { name: "source-arrowhead" },
      { name: "target-arrowhead" },
    ]);
    options.onSelect(edge.id);
  });
  graph.on("blank:click", ({ x, y }) => {
    if (onPlaceRef.current?.(x, y)) return;
    currentId = null;
    picker.cleanSelection?.();
    graph.getEdges().forEach((edge) => edge.removeTools());
    options.onSelect(null);
  });
  if (options.mode === "edit") {
    graph.on("node:moved", ({ node }) => {
      const p = node.position();
      const x = Math.round(p.x / 10) * 10;
      const y = Math.round(p.y / 10) * 10;
      if (x !== p.x || y !== p.y) node.position(x, y);
      schedule();
    });
    graph.on("node:resized", schedule);
    graph.on("edge:connected", schedule);
    graph.on("cell:added", schedule);
    graph.on("cell:removed", schedule);
    graph.on("cell:change:data", schedule);
    graph.on("cell:change:vertices", schedule);
    graph.on("cell:change:source", schedule);
    graph.on("cell:change:target", schedule);
  }

  const onKey = (event: KeyboardEvent) => {
    if (options.mode !== "edit") return;
    const tag = (event.target as HTMLElement | null)?.tagName;
    if (tag === "INPUT" || tag === "SELECT" || tag === "TEXTAREA") return;
    if (event.key === "Delete" || event.key === "Backspace") {
      const selected = graph.getSelectedCells?.() ?? [];
      if (!selected.length && !currentId) return;
      event.preventDefault();
      if (selected.length) graph.removeCells(selected);
      else graph.getCellById(currentId!)?.remove();
      currentId = null;
      options.onSelect(null);
    }
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "d" && currentId) {
      event.preventDefault();
      const cell = graph.getCellById(currentId);
      if (!cell?.isNode()) return;
      const pos = cell.position();
      const clone = cell.clone();
      clone.position(pos.x + 24, pos.y + 24);
      graph.addNode(clone);
      ensurePorts(clone);
      focusCell(clone.id);
    }
    const nudge =
      event.key === "ArrowLeft" ? [-10, 0] : event.key === "ArrowRight" ? [10, 0] : event.key === "ArrowUp" ? [0, -10] : event.key === "ArrowDown" ? [0, 10] : null;
    if (nudge) {
      const nodes = (graph.getSelectedCells?.() ?? []).filter((cell) => cell.isNode());
      if (!nodes.length && currentId) {
        const cell = graph.getCellById(currentId);
        if (cell?.isNode()) nodes.push(cell);
      }
      if (!nodes.length) return;
      event.preventDefault();
      graph.startBatch("nudge");
      for (const node of nodes) {
        const pos = node.position();
        node.position(pos.x + nudge[0], pos.y + nudge[1]);
      }
      graph.stopBatch("nudge");
      schedule();
    }
  };
  window.addEventListener("keydown", onKey);

  requestAnimationFrame(() => {
    suppress = false;
  });

  const api: CanvasApi = {
    drag: (symbolId, ev) => {
      if (!dnd) return;
      dnd.start(makeGlyph(graph, symbolId), ev);
    },
    undo: () => history?.undo(),
    redo: () => history?.redo(),
    removeSelected: () => {
      const selected = graph.getSelectedCells?.() ?? [];
      if (selected.length) graph.removeCells(selected);
      else if (currentId) {
        graph.getCellById(currentId)?.remove();
      }
      currentId = null;
      options.onSelect(null);
    },
    zoomFit: () => graph.zoomToFit({ padding: 28, maxScale: 1 }),
    focus: (id) => {
      const cell = graph.getCellById(id);
      if (cell) {
        currentId = id;
        graph.centerCell(cell);
      }
    },
    updateSelected: (patch) => {
      if (!currentId) return;
      const cell = graph.getCellById(currentId);
      if (!cell?.isNode()) return;
      const prev = (cell.getData() ?? {}) as Record<string, unknown>;
      const next = { ...prev, ...patch };
      if (patch.pointId === "") delete next.pointId;
      cell.setData(next, { overwrite: true });
      if (patch.name != null) cell.attr("label/text", patch.name);
      paintKey.delete(cell);
      paintNode(cell, currentLive(), currentId);
    },
    addGlyphAt: (symbolId, x, y) => {
      const node = makeGlyph(graph, symbolId);
      node.position(Math.round((x - 60) / 10) * 10, Math.round((y - 46) / 10) * 10);
      node.setZIndex(2);
      graph.addNode(node);
      ensurePorts(node);
      focusCell(node.id);
      return node.id;
    },
    dropGlyph: (symbolId, clientX, clientY) => {
      const rect = options.container.getBoundingClientRect();
      if (clientX < rect.left || clientX > rect.right || clientY < rect.top || clientY > rect.bottom) {
        return false;
      }
      const local = graph.clientToLocal(clientX, clientY);
      const node = makeGlyph(graph, symbolId);
      node.position(Math.round((local.x - 60) / 10) * 10, Math.round((local.y - 46) / 10) * 10);
      node.setZIndex(2);
      graph.addNode(node);
      ensurePorts(node);
      focusCell(node.id);
      return true;
    },
    setLine: (lineId) => {
      if (!currentId) return;
      const cell = graph.getCellById(currentId);
      if (!cell?.isEdge()) return;
      const spec = lineById(lineId);
      const prev = (cell.getData() ?? {}) as Record<string, unknown>;
      cell.setData({ ...prev, kind: "link", line: spec.id, name: spec.name }, { overwrite: true });
      paintKey.delete(cell);
      paintEdge(cell, currentLive(), currentId);
    },
    setEdgePoint: (pointId) => {
      if (!currentId) return;
      const cell = graph.getCellById(currentId);
      if (!cell?.isEdge()) return;
      const prev = (cell.getData() ?? {}) as Record<string, unknown>;
      const next: Record<string, unknown> = { ...prev, kind: "link" };
      if (pointId) next.pointId = pointId;
      else delete next.pointId;
      cell.setData(next, { overwrite: true });
      paintKey.delete(cell);
      paintEdge(cell, currentLive(), currentId);
    },
    align: (how) => {
      const nodes = graph.getSelectedCells().filter((cell) => cell.isNode());
      if (nodes.length < 2) return;
      graph.startBatch("align");
      const boxes = nodes.map((node) => ({ node, box: node.getBBox() }));
      if (how === "left") {
        const x = Math.min(...boxes.map((item) => item.box.x));
        boxes.forEach((item) => item.node.position(x, item.box.y));
      } else if (how === "right") {
        const right = Math.max(...boxes.map((item) => item.box.x + item.box.width));
        boxes.forEach((item) => item.node.position(right - item.box.width, item.box.y));
      } else if (how === "hcenter") {
        const mid = boxes.reduce((sum, item) => sum + item.box.x + item.box.width / 2, 0) / boxes.length;
        boxes.forEach((item) => item.node.position(mid - item.box.width / 2, item.box.y));
      } else if (how === "top") {
        const y = Math.min(...boxes.map((item) => item.box.y));
        boxes.forEach((item) => item.node.position(item.box.x, y));
      } else if (how === "bottom") {
        const bottom = Math.max(...boxes.map((item) => item.box.y + item.box.height));
        boxes.forEach((item) => item.node.position(item.box.x, bottom - item.box.height));
      } else {
        const mid = boxes.reduce((sum, item) => sum + item.box.y + item.box.height / 2, 0) / boxes.length;
        boxes.forEach((item) => item.node.position(item.box.x, mid - item.box.height / 2));
      }
      graph.stopBatch("align");
      schedule();
    },
    distribute: (axis) => {
      const nodes = graph.getSelectedCells().filter((cell) => cell.isNode());
      if (nodes.length < 3) return;
      graph.startBatch("distribute");
      const boxes = nodes
        .map((node) => ({ node, box: node.getBBox() }))
        .sort((a, b) => (axis === "x" ? a.box.x - b.box.x : a.box.y - b.box.y));
      const first = boxes[0];
      const last = boxes[boxes.length - 1];
      if (axis === "x") {
        const span = last.box.x + last.box.width - first.box.x;
        const gap = (span - boxes.reduce((sum, item) => sum + item.box.width, 0)) / (boxes.length - 1);
        let x = first.box.x;
        boxes.forEach((item) => {
          item.node.position(x, item.box.y);
          x += item.box.width + gap;
        });
      } else {
        const span = last.box.y + last.box.height - first.box.y;
        const gap = (span - boxes.reduce((sum, item) => sum + item.box.height, 0)) / (boxes.length - 1);
        let y = first.box.y;
        boxes.forEach((item) => {
          item.node.position(item.box.x, y);
          y += item.box.height + gap;
        });
      }
      graph.stopBatch("distribute");
      schedule();
    },
    setRouter: (name) => {
      const edges = graph.getSelectedCells().filter((cell) => cell.isEdge());
      const current = currentId ? graph.getCellById(currentId) : null;
      const list = edges.length ? edges : current?.isEdge() ? [current] : [];
      list.forEach((edge) => {
        edge.setRouter(name);
        edge.setConnector(name === "normal" ? "normal" : "rounded");
      });
      schedule();
    },
    showGrid: (on) => {
      if (on) graph.showGrid();
      else graph.hideGrid();
    },
    snapGrid: () => {
      const selected = graph.getSelectedCells().filter((cell) => cell.isNode());
      const current = currentId ? graph.getCellById(currentId) : null;
      const nodes = selected.length ? selected : current?.isNode() ? [current] : [];
      if (!nodes.length) return;
      graph.startBatch("snap");
      for (const node of nodes) {
        const pos = node.position();
        node.position(Math.round(pos.x / 10) * 10, Math.round(pos.y / 10) * 10);
      }
      graph.stopBatch("snap");
      schedule();
    },
  };

  return {
    graph,
    api,
    dispose: () => {
      if (draftTimer) clearTimeout(draftTimer);
      window.removeEventListener("keydown", onKey);
      graph.dispose();
    },
  };
}
