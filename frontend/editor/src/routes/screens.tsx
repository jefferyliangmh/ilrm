import { createFileRoute, Link } from "@tanstack/react-router";
import { useMemo, useState } from "react";
import { alarmLabel, pointIds, screenStatus } from "@/lib/scada/catalog";
import { AREAS } from "@/lib/scada/mine";
import { useScada } from "@/lib/scada/store";
import { Button } from "@/components/ui/button";
import { TopBar } from "@/components/scada/chrome";

export const Route = createFileRoute("/screens")({ component: ScreenCatalog });

function ScreenCatalog() {
  const screens = useScada((s) => s.screens);
  const live = useScada((s) => s.live);
  const role = useScada((s) => s.role);
  const reset = useScada((s) => s.reset);
  const canEdit = role === "engineer" || role === "publisher";
  const [area, setArea] = useState<string>("全部");
  const visible = useMemo(
    () => (area === "全部" ? screens : screens.filter((screen) => screen.area === area)),
    [area, screens],
  );
  const groups = AREAS.map((name) => ({
    name,
    items: visible.filter((screen) => screen.area === name),
  })).filter((group) => group.items.length);

  return (
    <div className="min-h-dvh bg-bg text-fg">
      <TopBar
        crumb="画面目录"
        actions={
          <Button variant="ghost" onClick={reset}>
            恢复示例
          </Button>
        }
      />
      <main className="mx-auto max-w-6xl px-4 py-8">
        <h1 className="text-2xl font-medium tracking-tight">东山煤矿场所画面</h1>
        <p className="mt-2 max-w-2xl text-sm leading-relaxed text-muted">
          覆盖通风排水、提升、供电、采掘运输和安全监控。草稿和已发布分开。主运二部皮带尚未发布，值班端打不开。
        </p>
        <div className="mt-5 flex gap-2 overflow-x-auto pb-1">
          {["全部", ...AREAS].map((name) => (
            <button
              key={name}
              className={
                area === name
                  ? "min-h-11 shrink-0 rounded-sm bg-fg px-3 text-sm text-bg"
                  : "min-h-11 shrink-0 rounded-sm border border-line px-3 text-sm text-muted"
              }
              onClick={() => setArea(name)}
            >
              {name}
            </button>
          ))}
        </div>
        {groups.map((group) => (
          <section key={group.name} className="mt-8">
            <h2 className="text-sm font-medium text-muted">{group.name}</h2>
            <ul className="mt-3 grid gap-4 md:grid-cols-2 xl:grid-cols-3">
              {group.items.map((screen) => {
                const status = screenStatus(screen);
                const alarms = pointIds(screen.published).filter((id) => {
                  const sample = live[id];
                  return sample && (sample.quality !== "good" || sample.alarm !== "normal");
                });
                return (
                  <li key={screen.id} className="flex flex-col rounded-lg border border-line bg-surface p-4">
                    <div className="flex items-center justify-between gap-2">
                      <p className="text-xs text-muted">{screen.discipline}</p>
                      {screen.critical ? <span className="text-xs text-warn">关键画面</span> : null}
                    </div>
                    <h3 className="mt-2 text-lg font-medium">{screen.name}</h3>
                    <p className="mt-2 flex-1 text-sm leading-relaxed text-muted">{screen.summary}</p>
                    <p className="mt-4 font-mono text-xs text-subtle">
                      {status === "unpublished"
                        ? "尚未发布"
                        : status === "dirty"
                          ? `值班仍是 v${screen.version}，草稿未发布`
                          : `值班 v${screen.version}`}
                      {alarms.length ? ` · 异常 ${alarms.length}` : ""}
                    </p>
                    {alarms[0] ? (
                      <p className="mt-1 text-xs text-alarm">
                        {alarmLabel(live[alarms[0]].alarm, live[alarms[0]].quality)}
                      </p>
                    ) : (
                      <p className="mt-1 text-xs text-ok">
                        {screen.published ? "已发布画面无异常" : "值班端不可见"}
                      </p>
                    )}
                    <div className="mt-4 flex flex-wrap gap-2">
                      <Link
                        to="/run/$screenId"
                        params={{ screenId: screen.id }}
                        className="inline-flex min-h-11 items-center rounded-sm bg-fg px-3 text-sm font-medium text-bg"
                      >
                        值班画面
                      </Link>
                      {canEdit ? (
                        <Link
                          to="/studio/$screenId"
                          params={{ screenId: screen.id }}
                          search={{ symbol: "" }}
                          className="inline-flex min-h-11 items-center rounded-sm border border-line px-3 text-sm text-fg"
                        >
                          编辑草稿
                        </Link>
                      ) : (
                        <span className="inline-flex min-h-11 items-center text-xs text-subtle">当前身份不能编辑</span>
                      )}
                    </div>
                  </li>
                );
              })}
            </ul>
          </section>
        ))}
      </main>
    </div>
  );
}
