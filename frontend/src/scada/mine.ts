export type Alarm = "normal" | "warn" | "alarm" | "trip" | "feed"
export type Quality = "good" | "bad" | "stale"
export type SymbolKind = "pump" | "valve" | "tank" | "sensor" | "fan" | "meter" | "belt" | "bin" | "hoist" | "breaker" | "road" | "caption"
export type PointDef = {
  name: string; place: string; unit: string; kind: "analog" | "discrete"
  decimals?: number; min?: number; max?: number
  warnHigh?: number; alarmHigh?: number; tripHigh?: number
  onText?: string; offText?: string; alarmEq?: number; alarmLevel?: Alarm
  controllable?: boolean; locked?: boolean; qualityFixed?: Quality
}
export type CellJSON = Record<string, unknown> & { id?: string; shape?: string; x?: number; y?: number; data?: { kind?: string; name?: string; pointId?: string; requiresPoint?: boolean } }
export type Screen = {
  id: string; name: string; area: string; discipline: string; critical: boolean; summary: string
  draft: CellJSON[]; published: CellJSON[] | null; publishedAt: number | null; version: number
}


type Kind = Exclude<SymbolKind, "road" | "caption">;

type Eq = {
  id: string;
  name: string;
  kind: Kind;
  unit: string;
  discrete?: boolean;
  base: number;
  wave?: number;
  period?: number;
  onText?: string;
  offText?: string;
  decimals?: number;
  min?: number;
  max?: number;
  warnHigh?: number;
  alarmHigh?: number;
  tripHigh?: number;
  alarmEq?: number;
  alarmLevel?: Alarm;
  controllable?: boolean;
  locked?: boolean;
  qualityFixed?: Quality;
  flow?: boolean;
  follow?: string;
};

type Place = {
  id: string;
  area: string;
  name: string;
  discipline: string;
  critical: boolean;
  summary: string;
  published: boolean;
  layout: "flow" | "grid";
  equipment: Eq[];
};

const BOX: Record<Kind, [number, number, string]> = {
  pump: [136, 100, "mine-pump"],
  valve: [92, 76, "mine-valve"],
  tank: [116, 190, "mine-tank"],
  sensor: [156, 78, "mine-sensor"],
  fan: [128, 100, "mine-fan"],
  meter: [148, 82, "mine-meter"],
  belt: [240, 84, "mine-belt"],
  bin: [110, 150, "mine-bin"],
  hoist: [168, 100, "mine-hoist"],
  breaker: [108, 76, "mine-breaker"],
};

function a(
  id: string,
  name: string,
  unit: string,
  base: number,
  extra: Partial<Eq> = {},
): Eq {
  return {
    id,
    name,
    kind: "meter",
    unit,
    base,
    wave: extra.wave ?? Math.max(0.02, Math.abs(base) * 0.03),
    decimals: extra.decimals ?? (Math.abs(base) >= 20 ? 1 : 2),
    ...extra,
  };
}

function d(id: string, name: string, base: number, extra: Partial<Eq> = {}): Eq {
  return {
    id,
    name,
    kind: "sensor",
    unit: "",
    discrete: true,
    base,
    onText: "运行",
    offText: "停止",
    ...extra,
  };
}

