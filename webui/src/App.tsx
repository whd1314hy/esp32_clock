import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import type { PointerEvent as ReactPointerEvent, ReactNode } from "react";
import {
  Activity,
  BellOff,
  BellRing,
  Check,
  CircleAlert,
  Cpu,
  Droplets,
  FlaskConical,
  Gauge,
  History,
  Minus,
  Plus,
  Radio,
  RotateCcw,
  Save,
  Settings2,
  Thermometer,
  Volume2,
  X,
} from "lucide-react";
import {
  DEFAULT_THRESHOLD,
  type ConnState,
  type EnvSample,
  type Threshold,
  type TransportKind,
  type TransportSettings,
  useClimate,
} from "./useClimate";
import { cn } from "./cn";

const STORE_THRESHOLD = "esp32.climate.threshold";
const STORE_ALARM = "esp32.climate.alarm";
const STORE_SOUND = "esp32.climate.sound";

function clamp(value: number, min: number, max: number) {
  return Math.min(max, Math.max(min, value));
}

function pad2(value: number) {
  return String(value).padStart(2, "0");
}

function safeBool(key: string, fallback: boolean) {
  try {
    const raw = localStorage.getItem(key);
    if (raw === null) return fallback;
    return raw === "1";
  } catch {
    return fallback;
  }
}

function safeStore(key: string, value: string) {
  try {
    localStorage.setItem(key, value);
  } catch {
    /* ignore */
  }
}

function formatUptime(seconds?: number) {
  if (!seconds) return "——";
  const days = Math.floor(seconds / 86400);
  const hours = Math.floor((seconds % 86400) / 3600);
  const minutes = Math.floor((seconds % 3600) / 60);
  const secs = Math.floor(seconds % 60);
  if (days > 0) return `${days} 天 ${pad2(hours)}:${pad2(minutes)}`;
  return `${pad2(hours)}:${pad2(minutes)}:${pad2(secs)}`;
}

function relativeTime(ts: number, now: number) {
  if (!ts) return "——";
  const seconds = Math.max(0, Math.floor((now - ts) / 1000));
  if (seconds < 2) return "刚刚";
  if (seconds < 60) return `${seconds} 秒前`;
  const minutes = Math.floor(seconds / 60);
  if (minutes < 60) return `${minutes} 分钟前`;
  return `${Math.floor(minutes / 60)} 小时前`;
}

function formatClock(ts: number) {
  const date = new Date(ts);
  return `${pad2(date.getHours())}:${pad2(date.getMinutes())}:${pad2(date.getSeconds())}`;
}

function parseStoredThreshold(): Threshold {
  try {
    const raw = localStorage.getItem(STORE_THRESHOLD);
    if (!raw) return DEFAULT_THRESHOLD;
    const parsed = JSON.parse(raw) as Partial<Threshold>;
    const next = { ...DEFAULT_THRESHOLD, ...parsed };
    if (
      Number.isFinite(next.t_min) &&
      Number.isFinite(next.t_max) &&
      Number.isFinite(next.h_min) &&
      Number.isFinite(next.h_max) &&
      next.t_min < next.t_max &&
      next.h_min < next.h_max
    ) {
      return next;
    }
  } catch {
    /* ignore */
  }
  return DEFAULT_THRESHOLD;
}

const STATUS_META: Record<
  ConnState,
  { label: string; text: string; dot: string; ring: string }
> = {
  demo: {
    label: "演示数据",
    text: "text-[#E7B47F]",
    dot: "bg-[#E0A46A]",
    ring: "border-[#E0A46A]/25 bg-[#E0A46A]/10",
  },
  connecting: {
    label: "连接中",
    text: "text-white/60",
    dot: "bg-white/50 animate-pulse",
    ring: "border-white/10 bg-white/[0.04]",
  },
  online: {
    label: "在线",
    text: "text-[#9DCBA6]",
    dot: "bg-[#8FC09A]",
    ring: "border-[#8FC09A]/25 bg-[#8FC09A]/10",
  },
  offline: {
    label: "离线",
    text: "text-[#E9A9A2]",
    dot: "bg-[#E4695E]",
    ring: "border-[#E4695E]/25 bg-[#E4695E]/10",
  },
};

function StatusPill({
  status,
  onClick,
}: {
  status: ConnState;
  onClick: () => void;
}) {
  const meta = STATUS_META[status];
  return (
    <button
      type="button"
      onClick={onClick}
      className={cn(
        "inline-flex items-center gap-2 rounded-full border px-3 py-1.5 text-[11.5px] transition hover:brightness-110",
        meta.ring,
        meta.text,
      )}
      aria-label="连接状态，点击打开连接设置"
    >
      <span className={cn("h-1.5 w-1.5 rounded-full", meta.dot)} />
      {meta.label}
    </button>
  );
}

function ComfortChip({ label, tone }: { label: string; tone: "ok" | "alert" | "muted" }) {
  const styles =
    tone === "ok"
      ? "border-[#8FC09A]/25 bg-[#8FC09A]/10 text-[#9DCBA6]"
      : tone === "alert"
        ? "border-[#E0A46A]/30 bg-[#E0A46A]/10 text-[#E7B47F]"
        : "border-white/10 bg-white/[0.04] text-white/40";
  return (
    <span
      className={cn(
        "inline-flex items-center gap-1.5 rounded-full border px-2.5 py-1 text-[11px]",
        styles,
      )}
    >
      <span className="h-1.5 w-1.5 rounded-full bg-current opacity-70" />
      {label}
    </span>
  );
}

