import { useCallback, useEffect, useRef, useState } from "react";
import { connect as mqttConnect, type MqttClient } from "mqtt";

export type Threshold = {
  t_min: number;
  t_max: number;
  h_min: number;
  h_max: number;
};

export type EnvSample = {
  valid: boolean;
  temp?: number;
  hum?: number;
  uptime?: number;
  ts: number;
};

export type DeviceInfo = {
  id: string;
  fw: string;
  uptime: number;
};

export type ConnState = "demo" | "connecting" | "online" | "offline";
export type LiveTransport = "ws" | "mqtt";
export type TransportKind = "auto" | LiveTransport;

export type TransportSettings = {
  kind: TransportKind;
  wsUrl: string;
  brokerUrl: string;
  username: string;
  password: string;
  topicPrefix: string;
  deviceId: string;
};

export const DEFAULT_THRESHOLD: Threshold = {
  t_min: 18,
  t_max: 28,
  h_min: 40,
  h_max: 65,
};

const STORE_MODE = "esp32.climate.mode";
const STORE_SETTINGS = "esp32.climate.settings";

function safeGet(key: string): string | null {
  try {
    return localStorage.getItem(key);
  } catch {
    return null;
  }
}

function safeSet(key: string, value: string) {
  try {
    localStorage.setItem(key, value);
  } catch {
    /* 隐私模式下忽略 */
  }
}

export function defaultWsUrl(): string {
  if (location.protocol === "http:" || location.protocol === "https:") {
    return `${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/ws`;
  }
  return "ws://192.168.1.50/ws";
}

export function defaultSettings(): TransportSettings {
  return {
    kind: "auto",
    wsUrl: defaultWsUrl(),
    brokerUrl: "",
    username: "",
    password: "",
    topicPrefix: "espclock",
    deviceId: "",
  };
}

function loadSettings(): TransportSettings {
  const base = defaultSettings();
  try {
    const raw = safeGet(STORE_SETTINGS);
    if (!raw) return base;
    const saved = JSON.parse(raw) as Partial<TransportSettings>;
    return {
      ...base,
      ...saved,
      kind: saved.kind === "mqtt" || saved.kind === "ws" ? saved.kind : "auto",
    };
  } catch {
    return base;
  }
}

function initialMode(): "live" | "demo" {
  try {
    if (new URLSearchParams(location.search).get("demo") === "1") {
      return "demo";
    }
  } catch {
    /* ignore */
  }
  const saved = safeGet(STORE_MODE);
  if (saved === "live" || saved === "demo") {
    return saved;
  }
  return location.protocol === "http:" || location.protocol === "https:"
    ? "live"
    : "demo";
}

/* 局域网主机优先走 WebSocket 直连；公网页面（如 GitHub Pages）走 MQTT */
function isLocalHost(hostname: string): boolean {
  const host = hostname.toLowerCase();
  if (host === "localhost" || host === "127.0.0.1" || host.endsWith(".local")) {
    return true;
  }
  return (
    /^192\.168\./.test(host) ||
    /^10\./.test(host) ||
    /^172\.(1[6-9]|2\d|3[01])\./.test(host)
  );
}

function resolveTransport(settings: TransportSettings): LiveTransport {
  if (settings.kind === "mqtt" || settings.kind === "ws") {
    return settings.kind;
  }
  const httpPage = location.protocol === "http:" || location.protocol === "https:";
  if (httpPage && isLocalHost(location.hostname)) {
    return "ws";
  }
  return settings.brokerUrl.trim() ? "mqtt" : "ws";
}

function normalizeThreshold(value: unknown): Threshold | null {
  if (!value || typeof value !== "object") {
    return null;
  }
  const raw = value as Record<string, unknown>;
  const nums = [raw.t_min, raw.t_max, raw.h_min, raw.h_max];
  if (!nums.every((n) => typeof n === "number" && Number.isFinite(n))) {
    return null;
  }
  const th: Threshold = {
    t_min: Number(raw.t_min),
    t_max: Number(raw.t_max),
    h_min: Number(raw.h_min),
    h_max: Number(raw.h_max),
  };
  if (
    th.t_min < 0 ||
    th.t_max > 50 ||
    th.h_min < 20 ||
    th.h_max > 90 ||
    th.t_min >= th.t_max ||
    th.h_min >= th.h_max
  ) {
    return null;
  }
  return th;
}

type ServerMessage = {
  type?: string;
  device?: string;
  fw?: string;
  uptime?: number;
  valid?: boolean;
  temp?: number;
  hum?: number;
  ok?: boolean;
  th?: unknown;
};

