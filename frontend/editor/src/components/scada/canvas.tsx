import { useEffect, useRef, useState } from "react";
import type { CanvasApi } from "@/lib/scada/engine";
import { useScada } from "@/lib/scada/store";
import type { CellJSON, Live } from "@/lib/scada/types";

type View = { tx: number; ty: number; scale: number };

function tickStep(scale: number) {
  const raw = 72 / Math.max(scale, 0.2);
  return [10, 20, 50, 100, 200, 500, 1000].find((step) => step >= raw) ?? 1000;
}

function Ruler({
  axis,
  length,
  origin,
  scale,
  cursor,
}: {
  axis: "x" | "y";
  length: number;
  origin: number;
  scale: number;
  cursor: number | null;
}) {
  const step = tickStep(scale);
  const start = Math.floor(-origin / scale / step) * step - step;
  const end = Math.ceil((length - origin) / scale / step) * step + step;
  const marks: { g: number; px: number }[] = [];
  for (let g = start; g <= end; g += step) {
    const px = g * scale + origin;
    if (px < -20 || px > length + 20) continue;
    marks.push({ g, px });
  }
  return (
    <div className="relative h-full w-full overflow-hidden bg-[#161c22] text-[10px] text-[#93a0ab]">
      {marks.map((mark) => (
        <span
          key={mark.g}
          className="absolute leading-none"
          style={
            axis === "x"
              ? { left: mark.px, top: 2, borderLeft: "1px solid #8ea4b4", height: 8, paddingLeft: 2 }
              : { top: mark.px, left: 2, borderTop: "1px solid #8ea4b4", width: 8, paddingTop: 1 }
          }
        >
          {mark.g}
        </span>
      ))}
      {cursor != null ? (
        <span
          className="absolute bg-[#e7ecef]"
          style={axis === "x" ? { left: cursor, top: 0, width: 1, height: "100%" } : { top: cursor, left: 0, height: 1, width: "100%" }}
        />
      ) : null}
    </div>
  );
}

export function ScadaCanvas({
  mode,
  cells,
  reloadKey,
  selectedId,
  onSelect,
  onDraft,
  onReady,
  onPlace,
  getLine,
  getRouter,
}: {
  mode: "edit" | "run";
  cells: CellJSON[];
  reloadKey: string;
  selectedId: string | null;
  onSelect: (id: string | null) => void;
  onDraft?: (cells: CellJSON[]) => void;
  onReady?: (api: CanvasApi | null) => void;
  onPlace?: (x: number, y: number) => boolean;
  getLine?: () => string;
  getRouter?: () => string;
}) {
  const host = useRef<HTMLDivElement>(null);
  const graphRef = useRef<{
    paint: (live: Record<string, Live>, id: string | null, prev?: Record<string, Live> | null) => void;
  } | null>(null);
  const cellsRef = useRef(cells);
  const selectedRef = useRef(selectedId);
  const onSelectRef = useRef(onSelect);
  const onDraftRef = useRef(onDraft);
  const onReadyRef = useRef(onReady);
  const onPlaceRef = useRef(onPlace);
  const getLineRef = useRef(getLine);
  const getRouterRef = useRef(getRouter);
  const [view, setView] = useState<View>({ tx: 0, ty: 0, scale: 1 });
  const [size, setSize] = useState({ w: 0, h: 0 });
  const [cursor, setCursor] = useState<{ x: number; y: number; gx: number; gy: number } | null>(null);
  cellsRef.current = cells;
  selectedRef.current = selectedId;
  onSelectRef.current = onSelect;
  onDraftRef.current = onDraft;
  onReadyRef.current = onReady;
  onPlaceRef.current = onPlace;
  getLineRef.current = getLine;
  getRouterRef.current = getRouter;

  useEffect(() => {
    let dead = false;
    let dispose = () => {};
    const hostEl = host.current;
    if (!hostEl) return;
    void import("@/lib/scada/engine").then((engine) => {
      if (dead) return;
      const mounted = engine.mountGraph({
        container: hostEl,
        mode,
        cells: cellsRef.current,
        onSelect: (id) => onSelectRef.current(id),
        onDraft: (next) => onDraftRef.current?.(next),
        onPlace: (x, y) => onPlaceRef.current?.(x, y) ?? false,
        getLine: () => getLineRef.current?.() ?? "pipe",
        getRouter: () => getRouterRef.current?.() ?? "manhattan",
        onView: (next) => setView(next),
      });
      const paint = () => {
        const state = useScada.getState();
        const live = state.replay && state.replayFrame ? state.replayFrame : state.live;
        engine.paintGraph(mounted.graph, live, selectedRef.current);
      };
      graphRef.current = {
        paint: (nextLive, id, prev) => engine.paintGraph(mounted.graph, nextLive, id, prev),
      };
      paint();
      onReadyRef.current?.(mounted.api);
      dispose = () => {
        graphRef.current = null;
        onReadyRef.current?.(null);
        mounted.dispose();
      };
    });
    return () => {
      dead = true;
      dispose();
    };
  }, [reloadKey, mode]);

  useEffect(() => {
    return useScada.subscribe((state, prev) => {
      if (state.live === prev.live && state.replay === prev.replay && state.replayFrame === prev.replayFrame) return;
      const live = state.replay && state.replayFrame ? state.replayFrame : state.live;
      const before = prev.replay && prev.replayFrame ? prev.replayFrame : prev.live;
      graphRef.current?.paint(live, selectedRef.current, before);
    });
  }, []);

  useEffect(() => {
    const state = useScada.getState();
    const live = state.replay && state.replayFrame ? state.replayFrame : state.live;
    graphRef.current?.paint(live, selectedId);
  }, [selectedId]);

  useEffect(() => {
    const el = host.current;
    if (!el) return;
    const read = () => setSize({ w: el.clientWidth, h: el.clientHeight });
    read();
    const observer = new ResizeObserver(read);
    observer.observe(el);
    return () => observer.disconnect();
  }, [mode]);

  return (
    <div
      className={mode === "edit" ? "grid h-full w-full" : "h-full w-full"}
      style={mode === "edit" ? { gridTemplateColumns: "22px 1fr", gridTemplateRows: "22px 1fr" } : undefined}
    >
      {mode === "edit" ? (
        <>
          <div className="border-b border-r border-[#2c3640] bg-[#161c22]" />
          <div className="min-w-0 border-b border-[#2c3640]">
            <Ruler axis="x" length={size.w} origin={view.tx} scale={view.scale} cursor={cursor?.x ?? null} />
          </div>
          <div className="min-h-0 border-r border-[#2c3640]">
            <Ruler axis="y" length={size.h} origin={view.ty} scale={view.scale} cursor={cursor?.y ?? null} />
          </div>
        </>
      ) : null}
      <div
        ref={host}
        className={mode === "run" ? "x6-run h-full min-h-0 w-full min-w-0 bg-bg" : "h-full min-h-0 w-full min-w-0 bg-bg"}
        onPointerMove={
          mode === "edit"
            ? (event) => {
                const rect = event.currentTarget.getBoundingClientRect();
                const x = event.clientX - rect.left;
                const y = event.clientY - rect.top;
                const gx = Math.round((x - view.tx) / view.scale);
                const gy = Math.round((y - view.ty) / view.scale);
                setCursor((prev) => (prev && prev.gx === gx && prev.gy === gy ? prev : { x, y, gx, gy }));
              }
            : undefined
        }
        onPointerLeave={mode === "edit" ? () => setCursor(null) : undefined}
      />
    </div>
  );
}
