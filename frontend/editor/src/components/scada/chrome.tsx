import { Link } from "@tanstack/react-router";
import { useEffect, useState, type ReactNode } from "react";
import { ROLE_LABEL } from "@/lib/scada/catalog";
import { useScada } from "@/lib/scada/store";
import type { Role } from "@/lib/scada/types";

const ROLES: Role[] = ["operator", "dispatcher", "engineer", "publisher"];

export function TopBar({ crumb, actions }: { crumb: string; actions?: ReactNode }) {
  const role = useScada((s) => s.role);
  const setRole = useScada((s) => s.setRole);
  const notice = useScada((s) => s.notice);
  const [clock, setClock] = useState("");

  useEffect(() => {
    const tick = () =>
      setClock(
        new Date().toLocaleString("zh-CN", {
          hour12: false,
          month: "2-digit",
          day: "2-digit",
          hour: "2-digit",
          minute: "2-digit",
          second: "2-digit",
        }),
      );
    tick();
    const id = setInterval(tick, 1000);
    return () => clearInterval(id);
  }, []);

  return (
    <header className="no-print border-b border-line bg-surface">
      <div className="flex flex-wrap items-center gap-3 px-4 py-3">
        <Link to="/" className="text-sm font-medium tracking-tight text-fg">
          图元库
        </Link>
        <Link to="/screens" className="text-sm text-muted">
          场所
        </Link>
        <span className="text-subtle">/</span>
        <span className="text-sm text-muted">{crumb}</span>
        <div className="ml-auto flex flex-wrap items-center gap-2">
          <span className="font-mono text-xs text-muted">{clock || "—"}</span>
          <label className="flex items-center gap-2 text-xs text-muted">
            身份
            <select
              className="min-h-11 rounded-sm border border-line bg-bg px-2 text-sm text-fg"
              value={role}
              onChange={(event) => setRole(event.target.value as Role)}
            >
              {ROLES.map((item) => (
                <option key={item} value={item}>
                  {ROLE_LABEL[item]}
                </option>
              ))}
            </select>
          </label>
          {actions}
        </div>
      </div>
      {notice ? (
        <p
          className={
            notice.tone === "ok"
              ? "border-t border-line px-4 py-2 text-sm text-ok"
              : "border-t border-line px-4 py-2 text-sm text-warn"
          }
        >
          {notice.text}
        </p>
      ) : null}
    </header>
  );
}