export function useClimate() {
  const [initial] = useState(() => ({
    mode: initialMode(),
    settings: loadSettings(),
  }));

  const [mode, setMode] = useState<"live" | "demo">(initial.mode);
  const [transport, setTransport] = useState<LiveTransport | "demo">("demo");
  const [endpoint, setEndpoint] = useState("");
  const [settings, setSettings] = useState<TransportSettings>(initial.settings);
  const [status, setStatus] = useState<ConnState>(
    initial.mode === "demo" ? "demo" : "connecting",
  );
  const [env, setEnv] = useState<EnvSample | null>(null);
  const [history, setHistory] = useState<EnvSample[]>([]);
  const [device, setDevice] = useState<DeviceInfo>({
    id: "——",
    fw: "——",
    uptime: 0,
  });
  const [threshold, setThreshold] = useState<Threshold>(DEFAULT_THRESHOLD);
  const [lastRx, setLastRx] = useState(0);

  const wsRef = useRef<WebSocket | null>(null);
  const mqttRef = useRef<MqttClient | null>(null);
  const reconnectRef = useRef<number | undefined>(undefined);
  const manualCloseRef = useRef(false);
  const modeRef = useRef(mode);
  const settingsRef = useRef(settings);
  const deviceIdRef = useRef(initial.settings.deviceId.trim());
  const lastRxRef = useRef(0);
  const backoffRef = useRef(1000);
  const pendingRef = useRef<{
    resolve: (ok: boolean) => void;
    timer: number;
  } | null>(null);

  const pushSample = useCallback((sample: EnvSample) => {
    setEnv(sample);
    if (!sample.valid || sample.temp === undefined || sample.hum === undefined) {
      return;
    }
    setHistory((prev) => [...prev, sample].slice(-90));
  }, []);

  const rejectPending = useCallback(() => {
    const pending = pendingRef.current;
    if (pending) {
      window.clearTimeout(pending.timer);
      pendingRef.current = null;
      pending.resolve(false);
    }
  }, []);

  const resolvePending = useCallback((ok: boolean) => {
    const pending = pendingRef.current;
    if (pending) {
      window.clearTimeout(pending.timer);
      pendingRef.current = null;
      pending.resolve(ok);
    }
  }, []);

  const markRx = useCallback((sample: EnvSample) => {
    const now = Date.now();
    lastRxRef.current = now;
    setLastRx(now);
    setStatus("online");
    pushSample(sample);
  }, [pushSample]);

  const openSocket = useCallback(
    (url: string) => {
      window.clearTimeout(reconnectRef.current);
      manualCloseRef.current = false;
      try {
        wsRef.current?.close();
      } catch {
        /* ignore */
      }

      setStatus("connecting");
      let ws: WebSocket;
      try {
        ws = new WebSocket(url);
      } catch {
        setStatus("offline");
        return;
      }
      wsRef.current = ws;

      ws.onopen = () => {
        backoffRef.current = 1000;
      };

      ws.onmessage = (event: MessageEvent) => {
        let msg: ServerMessage;
        try {
          msg = JSON.parse(String(event.data)) as ServerMessage;
        } catch {
          return;
        }
        const now = Date.now();
        const th = normalizeThreshold(msg.th);

        if (msg.type === "hello") {
          lastRxRef.current = now;
          setLastRx(now);
          setStatus("online");
          setDevice({
            id: msg.device ?? "——",
            fw: msg.fw ?? "——",
            uptime: Number(msg.uptime ?? 0),
          });
          if (th) {
            setThreshold(th);
          }
        } else if (msg.type === "env") {
          if (msg.device) {
            setDevice((d) => ({ ...d, id: msg.device ?? d.id }));
          }
          if (msg.fw) {
            setDevice((d) => ({ ...d, fw: msg.fw ?? d.fw }));
          }
          markRx({
            valid: Boolean(msg.valid),
            temp: typeof msg.temp === "number" ? msg.temp : undefined,
            hum: typeof msg.hum === "number" ? msg.hum : undefined,
            uptime: typeof msg.uptime === "number" ? msg.uptime : undefined,
            ts: now,
          });
          if (th) {
            setThreshold(th);
          }
          if (typeof msg.uptime === "number") {
            setDevice((d) => ({ ...d, uptime: Number(msg.uptime) }));
          }
        } else if (msg.type === "ack") {
          if (th) {
            setThreshold(th);
          }
          resolvePending(Boolean(msg.ok));
        }
      };

      ws.onclose = () => {
        if (wsRef.current !== ws) {
          return;
        }
        wsRef.current = null;
        rejectPending();
        if (manualCloseRef.current || modeRef.current !== "live") {
          return;
        }
        setStatus("offline");
        const delay = backoffRef.current;
        backoffRef.current = Math.min(delay * 2, 8000);
        reconnectRef.current = window.setTimeout(() => {
          openSocket(settingsRef.current.wsUrl);
        }, delay);
      };

      ws.onerror = () => {
        try {
          ws.close();
        } catch {
          /* ignore */
        }
      };
    },
    [markRx, rejectPending, resolvePending],
  );

  const handleMqttMessage = useCallback(
    (topic: string, raw: string) => {
      const parts = topic.split("/");
      const kind = parts[parts.length - 1];
      const id = parts.length >= 3 ? parts[parts.length - 2] : "";
      if (id && deviceIdRef.current !== id) {
        deviceIdRef.current = id;
        setDevice((d) => ({ ...d, id }));
      }

      if (kind === "status") {
        const text = raw.trim().toLowerCase();
        if (text === "online") {
          setStatus((s) => (s === "online" ? s : "connecting"));
        } else if (text === "offline") {
          setStatus("offline");
        }
        return;
      }

      let msg: ServerMessage;
      try {
        msg = JSON.parse(raw) as ServerMessage;
      } catch {
        return;
      }
      const th = normalizeThreshold(msg.th);

      if (kind === "env") {
        if (msg.device) {
          setDevice((d) => ({ ...d, id: msg.device ?? d.id }));
        }
        if (msg.fw) {
          setDevice((d) => ({ ...d, fw: msg.fw ?? d.fw }));
        }
        markRx({
          valid: Boolean(msg.valid),
          temp: typeof msg.temp === "number" ? msg.temp : undefined,
          hum: typeof msg.hum === "number" ? msg.hum : undefined,
          uptime: typeof msg.uptime === "number" ? msg.uptime : undefined,
          ts: Date.now(),
        });
        if (th) {
          setThreshold(th);
        }
        if (typeof msg.uptime === "number") {
          setDevice((d) => ({ ...d, uptime: Number(msg.uptime) }));
        }
      } else if (kind === "ack") {
        if (th) {
          setThreshold(th);
        }
        resolvePending(Boolean(msg.ok));
      }
    },
    [markRx, resolvePending],
  );

  const openMqtt = useCallback(
    (conf: TransportSettings) => {
      const url = conf.brokerUrl.trim();
      if (!url) {
        setStatus("offline");
        return;
      }
      setStatus("connecting");
      deviceIdRef.current = conf.deviceId.trim();
      const prefix = conf.topicPrefix.trim().replace(/^\/+|\/+$/g, "") || "espclock";

      let client: MqttClient;
      try {
        client = mqttConnect(url, {
          clientId: `web-${Math.random().toString(16).slice(2, 10)}`,
          username: conf.username.trim() || undefined,
          password: conf.password || undefined,
          clean: true,
          keepalive: 30,
          connectTimeout: 8000,
          reconnectPeriod: 3000,
        });
      } catch {
        setStatus("offline");
        return;
      }
      mqttRef.current = client;

      client.on("connect", () => {
        if (mqttRef.current !== client) {
          return;
        }
        const scope = deviceIdRef.current
          ? `${prefix}/${deviceIdRef.current}`
          : `${prefix}/+`;
        client.subscribe([`${scope}/env`, `${scope}/ack`, `${scope}/status`], { qos: 1 });
        setStatus((s) => (s === "online" ? s : "connecting"));
      });

      client.on("message", (topic, payload) => {
        if (mqttRef.current !== client) {
          return;
        }
        handleMqttMessage(topic, payload.toString());
      });

      client.on("close", () => {
        if (mqttRef.current === client && modeRef.current === "live") {
          setStatus("offline");
        }
      });
    },
    [handleMqttMessage],
  );

  const closeLive = useCallback(() => {
    window.clearTimeout(reconnectRef.current);
    rejectPending();
    const ws = wsRef.current;
    wsRef.current = null;
    try {
      ws?.close();
    } catch {
      /* ignore */
    }
    const client = mqttRef.current;
    mqttRef.current = null;
    if (client) {
      try {
        client.end(true);
      } catch {
        /* ignore */
      }
    }
  }, [rejectPending]);

  const connect = useCallback(
    (conf: TransportSettings) => {
      const clean: TransportSettings = {
        ...conf,
        wsUrl: conf.wsUrl.trim() || defaultWsUrl(),
        brokerUrl: conf.brokerUrl.trim(),
        username: conf.username.trim(),
        topicPrefix: conf.topicPrefix.trim() || "espclock",
        deviceId: conf.deviceId.trim(),
      };
      modeRef.current = "live";
      settingsRef.current = clean;
      deviceIdRef.current = clean.deviceId;
      manualCloseRef.current = true;
      closeLive();
      manualCloseRef.current = false;

      setMode("live");
      setSettings(clean);
      safeSet(STORE_MODE, "live");
      safeSet(STORE_SETTINGS, JSON.stringify(clean));
      setHistory([]);
      setEnv(null);
      lastRxRef.current = 0;
      setLastRx(0);
      setDevice({ id: "——", fw: "——", uptime: 0 });

      const kind = resolveTransport(clean);
      setTransport(kind);
      if (kind === "mqtt") {
        setEndpoint(clean.brokerUrl);
        openMqtt(clean);
      } else {
        setEndpoint(clean.wsUrl);
        openSocket(clean.wsUrl);
      }
    },
    [closeLive, openMqtt, openSocket],
  );

  const startDemo = useCallback(() => {
    modeRef.current = "demo";
    manualCloseRef.current = true;
    closeLive();
    setMode("demo");
    setTransport("demo");
    setEndpoint("");
    setStatus("demo");
    safeSet(STORE_MODE, "demo");
    setHistory([]);
    setEnv(null);
    lastRxRef.current = 0;
    setLastRx(0);
    setDevice({ id: "DEMO-01", fw: "demo", uptime: 0 });
  }, [closeLive]);

  const applyThreshold = useCallback(
    (next: Threshold): Promise<boolean> => {
      if (modeRef.current === "demo") {
        setThreshold(next);
        return Promise.resolve(true);
      }

      const payload = JSON.stringify({ type: "set_threshold", ...next });
      const kind = resolveTransport(settingsRef.current);
      let send: (() => void) | null = null;

      if (kind === "ws") {
        const ws = wsRef.current;
        if (ws && ws.readyState === WebSocket.OPEN) {
          send = () => ws.send(payload);
        }
      } else {
        const client = mqttRef.current;
        const id = deviceIdRef.current;
        if (client && client.connected && id) {
          const prefix =
            settingsRef.current.topicPrefix.trim().replace(/^\/+|\/+$/g, "") || "espclock";
          send = () => {
            client.publish(`${prefix}/${id}/threshold/set`, payload, { qos: 1 });
          };
        }
      }

      if (!send) {
        return Promise.resolve(false);
      }

      return new Promise<boolean>((resolve) => {
        const timer = window.setTimeout(() => {
          if (pendingRef.current?.timer === timer) {
            pendingRef.current = null;
          }
          resolve(false);
        }, 5000);
        pendingRef.current = { resolve, timer };
        try {
          send();
        } catch {
          window.clearTimeout(timer);
          pendingRef.current = null;
          resolve(false);
        }
      });
    },
    [],
  );

  /* 首次进入：若上次为实时模式则自动连接 */
  useEffect(() => {
    if (modeRef.current === "live") {
      connect(settingsRef.current);
    }
    return () => {
      modeRef.current = "demo";
      manualCloseRef.current = true;
      window.clearTimeout(reconnectRef.current);
      try {
        wsRef.current?.close();
      } catch {
        /* ignore */
      }
      const client = mqttRef.current;
      if (client) {
        try {
          client.end(true);
        } catch {
          /* ignore */
        }
      }
    };
    // 仅在挂载时执行一次
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  /* 演示数据：2s 一条，缓变 + 轻微噪声 */
  useEffect(() => {
    if (mode !== "demo") {
      return;
    }
    let seconds = 0;
    const tick = () => {
      seconds += 2;
      const temp = Math.round(
        24 + 2.2 * Math.sin(seconds / 120) + (Math.random() - 0.5) * 0.9,
      );
      const hum = Math.round(
        55 + 6 * Math.sin(seconds / 170 + 1.1) + (Math.random() - 0.5) * 2,
      );
      const sample: EnvSample = {
        valid: true,
        temp,
        hum,
        uptime: seconds,
        ts: Date.now(),
      };
      pushSample(sample);
      lastRxRef.current = Date.now();
      setLastRx(Date.now());
      setDevice((d) => ({ ...d, uptime: seconds }));
    };
    tick();
    const id = window.setInterval(tick, 2000);
    return () => window.clearInterval(id);
  }, [mode, pushSample]);

  /* 超过 10s 没有新数据判离线 */
  useEffect(() => {
    const id = window.setInterval(() => {
      if (
        modeRef.current === "live" &&
        lastRxRef.current > 0 &&
        Date.now() - lastRxRef.current > 10000
      ) {
        setStatus((s) => (s === "online" ? "offline" : s));
      }
    }, 1000);
    return () => window.clearInterval(id);
  }, []);

  return {
    mode,
    status,
    transport,
    endpoint,
    settings,
    env,
    history,
    device,
    threshold,
    lastRx,
    connect,
    startDemo,
    applyThreshold,
  };
}