function RangeTrack({
  min,
  max,
  band,
  value,
  color,
  unit,
}: {
  min: number;
  max: number;
  band: [number, number];
  value?: number;
  color: string;
  unit: string;
}) {
  const percent = (v: number) => clamp(((v - min) / (max - min)) * 100, 0, 100);
  return (
    <div className="mt-4">
      <div className="relative h-[5px] rounded-full bg-white/[0.06]">
        <div
          className="absolute inset-y-0 rounded-full"
          style={{
            left: `${percent(band[0])}%`,
            width: `${percent(band[1]) - percent(band[0])}%`,
            background: `${color}26`,
          }}
        />
        {value !== undefined && (
          <div
            className="absolute top-1/2 h-[11px] w-[11px] -translate-y-1/2 rounded-full border-2 bg-[#0a0d0c] transition-all duration-500"
            style={{
              left: `calc(${percent(value)}% - 5.5px)`,
              borderColor: color,
              boxShadow: `0 0 0 4px ${color}1a`,
            }}
          />
        )}
      </div>
      <div className="mt-2 flex justify-between text-[10.5px] text-white/30">
        <span>
          {min}
          {unit}
        </span>
        <span>
          {max}
          {unit}
        </span>
      </div>
    </div>
  );
}

function TrendChart({
  samples,
  metric,
  threshold,
}: {
  samples: EnvSample[];
  metric: "temp" | "hum";
  threshold: Threshold;
}) {
  const [hover, setHover] = useState<number | null>(null);

  const data = samples
    .filter((s) => s.valid && s.temp !== undefined && s.hum !== undefined)
    .slice(-60);
  const values = data.map((s) => (metric === "temp" ? s.temp! : s.hum!));
  const domain: [number, number] = metric === "temp" ? [10, 36] : [20, 90];
  const band: [number, number] =
    metric === "temp" ? [threshold.t_min, threshold.t_max] : [threshold.h_min, threshold.h_max];
  const color = metric === "temp" ? "#E0A46A" : "#6FC6B2";
  const unit = metric === "temp" ? "°C" : "%";

  const W = 640;
  const H = 210;
  const padL = 40;
  const padR = 14;
  const padT = 18;
  const padB = 26;
  const x = (index: number) =>
    padL + (W - padL - padR) * (data.length <= 1 ? 1 : index / (data.length - 1));
  const y = (value: number) =>
    padT +
    (H - padT - padB) *
      (1 - (clamp(value, domain[0], domain[1]) - domain[0]) / (domain[1] - domain[0]));

  const line = values
    .map((value, index) => `${index === 0 ? "M" : "L"}${x(index).toFixed(1)} ${y(value).toFixed(1)}`)
    .join(" ");
  const area =
    data.length > 1
      ? `${line} L ${x(values.length - 1).toFixed(1)} ${H - padB} L ${x(0).toFixed(1)} ${H - padB} Z`
      : "";

  const gradients = [0, 1, 2, 3].map((i) => domain[0] + ((domain[1] - domain[0]) * i) / 3);

  const handlePointer = (event: ReactPointerEvent<SVGSVGElement>) => {
    if (data.length < 2) return;
    const rect = event.currentTarget.getBoundingClientRect();
    const ratio = clamp((event.clientX - rect.left) / rect.width, 0, 1);
    const px = ratio * W;
    const index = Math.round(
      clamp((px - padL) / (W - padL - padR), 0, 1) * (data.length - 1),
    );
    setHover(index);
  };

  const hoverValue = hover !== null ? values[hover] : undefined;
  const hoverLabel =
    hover !== null && hoverValue !== undefined
      ? `${hoverValue}${unit} · ${formatClock(data[hover].ts)}`
      : "";

  return (
    <div>
      <svg
        viewBox={`0 0 ${W} ${H}`}
        className="w-full touch-none select-none"
        role="img"
        aria-label={metric === "temp" ? "温度趋势" : "湿度趋势"}
        onPointerMove={handlePointer}
        onPointerLeave={() => setHover(null)}
      >
        <defs>
          <linearGradient id={`fill-${metric}`} x1="0" y1="0" x2="0" y2="1">
            <stop offset="0%" stopColor={color} stopOpacity="0.16" />
            <stop offset="100%" stopColor={color} stopOpacity="0" />
          </linearGradient>
        </defs>

        <rect
          x={padL}
          y={y(band[1])}
          width={W - padL - padR}
          height={Math.max(0, y(band[0]) - y(band[1]))}
          fill={`${color}14`}
        />

        {gradients.map((value) => (
          <g key={value}>
            <line
              x1={padL}
              y1={y(value)}
              x2={W - padR}
              y2={y(value)}
              stroke="rgba(255,255,255,0.06)"
              strokeWidth="1"
            />
            <text x={padL - 8} y={y(value) + 3.5} textAnchor="end" fontSize="10" fill="#6d776f">
              {Math.round(value)}
            </text>
          </g>
        ))}

        {area && data.length >= 8 && <path d={area} fill={`url(#fill-${metric})`} />}
        {line && (
          <path
            d={line}
            fill="none"
            stroke={color}
            strokeWidth="2"
            strokeLinecap="round"
            strokeLinejoin="round"
          />
        )}

        {data.length > 0 && (
          <circle
            cx={x(data.length - 1)}
            cy={y(values[values.length - 1])}
            r="3.6"
            fill={color}
            stroke="#0a0d0c"
            strokeWidth="2"
          />
        )}

        {hover !== null && hoverValue !== undefined && (
          <g>
            <line
              x1={x(hover)}
              y1={padT}
              x2={x(hover)}
              y2={H - padB}
              stroke="rgba(255,255,255,0.16)"
              strokeDasharray="3 4"
            />
            <circle
              cx={x(hover)}
              cy={y(hoverValue)}
              r="4"
              fill={color}
              stroke="#0a0d0c"
              strokeWidth="2"
            />
            <rect
              x={clamp(x(hover) - 70, padL, W - padR - 140)}
              y={4}
              width="140"
              height="24"
              rx="12"
              fill="#0d1210"
              stroke="rgba(255,255,255,0.12)"
            />
            <text
              x={clamp(x(hover) - 70, padL, W - padR - 140) + 70}
              y="20"
              textAnchor="middle"
              fontSize="11.5"
              fill="#e9ece7"
            >
              {hoverLabel}
            </text>
          </g>
        )}

        {data.length === 0 && (
          <text x={W / 2} y={H / 2} textAnchor="middle" fontSize="12" fill="#6d776f">
            等待设备数据…
          </text>
        )}

        <text x={padL} y={H - 8} fontSize="10" fill="#5f6a63">
          2 分钟前
        </text>
        <text x={W / 2} y={H - 8} textAnchor="middle" fontSize="10" fill="#5f6a63">
          1 分钟前
        </text>
        <text x={W - padR} y={H - 8} textAnchor="end" fontSize="10" fill="#5f6a63">
          现在
        </text>
      </svg>

      <div className="mt-2 flex items-center gap-4 text-[10.5px] text-white/35">
        <span className="inline-flex items-center gap-1.5">
          <i className="h-1.5 w-1.5 rounded-full" style={{ background: color }} />
          {metric === "temp" ? "温度" : "湿度"}
        </span>
        <span className="inline-flex items-center gap-1.5">
          <i className="h-2 w-4 rounded-sm" style={{ background: `${color}26` }} />
          阈值区间
        </span>
        <span className="ml-auto">
          {domain[0]}–{domain[1]}
          {unit}
        </span>
      </div>
    </div>
  );
}

