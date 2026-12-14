import { createFileRoute, Link } from "@tanstack/react-router";
import { useMemo, useState } from "react";
import { ScadaCanvas } from "@/components/scada/canvas";
import { TopBar } from "@/components/scada/chrome";
import { Button } from "@/components/ui/button";
import { POINTS, alarmLabel, formatLive, pointIds } from "@/lib/scada/catalog";
import type { CanvasApi } from "@/lib/scada/engine";
import { useScada } from "@/lib/scada/store";
import type { Live, Quality } from "@/lib/scada/types";

export const Route = createFileRoute("/run/$screenId")({ component: RunPage });

const RANK: Record<string, number> = { trip: 0, feed: 1, alarm: 2, bad: 3, stale: 4, warn: 5 };

function rank(sample: Live): number {
  if (sample.quality === "bad") return RANK.bad;
  if (sample.quality === "stale") return RANK.stale;
  return RANK[sample.alarm] ?? 9;
}

function RunPage() {
  const { screenId } = Route.useParams();
  const screen = useScada((s) => s.screens.find((item) => item.id === screenId));
  const live = useScada((s) => s.live);
  const history = useScada((s) => s.history);
  const replay = useScada((s) => s.replay);
  const replayFrame = useScada((s) => s.replayFrame);
  const setReplay = useScada((s) => s.setReplay);
  const role = useScada((s) => s.role);
  const command = useScada((s) => s.command);
  const [selectedId, setSelectedId] = useState<string | null>(null);
  const [api, setApi] = useState<CanvasApi | null>(null);
  const [confirm, setConfirm] = useState<"start" | "stop" | null>(null);
  const [commandNote, setCommandNote] = useState<string | null>(null);

  const shown = replay && replayFrame ? replayFrame : live;
  const cells = screen?.published ?? [];
  const alarms = useMemo(() => {
    return pointIds(cells)
      .map((id) => ({ id, sample: shown[id] }))
      .filter((row): row is { id: string; sample: Live } => {
        if (!row.sample) return false;
        return row.sample.quality !== "good" || row.sample.alarm !== "normal";
      })
      .sort((a, b) => rank(a.sample) - rank(b.sample));
  }, [cells, shown]);

  if (!screen) {
    return (
      <div className="min-h-dvh bg-bg p-6 text-fg">
        <p>没有这幅画面。</p>
        <Link to="/" className="mt-4 inline-flex min-h-11 items-center text-sm text-muted">
          返回目录
        </Link>
      </div>
    );
  }

  const selected = cells.find((cell) => cell.id === selectedId);
  const pointId = selected?.data?.pointId;
  const point = pointId ? POINTS[pointId] : undefined;
  const sample = pointId ? shown[pointId] : undefined;

  return (
    <div className="flex min-h-dvh flex-col bg-bg text-fg">
      <div className="no-print">
        <TopBar
          crumb={screen.name}
          actions={
            <>
              <Button variant={replay ? "primary" : "quiet"} onClick={() => setReplay(!replay)}>
                {replay ? "回到实时" : "历史回放"}
              </Button>
              <Button variant="ghost" onClick={() => window.print()}>
                打印
              </Button>
            </>
          }
        />
      </div>
      {replay ? (
        <div className="bg-alarm px-4 py-2 text-center text-sm font-medium text-bg">
          历史回放 · 非实时 · 控制已关闭
        </div>
      ) : null}
      {!screen.published ? (
        <main className="mx-auto max-w-lg px-4 py-16">
          <h1 className="text-xl font-medium">{screen.name} 尚未发布</h1>
          <p className="mt-3 text-sm leading-relaxed text-muted">
            值班画面只加载已发布版本。编辑台里的草稿不会出现在这里。请用发布员身份发布后再回来。
          </p>
          <Link
            to="/studio/$screenId"
            params={{ screenId }}
            search={{ symbol: "" }}
            className="mt-6 inline-flex min-h-11 items-center text-sm text-fg"
          >
            去编辑草稿
          </Link>
        </main>
      ) : (
        <div className="flex min-h-0 flex-1 flex-col lg:flex-row">
          <section className="flex min-h-[560px] flex-1 flex-col lg:min-h-0">
            <div className="no-print flex gap-2 overflow-x-auto border-b border-line px-3 py-2">
              {alarms.length === 0 ? (
                <span className="inline-flex min-h-11 items-center text-sm text-ok">
                  当前画面无报警、断电或中断
                </span>
              ) : (
                alarms.map((row) => (
                  <button
                    key={row.id}
                    className="inline-flex min-h-11 shrink-0 items-center gap-2 rounded-sm border border-line bg-surface px-3 text-left text-sm"
                    onClick={() => {
                      const cell = cells.find((item) => item.data?.pointId === row.id);
                      if (!cell?.id) return;
                      setSelectedId(String(cell.id));
                      api?.focus(String(cell.id));
                    }}
                  >
                    <span className={chipClass(row.sample)}>
                      {alarmLabel(row.sample.alarm, row.sample.quality)}
                    </span>
                    <span>{POINTS[row.id]?.name}</span>
                    <span className="font-mono text-muted">{formatLive(row.id, row.sample)}</span>
                  </button>
                ))
              )}
            </div>
            <div className="min-h-0 flex-1">
              <ScadaCanvas
                mode="run"
                cells={cells}
                reloadKey={`${screen.id}:${screen.version}:${screen.publishedAt}`}
                selectedId={selectedId}
                onSelect={setSelectedId}
                onReady={setApi}
              />
            </div>
          </section>
          <aside className="w-full border-t border-line bg-surface p-4 lg:w-80 lg:border-l lg:border-t-0">
            <p className="text-xs text-muted">
              {screen.discipline} · 发布 v{screen.version}
            </p>
            {!selected || !point || !pointId || !sample ? (
              <p className="mt-4 text-sm leading-relaxed text-muted">
                点一个设备看数值、质量和曲线。报警条可以定位到图元。报警、断电、馈电异常和中断都带文字，不只靠颜色。
              </p>
            ) : (
              <Detail
                pointId={pointId}
                name={selected.data?.name || point.name}
                sample={sample}
                history={history[pointId] ?? []}
                controllable={Boolean(point.controllable) && role === "dispatcher" && !replay}
                confirm={confirm}
                note={commandNote}
                onAsk={setConfirm}
                onCancel={() => setConfirm(null)}
                onSend={(verb) => {
                  const result = command(pointId, verb);
                  setCommandNote(result.reason);
                  setConfirm(null);
                }}
              />
            )}
            <p className="mt-6 text-xs leading-relaxed text-subtle">
              图例：正常为绿，预警为琥珀，报警与断电为红，馈电异常单独标出，中断为虚线加“中断”。远控不是现场瓦斯闭锁。
            </p>
          </aside>
        </div>
      )}
    </div>
  );
}

