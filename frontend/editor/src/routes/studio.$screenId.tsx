import { createFileRoute, Link } from "@tanstack/react-router";
import { useEffect, useMemo, useRef, useState } from "react";
import { ScadaCanvas } from "@/components/scada/canvas";
import { TopBar } from "@/components/scada/chrome";
import { Button } from "@/components/ui/button";
import { POINTS, formatLive, screenStatus, validateCells } from "@/lib/scada/catalog";
import { GLYPH_GROUPS, GLYPHS, glyphById } from "@/lib/scada/glyphs";
import { LINES } from "@/lib/scada/lines";
import type { CanvasApi } from "@/lib/scada/engine";
import { useScada } from "@/lib/scada/store";

export const Route = createFileRoute("/studio/$screenId")({
  validateSearch: (search: Record<string, unknown>) => ({
    symbol: typeof search.symbol === "string" ? search.symbol : "",
  }),
  component: StudioPage,
});

function StudioPage() {
  const { screenId } = Route.useParams();
  const { symbol } = Route.useSearch();
  const screen = useScada((s) => s.screens.find((item) => item.id === screenId));
  const role = useScada((s) => s.role);
  const setRole = useScada((s) => s.setRole);
  const epoch = useScada((s) => s.epoch);
  const saveDraft = useScada((s) => s.saveDraft);
  const publish = useScada((s) => s.publish);
  const rollback = useScada((s) => s.rollback);
  const [selectedId, setSelectedId] = useState<string | null>(null);
  const [api, setApi] = useState<CanvasApi | null>(null);
  const [name, setName] = useState("");
  const [error, setError] = useState<string | null>(null);
  const [pointQuery, setPointQuery] = useState("");
  const [group, setGroup] = useState("全部");
  const [query, setQuery] = useState("");
  const [armed, setArmed] = useState<string | null>(symbol || null);
  const [tool, setTool] = useState<"glyph" | "line">("glyph");
  const [line, setLine] = useState("pipe");
  const [gridOn, setGridOn] = useState(true);
  const [routeName, setRouteName] = useState<"manhattan" | "orth" | "normal">("manhattan");
  const apiRef = useRef<CanvasApi | null>(null);
  const armedRef = useRef<string | null>(armed);
  const lineRef = useRef(line);
  const routeRef = useRef(routeName);
  const draggedRef = useRef(false);
  armedRef.current = armed;
  lineRef.current = line;
  routeRef.current = routeName;

  useEffect(() => {
    if (symbol) setArmed(symbol);
  }, [symbol]);

  useEffect(() => {
    const onKey = (event: KeyboardEvent) => {
      if (event.key === "Escape") setArmed(null);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);

  const palette = useMemo(() => {
    const q = query.trim();
    return GLYPHS.filter((item) => {
      if (group !== "全部" && item.group !== group) return false;
      if (!q) return true;
      return item.name.includes(q) || item.code.includes(q);
    });
  }, [group, query]);

  const selected = screen?.draft.find((cell) => cell.id === selectedId);
  useEffect(() => {
    setName(selected?.data?.name ?? "");
  }, [selectedId, selected?.data?.name]);

  if (!screen) {
    return (
      <div className="min-h-dvh bg-bg p-6 text-fg">
        <p>没有这幅画面。</p>
        <Link to="/screens" className="mt-4 inline-flex min-h-11 items-center text-sm text-muted">
          返回目录
        </Link>
      </div>
    );
  }

  const canEdit = role === "engineer" || role === "publisher";
  if (!canEdit) {
    return (
      <div className="min-h-dvh bg-bg text-fg">
        <TopBar crumb="编辑台" />
        <main className="mx-auto max-w-lg px-4 py-16">
          <h1 className="text-xl font-medium">当前身份不能编辑</h1>
          <p className="mt-3 text-sm leading-relaxed text-muted">
            值班监控员和调度员只看已发布画面。编辑草稿需要专业工程师或发布员。
          </p>
          <button
            className="mt-6 inline-flex min-h-11 items-center rounded-sm bg-fg px-3 text-sm text-bg"
            onClick={() => setRole("engineer")}
          >
            切换为专业工程师
          </button>
          <Link to="/screens" className="mt-6 inline-flex min-h-11 items-center text-sm">
            返回目录
          </Link>
        </main>
      </div>
    );
  }

  const errors = validateCells(screen.draft);
  const status = screenStatus(screen);
  const canPublish =
    errors.length === 0 && (role === "publisher" || (role === "engineer" && !screen.critical));
  const armedGlyph = glyphById(armed ?? undefined);

  return (
    <div className="flex h-dvh flex-col overflow-hidden bg-bg text-fg">
      <TopBar
        crumb={`${screen.name} · 草稿`}
        actions={
          <>
            <Button variant="ghost" onClick={() => api?.undo()}>
              撤销
            </Button>
            <Button variant="ghost" onClick={() => api?.redo()}>
              重做
            </Button>
            <Button variant="ghost" onClick={() => rollback(screen.id)} disabled={role !== "publisher"}>
              草稿回到发布版
            </Button>
            <Button
              variant="primary"
              disabled={!canPublish}
              onClick={() => {
                const result = publish(screen.id);
                setError(result.ok ? null : (result.reason ?? "不能发布"));
              }}
            >
              发布到值班
            </Button>
          </>
        }
      />
      <p className="border-b border-line px-4 py-2 text-xs text-muted">
        {armedGlyph
          ? `已选「${armedGlyph.name}」。按住拖到画布，或在空白处点击放下。Esc 取消。选中后会出现亮边。`
          : `空白处拖动平移，滚轮缩放。Shift 框选多个设备后可对齐或等距。从锚点拉线，选中连线后可改走向和折点。测点变化才刷新图元。`}
        {status === "dirty" ? " 草稿已改，值班端仍是上一发布版。" : ""}
        {error ? ` ${error}` : ""}
      </p>
      <div className="no-print flex flex-wrap items-center gap-1 border-b border-line px-2 py-1">
        <button
          className={gridOn ? "min-h-9 rounded-sm bg-fg px-2 text-xs text-bg" : "min-h-9 rounded-sm border border-line px-2 text-xs text-muted"}
          onClick={() => {
            const next = !gridOn;
            setGridOn(next);
            api?.showGrid(next);
          }}
        >
          网格
        </button>
        <button className="min-h-9 rounded-sm border border-line px-2 text-xs" onClick={() => api?.snapGrid()}>
          贴网格
        </button>
        <span className="mx-1 h-4 w-px bg-line" />
        {(
          [
            ["left", "左对齐"],
            ["hcenter", "水平居中"],
            ["right", "右对齐"],
            ["top", "顶对齐"],
            ["vcenter", "垂直居中"],
            ["bottom", "底对齐"],
          ] as const
        ).map(([how, label]) => (
          <button key={how} className="min-h-9 rounded-sm border border-line px-2 text-xs" onClick={() => api?.align(how)}>
            {label}
          </button>
        ))}
        <span className="mx-1 h-4 w-px bg-line" />
        <button className="min-h-9 rounded-sm border border-line px-2 text-xs" onClick={() => api?.distribute("x")}>
          水平等距
        </button>
        <button className="min-h-9 rounded-sm border border-line px-2 text-xs" onClick={() => api?.distribute("y")}>
          垂直等距
        </button>
        <span className="mx-1 h-4 w-px bg-line" />
        {(
          [
            ["manhattan", "曼哈顿"],
            ["orth", "正交"],
            ["normal", "直线"],
          ] as const
        ).map(([name, label]) => (
          <button
            key={name}
            className={
              routeName === name
                ? "min-h-9 rounded-sm bg-fg px-2 text-xs text-bg"
                : "min-h-9 rounded-sm border border-line px-2 text-xs text-muted"
            }
            onClick={() => {
              setRouteName(name);
              api?.setRouter(name);
            }}
          >
            {label}
          </button>
        ))}
      </div>
      <div className="flex min-h-0 flex-1 flex-col lg:flex-row">
        <aside className="no-print flex max-h-80 flex-col border-b border-line p-2 lg:max-h-none lg:w-64 lg:border-b-0 lg:border-r">
          <div className="mb-2 grid grid-cols-2 gap-1">
            <button
              className={tool === "glyph" ? "min-h-11 rounded-sm bg-fg text-sm text-bg" : "min-h-11 rounded-sm border border-line text-sm text-muted"}
              onClick={() => setTool("glyph")}
            >
              设备
            </button>
            <button
              className={tool === "line" ? "min-h-11 rounded-sm bg-fg text-sm text-bg" : "min-h-11 rounded-sm border border-line text-sm text-muted"}
              onClick={() => setTool("line")}
            >
              连线
            </button>
          </div>
          {tool === "line" ? (
            <div className="flex-1 space-y-1 overflow-y-auto">
              {LINES.map((item) => (
                <button
                  key={item.id}
                  className={
                    line === item.id
                      ? "flex min-h-11 w-full items-center gap-2 rounded-sm border border-fg bg-surface px-2 text-left text-xs"
                      : "flex min-h-11 w-full items-center gap-2 rounded-sm border border-line bg-surface px-2 text-left text-xs"
                  }
                  onClick={() => {
                    setLine(item.id);
                    setArmed(null);
                  }}
                >
                  <svg viewBox="0 0 48 16" className="h-4 w-12 shrink-0">
                    <line
                      x1="2"
                      y1="8"
                      x2="46"
                      y2="8"
                      stroke={item.stroke}
                      strokeWidth={item.strokeWidth}
                      strokeDasharray={item.dash}
                      className={item.motion === "fast" ? "scada-flow-fast" : item.motion === "slow" ? "scada-flow-slow" : item.motion ? "scada-flow" : undefined}
                    />
                  </svg>
                  <span>
                    <span className="block text-fg">{item.name}</span>
                    <span className="text-subtle">{item.group} · {item.hint}</span>
                  </span>
                </button>
              ))}
            </div>
          ) : (
          <>
          <input
            className="mb-2 min-h-11 rounded-sm border border-line bg-surface px-2 text-sm"
            placeholder="搜设备"
            value={query}
            onChange={(event) => setQuery(event.target.value)}
          />
          <div className="mb-2 flex gap-1 overflow-x-auto pb-1">
            {["全部", ...GLYPH_GROUPS].map((name) => (
              <button
                key={name}
                className={
                  group === name
                    ? "min-h-9 shrink-0 rounded-sm bg-fg px-2 text-xs text-bg"
                    : "min-h-9 shrink-0 rounded-sm border border-line px-2 text-xs text-muted"
                }
                onClick={() => setGroup(name)}
              >
                {name}
              </button>
            ))}
          </div>
          <div className="grid flex-1 grid-cols-2 gap-1 overflow-y-auto">
            {palette.map((item) => (
              <button
                key={item.id}
                className={
                  armed === item.id
                    ? "flex min-h-16 flex-col items-center justify-center rounded-sm border border-fg bg-surface px-1 py-1 text-center text-xs"
                    : "flex min-h-16 flex-col items-center justify-center rounded-sm border border-line bg-surface px-1 py-1 text-center text-xs"
                }
                onClick={() => {
                  if (draggedRef.current) {
                    draggedRef.current = false;
                    return;
                  }
                  setArmed((current) => (current === item.id ? null : item.id));
                }}
                onPointerDown={(event) => {
                  if (event.button !== 0) return;
                  const startX = event.clientX;
                  const startY = event.clientY;
                  draggedRef.current = false;
                  const ghost = document.createElement("div");
                  ghost.style.cssText =
                    "position:fixed;z-index:80;width:72px;height:64px;pointer-events:none;opacity:0.92;transform:translate(-50%,-60%)";
                  ghost.innerHTML = item.svg;
                  const move = (ev: PointerEvent) => {
                    if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < 5) return;
                    draggedRef.current = true;
                    if (!ghost.isConnected) document.body.appendChild(ghost);
                    ghost.style.left = `${ev.clientX}px`;
                    ghost.style.top = `${ev.clientY}px`;
                  };
                  const up = (ev: PointerEvent) => {
                    window.removeEventListener("pointermove", move);
                    window.removeEventListener("pointerup", up);
                    ghost.remove();
                    if (!draggedRef.current) return;
                    apiRef.current?.dropGlyph(item.id, ev.clientX, ev.clientY);
                  };
                  window.addEventListener("pointermove", move);
                  window.addEventListener("pointerup", up);
                }}
              >
                <span
                  className="h-10 w-12 [&_svg]:h-full [&_svg]:w-full"
                  dangerouslySetInnerHTML={{ __html: item.svg }}
                />
                <span className="mt-1 leading-tight">{item.name}</span>
              </button>
            ))}
          </div>
          </>
          )}
        </aside>
        <div className="relative min-h-0 flex-1 overflow-hidden">
          <ScadaCanvas
            mode="edit"
            cells={screen.draft}
            reloadKey={`${screen.id}:${epoch}`}
            selectedId={selectedId}
            onSelect={setSelectedId}
            onDraft={(cells) => saveDraft(screen.id, cells)}
            onReady={(next) => {
              apiRef.current = next;
              setApi(next);
            }}
            onPlace={(x, y) => {
              const id = armedRef.current;
              const current = apiRef.current;
              if (!id || !current) return false;
              current.addGlyphAt(id, x, y);
              return true;
            }}
            getLine={() => lineRef.current}
            getRouter={() => routeRef.current}
          />
        </div>
        <aside className="w-full border-t border-line bg-surface p-4 lg:w-72 lg:border-l lg:border-t-0">
          <div className="flex items-center justify-between">
            <h2 className="text-sm font-medium">属性</h2>
            <Button variant="ghost" onClick={() => api?.zoomFit()}>
              适应
            </Button>
          </div>
          {selected?.shape === "edge" ? (
            <div className="mt-3 space-y-3">
              <p className="text-sm">连线已选中，可拖折点改走向。</p>
              <label className="block text-xs text-muted">
                样式
                <select
                  className="mt-1 min-h-11 w-full rounded-sm border border-line bg-bg px-2 text-sm text-fg"
                  value={selected.data?.line ?? "pipe"}
                  onChange={(event) => api?.setLine(event.target.value)}
                >
                  {LINES.map((item) => (
                    <option key={item.id} value={item.id}>
                      {item.group} · {item.name}
                    </option>
                  ))}
                </select>
              </label>
              <label className="block text-xs text-muted">
                跟随测点
                <select
                  className="mt-1 min-h-11 w-full rounded-sm border border-line bg-bg px-2 text-sm text-fg"
                  value={selected.data?.pointId ?? ""}
                  onChange={(event) => api?.setEdgePoint(event.target.value)}
                >
                  <option value="">不跟随</option>
                  {Object.entries(POINTS).map(([id, point]) => (
                    <option key={id} value={id}>
                      {point.name} · {point.place}
                    </option>
                  ))}
                </select>
              </label>
              <p className="text-xs text-subtle">动态线会沿箭头走动。绑了测点后，线色跟随该点的正常、预警和故障。</p>
              <Button variant="ghost" onClick={() => api?.removeSelected()}>
                删除此连线
              </Button>
            </div>
          ) : !selected?.data ? (
            <p className="mt-3 text-sm text-muted">选中的设备会亮起白边。从锚点拉出当前连线样式。Delete 删除，Ctrl+D 复制设备。</p>
          ) : (
            <div className="mt-3 space-y-3">
              <label className="block text-xs text-muted">
                名称
                <input
                  className="mt-1 min-h-11 w-full rounded-sm border border-line bg-bg px-2 text-sm text-fg"
                  value={name}
                  onChange={(event) => {
                    const next = event.target.value;
                    setName(next);
                    api?.updateSelected({ name: next });
                  }}
                />
              </label>
              {selected.data.requiresPoint ? (
                <label className="block text-xs text-muted">
                  绑定测点
                  <input
                    className="mt-1 min-h-11 w-full rounded-sm border border-line bg-bg px-2 text-sm text-fg"
                    placeholder="搜测点名称或场所"
                    value={pointQuery}
                    onChange={(event) => setPointQuery(event.target.value)}
                  />
                  <select
                    className="mt-1 min-h-11 w-full rounded-sm border border-line bg-bg px-2 text-sm text-fg"
                    value={selected.data.pointId ?? ""}
                    onChange={(event) => api?.updateSelected({ pointId: event.target.value })}
                  >
                    <option value="">未绑定</option>
                    {Object.entries(POINTS)
                      .filter(([id, point]) => {
                        if (id === selected.data?.pointId) return true;
                        const q = pointQuery.trim();
                        if (!q) return true;
                        return point.name.includes(q) || point.place.includes(q);
                      })
                      .map(([id, point]) => (
                        <option key={id} value={id}>
                          {point.place} · {point.name}
                        </option>
                      ))}
                  </select>
                </label>
              ) : null}
              {selected.data.pointId ? <BoundValue id={selected.data.pointId} /> : null}
              <Button variant="ghost" onClick={() => api?.removeSelected()}>
                删除此图元
              </Button>
            </div>
          )}
          {errors.length ? (
            <ul className="mt-4 space-y-1 text-xs text-alarm">
              {errors.slice(0, 6).map((item) => (
                <li key={item}>{item}</li>
              ))}
            </ul>
          ) : (
            <p className="mt-4 text-xs text-ok">校验通过，可以发布。</p>
          )}
        </aside>
      </div>
    </div>
  );
}

function BoundValue({ id }: { id: string }) {
  const sample = useScada((s) => s.live[id]);
  return (
    <p className="font-mono text-sm text-fg">
      当前值 {formatLive(id, sample)}
      <span className="ml-2 text-xs text-muted">{POINTS[id]?.place}</span>
    </p>
  );
}