function Stepper({
  label,
  value,
  unit,
  min,
  max,
  color,
  onChange,
}: {
  label: string;
  value: number;
  unit: string;
  min: number;
  max: number;
  color: string;
  onChange: (value: number) => void;
}) {
  const update = (next: number) => onChange(clamp(next, min, max));
  return (
    <div className="rounded-xl border border-white/[0.06] bg-white/[0.02] px-3 py-2.5">
      <div className="text-[10.5px] text-white/40">{label}</div>
      <div className="mt-1.5 flex items-center justify-between gap-1">
        <button
          type="button"
          aria-label={`${label}减小`}
          onClick={() => update(value - 1)}
          className="grid h-8 w-8 place-items-center rounded-lg border border-white/[0.07] text-white/55 transition hover:bg-white/[0.05] active:scale-95"
        >
          <Minus size={13} />
        </button>
        <div className="num flex items-baseline gap-0.5 text-[21px] leading-none" style={{ color }}>
          {value}
          <span className="text-[10px] font-normal text-white/35">{unit}</span>
        </div>
        <button
          type="button"
          aria-label={`${label}增大`}
          onClick={() => update(value + 1)}
          className="grid h-8 w-8 place-items-center rounded-lg border border-white/[0.07] text-white/55 transition hover:bg-white/[0.05] active:scale-95"
        >
          <Plus size={13} />
        </button>
      </div>
    </div>
  );
}

function Toggle({
  checked,
  onChange,
  label,
  description,
  icon,
}: {
  checked: boolean;
  onChange: (next: boolean) => void;
  label: string;
  description?: string;
  icon: ReactNode;
}) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      onClick={() => onChange(!checked)}
      className="flex w-full items-center gap-3 py-2.5 text-left"
    >
      <span className="grid h-8 w-8 shrink-0 place-items-center rounded-lg border border-white/[0.07] bg-white/[0.02] text-white/50">
        {icon}
      </span>
      <span className="min-w-0 flex-1">
        <span className="block text-[12.5px] text-white/80">{label}</span>
        {description && (
          <span className="mt-0.5 block text-[10.5px] text-white/32">{description}</span>
        )}
      </span>
      <span
        className={cn(
          "relative h-[22px] w-[38px] shrink-0 rounded-full transition-colors",
          checked ? "bg-[#E0A46A]" : "bg-white/[0.12]",
        )}
      >
        <span
          className={cn(
            "absolute top-[3px] h-4 w-4 rounded-full bg-[#0a0d0c] transition-all",
            checked ? "left-[19px]" : "left-[3px]",
          )}
        />
      </span>
    </button>
  );
}

const INPUT_CLASS =
  "mt-2 w-full rounded-xl border border-white/[0.08] bg-[#0c100e] px-3.5 py-2.5 text-[13px] text-white/85 outline-none transition placeholder:text-white/25 focus:border-[#E0A46A]/40";

const TRANSPORT_OPTIONS: { value: TransportKind; label: string }[] = [
  { value: "auto", label: "自动" },
  { value: "mqtt", label: "远程 MQTT" },
  { value: "ws", label: "局域网 WS" },
];