function chipClass(sample: Live): string {
  if (sample.quality !== "good") return "text-stale";
  if (sample.alarm === "warn") return "text-warn";
  if (sample.alarm === "normal") return "text-ok";
  return "text-alarm";
}

function Detail({
  pointId,
  name,
  sample,
  history,
  controllable,
  confirm,
  note,
  onAsk,
  onCancel,
  onSend,
}: {
  pointId: string;
  name: string;
  sample: Live;
  history: number[];
  controllable: boolean;
  confirm: "start" | "stop" | null;
  note: string | null;
  onAsk: (verb: "start" | "stop") => void;
  onCancel: () => void;
  onSend: (verb: "start" | "stop") => void;
}) {
  const point = POINTS[pointId];
  return (
    <div className="mt-4">
      <h2 className="text-lg font-medium">{name}</h2>
      <p className="mt-1 font-mono text-2xl">{formatLive(pointId, sample)}</p>
      <p className="mt-2 text-sm text-muted">
        {alarmLabel(sample.alarm, sample.quality)} · {point.place}
      </p>
      <dl className="mt-4 space-y-1 text-sm">
        <div className="flex justify-between gap-3">
          <dt className="text-muted">点标识</dt>
          <dd className="font-mono text-xs">{pointId}</dd>
        </div>
        <div className="flex justify-between gap-3">
          <dt className="text-muted">质量</dt>
          <dd>{qualityText(sample.quality)}</dd>
        </div>
        {point.alarmHigh != null ? (
          <div className="flex justify-between gap-3">
            <dt className="text-muted">报警门限</dt>
            <dd className="font-mono">{point.alarmHigh}</dd>
          </div>
        ) : null}
      </dl>
      <div className="mt-4 text-muted">
        <p className="text-xs">近期曲线</p>
        <Spark values={history} />
      </div>
      {controllable ? (
        <div className="mt-4 space-y-2">
          {confirm ? (
            <div className="rounded-md border border-line bg-bg p-3">
              <p className="text-sm">
                确认{confirm === "start" ? "启动" : "停止"}？最终状态以反馈点为准。
              </p>
              <div className="mt-3 flex gap-2">
                <Button variant="primary" onClick={() => onSend(confirm)}>
                  确认下发
                </Button>
                <Button onClick={onCancel}>取消</Button>
              </div>
            </div>
          ) : (
            <div className="flex gap-2">
              <Button variant="primary" onClick={() => onAsk("start")}>
                启动
              </Button>
              <Button onClick={() => onAsk("stop")}>停止</Button>
            </div>
          )}
          {note ? <p className="text-sm text-muted">{note}</p> : null}
        </div>
      ) : (
        <p className="mt-4 text-xs text-subtle">
          {point.controllable ? "调度员身份才能发令。回放中发令关闭。" : "此点只监视，不提供远控。"}
        </p>
      )}
    </div>
  );
}

function qualityText(quality: Quality): string {
  if (quality === "bad") return "坏 / 中断";
  if (quality === "stale") return "陈旧";
  return "良好";
}

function Spark({ values }: { values: number[] }) {
  if (values.length < 2) {
    return <p className="mt-2 text-xs text-subtle">曲线点数还不够。</p>;
  }
  const min = Math.min(...values);
  const max = Math.max(...values);
  const w = 260;
  const h = 72;
  const d = values
    .map((value, index) => {
      const x = (index / (values.length - 1)) * w;
      const y = h - 6 - ((value - min) / (max - min || 1)) * (h - 16);
      return `${index === 0 ? "M" : "L"}${x.toFixed(1)} ${y.toFixed(1)}`;
    })
    .join(" ");
  return (
    <svg viewBox={`0 0 ${w} ${h}`} className="mt-2 h-16 w-full text-fg" role="img" aria-label="近期曲线">
      <path d={d} fill="none" stroke="currentColor" strokeWidth="1.5" />
    </svg>
  );
}
