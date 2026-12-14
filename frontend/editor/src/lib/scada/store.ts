import { create } from "zustand";
import { deriveLive, POINTS, screenStatus, seedScreens, validateCells } from "./catalog";
import { sampleValue } from "./mine";
import type { CellJSON, Live, Role, Screen } from "./types";

const KEY = "cm-x6-scada-v3";

type Notice = { text: string; tone: "ok" | "warn" } | null;

type State = {
  ready: boolean;
  role: Role;
  screens: Screen[];
  live: Record<string, Live>;
  history: Record<string, number[]>;
  replay: boolean;
  replayFrame: Record<string, Live> | null;
  notice: Notice;
  epoch: number;
  boot: () => void;
  setRole: (role: Role) => void;
  saveDraft: (id: string, cells: CellJSON[]) => void;
  publish: (id: string) => { ok: boolean; reason?: string };
  rollback: (id: string) => void;
  reset: () => void;
  setReplay: (on: boolean) => void;
  command: (pointId: string, verb: "start" | "stop") => { ok: boolean; reason: string };
  dismissNotice: () => void;
};

let timer: ReturnType<typeof setInterval> | null = null;
let simT = 1.2;
let noticeTimer: ReturnType<typeof setTimeout> | null = null;

function snapshot(t: number, prev: Record<string, number> = {}): Record<string, Live> {
  const at = Date.now();
  const values: Record<string, number> = { ...prev };
  for (const id of Object.keys(POINTS)) {
    if (POINTS[id].kind === "discrete") values[id] = sampleValue(id, t, values);
  }
  for (const id of Object.keys(POINTS)) {
    if (POINTS[id].kind !== "discrete") values[id] = sampleValue(id, t, values);
  }
  const live: Record<string, Live> = {};
  for (const id of Object.keys(POINTS)) {
    live[id] = deriveLive(id, values[id], at, POINTS[id].qualityFixed);
  }
  return live;
}

function initialLive(): Record<string, Live> {
  return snapshot(1.2);
}

function stepLive(prevLive: Record<string, Live>, t: number): Record<string, Live> {
  const prev: Record<string, number> = {};
  for (const [id, sample] of Object.entries(prevLive)) prev[id] = sample.value;
  const next = snapshot(t, prev);
  for (const id of Object.keys(next)) {
    const before = prevLive[id];
    const after = next[id];
    if (
      before &&
      before.value === after.value &&
      before.quality === after.quality &&
      before.alarm === after.alarm
    ) {
      next[id] = before;
    }
  }
  return next;
}

function pushHistory(history: Record<string, number[]>, live: Record<string, Live>) {
  const next: Record<string, number[]> = { ...history };
  for (const [id, sample] of Object.entries(live)) {
    if (POINTS[id]?.kind !== "analog") continue;
    const prev = next[id] ?? [];
    next[id] = [...prev, sample.value].slice(-36);
  }
  return next;
}

function persist(role: Role, screens: Screen[]) {
  try {
    localStorage.setItem(KEY, JSON.stringify({ schema: 3, role, screens }));
  } catch {
    /* ignore quota */
  }
}

export const useScada = create<State>((set, get) => ({
  ready: false,
  role: "engineer",
  screens: seedScreens(),
  live: initialLive(),
  history: {},
  replay: false,
  replayFrame: null,
  notice: null,
  epoch: 0,
  boot: () => {
    if (!get().ready) {
      try {
        const raw = localStorage.getItem(KEY);
        if (raw) {
          const saved = JSON.parse(raw) as { schema?: number; role?: Role; screens?: Screen[] };
          if (saved.schema === 3 && saved.screens && saved.role) {
            set({ role: saved.role, screens: saved.screens });
          }
        }
      } catch {
        /* keep seed */
      }
      set({ ready: true, history: pushHistory({}, get().live) });
    }
    if (timer) return;
    timer = setInterval(() => {
      simT += 1;
      const live = stepLive(get().live, simT);
      set({ live, history: pushHistory(get().history, live) });
    }, 1000);
  },
  setRole: (role) => {
    set({ role });
    persist(role, get().screens);
  },
  saveDraft: (id, cells) => {
    const screens = get().screens.map((screen) =>
      screen.id === id ? { ...screen, draft: cells } : screen,
    );
    set({ screens });
    persist(get().role, screens);
  },
  publish: (id) => {
    const { role, screens } = get();
    const screen = screens.find((item) => item.id === id);
    if (!screen) return { ok: false, reason: "画面不存在" };
    if (role !== "publisher" && !(role === "engineer" && !screen.critical)) {
      return { ok: false, reason: "关键画面只能由组态发布员发布" };
    }
    const errors = validateCells(screen.draft);
    if (errors.length) return { ok: false, reason: errors[0] };
    const next = screens.map((item) =>
      item.id === id
        ? {
            ...item,
            published: item.draft,
            publishedAt: Date.now(),
            version: item.version + 1,
          }
        : item,
    );
    set({
      screens: next,
      notice: { text: `已发布 ${screen.name}，值班画面已切换`, tone: "ok" },
    });
    persist(role, next);
    scheduleClear();
    return { ok: true };
  },
  rollback: (id) => {
    const { role, screens } = get();
    if (role !== "publisher") {
      set({ notice: { text: "只有发布员可以回滚", tone: "warn" } });
      scheduleClear();
      return;
    }
    const screen = screens.find((item) => item.id === id);
    if (!screen?.published) return;
    const next = screens.map((item) =>
      item.id === id ? { ...item, draft: item.published ? item.published : item.draft } : item,
    );
    set({
      screens: next,
      epoch: get().epoch + 1,
      notice: { text: `${screen.name} 的草稿已回到当前发布版`, tone: "ok" },
    });
    persist(role, next);
    scheduleClear();
  },
  reset: () => {
    const screens = seedScreens();
    set({
      role: "engineer",
      screens,
      live: initialLive(),
      history: {},
      replay: false,
      replayFrame: null,
      epoch: get().epoch + 1,
      notice: { text: "已恢复出厂画面", tone: "ok" },
    });
    try {
      localStorage.removeItem(KEY);
    } catch {
      /* ignore */
    }
    scheduleClear();
  },
  setReplay: (on) => {
    if (on) set({ replay: true, replayFrame: get().live });
    else set({ replay: false, replayFrame: null });
  },
  command: (pointId, verb) => {
    const { role, replay, live } = get();
    if (replay) return { ok: false, reason: "回放中不能发令" };
    if (role !== "dispatcher") return { ok: false, reason: "当前身份不能发令" };
    const def = POINTS[pointId];
    if (!def?.controllable) return { ok: false, reason: "该点不允许远控" };
    if (def.locked) return { ok: false, reason: "故障闭锁，未下发" };
    const value = verb === "start" ? 1 : 0;
    const at = Date.now();
    set({
      live: { ...live, [pointId]: deriveLive(pointId, value, at) },
      notice: {
        text: verb === "start" ? "命令已受理，等待反馈点变化" : "停止命令已受理",
        tone: "ok",
      },
    });
    scheduleClear();
    return { ok: true, reason: "已受理" };
  },
  dismissNotice: () => set({ notice: null }),
}));

function scheduleClear() {
  if (noticeTimer) clearTimeout(noticeTimer);
  noticeTimer = setTimeout(() => useScada.setState({ notice: null }), 4200);
}

export function screenById(id: string): Screen | undefined {
  return useScada.getState().screens.find((screen) => screen.id === id);
}

export { screenStatus };