function SettingsDialog({
  open,
  onClose,
  settings,
  status,
  deviceId,
  firmware,
  onConnect,
  onDemo,
}: {
  open: boolean;
  onClose: () => void;
  settings: TransportSettings;
  status: ConnState;
  deviceId: string;
  firmware: string;
  onConnect: (settings: TransportSettings) => void;
  onDemo: () => void;
}) {
  const [draft, setDraft] = useState<TransportSettings>(settings);

  useEffect(() => {
    if (open) setDraft(settings);
  }, [open, settings]);

  if (!open) return null;

  const patch = (key: keyof TransportSettings, value: string) =>
    setDraft((prev) => ({ ...prev, [key]: value }));

  return (
    <div className="fixed inset-0 z-50 grid place-items-center bg-black/65 p-4 backdrop-blur-sm">
      <button
        type="button"
        aria-label="关闭设置"
        className="absolute inset-0 cursor-default"
        onClick={onClose}
      />
      <div className="fade-up relative max-h-[90vh] w-full max-w-[480px] overflow-y-auto rounded-[20px] border border-white/[0.08] bg-[#111614] p-6 shadow-[0_30px_80px_-20px_rgba(0,0,0,0.8)]">
        <div className="flex items-start justify-between">
          <div>
            <div className="text-[15px] font-medium text-white/90">连接与设置</div>
            <div className="mt-1 text-[11.5px] text-white/35">
              局域网直连设备，或经 EMQX 远程访问
            </div>
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="关闭"
            className="grid h-8 w-8 place-items-center rounded-lg border border-white/[0.07] text-white/45 transition hover:bg-white/[0.05]"
          >
            <X size={15} />
          </button>
        </div>

        <div className="mt-4 flex items-center gap-2">
          <StatusPill status={status} onClick={() => undefined} />
          <span className="text-[11px] text-white/30">
            设备 {deviceId} · 固件 {firmware}
          </span>
        </div>

        <div className="mt-5 text-[11.5px] text-white/45">传输方式</div>
        <div className="mt-2 grid grid-cols-3 gap-1.5 rounded-xl border border-white/[0.07] bg-[#0c100e] p-1">
          {TRANSPORT_OPTIONS.map((option) => (
            <button
              key={option.value}
              type="button"
              onClick={() => patch("kind", option.value)}
              className={cn(
                "rounded-lg py-2 text-[11.5px] transition",
                draft.kind === option.value
                  ? "bg-[#E0A46A]/15 text-[#E7B47F]"
                  : "text-white/45 hover:bg-white/[0.04]",
              )}
            >
              {option.label}
            </button>
          ))}
        </div>
        <p className="mt-2 text-[10.5px] leading-relaxed text-white/28">
          自动：局域网页面走 WebSocket，公网页面（如 GitHub Pages）走 MQTT over WSS。
        </p>

        {draft.kind !== "mqtt" && (
          <>
            <label className="mt-4 block text-[11.5px] text-white/45" htmlFor="ws-url">
              WebSocket 地址
            </label>
            <input
              id="ws-url"
              value={draft.wsUrl}
              onChange={(event) => patch("wsUrl", event.target.value)}
              placeholder="ws://192.168.1.50/ws"
              spellCheck={false}
              autoCapitalize="off"
              autoCorrect="off"
              className={INPUT_CLASS}
            />
          </>
        )}

        {draft.kind !== "ws" && (
          <>
            <label className="mt-4 block text-[11.5px] text-white/45" htmlFor="broker-url">
              Broker WSS 地址
            </label>
            <input
              id="broker-url"
              value={draft.brokerUrl}
              onChange={(event) => patch("brokerUrl", event.target.value)}
              placeholder="wss://<broker>:8084/mqtt"
              spellCheck={false}
              autoCapitalize="off"
              autoCorrect="off"
              className={INPUT_CLASS}
            />

            <div className="mt-3 grid grid-cols-2 gap-3">
              <div>
                <label className="block text-[11.5px] text-white/45" htmlFor="mqtt-user">
                  用户名
                </label>
                <input
                  id="mqtt-user"
                  value={draft.username}
                  onChange={(event) => patch("username", event.target.value)}
                  placeholder="MQTT 用户名"
                  spellCheck={false}
                  autoCapitalize="off"
                  autoCorrect="off"
                  className={INPUT_CLASS}
                />
              </div>
              <div>
                <label className="block text-[11.5px] text-white/45" htmlFor="mqtt-pass">
                  密码
                </label>
                <input
                  id="mqtt-pass"
                  type="password"
                  value={draft.password}
                  onChange={(event) => patch("password", event.target.value)}
                  placeholder="••••••"
                  className={INPUT_CLASS}
                />
              </div>
            </div>

            <div className="mt-3 grid grid-cols-2 gap-3">
              <div>
                <label className="block text-[11.5px] text-white/45" htmlFor="topic-prefix">
                  主题前缀
                </label>
                <input
                  id="topic-prefix"
                  value={draft.topicPrefix}
                  onChange={(event) => patch("topicPrefix", event.target.value)}
                  placeholder="espclock"
                  spellCheck={false}
                  autoCapitalize="off"
                  autoCorrect="off"
                  className={INPUT_CLASS}
                />
              </div>
              <div>
                <label className="block text-[11.5px] text-white/45" htmlFor="device-id">
                  设备编号
                </label>
                <input
                  id="device-id"
                  value={draft.deviceId}
                  onChange={(event) => patch("deviceId", event.target.value)}
                  placeholder="留空自动发现"
                  spellCheck={false}
                  autoCapitalize="off"
                  autoCorrect="off"
                  className={INPUT_CLASS}
                />
              </div>
            </div>

            <p className="mt-2 text-[10.5px] leading-relaxed text-white/28">
              MQTT 密码仅保存在本机浏览器 localStorage，不会写入仓库或页面源码。
            </p>
          </>
        )}

        <div className="mt-4 flex items-center gap-2">
          <button
            type="button"
            onClick={() => {
              if (draft.kind !== "ws" && !draft.brokerUrl.trim()) {
                return;
              }
              if (draft.kind !== "mqtt" && !draft.wsUrl.trim()) {
                return;
              }
              onConnect(draft);
              onClose();
            }}
            className="inline-flex flex-1 items-center justify-center gap-2 rounded-xl bg-[#E9ECE7] py-2.5 text-[12.5px] font-medium text-[#0b0f0d] transition hover:bg-white active:scale-[0.99]"
          >
            <Check size={14} />
            连接设备
          </button>
          <button
            type="button"
            onClick={() => {
              onDemo();
              onClose();
            }}
            className="inline-flex items-center justify-center gap-2 rounded-xl border border-white/[0.1] px-3.5 py-2.5 text-[12.5px] text-white/65 transition hover:bg-white/[0.04]"
          >
            <FlaskConical size={14} />
            演示
          </button>
        </div>

        <div className="mt-5 rounded-xl border border-white/[0.06] bg-white/[0.02] px-3.5 py-3 text-[10.5px] leading-relaxed text-white/30">
          局域网 WebSocket 为备用通道，不依赖云服务；远程 MQTT 需要 Broker 已开启 WSS 8084 与账号密码。
          系统通知需要 HTTPS 或 localhost。
        </div>
      </div>
    </div>
  );
}