const PLACES: Place[] = [
  {
    id: "overview",
    area: "矿井",
    name: "矿井总览",
    discipline: "调度",
    critical: true,
    published: true,
    layout: "grid",
    summary: "主扇、排水、抽采、提升、运输和安全监控的矿级状态。值班先看这张。",
    equipment: [
      a("fan", "主扇风量", "m³/s", 186, { kind: "meter", wave: 4 }),
      a("level", "中央水仓", "m", 3.4, { kind: "meter", decimals: 2, alarmHigh: 4.5 }),
      a("ch4", "总回风甲烷", "%CH4", 0.22, { kind: "sensor", decimals: 2, alarmHigh: 1 }),
      a("drain", "抽采浓度", "%CH4", 8.4, { kind: "sensor", decimals: 1, alarmHigh: 30 }),
      a("hoist", "主井速度", "m/s", 8.2, { kind: "meter", wave: 0.3 }),
      a("load", "井下负荷", "kW", 2400, { kind: "meter", wave: 80, decimals: 0 }),
      a("belt", "主运带速", "m/s", 3.1, { kind: "meter", wave: 0.08 }),
      a("people", "井下人数", "人", 186, { kind: "meter", wave: 4, decimals: 0 }),
    ],
  },
  {
    id: "main-fan",
    area: "通风排水",
    name: "主通风机房",
    discipline: "通风",
    critical: true,
    published: true,
    layout: "flow",
    summary: "两台主扇、风门、风量和轴承温度。一号运行，二号备用。",
    equipment: [
      d("f1", "1#主扇", 1, { kind: "fan", flow: true, controllable: true }),
      d("d1", "1#风门", 1, { kind: "valve", flow: true, onText: "开", offText: "关" }),
      d("f2", "2#主扇", 0, { kind: "fan", flow: true, controllable: true }),
      d("d2", "2#风门", 0, { kind: "valve", flow: true, onText: "开", offText: "关" }),
      a("flow", "总风量", "m³/s", 186, { wave: 4, follow: "f1" }),
      a("temp", "1#轴承温度", "℃", 62, { kind: "sensor", warnHigh: 70, alarmHigh: 80 }),
      a("vib", "1#振动", "mm/s", 2.4, { kind: "sensor", alarmHigh: 4.5 }),
    ],
  },
  {
    id: "compressor",
    area: "通风排水",
    name: "压风机房",
    discipline: "压风",
    critical: false,
    published: true,
    layout: "flow",
    summary: "两台空压机、风包和出口压力。",
    equipment: [
      d("c1", "1#压风机", 1, { kind: "pump", flow: true, controllable: true }),
      d("c2", "2#压风机", 0, { kind: "pump", flow: true, controllable: true }),
      a("tank", "风包", "MPa", 0.72, { kind: "tank", flow: true, min: 0, max: 1, decimals: 2, alarmHigh: 0.85 }),
      a("p", "出口压力", "MPa", 0.7, { decimals: 2, wave: 0.03, follow: "c1" }),
      a("temp", "排气温度", "℃", 78, { kind: "sensor", alarmHigh: 110 }),
    ],
  },
  {
    id: "gas-pump",
    area: "通风排水",
    name: "瓦斯抽采泵站",
    discipline: "抽采",
    critical: true,
    published: true,
    layout: "flow",
    summary: "抽采泵、进气阀、抽采浓度和负压。浓度按低浓抽采监视。",
    equipment: [
      d("v1", "进气阀", 1, { kind: "valve", flow: true, onText: "开", offText: "关" }),
      d("p1", "1#抽采泵", 1, { kind: "pump", flow: true, controllable: true }),
      d("p2", "2#抽采泵", 0, { kind: "pump", flow: true, controllable: true }),
      a("ch4", "抽采浓度", "%CH4", 12, { kind: "sensor", wave: 3, alarmHigh: 25, decimals: 1 }),
      a("vac", "负压", "kPa", 18, { wave: 1.2 }),
      a("flow", "抽采流量", "m³/min", 42, { wave: 2, follow: "p1" }),
    ],
  },
  {
    id: "nitrogen",
    area: "通风排水",
    name: "制氮机房",
    discipline: "防灭火",
    critical: false,
    published: true,
    layout: "flow",
    summary: "制氮主机、纯度、流量。注氮只监视，不在这里发令。",
    equipment: [
      d("n1", "制氮机", 1, { kind: "pump", flow: true, controllable: true }),
      a("purity", "氮气纯度", "%", 97.6, { decimals: 1, wave: 0.3 }),
      a("flow", "产氮流量", "m³/h", 800, { decimals: 0, wave: 20, follow: "n1" }),
      a("o2", "出口氧含量", "%", 2.1, { kind: "sensor", decimals: 2, alarmHigh: 5 }),
    ],
  },
  {
    id: "fire",
    area: "通风排水",
    name: "消防泵房",
    discipline: "防灭火",
    critical: true,
    published: true,
    layout: "flow",
    summary: "消防水池和两台消防泵。平时一台备用，压力保持管网。",
    equipment: [
      a("pool", "消防水池", "m", 3.1, { kind: "tank", flow: true, min: 0, max: 4, decimals: 2, alarmHigh: 3.6 }),
      d("p1", "1#消防泵", 0, { kind: "pump", flow: true, controllable: true }),
      d("p2", "2#消防泵", 0, { kind: "pump", flow: true, controllable: true }),
      a("press", "管网压力", "MPa", 0.35, { decimals: 2, wave: 0.02, warnHigh: 0.15 }),
    ],
  },
  {
    id: "pumphouse",
    area: "通风排水",
    name: "中央水泵房",
    discipline: "排水",
    critical: true,
    published: true,
    layout: "flow",
    summary: "水仓、三台主排水泵、流量和馈电。三号泵故障闭锁。",
    equipment: [
      a("level", "水仓", "m", 3.45, { kind: "tank", flow: true, min: 0, max: 6, decimals: 2, wave: 0.9, period: 7, warnHigh: 4, alarmHigh: 4.5, tripHigh: 5.2 }),
      d("v1", "1#闸阀", 1, { kind: "valve", flow: true, onText: "开", offText: "关" }),
      d("p1", "1#水泵", 1, { kind: "pump", flow: true, controllable: true }),
      d("v2", "2#闸阀", 0, { kind: "valve", flow: true, onText: "开", offText: "关" }),
      d("p2", "2#水泵", 0, { kind: "pump", flow: true, controllable: true }),
      d("p3", "3#水泵", 1, { kind: "pump", flow: true, onText: "故障", offText: "停止", alarmEq: 1, alarmLevel: "alarm", locked: true }),
      a("flow", "排水流量", "m³/h", 280, { decimals: 0, wave: 8, follow: "p1" }),
      a("ch4", "泵房甲烷", "%CH4", 0.08, { kind: "sensor", decimals: 2, wave: 0.02, alarmHigh: 1 }),
      d("feed", "3#馈电", 1, { kind: "sensor", onText: "异常", offText: "一致", alarmEq: 1, alarmLevel: "feed" }),
    ],
  },
  {
    id: "district-pump",
    area: "通风排水",
    name: "采区水泵房",
    discipline: "排水",
    critical: false,
    published: true,
    layout: "flow",
    summary: "采区水仓和两台水泵，排向中央水仓。",
    equipment: [
      a("level", "采区水仓", "m", 1.6, { kind: "tank", flow: true, min: 0, max: 3, decimals: 2, alarmHigh: 2.4 }),
      d("p1", "1#采区泵", 1, { kind: "pump", flow: true, controllable: true }),
      d("p2", "2#采区泵", 0, { kind: "pump", flow: true, controllable: true }),
      a("flow", "排水流量", "m³/h", 90, { decimals: 0, follow: "p1" }),
    ],
  },
  {
    id: "main-hoist",
    area: "提升",
    name: "主井提升",
    discipline: "提升",
    critical: true,
    published: true,
    layout: "flow",
    summary: "主井提升机、闸、速度和过卷。过卷为保护点，平时正常。",
    equipment: [
      d("run", "主井提升机", 1, { kind: "hoist", flow: true, controllable: true }),
      d("brake", "工作闸", 0, { kind: "breaker", flow: true, onText: "抱闸", offText: "松闸" }),
      a("speed", "速度", "m/s", 8.2, { wave: 0.4, follow: "run" }),
      a("amp", "电流", "A", 420, { decimals: 0, wave: 12, follow: "run" }),
      d("over", "过卷", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1, alarmLevel: "trip" }),
    ],
  },
  {
    id: "aux-hoist",
    area: "提升",
    name: "副井提升",
    discipline: "提升",
    critical: true,
    published: true,
    layout: "flow",
    summary: "副井罐笼提升、速度和安全门。",
    equipment: [
      d("run", "副井提升机", 1, { kind: "hoist", flow: true, controllable: true }),
      d("door", "安全门", 0, { kind: "valve", flow: true, onText: "开", offText: "关" }),
      a("speed", "速度", "m/s", 4.6, { wave: 0.2, follow: "run" }),
      a("amp", "电流", "A", 210, { decimals: 0, follow: "run" }),
      d("slack", "松绳", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1 }),
    ],
  },
  {
    id: "surface-sub",
    area: "供电",
    name: "地面变电所",
    discipline: "供电",
    critical: true,
    published: true,
    layout: "grid",
    summary: "两回进线、主变和母线电压。",
    equipment: [
      d("in1", "I回进线", 1, { kind: "breaker", onText: "合闸", offText: "分闸", controllable: true }),
      d("in2", "II回进线", 1, { kind: "breaker", onText: "合闸", offText: "分闸", controllable: true }),
      a("t1", "1#主变", "℃", 58, { kind: "meter", alarmHigh: 85 }),
      a("t2", "2#主变", "℃", 55, { kind: "meter", alarmHigh: 85 }),
      a("bus", "6kV母线", "kV", 6.2, { decimals: 2, wave: 0.05, alarmHigh: 6.6, warnHigh: 6.4 }),
      a("pf", "功率因数", "", 0.93, { decimals: 2, wave: 0.01 }),
    ],
  },
  {
    id: "ug-sub",
    area: "供电",
    name: "井下中央变电所",
    discipline: "供电",
    critical: true,
    published: true,
    layout: "flow",
    summary: "井下进线、水泵和局扇馈电。一路馈电不一致。",
    equipment: [
      d("in", "进线柜", 1, { kind: "breaker", flow: true, onText: "合闸", offText: "分闸" }),
      d("pump", "水泵馈电", 1, { kind: "breaker", flow: true, onText: "异常", offText: "一致", alarmEq: 1, alarmLevel: "feed" }),
      d("fan", "局扇馈电", 1, { kind: "breaker", flow: true, onText: "合闸", offText: "分闸" }),
      d("belt", "皮带馈电", 1, { kind: "breaker", flow: true, onText: "合闸", offText: "分闸" }),
      a("bus", "母线电压", "kV", 6.15, { decimals: 2, wave: 0.04 }),
      d("leak", "漏电", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1, alarmLevel: "trip" }),
    ],
  },
  {
    id: "district-sub",
    area: "供电",
    name: "一采区变电所",
    discipline: "供电",
    critical: false,
    published: true,
    layout: "grid",
    summary: "采区进线、移变和照明综保。",
    equipment: [
      d("in", "采区进线", 1, { kind: "breaker", onText: "合闸", offText: "分闸" }),
      a("mv", "移动变电站", "℃", 64, { alarmHigh: 90 }),
      d("light", "照明综保", 1, { kind: "breaker", onText: "合闸", offText: "分闸" }),
      a("bus", "690V母线", "V", 680, { decimals: 0, wave: 6 }),
    ],
  },
  {
    id: "longwall",
    area: "采掘运输",
    name: "综采工作面",
    discipline: "采煤",
    critical: true,
    published: true,
    layout: "flow",
    summary: "采煤机、刮板、支架压力和工作面瓦斯。",
    equipment: [
      d("shearer", "采煤机", 1, { kind: "hoist", flow: true, controllable: true }),
      d("afc", "刮板输送机", 1, { kind: "belt", flow: true, controllable: true }),
      a("support", "支架压力", "MPa", 28, { decimals: 1, wave: 1.2, alarmHigh: 40 }),
      a("ch4", "工作面甲烷", "%CH4", 0.35, { kind: "sensor", decimals: 2, wave: 0.08, alarmHigh: 1 }),
      a("co", "一氧化碳", "ppm", 6, { kind: "sensor", decimals: 0, wave: 2, alarmHigh: 24 }),
      a("dust", "粉尘", "mg/m³", 18, { kind: "sensor", decimals: 0, alarmHigh: 50 }),
    ],
  },
  {
    id: "face-gas",
    area: "安全监控",
    name: "一采区环境监测",
    discipline: "安全监控",
    critical: true,
    published: true,
    layout: "grid",
    summary: "掘进迎头和回风甲烷、一氧化碳、风速。一路传感器通信中断。",
    equipment: [
      d("fan", "局部通风机", 1, { kind: "fan", controllable: true }),
      a("t0", "迎头甲烷", "%CH4", 0.18, { kind: "sensor", decimals: 2, wave: 0.04, alarmHigh: 1, tripHigh: 1.5 }),
      a("co", "一氧化碳", "ppm", 6, { kind: "sensor", decimals: 0, wave: 2, alarmHigh: 24 }),
      a("wind", "风速", "m/s", 1.7, { kind: "sensor", decimals: 2, wave: 0.1 }),
      a("temp", "温度", "℃", 23.4, { kind: "sensor", decimals: 1, wave: 0.3 }),
      a("ret", "回风甲烷", "%CH4", 0.95, { kind: "sensor", decimals: 2, wave: 0.28, period: 5, alarmHigh: 1, tripHigh: 1.5 }),
      d("door", "风门", 0, { kind: "valve", onText: "开", offText: "关" }),
      a("dead", "巷道甲烷", "%CH4", 0.3, { kind: "sensor", qualityFixed: "bad" }),
    ],
  },
  {
    id: "heading",
    area: "采掘运输",
    name: "掘进工作面",
    discipline: "掘进",
    critical: true,
    published: true,
    layout: "flow",
    summary: "掘进机、局部通风机和迎头甲烷。局扇停风要能直接看出来。",
    equipment: [
      d("fan", "局部通风机", 1, { kind: "fan", flow: true, controllable: true }),
      d("roadheader", "掘进机", 1, { kind: "hoist", flow: true, controllable: true }),
      a("ch4", "迎头甲烷", "%CH4", 0.16, { kind: "sensor", decimals: 2, wave: 0.05, alarmHigh: 1 }),
      a("air", "风筒风量", "m³/s", 4.2, { wave: 0.2, follow: "fan" }),
      d("trip", "瓦斯断电", 0, { kind: "sensor", onText: "断电", offText: "正常", alarmEq: 1, alarmLevel: "trip" }),
    ],
  },
  {
    id: "belt-1",
    area: "采掘运输",
    name: "主运一部皮带",
    discipline: "运输",
    critical: false,
    published: true,
    layout: "flow",
    summary: "一部皮带、煤仓、带速和保护。",
    equipment: [
      d("run", "一部皮带", 1, { kind: "belt", flow: true, controllable: true }),
      a("bin", "煤仓", "%", 62, { kind: "bin", flow: true, min: 0, max: 100, decimals: 0, wave: 8, warnHigh: 80, alarmHigh: 90 }),
      a("speed", "带速", "m/s", 3.15, { wave: 0.06, follow: "run" }),
      a("amp", "驱动电流", "A", 140, { decimals: 0, follow: "run" }),
      d("tear", "纵撕", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1 }),
      d("smoke", "烟雾", 0, { kind: "sensor", onText: "有烟", offText: "正常", alarmEq: 1 }),
    ],
  },
  {
    id: "belt-2",
    area: "采掘运输",
    name: "主运二部皮带",
    discipline: "运输",
    critical: false,
    published: false,
    layout: "flow",
    summary: "二部皮带只有草稿，发布前值班画面看不到。",
    equipment: [
      d("run", "二部皮带", 1, { kind: "belt", flow: true, controllable: true }),
      a("speed", "带速", "m/s", 2.8, { follow: "run" }),
      a("amp", "驱动电流", "A", 126, { decimals: 0, follow: "run" }),
      d("tear", "纵撕", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1 }),
      d("misalign", "跑偏", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1 }),
    ],
  },
  {
    id: "scraper",
    area: "采掘运输",
    name: "顺槽刮板输送机",
    discipline: "运输",
    critical: false,
    published: true,
    layout: "flow",
    summary: "顺槽刮板、电流和堆煤保护。",
    equipment: [
      d("run", "顺槽刮板", 1, { kind: "belt", flow: true, controllable: true }),
      a("amp", "电流", "A", 96, { decimals: 0, follow: "run" }),
      a("temp", "减速器温度", "℃", 54, { kind: "sensor", alarmHigh: 80 }),
      d("pile", "堆煤", 0, { kind: "sensor", onText: "动作", offText: "正常", alarmEq: 1 }),
    ],
  },
  {
    id: "safety",
    area: "安全监控",
    name: "安全监控分站",
    discipline: "安全监控",
    critical: true,
    published: true,
    layout: "grid",
    summary: "分站通信、馈电和关键环境量。分站中断时数值不可当实时值用。",
    equipment: [
      d("st1", "1#分站", 1, { kind: "breaker", onText: "在线", offText: "中断" }),
      d("st2", "2#分站", 0, { kind: "breaker", onText: "在线", offText: "中断", alarmEq: 0, alarmLevel: "alarm" }),
      a("ch4", "总回风甲烷", "%CH4", 0.24, { kind: "sensor", decimals: 2, alarmHigh: 1 }),
      a("co", "回风一氧化碳", "ppm", 4, { kind: "sensor", decimals: 0, alarmHigh: 24 }),
      d("feed", "断电馈电", 0, { kind: "sensor", onText: "异常", offText: "一致", alarmEq: 1, alarmLevel: "feed" }),
      a("dead", "3#分站甲烷", "%CH4", 0.2, { kind: "sensor", qualityFixed: "bad" }),
    ],
  },
  {
    id: "personnel",
    area: "安全监控",
    name: "人员定位井口",
    discipline: "人员",
    critical: false,
    published: true,
    layout: "grid",
    summary: "入井、出井和井下人数。超时和限制区域只给出状态，不是定位地图。",
    equipment: [
      a("in", "本班入井", "人", 214, { decimals: 0, wave: 0 }),
      a("out", "本班出井", "人", 28, { decimals: 0, wave: 1 }),
      a("under", "井下人数", "人", 186, { decimals: 0, wave: 3 }),
      d("limit", "限制区域", 0, { kind: "sensor", onText: "有人", offText: "无人", alarmEq: 1 }),
      d("over", "超时", 0, { kind: "sensor", onText: "超时", offText: "正常", alarmEq: 1, alarmLevel: "warn" }),
    ],
  },
];

