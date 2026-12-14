import { createFileRoute } from "@tanstack/react-router";
import { useMemo, useState } from "react";
import { TopBar } from "@/components/scada/chrome";
import { GLYPH_GROUPS, GLYPHS } from "@/lib/scada/glyphs";

export const Route = createFileRoute("/library")({ component: LibraryPage });

function LibraryPage() {
  const [group, setGroup] = useState("全部");
  const [query, setQuery] = useState("");
  const visible = useMemo(() => {
    const q = query.trim().toLowerCase();
    return GLYPHS.filter((item) => {
      if (group !== "全部" && item.group !== group) return false;
      if (!q) return true;
      return item.name.includes(query.trim()) || item.code.toLowerCase().includes(q);
    });
  }, [group, query]);

  return (
    <div className="min-h-dvh bg-bg text-fg">
      <TopBar crumb="设备图元库" />
      <main className="mx-auto max-w-6xl px-4 py-8">
        <h1 className="text-2xl font-medium tracking-tight">设备图元</h1>
        <p className="mt-2 max-w-2xl text-sm leading-relaxed text-muted">
          线宽和颜色仍统一，外形按设备本身区分：探头、风机、泵、阀门、输送机和开关不再套同一个外框。图里的字母改成汉字。
        </p>
        <div className="mt-5 flex flex-wrap items-center gap-2">
          <input
            className="min-h-11 w-48 rounded-sm border border-line bg-surface px-3 text-sm"
            placeholder="搜名称或代号"
            value={query}
            onChange={(event) => setQuery(event.target.value)}
          />
          {["全部", ...GLYPH_GROUPS].map((name) => (
            <button
              key={name}
              className={
                group === name
                  ? "min-h-11 rounded-sm bg-fg px-3 text-sm text-bg"
                  : "min-h-11 rounded-sm border border-line px-3 text-sm text-muted"
              }
              onClick={() => setGroup(name)}
            >
              {name}
            </button>
          ))}
        </div>
        <p className="mt-4 text-xs text-subtle">{visible.length} 个图元</p>
        <ul className="mt-3 grid grid-cols-2 gap-3 sm:grid-cols-3 lg:grid-cols-4">
          {visible.map((item) => (
            <li key={item.id} className="rounded-lg border border-line bg-surface p-3">
              <div
                className="mx-auto h-16 w-20 [&_svg]:h-full [&_svg]:w-full"
                dangerouslySetInnerHTML={{ __html: item.svg }}
              />
              <p className="mt-2 text-sm">{item.name}</p>
              <p className="text-xs text-muted">{item.group}</p>
            </li>
          ))}
        </ul>
      </main>
    </div>
  );
}
