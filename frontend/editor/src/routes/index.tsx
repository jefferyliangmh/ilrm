import { createFileRoute, useNavigate } from "@tanstack/react-router";
import { useMemo, useState } from "react";
import { TopBar } from "@/components/scada/chrome";
import { GLYPH_GROUPS, GLYPHS } from "@/lib/scada/glyphs";
import { useScada } from "@/lib/scada/store";

export const Route = createFileRoute("/")({ component: GlyphHome });

function GlyphHome() {
  const screens = useScada((s) => s.screens);
  const navigate = useNavigate();
  const [group, setGroup] = useState("全部");
  const [query, setQuery] = useState("");
  const visible = useMemo(() => {
    const q = query.trim();
    return GLYPHS.filter((item) => {
      if (group !== "全部" && item.group !== group) return false;
      if (!q) return true;
      return item.name.includes(q) || item.code.includes(q);
    });
  }, [group, query]);

  return (
    <div className="min-h-dvh bg-bg text-fg">
      <TopBar crumb="设备图元库" />
      <main className="mx-auto max-w-6xl px-4 py-6">
        <h1 className="text-2xl font-medium tracking-tight">设备图元</h1>
        <p className="mt-2 max-w-2xl text-sm leading-relaxed text-muted">
          选一个设备，再选要放进的画面。进入编辑台后，在画布空白处点击即可放下，也可以按住拖过去。
        </p>
        <div className="mt-4 flex flex-wrap items-center gap-2">
          <input
            className="min-h-11 w-48 rounded-sm border border-line bg-surface px-3 text-sm"
            placeholder="搜名称"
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
                className="mx-auto h-28 w-full [&_svg]:h-full [&_svg]:w-full"
                dangerouslySetInnerHTML={{ __html: item.svg }}
              />
              <p className="mt-2 text-sm">{item.name}</p>
              <p className="text-xs text-muted">{item.group}</p>
              <label className="mt-3 block text-xs text-muted">
                放到画面
                <select
                  className="mt-1 min-h-11 w-full rounded-sm border border-line bg-bg px-2 text-sm text-fg"
                  defaultValue=""
                  onChange={(event) => {
                    const screenId = event.target.value;
                    event.target.value = "";
                    if (!screenId) return;
                    void navigate({
                      to: "/studio/$screenId",
                      params: { screenId },
                      search: { symbol: item.id },
                    });
                  }}
                >
                  <option value="">选择画面</option>
                  {screens.map((screen) => (
                    <option key={screen.id} value={screen.id}>
                      {screen.name}
                    </option>
                  ))}
                </select>
              </label>
            </li>
          ))}
        </ul>
      </main>
    </div>
  );
}