type Sim = {
  base: number;
  wave: number;
  period: number;
  discrete: boolean;
  locked: boolean;
  follow?: string;
  qualityFixed?: Quality;
};

export const POINTS: Record<string, PointDef> = {};
const SIM: Record<string, Sim> = {};

function pid(place: string, id: string) {
  return `${place}.${id}`;
}

for (const place of PLACES) {
  for (const eq of place.equipment) {
    const id = pid(place.id, eq.id);
    POINTS[id] = {
      name: eq.name,
      place: place.name,
      unit: eq.unit,
      kind: eq.discrete ? "discrete" : "analog",
      decimals: eq.decimals,
      min: eq.min,
      max: eq.max,
      warnHigh: eq.warnHigh,
      alarmHigh: eq.alarmHigh,
      tripHigh: eq.tripHigh,
      onText: eq.onText,
      offText: eq.offText,
      alarmEq: eq.alarmEq,
      alarmLevel: eq.alarmLevel,
      controllable: eq.controllable,
      locked: eq.locked,
      qualityFixed: eq.qualityFixed,
    };
    SIM[id] = {
      base: eq.base,
      wave: eq.wave ?? 0,
      period: eq.period ?? 8,
      discrete: Boolean(eq.discrete),
      locked: Boolean(eq.locked),
      follow: eq.follow ? pid(place.id, eq.follow) : undefined,
      qualityFixed: eq.qualityFixed,
    };
  }
}