export default function App() {
  const climate = useClimate();
  const { env, history, threshold, status, mode, device, endpoint, transport, settings, lastRx } =
    climate;

  const [metric, setMetric] = useState<"temp" | "hum">("temp");
  const [draft, setDraft] = useState<Threshold>(parseStoredThreshold);
  const [dirty, setDirty] = useState(false);
  const [saving, setSaving] = useState(false);
  const [alarmOn, setAlarmOn] = useState(() => safeBool(STORE_ALARM, true));
  const [soundOn, setSoundOn] = useState(() => safeBool(STORE_SOUND, true));
  const [notifyOn, setNotifyOn] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [snoozeUntil, setSnoozeUntil] = useState(0);
  const [toast, setToast] = useState<string | null>(null);
  const [now, setNow] = useState(Date.now());

  const audioRef = useRef<AudioContext | null>(null);
  const toastTimerRef = useRef<number | undefined>(undefined);
  const wasBreachRef = useRef(false);

  const showToast = useCallback((message: string) => {
    setToast(message);
    window.clearTimeout(toastTimerRef.current);
    toastTimerRef.current = window.setTimeout(() => setToast(null), 2600);
  }, []);

  useEffect(() => {
    const id = window.setInterval(() => setNow(Date.now()), 1000);
    return () => window.clearInterval(id);
  }, []);

  /* 仅实时模式收到设备数据后才用设备阈值覆盖草稿，避免冲掉本地副本 */
  useEffect(() => {
    if (mode === "live" && lastRx > 0 && !dirty) {
      setDraft(threshold);
    }
  }, [threshold, dirty, mode, lastRx]);

  useEffect(() => {
    safeStore(STORE_THRESHOLD, JSON.stringify(draft));
  }, [draft]);

  useEffect(() => {
    safeStore(STORE_ALARM, alarmOn ? "1" : "0");
  }, [alarmOn]);

  useEffect(() => {
    safeStore(STORE_SOUND, soundOn ? "1" : "0");
  }, [soundOn]);

  const beep = useCallback(() => {
    try {
      const Ctor =
        window.AudioContext ??
        (window as unknown as { webkitAudioContext?: typeof AudioContext })
          .webkitAudioContext;
      if (!Ctor) return;
      const ctx = audioRef.current ?? new Ctor();
      audioRef.current = ctx;
      if (ctx.state === "suspended") {
        void ctx.resume();
      }
      const start = ctx.currentTime;
      [0, 0.22, 0.44].forEach((offset, index) => {
        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        osc.type = "sine";
        osc.frequency.value = index === 2 ? 1046 : 880;
        gain.gain.setValueAtTime(0.0001, start + offset);
        gain.gain.exponentialRampToValueAtTime(0.16, start + offset + 0.02);
        gain.gain.exponentialRampToValueAtTime(0.0001, start + offset + 0.16);
        osc.connect(gain);
        gain.connect(ctx.destination);
        osc.start(start + offset);
        osc.stop(start + offset + 0.18);
      });
    } catch {
      /* 浏览器限制自动播放时忽略 */
    }
  }, []);

  const sendNotification = useCallback((title: string, body: string) => {
    try {
      if ("Notification" in window && Notification.permission === "granted") {
        new Notification(title, { body, tag: "esp32-climate" });
      }
    } catch {
      /* ignore */
    }
  }, []);

  const breach = useMemo(() => {
    if (!env?.valid || env.temp === undefined || env.hum === undefined) {
      return null;
    }
    if (env.temp > threshold.t_max) {
      return `温度 ${env.temp}°C 高于上限 ${threshold.t_max}°C`;
    }
    if (env.temp < threshold.t_min) {
      return `温度 ${env.temp}°C 低于下限 ${threshold.t_min}°C`;
    }
    if (env.hum > threshold.h_max) {
      return `湿度 ${env.hum}%RH 高于上限 ${threshold.h_max}%RH`;
    }
    if (env.hum < threshold.h_min) {
      return `湿度 ${env.hum}%RH 低于下限 ${threshold.h_min}%RH`;
    }
    return null;
  }, [env, threshold]);

  const comfort = useMemo(() => {
    if (!env?.valid || env.temp === undefined || env.hum === undefined) {
      return { label: "等待数据", tone: "muted" as const };
    }
    if (env.temp > threshold.t_max) return { label: "偏热", tone: "alert" as const };
    if (env.temp < threshold.t_min) return { label: "偏冷", tone: "alert" as const };
    if (env.hum > threshold.h_max) return { label: "偏湿", tone: "alert" as const };
    if (env.hum < threshold.h_min) return { label: "偏干", tone: "alert" as const };
    return { label: "舒适", tone: "ok" as const };
  }, [env, threshold]);

  useEffect(() => {
    const active = Boolean(breach) && alarmOn && Date.now() >= snoozeUntil;
    if (active && !wasBreachRef.current) {
      if (soundOn) beep();
      if (notifyOn) sendNotification("室内环境超限", breach ?? "");
    }
    wasBreachRef.current = Boolean(breach) && alarmOn;
  }, [breach, alarmOn, soundOn, notifyOn, snoozeUntil, beep, sendNotification]);

  const draftValid =
    draft.t_min >= 0 &&
    draft.t_max <= 50 &&
    draft.h_min >= 20 &&
    draft.h_max <= 90 &&
    draft.t_min < draft.t_max &&
    draft.h_min < draft.h_max;

  const updateDraft = (key: keyof Threshold, value: number) => {
    setDraft((prev) => ({ ...prev, [key]: value }));
    setDirty(true);
  };

  const saveThreshold = async () => {
    if (!draftValid) {
      showToast("阈值不合法：下限需小于上限，温度 0–50°C，湿度 20–90%RH");
      return;
    }
    setSaving(true);
    const ok = await climate.applyThreshold(draft);
    setSaving(false);
    if (ok) {
      setDirty(false);
      showToast(mode === "demo" ? "已保存到本地演示配置" : "阈值已写入设备 NVS");
    } else {
      showToast("保存失败，请检查设备连接");
    }
  };

  const resetThreshold = () => {
    setDraft(DEFAULT_THRESHOLD);
    setDirty(true);
    showToast("已恢复默认阈值，保存后生效");
  };

  const toggleNotify = async (next: boolean) => {
    if (!next) {
      setNotifyOn(false);
      return;
    }
    if (!("Notification" in window)) {
      showToast("当前浏览器不支持系统通知");
      return;
    }
    try {
      const permission = await Notification.requestPermission();
      if (permission === "granted") {
        setNotifyOn(true);
        showToast("已开启浏览器通知");
      } else {
        showToast("通知权限被拒绝");
      }
    } catch {
      showToast("无法申请通知权限（需 HTTPS 或 localhost）");
    }
  };

  const testAlarm = () => {
    beep();
    sendNotification("报警测试", "这是 ESP32-S3 室内气候的报警测试");
    showToast("已触发报警测试");
  };

  const tempText = env?.valid && env.temp !== undefined ? env.temp : "--";
  const humText = env?.valid && env.hum !== undefined ? env.hum : "--";
  const snoozed = Date.now() < snoozeUntil;

  return (
    <div className="min-h-screen pb-[max(24px,env(safe-area-inset-bottom))]">
      <div className="mx-auto w-full max-w-[1180px] px-4 py-6 sm:px-6 lg:px-8 lg:py-10">
        <header className="flex items-center justify-between gap-3">
          <div className="flex items-center gap-3">
            <div className="grid h-10 w-10 place-items-center rounded-xl border border-white/[0.08] bg-[#151b18]">
              <Activity size={19} className="text-[#E0A46A]" />
            </div>
            <div>
              <div className="text-[15px] font-medium tracking-wide text-white/90">
                室内气候
              </div>
              <div className="mt-0.5 text-[11px] text-white/38">
                ESP32-S3 · {mode === "demo" ? "演示模式" : `设备 ${device.id}`}
              </div>
            </div>
          </div>
          <div className="flex items-center gap-2">
            <StatusPill status={status} onClick={() => setSettingsOpen(true)} />
            <button
              type="button"
              onClick={() => setSettingsOpen(true)}
              aria-label="打开设置"
              className="grid h-9 w-9 place-items-center rounded-full border border-white/[0.08] text-white/50 transition hover:bg-white/[0.04] hover:text-white/80"
            >
              <Settings2 size={16} />
            </button>
          </div>
        </header>

        {breach && alarmOn && !snoozed && (
          <div className="alarm-pulse mt-5 flex flex-col gap-3 rounded-2xl border border-[#E4695E]/30 bg-[#2a1512]/70 px-4 py-3.5 sm:flex-row sm:items-center">
            <div className="flex items-center gap-3">
              <span className="grid h-9 w-9 shrink-0 place-items-center rounded-full bg-[#E4695E]/15 text-[#E4695E]">
                <BellRing size={17} />
              </span>
              <div>
                <div className="text-[13px] font-medium text-[#F2B8B2]">环境超限</div>
                <div className="mt-0.5 text-[11.5px] text-[#E9B4AE]/80">{breach}</div>
              </div>
            </div>
            <div className="flex items-center gap-2 sm:ml-auto">
              <button
                type="button"
                onClick={() => setSnoozeUntil(Date.now() + 10 * 60 * 1000)}
                className="rounded-full border border-white/10 px-3 py-1.5 text-[11px] text-white/60 transition hover:bg-white/[0.05]"
              >
                静音 10 分钟
              </button>
              <button
                type="button"
                onClick={() => {
                  setAlarmOn(false);
                  showToast("已关闭超限提醒");
                }}
                className="rounded-full bg-[#E4695E]/15 px-3 py-1.5 text-[11px] text-[#F2B8B2] transition hover:bg-[#E4695E]/25"
              >
                关闭提醒
              </button>
            </div>
          </div>
        )}

        <main className="mt-5 grid gap-4 lg:grid-cols-[1.35fr_1fr] lg:gap-5">
          <div className="flex flex-col gap-4 lg:gap-5">
            <section className="fade-up overflow-hidden rounded-[20px] border border-white/[0.07] bg-[#111614]">
              <div className="flex items-center justify-between gap-3 px-6 pt-5 sm:px-7">
                <div className="flex items-center gap-2 text-[11px] uppercase tracking-[0.18em] text-white/38">
                  <Radio size={13} className="text-[#E0A46A]" />
                  实时读数
                </div>
                <ComfortChip label={comfort.label} tone={comfort.tone} />
              </div>

              <div className="mt-3 grid grid-cols-1 sm:grid-cols-2">
                <div className="px-6 pb-6 pt-4 sm:px-7">
                  <div className="flex items-center gap-2 text-[11.5px] text-white/40">
                    <Thermometer size={14} className="text-[#E0A46A]" />
                    温度
                  </div>
                  <div className="mt-2 flex items-end gap-2">
                    <span className="num text-[clamp(52px,9vw,76px)] font-[350] leading-none tracking-[-0.045em] text-white">
                      {tempText}
                    </span>
                    <span className="mb-2 text-[16px] text-white/35">°C</span>
                  </div>
                  <RangeTrack
                    min={0}
                    max={50}
                    band={[threshold.t_min, threshold.t_max]}
                    value={env?.valid ? env.temp : undefined}
                    color="#E0A46A"
                    unit="°"
                  />
                </div>

                <div className="border-t border-white/[0.06] px-6 pb-6 pt-4 sm:border-l sm:border-t-0 sm:px-7">
                  <div className="flex items-center gap-2 text-[11.5px] text-white/40">
                    <Droplets size={14} className="text-[#6FC6B2]" />
                    湿度
                  </div>
                  <div className="mt-2 flex items-end gap-2">
                    <span className="num text-[clamp(44px,7.5vw,62px)] font-[350] leading-none tracking-[-0.045em] text-white">
                      {humText}
                    </span>
                    <span className="mb-1.5 text-[14px] text-white/35">%RH</span>
                  </div>
                  <RangeTrack
                    min={20}
                    max={90}
                    band={[threshold.h_min, threshold.h_max]}
                    value={env?.valid ? env.hum : undefined}
                    color="#6FC6B2"
                    unit="%"
                  />
                </div>
              </div>

              <div className="flex items-center justify-between gap-3 border-t border-white/[0.06] px-6 py-3.5 text-[10.5px] text-white/30 sm:px-7">
                <span className="inline-flex items-center gap-1.5">
                  <Cpu size={12} />
                  DHT11 · 2s 采样
                </span>
                <span>
                  {env?.valid ? `更新于 ${relativeTime(env.ts, now)}` : "等待传感器有效数据"}
                </span>
              </div>
            </section>

            <section className="fade-up rounded-[20px] border border-white/[0.07] bg-[#111614] p-5 sm:p-6">
              <div className="flex items-start justify-between gap-4">
                <div>
                  <div className="flex items-center gap-2 text-[13px] font-medium text-white/80">
                    <History size={15} className="text-[#E0A46A]" />
                    近两分钟趋势
                  </div>
                  <div className="mt-1 text-[10.5px] text-white/30">
                    每 2 秒一个采样点，最多保留 3 分钟
                  </div>
                </div>
                <div className="inline-flex shrink-0 rounded-full border border-white/[0.08] bg-white/[0.03] p-0.5">
                  <button
                    type="button"
                    onClick={() => setMetric("temp")}
                    className={cn(
                      "rounded-full px-3 py-1.5 text-[11.5px] transition",
                      metric === "temp"
                        ? "bg-[#E0A46A]/15 text-[#E7B47F]"
                        : "text-white/40 hover:text-white/70",
                    )}
                  >
                    温度
                  </button>
                  <button
                    type="button"
                    onClick={() => setMetric("hum")}
                    className={cn(
                      "rounded-full px-3 py-1.5 text-[11.5px] transition",
                      metric === "hum"
                        ? "bg-[#6FC6B2]/15 text-[#8FD8C7]"
                        : "text-white/40 hover:text-white/70",
                    )}
                  >
                    湿度
                  </button>
                </div>
              </div>
              <div className="mt-3">
                <TrendChart samples={history} metric={metric} threshold={threshold} />
              </div>
            </section>
          </div>

          <div className="flex flex-col gap-4 lg:gap-5">
            <section className="fade-up rounded-[20px] border border-white/[0.07] bg-[#111614] p-5 sm:p-6">
              <div className="flex items-center justify-between">
                <div className="flex items-center gap-2 text-[13px] font-medium text-white/80">
                  <Gauge size={15} className="text-[#E0A46A]" />
                  报警阈值
                </div>
                <span
                  className={cn(
                    "rounded-full border px-2 py-0.5 text-[10px]",
                    dirty
                      ? "border-[#E0A46A]/30 bg-[#E0A46A]/10 text-[#E7B47F]"
                      : "border-white/[0.08] text-white/30",
                  )}
                >
                  {dirty ? "未保存" : "已同步"}
                </span>
              </div>

              <div className="mt-4">
                <div className="flex items-center justify-between text-[10.5px] text-white/35">
                  <span>温度区间</span>
                  <span>0–50 °C</span>
                </div>
                <div className="mt-2 grid grid-cols-2 gap-2.5">
                  <Stepper
                    label="温度下限"
                    value={draft.t_min}
                    unit="°C"
                    min={0}
                    max={draft.t_max - 1}
                    color="#E0A46A"
                    onChange={(value) => updateDraft("t_min", value)}
                  />
                  <Stepper
                    label="温度上限"
                    value={draft.t_max}
                    unit="°C"
                    min={draft.t_min + 1}
                    max={50}
                    color="#E0A46A"
                    onChange={(value) => updateDraft("t_max", value)}
                  />
                </div>
                <RangeTrack
                  min={0}
                  max={50}
                  band={[draft.t_min, draft.t_max]}
                  value={env?.valid ? env.temp : undefined}
                  color="#E0A46A"
                  unit="°"
                />
              </div>

              <div className="mt-4">
                <div className="flex items-center justify-between text-[10.5px] text-white/35">
                  <span>湿度区间</span>
                  <span>20–90 %RH</span>
                </div>
                <div className="mt-2 grid grid-cols-2 gap-2.5">
                  <Stepper
                    label="湿度下限"
                    value={draft.h_min}
                    unit="%"
                    min={20}
                    max={draft.h_max - 1}
                    color="#6FC6B2"
                    onChange={(value) => updateDraft("h_min", value)}
                  />
                  <Stepper
                    label="湿度上限"
                    value={draft.h_max}
                    unit="%"
                    min={draft.h_min + 1}
                    max={90}
                    color="#6FC6B2"
                    onChange={(value) => updateDraft("h_max", value)}
                  />
                </div>
                <RangeTrack
                  min={20}
                  max={90}
                  band={[draft.h_min, draft.h_max]}
                  value={env?.valid ? env.hum : undefined}
                  color="#6FC6B2"
                  unit="%"
                />
              </div>

              {!draftValid && (
                <div className="mt-3 flex items-start gap-2 rounded-lg border border-[#E4695E]/25 bg-[#E4695E]/[0.07] px-2.5 py-2 text-[10.5px] text-[#E9A9A2]">
                  <CircleAlert size={13} className="mt-0.5 shrink-0" />
                  下限需小于上限；温度 0–50°C，湿度 20–90%RH。
                </div>
              )}

              <div className="mt-4 flex items-center gap-2">
                <button
                  type="button"
                  onClick={saveThreshold}
                  disabled={saving}
                  className="inline-flex flex-1 items-center justify-center gap-2 rounded-xl bg-[#E9ECE7] py-2.5 text-[12.5px] font-medium text-[#0b0f0d] transition hover:bg-white active:scale-[0.99] disabled:opacity-50"
                >
                  <Save size={14} />
                  {saving ? "保存中…" : "保存到设备"}
                </button>
                <button
                  type="button"
                  onClick={resetThreshold}
                  aria-label="恢复默认阈值"
                  className="grid h-10 w-10 place-items-center rounded-xl border border-white/[0.08] text-white/45 transition hover:bg-white/[0.04] hover:text-white/75"
                >
                  <RotateCcw size={15} />
                </button>
              </div>
              <p className="mt-3 text-[10px] leading-relaxed text-white/25">
                阈值同时写入设备 NVS 与浏览器本地；断网时页面仍使用本地副本提示。
              </p>
            </section>

            <section className="fade-up rounded-[20px] border border-white/[0.07] bg-[#111614] p-5 sm:p-6">
              <div className="flex items-center justify-between">
                <div className="flex items-center gap-2 text-[13px] font-medium text-white/80">
                  {alarmOn ? (
                    <BellRing size={15} className="text-[#E0A46A]" />
                  ) : (
                    <BellOff size={15} className="text-white/40" />
                  )}
                  报警与提醒
                </div>
                <span
                  className={cn(
                    "rounded-full border px-2 py-0.5 text-[10px]",
                    breach
                      ? "border-[#E4695E]/30 bg-[#E4695E]/10 text-[#E9A9A2]"
                      : env?.valid
                        ? "border-[#8FC09A]/25 bg-[#8FC09A]/10 text-[#9DCBA6]"
                        : "border-white/[0.08] text-white/30",
                  )}
                >
                  {breach ? "超限" : env?.valid ? "正常" : "等待数据"}
                </span>
              </div>
              <div className="mt-1 divide-y divide-white/[0.05]">
                <Toggle
                  checked={alarmOn}
                  onChange={setAlarmOn}
                  label="超限即时提醒"
                  description="越界时显示横幅并提示音"
                  icon={<BellRing size={15} />}
                />
                <Toggle
                  checked={soundOn}
                  onChange={setSoundOn}
                  label="报警声音"
                  description="三声短提示音，受浏览器自动播放限制"
                  icon={<Volume2 size={15} />}
                />
                <Toggle
                  checked={notifyOn}
                  onChange={(next) => {
                    void toggleNotify(next);
                  }}
                  label="浏览器系统通知"
                  description="需要 HTTPS 或 localhost"
                  icon={<BellRing size={15} />}
                />
              </div>
              <button
                type="button"
                onClick={testAlarm}
                className="mt-2 w-full rounded-xl border border-white/[0.08] py-2 text-[11.5px] text-white/55 transition hover:bg-white/[0.04] hover:text-white/80"
              >
                试听报警
              </button>
              {breach && !alarmOn && (
                <p className="mt-2 text-[10.5px] text-white/30">
                  当前已超限，但提醒已关闭。
                </p>
              )}
            </section>

            <section className="fade-up rounded-[20px] border border-white/[0.07] bg-[#111614] p-5">
              <div className="text-[11px] uppercase tracking-[0.16em] text-white/30">设备</div>
              <dl className="mt-3 grid grid-cols-2 gap-x-4 gap-y-3 text-[11.5px]">
                <div>
                  <dt className="text-white/28">编号</dt>
                  <dd className="num mt-0.5 text-white/75">{device.id}</dd>
                </div>
                <div>
                  <dt className="text-white/28">固件</dt>
                  <dd className="num mt-0.5 text-white/75">{device.fw}</dd>
                </div>
                <div>
                  <dt className="text-white/28">运行时长</dt>
                  <dd className="num mt-0.5 text-white/75">
                    {formatUptime(env?.uptime ?? device.uptime)}
                  </dd>
                </div>
                <div>
                  <dt className="text-white/28">最后更新</dt>
                  <dd className="mt-0.5 text-white/75">
                    {lastRx ? relativeTime(lastRx, now) : "——"}
                  </dd>
                </div>
              </dl>
              <div className="mt-3 flex items-center gap-2 rounded-lg bg-white/[0.02] px-2.5 py-2 text-[10px] text-white/28">
                <span
                  className={cn(
                    "h-1.5 w-1.5 shrink-0 rounded-full",
                    status === "online"
                      ? "bg-[#8FC09A]"
                      : status === "demo"
                        ? "bg-[#E0A46A]"
                        : "bg-white/30",
                  )}
                />
                <span className="truncate">
                  {mode === "demo"
                    ? "演示模式 · 本地模拟数据"
                    : transport === "mqtt"
                      ? `MQTT · ${endpoint}`
                      : `WebSocket · ${endpoint}`}
                </span>
              </div>
            </section>
          </div>
        </main>

        <footer className="mt-6 flex flex-col items-center justify-between gap-2 text-[10px] text-white/22 sm:flex-row">
          <span>
            ESP32-S3 室内气候 ·{" "}
            {mode === "demo"
              ? "本地演示"
              : transport === "mqtt"
                ? "MQTT over WSS"
                : "WebSocket 直连"}
          </span>
          <span className="num">
            {mode === "demo" ? "DEMO" : status === "online" ? "LIVE" : "OFFLINE"} ·{" "}
            {formatClock(now)}
          </span>
        </footer>
      </div>

      <SettingsDialog
        open={settingsOpen}
        onClose={() => setSettingsOpen(false)}
        settings={settings}
        status={status}
        deviceId={device.id}
        firmware={device.fw}
        onConnect={(next) => {
          climate.connect(next);
          showToast("正在连接设备…");
        }}
        onDemo={() => {
          climate.startDemo();
          showToast("已切换到演示数据");
        }}
      />

      {toast && (
        <div className="fixed bottom-6 left-1/2 z-[60] -translate-x-1/2 rounded-full border border-white/[0.1] bg-[#151b18] px-4 py-2 text-[12px] text-white/85 shadow-[0_16px_40px_-12px_rgba(0,0,0,0.9)]">
          {toast}
        </div>
      )}
    </div>
  );
}