function pipe(id: string, source: string, target: string): CellJSON {
  return {
    id,
    shape: "edge",
    source: { cell: source, anchor: "right" },
    target: { cell: target, anchor: "left" },
    router: { name: "orth" },
    connector: { name: "rounded", args: { radius: 6 } },
    attrs: {
      line: {
        stroke: "#3d6d86",
        strokeWidth: 3,
        targetMarker: null,
        strokeDasharray: "7 5",
        style: { animation: "pipe-flow 1.1s linear infinite" },
      },
    },
  };
}

function cell(place: string, eq: Eq, x: number, y: number): CellJSON {
  const [w, h, shape] = BOX[eq.kind];
  return {
    id: `${place}-${eq.id}`,
    shape,
    x,
    y,
    width: w,
    height: h,
    data: {
      kind: eq.kind,
      name: eq.name,
      pointId: pid(place, eq.id),
      requiresPoint: true,
    },
    attrs: { label: { text: eq.name } },
  };
}

function layout(place: Place): CellJSON[] {
  const cells: CellJSON[] = [];
  if (place.layout === "grid") {
    place.equipment.forEach((eq, index) => {
      const col = index % 4;
      const row = Math.floor(index / 4);
      const [w, h] = BOX[eq.kind];
      cells.push(cell(place.id, eq, 36 + col * (w + 28), 36 + row * (h + 28)));
    });
    return cells;
  }
  const flow = place.equipment.filter((eq) => eq.flow);
  const watch = place.equipment.filter((eq) => !eq.flow);
  let x = 36;
  const flowIds: string[] = [];
  for (const eq of flow) {
    const [w, h] = BOX[eq.kind];
    const y = eq.kind === "tank" || eq.kind === "bin" ? 108 : 168;
    cells.push(cell(place.id, eq, x, y));
    flowIds.push(`${place.id}-${eq.id}`);
    x += w + 36;
  }
  for (let i = 0; i < flowIds.length - 1; i += 1) {
    cells.push(pipe(`${place.id}-e${i}`, flowIds[i], flowIds[i + 1]));
  }
  watch.forEach((eq, index) => {
    const [w] = BOX[eq.kind];
    cells.push(cell(place.id, eq, 36 + index * (w + 16), 28));
  });
  return cells;
}

export function seedScreens(): Screen[] {
  const at = Date.parse("2026-12-14T08:00:00+08:00");
  return PLACES.map((place) => {
    const draft = layout(place);
    return {
      id: place.id,
      name: place.name,
      area: place.area,
      discipline: place.discipline,
      critical: place.critical,
      summary: place.summary,
      draft,
      published: place.published ? draft : null,
      publishedAt: place.published ? at : null,
      version: place.published ? 4 : 0,
    };
  });
}

export function sampleValue(id: string, t: number, prev: Record<string, number>): number {
  const spec = SIM[id];
  if (!spec) return 0;
  if (spec.discrete) {
    if (spec.locked) return spec.base;
    return prev[id] ?? spec.base;
  }
  if (spec.follow && (prev[spec.follow] ?? 1) <= 0) return 0;
  const phase = id.length * 0.37;
  return spec.base + Math.sin(t / spec.period + phase) * spec.wave;
}

export const AREAS = ["矿井", "通风排水", "提升", "供电", "采掘运输", "安全监控"] as const;
