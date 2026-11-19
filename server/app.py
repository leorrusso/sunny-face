#!/usr/bin/env python3
"""sunny-face: estado do rosto, toques, notificações, previsão e página de configurações."""
import json, os, re, time, hmac, threading, hashlib, datetime, urllib.parse, urllib.request, urllib.error
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from collections import deque

TOKEN = os.environ.get("SUNNY_FACE_TOKEN", "")
DATA = os.environ.get("DATA_DIR", "/data")
MAX_TAPS = int(os.environ.get("MAX_TAPS", "50"))
EXPR = {
    "idle", "happy", "thinking", "listening", "talking", "sleeping", "sad",
    "neutro", "feliz", "pensando", "ouvindo", "falando", "dormindo", "triste",
}
ACCENT_RE = re.compile(r"^#[0-9A-Fa-f]{6}$")
THEMES = {"light", "dark"}
# Nomes estáveis do contrato com o firmware. Rótulos só na página.
# Nomes oficiais do firmware (LEIA-ME.md). Apelidos são normalizados para estes.
REACTIONS = [
    ("happy", "Feliz"),
    ("surprised", "Surpresa"),
    ("giggle", "Risadinha"),
    ("wink", "Piscadela"),
    ("hearts", "Corações"),
    ("dizzy", "Tonta"),
    ("tongue", "Língua de fora"),
    ("angry", "Bravo"),
    ("yawn", "Bocejo"),
]
REACTION_NAMES = {name for name, _ in REACTIONS}
REACTION_ALIASES = {
    "feliz": "happy",
    "surpresa": "surprised",
    "risadinha": "giggle",
    "piscadela": "wink",
    "amor": "hearts",
    "coracao": "hearts",
    "coração": "hearts",
    "love": "hearts",
    "tontinha": "dizzy",
    "espiral": "dizzy",
    "lingua": "tongue",
    "língua": "tongue",
    "brava": "angry",
    "puff": "angry",
    "raiva": "angry",
    "bocejo": "yawn",
}
DEFAULT_CONFIG = {
    "accent": "#7C3AED",
    "theme": "light",
    "clock": False,
    "reaction": {"name": "", "id": 0},
}

FW_DIR = os.path.join(DATA, "firmware")
FW_MAX = 6553600          # partição app0/app1 da placa (6400K)
FW_KEEP = 6               # quantos .bin guardar
VERSION_RE = re.compile(r"^\d{1,3}\.\d{1,3}\.\d{1,3}$")
OTA_STATUS = {"downloading", "installed", "ok", "failed", "rolled_back", "up_to_date", "skipped"}
DEVICE_RE = re.compile(r"^[A-Za-z0-9_.-]{1,32}$")

lock = threading.Lock()
# firmware: {"latest": "0.3.0"|None, "ota_id": n, "versions": {"0.3.0": {size, sha256, uploaded_at, published_at}}}
fwdb = {"latest": None, "ota_id": 0, "versions": {}}
# placas vistas: {"Sunny-58DE": {fw, partition, last_seen, ota: {status, version, detail, at}, history: [...]}}
devices = {}
_dev_saved_at = 0
state = {"expression": "idle", "text": ""}
config = dict(DEFAULT_CONFIG)
config["reaction"] = dict(DEFAULT_CONFIG["reaction"])
taps = deque(maxlen=MAX_TAPS)

# ---- uso semanal (anel no rosto) ------------------------------------------
# usage: {"pct": 8.2, "resets_at": epoch, "updated_at": epoch, "received_at": epoch}
usage = {}
# meta do pedido de atualização: {"requested_at", "last_attempt_at", "last_ok_at", "failed_at"}
usage_meta = {}
# webhook da rotina externa (SEGREDO: nunca sai em API/página):
# {"url", "key", "header_name", "header_format"}
usage_hook = {}
usage_log = deque(maxlen=20)
REFRESH_EVERY = 600        # 1 pedido que deu certo a cada 10 min
REFRESH_MIN_GAP = 30       # e no mínimo 30 s entre tentativas (mesmo falhas)
REFRESHING_MAX = 300       # "atualizando" some sozinho depois de 5 min
HOOK_TIMEOUT = 15
HEADER_RE = re.compile(r"^[A-Za-z0-9-]{1,64}$")

# ---- notificações (Teams / e-mail / Grok Bot) — desde a 0.6.0 ---------------
# Fila curta. A placa vê a 1ª pendente em GET /state ("notify") e confirma com
# POST /notify/ack (toque na tela ou fim do ttl). Persistida em /data/notify.json.
NOTIFY_MAX = 10
NOTIFY_SOURCES = {"teams", "email", "grokbot", "generic"}
NOTIFY_ALIASES = {
    "e-mail": "email", "mail": "email", "gmail": "email", "outlook": "email", "imap": "email",
    "msteams": "teams", "microsoft teams": "teams", "ms-teams": "teams",
    "grok": "grokbot", "grok bot": "grokbot", "grok-bot": "grokbot", "sunny": "grokbot", "bot": "grokbot",
}
NOTIFY_PRIORITIES = {"low": 0, "normal": 1, "high": 2}
NOTIFY_TTL_DEFAULT = 20     # s na tela (placa)
NOTIFY_TTL_MIN, NOTIFY_TTL_MAX = 3, 600
NOTIFY_KEEP = 3600          # s esperando a placa (offline) antes de descartar
notifs = []                 # [{id, source, title, text, ttl_s, priority, created_at, expires_at, dedup}]
notify_seq = 0
notify_log = deque(maxlen=30)
# Token só para POST /notify (para o n8n): guardamos só o sha256. Gerado por POST /notify/token.
notify_token_sha = ""  # últimas entregues/confirmadas (sem conteúdo sensível além do título)
DEFAULT_HOOK_HEADER = "Authorization"
DEFAULT_HOOK_FORMAT = "Bearer {key}"


def _path(n):
    return os.path.join(DATA, n)


def _load_json(name, default):
    try:
        with open(_path(name)) as f:
            return json.load(f)
    except Exception:
        return default


def load():
    global state, config
    s = _load_json("state.json", None)
    if isinstance(s, dict):
        state = s
    t = _load_json("taps.json", None)
    if isinstance(t, list):
        taps.extend(t[-MAX_TAPS:])
    c = _load_json("config.json", None)
    if isinstance(c, dict):
        config = normalize_config(c, keep_reaction=True)
    global fwdb, devices
    f = _load_json(os.path.join("firmware", "index.json"), None)
    if isinstance(f, dict) and isinstance(f.get("versions"), dict):
        fwdb = {"latest": f.get("latest"), "ota_id": int(f.get("ota_id") or 0), "versions": f["versions"]}
    d = _load_json("devices.json", None)
    if isinstance(d, dict):
        devices = d
    global usage, usage_meta, usage_hook
    u = _load_json("usage.json", None)
    if isinstance(u, dict):
        usage = u.get("usage") if isinstance(u.get("usage"), dict) else {}
        usage_meta = u.get("meta") if isinstance(u.get("meta"), dict) else {}
    h = _load_json("usage_webhook.json", None)
    if isinstance(h, dict):
        usage_hook = h
    global notify_seq, notify_token_sha
    nt = _load_json("notify_token.json", None)
    if isinstance(nt, dict):
        notify_token_sha = str(nt.get("sha256") or "")
    nf = _load_json("notify.json", None)
    if isinstance(nf, dict):
        notify_seq = int(nf.get("seq") or 0)
        notifs[:] = [n for n in (nf.get("items") or []) if isinstance(n, dict) and "id" in n][-NOTIFY_MAX:]
        notify_log.extend([e for e in (nf.get("log") or []) if isinstance(e, dict)][-30:])
    lg = _load_json("usage_webhook_log.json", None)
    if isinstance(lg, list):
        usage_log.extend(lg[-20:])


def save(name, obj):
    try:
        os.makedirs(DATA, exist_ok=True)
        tmp = _path(name + ".tmp")
        with open(tmp, "w") as f:
            json.dump(obj, f, ensure_ascii=False)
        os.replace(tmp, _path(name))
    except Exception:
        pass


def normalize_config(src, keep_reaction=False):
    out = {
        "accent": DEFAULT_CONFIG["accent"],
        "theme": DEFAULT_CONFIG["theme"],
        "clock": DEFAULT_CONFIG["clock"],
        "reaction": dict(config.get("reaction") or DEFAULT_CONFIG["reaction"]),
    }
    accent = str(src.get("accent", out["accent"])).strip()
    if ACCENT_RE.match(accent):
        out["accent"] = accent.upper()
    elif ACCENT_RE.match("#" + accent):
        out["accent"] = ("#" + accent).upper()
    theme = str(src.get("theme", out["theme"])).strip().lower()
    if theme in ("escuro", "dark"):
        out["theme"] = "dark"
    elif theme in ("claro", "light"):
        out["theme"] = "light"
    if "clock" in src:
        v = src["clock"]
        if isinstance(v, str):
            out["clock"] = v.strip().lower() in ("1", "true", "on", "yes", "sim")
        else:
            out["clock"] = bool(v)
    if keep_reaction and isinstance(src.get("reaction"), dict):
        r = src["reaction"]
        name = str(r.get("name", "") or "")
        try:
            rid = int(r.get("id", 0) or 0)
        except (TypeError, ValueError):
            rid = 0
        name = REACTION_ALIASES.get(name, name)
        if name and name not in REACTION_NAMES:
            name = ""
        out["reaction"] = {"name": name, "id": max(0, rid)}
    return out


def current_config():
    r = config.get("reaction") or {"name": "", "id": 0}
    return {
        "accent": config.get("accent", DEFAULT_CONFIG["accent"]),
        "theme": config.get("theme", DEFAULT_CONFIG["theme"]),
        "clock": bool(config.get("clock", False)),
        "reaction": {"name": r.get("name", "") or "", "id": int(r.get("id", 0) or 0)},
    }


def vkey(v):
    try:
        return tuple(int(x) for x in str(v).split("."))
    except ValueError:
        return (0, 0, 0)


def fw_path(version):
    return os.path.join(FW_DIR, "sunny-rosto-%s.bin" % version)


def save_fwdb():
    save(os.path.join("firmware", "index.json"), fwdb)


def save_devices(force=False):
    global _dev_saved_at
    now = time.time()
    if force or now - _dev_saved_at > 60:
        _dev_saved_at = now
        save("devices.json", devices)


def firmware_latest():
    v = fwdb.get("latest")
    meta = fwdb["versions"].get(v) if v else None
    if not meta or not os.path.exists(fw_path(v)):
        return None
    return {"version": v, "size": meta["size"], "sha256": meta["sha256"],
            "url": "/firmware/download/" + v, "published_at": meta.get("published_at")}


def firmware_for_state():
    out = {"id": int(fwdb.get("ota_id") or 0)}
    lat = firmware_latest()
    if lat:
        out.update({k: lat[k] for k in ("version", "size", "sha256", "url")})
    return out


def store_firmware(version, blob, publish):
    """Grava o .bin em /data/firmware e (opcional) publica. Chamar com lock."""
    if not VERSION_RE.match(version):
        raise ValueError("versão inválida (use a.b.c)")
    if not blob or len(blob) > FW_MAX:
        raise ValueError("tamanho inválido (máx. %d bytes)" % FW_MAX)
    if blob[0] != 0xE9:
        raise ValueError("não parece um app do ESP32 (byte mágico 0xE9 ausente)")
    if blob.find(version.encode() + b"\x00") < 0:
        raise ValueError("a string da versão %s não está dentro do binário" % version)
    os.makedirs(FW_DIR, exist_ok=True)
    tmp = fw_path(version) + ".tmp"
    with open(tmp, "wb") as f:
        f.write(blob)
    os.replace(tmp, fw_path(version))
    now = int(time.time())
    meta = {"size": len(blob), "sha256": hashlib.sha256(blob).hexdigest(), "uploaded_at": now}
    old = fwdb["versions"].get(version) or {}
    if old.get("published_at") and old.get("sha256") == meta["sha256"]:
        meta["published_at"] = old["published_at"]
    fwdb["versions"][version] = meta
    if publish:
        meta["published_at"] = now
        fwdb["latest"] = version
    # limpa versões antigas (nunca a publicada)
    vs = sorted(fwdb["versions"], key=vkey)
    for v in vs[:-FW_KEEP]:
        if v == fwdb.get("latest"):
            continue
        fwdb["versions"].pop(v, None)
        try:
            os.remove(fw_path(v))
        except OSError:
            pass
    save_fwdb()
    return dict(meta, version=version, published=fwdb.get("latest") == version)


def note_device(dev, fw=None, partition=None):
    if not dev or not DEVICE_RE.match(dev):
        return None
    d = devices.setdefault(dev, {})
    changed = False
    if fw and VERSION_RE.match(fw) and d.get("fw") != fw:
        d["fw"] = fw
        changed = True
    if partition and d.get("partition") != partition and len(partition) <= 16:
        d["partition"] = partition
        changed = True
    d["last_seen"] = int(time.time())
    save_devices(force=changed)
    return d


def firmware_overview():
    lat = firmware_latest()
    vers = [dict(m, version=v) for v, m in sorted(fwdb["versions"].items(), key=lambda kv: vkey(kv[0]), reverse=True)]
    return {"latest": lat, "ota_id": int(fwdb.get("ota_id") or 0), "versions": vers, "devices": devices}


def parse_time(v, default=None):
    """epoch (s ou ms) ou ISO 8601 (com fuso; sem fuso = America/Sao_Paulo) -> epoch int."""
    if v is None or v == "":
        return default
    if isinstance(v, bool):
        raise ValueError("data inválida")
    if isinstance(v, (int, float)):
        n = float(v)
        if n > 1e11:
            n /= 1000.0
        if n <= 0:
            raise ValueError("data inválida")
        return int(n)
    t = str(v).strip()
    if re.match(r"^\d+(\.\d+)?$", t):
        return parse_time(float(t))
    if t.endswith("Z"):
        t = t[:-1] + "+00:00"
    dt = datetime.datetime.fromisoformat(t)
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=datetime.timezone(datetime.timedelta(hours=-3)))
    return int(dt.timestamp())


def save_usage():
    save("usage.json", {"usage": usage, "meta": usage_meta})


def usage_refreshing(now=None):
    now = now or time.time()
    req = usage_meta.get("requested_at") or 0
    if not req or now - req >= REFRESHING_MAX:
        return False
    if (usage.get("received_at") or 0) >= req:
        return False
    if (usage_meta.get("failed_at") or 0) >= req:
        return False
    return True


def usage_for_state():
    """Objeto curto que vai no GET /state (a placa só usa pct e refreshing)."""
    out = {"refreshing": usage_refreshing()}
    if "pct" in usage:
        out.update({"pct": usage["pct"], "resets_at": usage.get("resets_at"),
                    "updated_at": usage.get("updated_at")})
    else:
        out.update({"pct": None, "resets_at": None, "updated_at": None})
    return out


def hook_configured():
    return bool(usage_hook.get("url") and usage_hook.get("key"))


def hook_public():
    """Só o que pode sair: nunca a URL nem a chave."""
    return {
        "configured": hook_configured(),
        "url_set": bool(usage_hook.get("url")),
        "key_set": bool(usage_hook.get("key")),
        "header_name": usage_hook.get("header_name") or DEFAULT_HOOK_HEADER,
        "header_format": usage_hook.get("header_format") or DEFAULT_HOOK_FORMAT,
    }


def usage_overview():
    now = time.time()
    last_try = usage_meta.get("last_attempt_at") or 0
    last_ok = usage_meta.get("last_ok_at") or 0
    nxt = max(last_ok + REFRESH_EVERY if last_ok else 0, last_try + REFRESH_MIN_GAP if last_try else 0)
    return {
        "usage": usage_for_state(),
        "requested_at": int(usage_meta.get("requested_at") or 0) or None,
        "next_refresh_at": int(nxt) if nxt > now else None,
        "webhook": hook_public(),
        "log": list(usage_log),
    }


def _scrub(text):
    t = str(text or "")
    for secret in (usage_hook.get("key"), usage_hook.get("url")):
        if secret:
            t = t.replace(secret, "***")
    return t[:200]


def _send_hook(hook, source, req_at):
    """Roda numa thread. POST no webhook; registra só status/tempo (sem segredos)."""
    body = json.dumps({"source": "sunny-face", "reason": "manual"}).encode()
    name = hook.get("header_name") or DEFAULT_HOOK_HEADER
    fmt = hook.get("header_format") or DEFAULT_HOOK_FORMAT
    headers = {"Content-Type": "application/json", "Accept": "application/json",
               "User-Agent": "sunny-face/4", name: fmt.replace("{key}", hook.get("key", ""))}
    ev = {"at": int(time.time()), "source": source, "header": name, "status": None, "ok": False}
    t0 = time.time()
    try:
        r = urllib.request.Request(hook["url"], data=body, headers=headers, method="POST")
        with urllib.request.urlopen(r, timeout=HOOK_TIMEOUT) as res:
            ev["status"] = res.status
            ev["ok"] = 200 <= res.status < 300
            ev["detail"] = res.read(300).decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        ev["status"] = e.code
        try:
            ev["detail"] = e.read(300).decode("utf-8", "replace")
        except Exception:
            ev["detail"] = ""
    except Exception as e:  # DNS, TLS, timeout...
        ev["detail"] = type(e).__name__ + ": " + str(getattr(e, "reason", e))
    ev["ms"] = int((time.time() - t0) * 1000)
    with lock:
        ev["detail"] = _scrub(ev.get("detail", ""))
        usage_log.append(ev)
        save("usage_webhook_log.json", list(usage_log))
        if ev["ok"]:
            usage_meta["last_ok_at"] = req_at
        elif usage_meta.get("requested_at") == req_at:
            usage_meta["failed_at"] = round(time.time(), 3)
        save_usage()
    print("[usage] webhook %s -> %s (%d ms)" % (source, ev["status"], ev["ms"]), flush=True)


def request_usage_refresh(source):
    """Chamar com lock. Retorna (http_code, dict)."""
    now = time.time()
    if not hook_configured():
        return 409, {"usage_refresh": "not_configured", "error": "webhook do uso não configurado"}
    last_try = usage_meta.get("last_attempt_at") or 0
    last_ok = usage_meta.get("last_ok_at") or 0
    wait = 0
    if last_ok and now - last_ok < REFRESH_EVERY:
        wait = REFRESH_EVERY - (now - last_ok)
    if last_try and now - last_try < REFRESH_MIN_GAP:
        wait = max(wait, REFRESH_MIN_GAP - (now - last_try))
    if wait > 0:
        return 429, {"usage_refresh": "rate_limited", "retry_in": int(wait) + 1,
                     "error": "aguarde %d s para pedir de novo" % (int(wait) + 1)}
    req_at = round(now, 3)
    usage_meta["last_attempt_at"] = req_at
    usage_meta["requested_at"] = req_at
    usage_meta.pop("failed_at", None)
    save_usage()
    threading.Thread(target=_send_hook, args=(dict(usage_hook), source, req_at), daemon=True).start()
    return 202, {"usage_refresh": "started", "requested_at": int(req_at)}


def _clean_line(v, n):
    t = " ".join(str(v or "").split())
    return t[:n].rstrip()


def save_notify():
    save("notify.json", {"seq": notify_seq, "items": notifs, "log": list(notify_log)})


def notify_prune(now=None):
    """Chamar com lock. Tira expiradas. True se mudou algo."""
    now = now or time.time()
    before = len(notifs)
    notifs[:] = [n for n in notifs if n.get("expires_at", 0) > now]
    return len(notifs) != before


def notify_add(b):
    """Chamar com lock. Retorna (code, dict)."""
    global notify_seq
    src = str(b.get("source") or "generic").strip().lower()
    src = NOTIFY_ALIASES.get(src, src)
    if src not in NOTIFY_SOURCES:
        return 400, {"error": "source inválido (teams, email, grokbot, generic)"}
    title = _clean_line(b.get("title"), 60)
    text = _clean_line(b.get("text"), 160)
    if not title and not text:
        return 400, {"error": "mande title e/ou text"}
    try:
        ttl = int(float(b.get("ttl_s") if b.get("ttl_s") not in (None, "") else NOTIFY_TTL_DEFAULT))
    except (TypeError, ValueError):
        return 400, {"error": "ttl_s inválido"}
    ttl = max(NOTIFY_TTL_MIN, min(NOTIFY_TTL_MAX, ttl))
    pr = b.get("priority", "normal")
    if isinstance(pr, (int, float)) and not isinstance(pr, bool):
        pr = "high" if pr >= 2 else ("low" if pr <= 0 else "normal")
    pr = str(pr or "normal").strip().lower()
    pr = {"alta": "high", "urgente": "high", "urgent": "high", "baixa": "low"}.get(pr, pr)
    if pr not in NOTIFY_PRIORITIES:
        return 400, {"error": "priority inválida (low, normal, high)"}
    dedup = _clean_line(b.get("dedup_key"), 120)
    now = time.time()
    notify_prune(now)
    if dedup:
        for n in notifs:
            if n.get("dedup") == dedup:
                return 200, {"ok": True, "id": n["id"], "duplicate": True, "pending": len(notifs)}
        for ev in notify_log:
            if ev.get("dedup") == dedup:
                return 200, {"ok": True, "id": ev["id"], "duplicate": True, "pending": len(notifs)}
    notify_seq += 1
    n = {"id": notify_seq, "source": src, "title": title, "text": text, "ttl_s": ttl, "priority": pr,
         "created_at": int(now), "expires_at": int(now + max(NOTIFY_KEEP, ttl))}
    if dedup:
        n["dedup"] = dedup
    notifs.append(n)
    # fila curta: descarta as mais antigas de menor prioridade
    while len(notifs) > NOTIFY_MAX:
        victim = min(notifs, key=lambda x: (NOTIFY_PRIORITIES[x["priority"]], x["id"]))
        notifs.remove(victim)
    save_notify()
    return 200, {"ok": True, "id": n["id"], "pending": len(notifs)}


def notify_next():
    """A que a placa deve mostrar: maior prioridade, depois a mais antiga."""
    if not notifs:
        return None
    n = max(notifs, key=lambda x: (NOTIFY_PRIORITIES[x["priority"]], -x["id"]))
    return {"id": n["id"], "source": n["source"], "title": n["title"], "text": n["text"],
            "ttl_s": n["ttl_s"], "priority": n["priority"], "pending": len(notifs)}


def notify_ack(nid, reason):
    """Chamar com lock."""
    for n in list(notifs):
        if n["id"] == nid:
            notifs.remove(n)
            ev = {"id": nid, "source": n["source"], "title": n["title"], "reason": reason,
                  "created_at": n["created_at"], "acked_at": int(time.time())}
            if n.get("dedup"):
                ev["dedup"] = n["dedup"]
            notify_log.append(ev)
            save_notify()
            return True
    return False


def notify_token_ok(header):
    if not notify_token_sha or not header.startswith("Bearer "):
        return False
    got = hashlib.sha256(header[7:].strip().encode()).hexdigest()
    return hmac.compare_digest(got, notify_token_sha)


def notify_overview():
    notify_prune()
    return {"pending": [{k: v for k, v in n.items() if k != "dedup"} for n in notifs],
            "next": notify_next(), "recent": [{k: v for k, v in e.items() if k != "dedup"} for e in notify_log]}


def current_state():
    s = dict(state)
    u = s.get("until")
    if isinstance(u, (int, float)):
        uu = u / 1000 if u > 1e11 else u
        if uu < time.time():
            s = {"expression": "idle", "text": ""}
    s["config"] = current_config()
    s["firmware"] = firmware_for_state()
    s["usage"] = usage_for_state()
    if notify_prune():
        save_notify()
    s["notify"] = notify_next()
    return s


# ---- previsão do tempo (0.7.0): sob demanda, cache curto --------------------
# A placa pede GET /weather ao tocar no relógio. Não há polling nem n8n.
# Padrão: Open-Meteo (sem chave) em Cotia/SP. OpenWeather só se
# WEATHER_PROVIDER=openweather e OPENWEATHER_API_KEY estiver no ambiente.
class WeatherError(Exception):
    def __init__(self, status, error):
        super().__init__(error)
        self.status = int(status)
        self.error = error


_weather_cache = {"at": 0.0, "key": "", "body": None}
_WEATHER_TZ_RE = re.compile(r"^[A-Za-z0-9_+-]{1,48}(?:/[A-Za-z0-9_+-]{1,48}){0,2}$")
_WEATHER_LABELS = {
    "clear": "Sol",
    "partly": "Sol e nuvens",
    "cloudy": "Nublado",
    "fog": "Neblina",
    "drizzle": "Garoa",
    "rain": "Chuva",
    "snow": "Neve",
    "storm": "Tempestade",
}


def _env_float(name, default):
    raw = os.environ.get(name, "")
    try:
        v = float(raw) if str(raw).strip() else float(default)
    except (TypeError, ValueError):
        v = float(default)
    if v != v:  # NaN
        v = float(default)
    return v


def weather_lat_lon():
    lat = _env_float("WEATHER_LAT", -23.6036)
    lon = _env_float("WEATHER_LON", -46.9192)
    if lat < -90 or lat > 90:
        lat = -23.6036
    if lon < -180 or lon > 180:
        lon = -46.9192
    return round(lat, 4), round(lon, 4)


def weather_provider_name():
    p = (os.environ.get("WEATHER_PROVIDER") or "open-meteo").strip().lower().replace("_", "-")
    aliases = {
        "openmeteo": "open-meteo",
        "meteo": "open-meteo",
        "open-meteo": "open-meteo",
        "openweather": "openweather",
        "open-weather": "openweather",
        "owm": "openweather",
    }
    return aliases.get(p, p)


def weather_place():
    place = (os.environ.get("WEATHER_PLACE") or "Cotia").replace("\r", " ").replace("\n", " ").strip()
    return (place or "Cotia")[:32]


def weather_timezone():
    tz = (os.environ.get("WEATHER_TIMEZONE") or "America/Sao_Paulo").strip()
    return tz if _WEATHER_TZ_RE.match(tz) else "America/Sao_Paulo"


def weather_cache_ttl():
    raw = (os.environ.get("WEATHER_CACHE_S") or "").strip()
    try:
        n = int(raw) if raw else 600
    except ValueError:
        n = 600
    return max(0, min(n, 3600))


def _round_c(v):
    if isinstance(v, bool):
        raise WeatherError(502, "weather_unavailable")
    f = float(v)
    if f != f or f in (float("inf"), float("-inf")) or abs(f) > 100:
        raise WeatherError(502, "weather_unavailable")
    return int(f + 0.5) if f >= 0 else int(f - 0.5)


def _labeled(key):
    return key, _WEATHER_LABELS[key]


def map_wmo(code):
    c = int(code)
    if c == 0:
        key = "clear"
    elif c in (1, 2):
        key = "partly"
    elif c == 3:
        key = "cloudy"
    elif c in (45, 48):
        key = "fog"
    elif c in (51, 53, 55, 56, 57):
        key = "drizzle"
    elif c in (61, 63, 65, 66, 67, 80, 81, 82):
        key = "rain"
    elif c in (71, 73, 75, 77, 85, 86):
        key = "snow"
    elif c in (95, 96, 99):
        key = "storm"
    else:
        key = "cloudy"
    return _labeled(key)


def map_owm(code):
    c = int(code)
    if 200 <= c < 300 or c in (771, 781):
        key = "storm"
    elif 300 <= c < 400:
        key = "drizzle"
    elif 500 <= c < 600:
        key = "rain"
    elif 600 <= c < 700:
        key = "snow"
    elif 700 <= c < 800:
        key = "fog"
    elif c == 800:
        key = "clear"
    elif c in (801, 802):
        key = "partly"
    elif c in (803, 804):
        key = "cloudy"
    else:
        key = "cloudy"
    return _labeled(key)


# Apelido para o teste trocar só a busca do tempo, sem afetar o cliente HTTP do teste.
_urlopen = urllib.request.urlopen


def _http_json(url, timeout):
    req = urllib.request.Request(url, headers={
        "Accept": "application/json",
        "User-Agent": "sunny-face",
    })
    try:
        with _urlopen(req, timeout=timeout) as res:
            status = getattr(res, "status", 200) or 200
            raw = res.read(65536)
    except Exception:
        raise WeatherError(502, "weather_unavailable")
    if status >= 400:
        raise WeatherError(502, "weather_unavailable")
    try:
        data = json.loads(raw.decode("utf-8"))
    except Exception:
        raise WeatherError(502, "weather_unavailable")
    if not isinstance(data, dict):
        raise WeatherError(502, "weather_unavailable")
    return data


def _opt_temp(v):
    if v is None or isinstance(v, bool):
        return None
    return _round_c(v)


def _first_temp(seq):
    if isinstance(seq, list) and seq:
        return _opt_temp(seq[0])
    return None


def _fetch_open_meteo(lat, lon):
    q = urllib.parse.urlencode({
        "latitude": "%.4f" % lat,
        "longitude": "%.4f" % lon,
        "current": "temperature_2m,weather_code",
        "daily": "temperature_2m_max,temperature_2m_min",
        "timezone": weather_timezone(),
        "forecast_days": "1",
    })
    data = _http_json("https://api.open-meteo.com/v1/forecast?" + q, 4)
    cur = data.get("current") if isinstance(data.get("current"), dict) else None
    if not cur or "temperature_2m" not in cur or cur.get("weather_code") is None:
        raise WeatherError(502, "weather_unavailable")
    if isinstance(cur.get("weather_code"), bool):
        raise WeatherError(502, "weather_unavailable")
    cond, label = map_wmo(int(cur["weather_code"]))
    daily = data.get("daily") if isinstance(data.get("daily"), dict) else {}
    return {
        "temp": _round_c(cur["temperature_2m"]),
        "temp_min": _first_temp(daily.get("temperature_2m_min")),
        "temp_max": _first_temp(daily.get("temperature_2m_max")),
        "condition": cond,
        "label": label,
    }


def _fetch_openweather(lat, lon):
    key = (os.environ.get("OPENWEATHER_API_KEY") or "").strip()
    if not key:
        raise WeatherError(503, "openweather_key_missing")
    q = urllib.parse.urlencode({
        "lat": "%.4f" % lat,
        "lon": "%.4f" % lon,
        "units": "metric",
        "appid": key,
    })
    data = _http_json("https://api.openweathermap.org/data/2.5/weather?" + q, 4)
    main = data.get("main") if isinstance(data.get("main"), dict) else None
    weather = data.get("weather")
    if not main or "temp" not in main or not isinstance(weather, list) or not weather or not isinstance(weather[0], dict):
        raise WeatherError(502, "weather_unavailable")
    wid = weather[0].get("id")
    if isinstance(wid, bool) or wid is None:
        raise WeatherError(502, "weather_unavailable")
    cond, label = map_owm(int(wid))
    return {
        "temp": _round_c(main["temp"]),
        "temp_min": _opt_temp(main.get("temp_min")),
        "temp_max": _opt_temp(main.get("temp_max")),
        "condition": cond,
        "label": label,
    }


def _weather_key(provider, lat, lon):
    return "%s|%.4f|%.4f|%s|%s" % (provider, lat, lon, weather_timezone(), weather_place())


def weather_response():
    """GET /weather. Busca na hora (ou devolve o cache de WEATHER_CACHE_S, padrão 10 min)."""
    provider = weather_provider_name()
    if provider not in ("open-meteo", "openweather"):
        return 400, {"ok": False, "error": "weather_provider"}
    lat, lon = weather_lat_lon()
    key = _weather_key(provider, lat, lon)
    ttl = weather_cache_ttl()
    now = time.time()
    with lock:
        c = _weather_cache
        if ttl > 0 and c.get("body") and c.get("key") == key and now - float(c.get("at") or 0) < ttl:
            out = dict(c["body"])
            out["cached"] = True
            return 200, out
    try:
        got = _fetch_open_meteo(lat, lon) if provider == "open-meteo" else _fetch_openweather(lat, lon)
    except WeatherError as e:
        print("[weather] falha %s" % e.error, flush=True)
        return e.status, {"ok": False, "error": e.error}
    except Exception:
        print("[weather] falha weather_unavailable", flush=True)
        return 502, {"ok": False, "error": "weather_unavailable"}
    body = {
        "ok": True,
        "temp": got["temp"],
        "temp_min": got["temp_min"],
        "temp_max": got["temp_max"],
        "condition": got["condition"],
        "label": got["label"],
        "place": weather_place(),
        "provider": provider,
        "fetched_at": int(time.time()),
        "cached": False,
    }
    with lock:
        stored = dict(body)
        _weather_cache["at"] = time.time()
        _weather_cache["key"] = key
        _weather_cache["body"] = stored
    print("[weather] fetch %s %.4f,%.4f %s" % (provider, lat, lon, body["condition"]), flush=True)
    return 200, body


def token_ok(header):
    if not TOKEN or not header.startswith("Bearer "):
        return False
    got = header[7:].strip()
    if len(got) != len(TOKEN):
        hmac.compare_digest(TOKEN, TOKEN)
        return False
    return hmac.compare_digest(got, TOKEN)


PAGE = """<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex,nofollow">
<title>Sunny — configurações do rosto</title>
<style>
:root {
  --accent: #7C3AED;
  --accent-soft: color-mix(in srgb, var(--accent) 16%, transparent);
  --bg: #f6f3fb;
  --card: #ffffff;
  --text: #1c1430;
  --muted: #6b6280;
  --line: #e6e0f0;
  --shadow: 0 10px 30px rgba(40, 20, 70, .08);
}
:root[data-theme="dark"] {
  --bg: #160f22;
  --card: #211830;
  --text: #f4f0fb;
  --muted: #b7aec8;
  --line: #3a3048;
  --shadow: 0 10px 30px rgba(0, 0, 0, .35);
}
* { box-sizing: border-box; }
html, body { margin: 0; padding: 0; }
body {
  font-family: Inter, ui-sans-serif, system-ui, -apple-system, Segoe UI, Roboto, Helvetica, Arial, sans-serif;
  background: var(--bg);
  color: var(--text);
  min-height: 100vh;
}
.wrap { max-width: 760px; margin: 0 auto; padding: 28px 18px 64px; }
header { display: flex; align-items: center; justify-content: space-between; gap: 12px; margin-bottom: 22px; }
.brand { display: flex; align-items: center; gap: 12px; }
.logo {
  width: 42px; height: 42px; border-radius: 50%;
  background: radial-gradient(circle at 35% 30%, #fff 0 18%, var(--accent) 19% 100%);
  box-shadow: 0 0 0 3px var(--accent-soft);
}
h1 { font-size: 1.25rem; margin: 0; letter-spacing: -.02em; }
.sub { color: var(--muted); font-size: .92rem; margin: 2px 0 0; }
.card {
  background: var(--card);
  border: 1px solid var(--line);
  border-radius: 18px;
  padding: 20px;
  box-shadow: var(--shadow);
  margin-bottom: 16px;
}
h2 { font-size: 1.02rem; margin: 0 0 14px; }
label { display: block; font-size: .88rem; color: var(--muted); margin: 0 0 6px; }
input[type="text"], input[type="password"], input[type="number"], select, textarea {
  width: 100%; border: 1px solid var(--line); border-radius: 12px;
  padding: 10px 12px; font: inherit; color: var(--text); background: transparent;
}
.row { display: flex; flex-wrap: wrap; gap: 10px; align-items: end; }
.row > * { flex: 1 1 140px; }
button, .btn {
  appearance: none; border: 0; border-radius: 12px; padding: 10px 14px;
  font: inherit; font-weight: 600; cursor: pointer;
  background: var(--accent); color: #fff;
}
button.secondary, .btn.secondary { background: transparent; color: var(--text); border: 1px solid var(--line); }
button:disabled { opacity: .55; cursor: default; }
.presets { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 10px; }
.swatch {
  width: 32px; height: 32px; border-radius: 50%; border: 2px solid #fff;
  box-shadow: 0 0 0 1px var(--line); cursor: pointer; padding: 0;
}
.swatch[aria-current="true"] { box-shadow: 0 0 0 2px var(--accent); }
.color-row { display: flex; gap: 12px; align-items: center; }
.color-row input[type="color"] {
  width: 52px; height: 40px; padding: 0; border: 1px solid var(--line);
  border-radius: 10px; background: transparent; cursor: pointer;
}
.seg { display: flex; background: var(--accent-soft); border-radius: 12px; padding: 3px; }
.seg button {
  flex: 1; background: transparent; color: var(--text); font-weight: 600;
}
.seg button[aria-current="true"] { background: var(--accent); color: #fff; }
.switch {
  display: flex; align-items: center; justify-content: space-between; gap: 12px;
}
.switch input { width: 44px; height: 26px; accent-color: var(--accent); }
.reactions { display: grid; grid-template-columns: repeat(auto-fill, minmax(140px, 1fr)); gap: 8px; }
.reactions button { background: var(--accent-soft); color: var(--text); }
.reactions button:hover { background: var(--accent); color: #fff; }
.kv { display: grid; grid-template-columns: 120px 1fr; gap: 6px 12px; font-size: .95rem; }
.kv span { color: var(--muted); }
.taps { list-style: none; margin: 0; padding: 0; }
.taps li {
  display: flex; justify-content: space-between; gap: 10px;
  padding: 8px 0; border-top: 1px solid var(--line); font-size: .92rem;
}
.usage-top { display: flex; align-items: center; gap: 18px; flex-wrap: wrap; }
.ring { width: 92px; height: 92px; border-radius: 50%; display: grid; place-items: center;
  background: conic-gradient(var(--ring, var(--accent)) calc(var(--p, 0) * 1%), var(--line) 0); }
.ring > div { width: 76px; height: 76px; border-radius: 50%; background: var(--card);
  display: grid; place-items: center; font-weight: 700; font-size: 1.2rem; }
.ring.pulse { animation: pulse 1.2s ease-in-out infinite; }
@keyframes pulse { 50% { opacity: .5; } }
details.hook { margin-top: 16px; border-top: 1px solid var(--line); padding-top: 12px; }
details.hook summary { cursor: pointer; font-weight: 600; }
.ok-badge { color: #067647; font-weight: 600; }
:root[data-theme="dark"] .ok-badge { color: #75e0a7; }
.log { list-style: none; margin: 8px 0 0; padding: 0; font-size: .85rem; }
.log li { padding: 6px 0; border-top: 1px solid var(--line); word-break: break-word; }
.toast {
  position: fixed; right: 16px; bottom: 16px; background: var(--card);
  color: var(--text); border: 1px solid var(--line); border-radius: 12px;
  padding: 10px 14px; box-shadow: var(--shadow); display: none;
}
.toast.show { display: block; }
.hidden { display: none !important; }
.login { max-width: 420px; margin: 12vh auto; }
.err { color: #b42318; font-size: .9rem; margin-top: 8px; min-height: 1.2em; }
:root[data-theme="dark"] .err { color: #ffa8a0; }
</style>
</head>
<body>
<div class="wrap" id="app">
  <section class="card login" id="login-card">
    <div class="brand" style="margin-bottom:16px">
      <div class="logo" aria-hidden="true"></div>
      <div>
        <h1>Rosto da Sunny</h1>
        <p class="sub">Entre com o mesmo token do rosto.</p>
      </div>
    </div>
    <label for="token">Token</label>
    <input id="token" type="password" autocomplete="current-password" placeholder="Cole o token aqui">
    <div class="row" style="margin-top:12px">
      <button id="login-btn" type="button">Entrar</button>
    </div>
    <div class="err" id="login-err"></div>
  </section>

  <div id="panel" class="hidden">
    <header>
      <div class="brand">
        <div class="logo" aria-hidden="true"></div>
        <div>
          <h1>Rosto da Sunny</h1>
          <p class="sub">A placa atualiza sozinha em alguns segundos.</p>
        </div>
      </div>
      <button type="button" class="secondary" id="logout">Sair</button>
    </header>

    <section class="card">
      <h2>Aparência</h2>
      <label>Cor de destaque</label>
      <div class="color-row">
        <input id="accent" type="color" value="#7C3AED">
        <code id="accent-hex">#7C3AED</code>
      </div>
      <div class="presets" id="presets"></div>
      <div class="row" style="margin-top:16px">
        <div>
          <label>Tema</label>
          <div class="seg" id="theme">
            <button type="button" data-theme="light">Claro</button>
            <button type="button" data-theme="dark">Escuro</button>
          </div>
        </div>
      </div>
      <div class="switch" style="margin-top:16px">
        <div>
          <strong>Mostrar a hora</strong>
          <div class="sub">O relógio aparece no rosto quando estiver ligado.</div>
        </div>
        <input id="clock" type="checkbox">
      </div>
    </section>

    <section class="card" id="usage-card">
      <h2>Uso semanal do Grok Bot</h2>
      <div class="usage-top">
        <div class="ring" id="usage-ring"><div id="usage-pct">—</div></div>
        <div class="kv" id="usage-kv" style="flex:1 1 260px"></div>
      </div>
      <div class="row" style="margin-top:14px">
        <button type="button" id="usage-btn">Atualizar uso agora</button>
      </div>
      <p class="sub" id="usage-note" style="margin:10px 0 0">No rosto, toque duas vezes rápido para pedir também. No máximo 1 atualização a cada 10 minutos.</p>
      <details class="hook" id="hook-box">
        <summary>Webhook da rotina <span id="hook-status" class="sub"></span></summary>
        <p class="sub">Cole a URL do webhook e a chave da rotina que lê o uso. Elas ficam guardadas só no servidor e nunca aparecem de novo aqui. Deixe em branco para manter o que já está salvo.</p>
        <label for="hook-url">URL do webhook</label>
        <input id="hook-url" type="password" autocomplete="off" placeholder="https://...">
        <label for="hook-key" style="margin-top:10px">Chave (sender key)</label>
        <input id="hook-key" type="password" autocomplete="off" placeholder="cole a chave">
        <div class="row" style="margin-top:10px">
          <div><label for="hook-hname">Cabeçalho</label><input id="hook-hname" type="text" value="Authorization"></div>
          <div><label for="hook-hfmt">Valor (use {key})</label><input id="hook-hfmt" type="text" value="Bearer {key}"></div>
        </div>
        <div class="row" style="margin-top:12px">
          <button type="button" id="hook-save">Salvar webhook</button>
          <button type="button" class="secondary" id="hook-clear">Remover</button>
        </div>
        <h2 style="margin-top:16px;font-size:.95rem">Últimas chamadas</h2>
        <ul class="log" id="hook-log"></ul>
      </details>
    </section>

    <section class="card">
      <h2>Reação engraçada</h2>
      <p class="sub" style="margin:0 0 12px">Dispara uma vez no rosto. Pode repetir a mesma.</p>
      <div class="reactions" id="reactions"></div>
    </section>

    <section class="card">
      <h2>Enviar mensagem</h2>
      <div class="row">
        <div>
          <label for="expr">Expressão</label>
          <select id="expr">
            <option value="idle">Parada</option>
            <option value="happy">Feliz</option>
            <option value="thinking">Pensando</option>
            <option value="listening">Ouvindo</option>
            <option value="talking">Falando</option>
            <option value="sleeping">Dormindo</option>
            <option value="sad">Triste</option>
          </select>
        </div>
        <div>
          <label for="seconds">Duração (segundos)</label>
          <input id="seconds" type="number" min="1" max="86400" value="15">
        </div>
      </div>
      <div style="margin-top:10px">
        <label for="text">Texto (até 40 caracteres no rosto)</label>
        <input id="text" type="text" maxlength="80" placeholder="Oi, Leo!">
      </div>
      <div class="row" style="margin-top:12px">
        <button type="button" id="send-msg">Enviar</button>
      </div>
    </section>

    <section class="card">
      <h2>Firmware</h2>
      <div class="kv" id="fw-kv"></div>
      <div class="row" style="margin-top:14px">
        <button type="button" id="ota-btn">Atualizar agora</button>
      </div>
      <p class="sub" style="margin:10px 0 0">A placa confere sozinha ao ligar e a cada 10 minutos. O botão pede para ela conferir agora. Se a versão nova não funcionar, a placa volta para a anterior sozinha.</p>
    </section>

    <section class="card">
      <h2>Estado atual</h2>
      <div class="kv" id="state-kv"></div>
    </section>

    <section class="card">
      <h2>Últimos toques</h2>
      <ul class="taps" id="taps"></ul>
    </section>
  </div>
</div>
<div class="toast" id="toast" role="status"></div>
<script>
const PRESETS = [
  ["#7C3AED","Roxo"],["#6D28D9","Violeta"],["#DB2777","Rosa"],
  ["#2563EB","Azul"],["#059669","Verde"],["#EA580C","Laranja"],
  ["#D97706","Âmbar"],["#DC2626","Vermelho"]
];
const REACTIONS = __REACTIONS__;
const KEY = "sunny-face-token";
let token = localStorage.getItem(KEY) || "";
let saveTimer = 0;

const $ = (id) => document.getElementById(id);
function toast(msg) {
  const el = $("toast");
  el.textContent = msg;
  el.classList.add("show");
  setTimeout(() => el.classList.remove("show"), 2200);
}
function applyChrome(cfg) {
  const accent = (cfg && cfg.accent) || "#7C3AED";
  const theme = (cfg && cfg.theme) || "light";
  document.documentElement.style.setProperty("--accent", accent);
  document.documentElement.setAttribute("data-theme", theme);
  $("accent").value = accent;
  $("accent-hex").textContent = accent;
  document.querySelectorAll("#theme button").forEach(b => {
    b.setAttribute("aria-current", b.dataset.theme === theme ? "true" : "false");
  });
  $("clock").checked = !!(cfg && cfg.clock);
  document.querySelectorAll(".swatch").forEach(b => {
    b.setAttribute("aria-current", b.dataset.color.toUpperCase() === accent.toUpperCase() ? "true" : "false");
  });
}
async function api(path, opts={}) {
  const headers = Object.assign({"Accept":"application/json"}, opts.headers || {});
  if (token) headers["Authorization"] = "Bearer " + token;
  if (opts.body && !headers["Content-Type"]) headers["Content-Type"] = "application/json";
  const res = await fetch(path, Object.assign({}, opts, {headers}));
  let data = null;
  const text = await res.text();
  try { data = text ? JSON.parse(text) : {}; } catch { data = {error:"resposta inválida"}; }
  if (!res.ok) {
    const err = new Error((data && data.error) || ("erro " + res.status));
    err.status = res.status;
    throw err;
  }
  return data;
}
function fmtTime(sec) {
  if (!sec) return "—";
  const n = Number(sec);
  const ms = n > 1e11 ? n : n * 1000;
  return new Date(ms).toLocaleString("pt-BR", {timeZone:"America/Sao_Paulo"});
}
function renderState(s) {
  const cfg = (s && s.config) || {};
  applyChrome(cfg);
  const rec = cfg.reaction || {};
  const rows = [
    ["Expressão", s.expression || "idle"],
    ["Texto", s.text || "—"],
    ["Até", s.until ? fmtTime(s.until) : "sem prazo"],
    ["Cor", cfg.accent || "—"],
    ["Tema", cfg.theme === "dark" ? "escuro" : "claro"],
    ["Relógio", cfg.clock ? "ligado" : "desligado"],
    ["Reação", rec.name ? (rec.name + " (#" + rec.id + ")") : "nenhuma"],
  ];
  $("state-kv").innerHTML = rows.map(([k,v]) => "<span>"+k+"</span><div>"+escapeHtml(String(v))+"</div>").join("");
}
function renderTaps(list) {
  const items = (list || []).slice().reverse();
  if (!items.length) { $("taps").innerHTML = "<li><span class='sub'>Nenhum toque ainda.</span></li>"; return; }
  $("taps").innerHTML = items.map(t => {
    const who = t.device || "placa";
    const xy = (t.x != null && t.y != null) ? " · "+t.x+","+t.y : "";
    return "<li><span>"+escapeHtml(who)+xy+"</span><span class='sub'>"+escapeHtml(fmtTime(t.received_at))+"</span></li>";
  }).join("");
}
function escapeHtml(s) {
  return s.replace(/[&<>"']/g, c => ({"&":"&amp;","<":"&lt;",">":"&gt;","\\"":"&quot;","'":"&#39;"}[c]));
}
const OTA_LABEL = {
  downloading: "baixando", installed: "instalada, reiniciando", ok: "atualizada com sucesso",
  failed: "falhou", rolled_back: "voltou para a versão anterior", up_to_date: "já estava atualizada",
  skipped: "pulada (versão marcada como ruim)"
};
function renderFirmware(f) {
  const lat = f.latest;
  const devs = Object.entries(f.devices || {}).sort((a,b) => (b[1].last_seen||0) - (a[1].last_seen||0));
  const rows = [];
  if (!devs.length) rows.push(["Placa", "ainda não reportou a versão"]);
  devs.forEach(([name, d]) => {
    const online = d.last_seen && (Date.now()/1000 - d.last_seen) < 30;
    rows.push([name, (d.fw || "versão antiga (antes da 0.3.0)") + (d.partition ? " · " + d.partition : "") + (online ? " · online" : " · visto " + fmtTime(d.last_seen))]);
    const o = d.ota;
    if (o) rows.push(["Última atualização", (OTA_LABEL[o.status] || o.status) + (o.version ? " (" + o.version + ")" : "") + (o.status === "downloading" && o.pct ? " " + o.pct + "%" : "") + " · " + fmtTime(o.at) + (o.detail ? " · " + o.detail : "")]);
  });
  rows.push(["Publicada", lat ? (lat.version + " · " + Math.round(lat.size/1024) + " KB · " + fmtTime(lat.published_at)) : "nenhuma"]);
  $("fw-kv").innerHTML = rows.map(([k,v]) => "<span>"+escapeHtml(String(k))+"</span><div>"+escapeHtml(String(v))+"</div>").join("");
  $("ota-btn").disabled = !lat;
}
function usageColor(p) {
  return p >= 90 ? "#EF4444" : p >= 75 ? "#F59E0B" : "var(--accent)";
}
let hookFieldsTouched = false;
function renderUsage(o) {
  const u = o.usage || {};
  const has = u.pct !== null && u.pct !== undefined;
  const p = has ? Math.max(0, Math.min(100, Number(u.pct))) : 0;
  const ring = $("usage-ring");
  ring.style.setProperty("--p", p);
  ring.style.setProperty("--ring", usageColor(p));
  ring.classList.toggle("pulse", !!u.refreshing);
  $("usage-pct").textContent = has ? (Number(u.pct).toLocaleString("pt-BR", {maximumFractionDigits: 1}) + "%") : "—";
  const rows = [
    ["Zera em", u.resets_at ? fmtTime(u.resets_at) : "—"],
    ["Atualizado", u.updated_at ? fmtTime(u.updated_at) : "nunca"],
    ["Situação", u.refreshing ? "atualizando..." : (o.next_refresh_at ? "pode pedir de novo às " + fmtTime(o.next_refresh_at).slice(-8, -3) : "pronto")],
  ];
  $("usage-kv").innerHTML = rows.map(([k,v]) => "<span>"+k+"</span><div>"+escapeHtml(String(v))+"</div>").join("");
  const w = o.webhook || {};
  $("hook-status").innerHTML = w.configured ? "<span class='ok-badge'>configurado ✓</span>" : "· não configurado";
  $("usage-btn").disabled = !w.configured || !!u.refreshing;
  if (!hookFieldsTouched) {
    $("hook-hname").value = w.header_name || "Authorization";
    $("hook-hfmt").value = w.header_format || "Bearer {key}";
  }
  const log = (o.log || []).slice().reverse();
  $("hook-log").innerHTML = log.length ? log.map(e =>
    "<li><strong>" + escapeHtml(String(e.status ?? "erro")) + "</strong> · " + escapeHtml(e.source || "") +
    " · " + escapeHtml(fmtTime(e.at)) + " · " + (e.ms ?? "?") + " ms · " + escapeHtml(e.header || "") +
    (e.detail ? "<div class='sub'>" + escapeHtml(String(e.detail)) + "</div>" : "") + "</li>").join("")
    : "<li class='sub'>Nenhuma chamada ainda.</li>";
}
async function refresh() {
  const [s, t, f, u] = await Promise.all([api("/state"), api("/taps"), api("/firmware"), api("/usage")]);
  renderState(s);
  renderTaps(t.taps || []);
  renderFirmware(f);
  renderUsage(u);
}
async function saveConfig() {
  const body = {
    accent: $("accent").value,
    theme: document.querySelector('#theme button[aria-current="true"]').dataset.theme,
    clock: $("clock").checked
  };
  applyChrome(body);
  const cfg = await api("/config", {method:"POST", body: JSON.stringify(body)});
  toast("Configuração salva");
  return cfg;
}
function scheduleSave() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => saveConfig().catch(e => toast(e.message)), 250);
}
async function login() {
  token = $("token").value.trim() || token;
  $("login-err").textContent = "";
  try {
    await api("/state");
    localStorage.setItem(KEY, token);
    $("token").value = "";
    $("login-card").classList.add("hidden");
    $("panel").classList.remove("hidden");
    await refresh();
  } catch (e) {
    token = "";
    localStorage.removeItem(KEY);
    $("login-err").textContent = e.status === 401 ? "Token inválido." : "Não foi possível entrar.";
  }
}
function logout() {
  token = "";
  localStorage.removeItem(KEY);
  $("panel").classList.add("hidden");
  $("login-card").classList.remove("hidden");
}
function init() {
  const box = $("presets");
  PRESETS.forEach(([color, name]) => {
    const b = document.createElement("button");
    b.className = "swatch";
    b.type = "button";
    b.style.background = color;
    b.dataset.color = color;
    b.title = name;
    b.addEventListener("click", () => { $("accent").value = color; scheduleSave(); });
    box.appendChild(b);
  });
  REACTIONS.forEach(([name, label]) => {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = label;
    b.addEventListener("click", async () => {
      try {
        await api("/reaction", {method:"POST", body: JSON.stringify({name})});
        toast("Reação: " + label);
        await refresh();
      } catch (e) { toast(e.message); }
    });
    $("reactions").appendChild(b);
  });
  $("accent").addEventListener("input", () => { $("accent-hex").textContent = $("accent").value; scheduleSave(); });
  document.querySelectorAll("#theme button").forEach(b => {
    b.addEventListener("click", () => {
      document.querySelectorAll("#theme button").forEach(x => x.setAttribute("aria-current", x===b ? "true":"false"));
      scheduleSave();
    });
  });
  $("clock").addEventListener("change", scheduleSave);
  $("login-btn").addEventListener("click", login);
  $("token").addEventListener("keydown", e => { if (e.key === "Enter") login(); });
  $("logout").addEventListener("click", logout);
  $("ota-btn").addEventListener("click", async () => {
    try {
      await api("/ota", {method:"POST", body: "{}"});
      toast("Pedido enviado. A placa confere em até 3 segundos.");
      await refresh();
    } catch (e) { toast(e.message); }
  });
  $("usage-btn").addEventListener("click", async () => {
    try {
      await api("/usage/refresh", {method:"POST", body: JSON.stringify({source: "página"})});
      toast("Pedido enviado para a rotina.");
    } catch (e) { toast(e.message); }
    refresh().catch(() => {});
  });
  ["hook-hname", "hook-hfmt"].forEach(id => $(id).addEventListener("input", () => { hookFieldsTouched = true; }));
  $("hook-save").addEventListener("click", async () => {
    const body = {header_name: $("hook-hname").value.trim(), header_format: $("hook-hfmt").value.trim()};
    if ($("hook-url").value.trim()) body.url = $("hook-url").value.trim();
    if ($("hook-key").value.trim()) body.key = $("hook-key").value.trim();
    try {
      await api("/usage/webhook", {method:"POST", body: JSON.stringify(body)});
      $("hook-url").value = ""; $("hook-key").value = "";
      hookFieldsTouched = false;
      toast("Webhook salvo");
      await refresh();
    } catch (e) { toast(e.message); }
  });
  $("hook-clear").addEventListener("click", async () => {
    if (!confirm("Remover a URL e a chave do webhook?")) return;
    try {
      await api("/usage/webhook", {method:"POST", body: JSON.stringify({clear: true})});
      toast("Webhook removido");
      await refresh();
    } catch (e) { toast(e.message); }
  });
  $("send-msg").addEventListener("click", async () => {
    const body = {
      expression: $("expr").value,
      text: $("text").value,
      seconds: Number($("seconds").value || 0)
    };
    try {
      await api("/state", {method:"POST", body: JSON.stringify(body)});
      toast("Mensagem enviada");
      $("text").value = "";
      await refresh();
    } catch (e) { toast(e.message); }
  });
  if (token) login();
  setInterval(() => { if (token) refresh().catch(() => {}); }, 3000);
}
init();
</script>
</body>
</html>
"""


def render_page():
    payload = json.dumps(REACTIONS, ensure_ascii=False)
    return PAGE.replace("__REACTIONS__", payload).encode("utf-8")


class H(BaseHTTPRequestHandler):
    server_version = "sunny-face/4"
    def log_message(self, *a):
        pass

    def send_json(self, code, obj):
        b = json.dumps(obj, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(b)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(b)

    def send_html(self, body):
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.end_headers()
        self.wfile.write(body)

    def authed(self):
        ok = token_ok(self.headers.get("Authorization", ""))
        if not ok:
            self.send_json(401, {"error": "unauthorized"})
        return ok

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        if n > 8192:
            raise ValueError("too big")
        return json.loads(self.rfile.read(n) or b"{}")

    def route(self):
        p = self.path.split("?")[0]
        if p != "/":
            p = p.rstrip("/") or "/"
        if p.startswith("/sunny"):
            rest = p[len("/sunny"):]
            p = rest if rest else "/"
        return p

    def device_headers(self):
        dev = (self.headers.get("X-Sunny-Device") or "").strip()
        fw = (self.headers.get("X-Sunny-FW") or "").strip()
        if dev:
            with lock:
                note_device(dev, fw or None)

    def send_file(self, path, name):
        size = os.path.getsize(path)
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(size))
        self.send_header("Content-Disposition", 'attachment; filename="%s"' % name)
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        with open(path, "rb") as f:
            while True:
                chunk = f.read(65536)
                if not chunk:
                    break
                self.wfile.write(chunk)

    def do_GET(self):
        p = self.route()
        if p == "/firmware/latest" or p == "/firmware" or p.startswith("/firmware/download/"):
            if not self.authed():
                return
            if p == "/firmware":
                with lock:
                    return self.send_json(200, firmware_overview())
            if p == "/firmware/latest":
                with lock:
                    lat = firmware_latest()
                return self.send_json(200, lat) if lat else self.send_json(404, {"error": "nenhum firmware publicado"})
            v = p[len("/firmware/download/"):]
            if not VERSION_RE.match(v) or not os.path.exists(fw_path(v)):
                return self.send_json(404, {"error": "versão não encontrada"})
            self.device_headers()
            return self.send_file(fw_path(v), "sunny-rosto-%s.bin" % v)
        if p in ("/", "/config", "/index.html"):
            return self.send_html(render_page())
        if p == "/health":
            return self.send_json(200, {"ok": True})
        if p == "/favicon.ico":
            self.send_response(204)
            self.end_headers()
            return
        if p not in ("/state", "/taps", "/usage", "/notify", "/notify/next", "/weather"):
            return self.send_json(404, {"error": "not found"})
        if not self.authed():
            return
        if p == "/weather":
            code, res = weather_response()
            return self.send_json(code, res)
        if p == "/state":
            self.device_headers()
        with lock:
            if p == "/state":
                return self.send_json(200, current_state())
            if p == "/usage":
                return self.send_json(200, usage_overview())
            if p == "/notify":
                return self.send_json(200, notify_overview())
            if p == "/notify/next":
                notify_prune()
                return self.send_json(200, {"notify": notify_next()})
            return self.send_json(200, {"taps": list(taps)})

    def upload_firmware(self):
        from urllib.parse import urlparse, parse_qs
        q = parse_qs(urlparse(self.path).query)
        version = (q.get("version") or [""])[0].strip()
        publish = (q.get("publish") or ["1"])[0].strip().lower() not in ("0", "false", "no", "nao", "não")
        try:
            n = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            n = 0
        if n <= 0 or n > FW_MAX:
            return self.send_json(413 if n > FW_MAX else 400, {"error": "tamanho inválido (máx. %d bytes)" % FW_MAX})
        buf = bytearray()
        while len(buf) < n:
            chunk = self.rfile.read(min(65536, n - len(buf)))
            if not chunk:
                break
            buf += chunk
        blob = bytes(buf)
        if len(blob) != n:
            return self.send_json(400, {"error": "upload incompleto"})
        expect = (q.get("sha256") or [""])[0].strip().lower()
        if expect and hashlib.sha256(blob).hexdigest() != expect:
            return self.send_json(400, {"error": "sha256 não confere com o enviado"})
        with lock:
            try:
                meta = store_firmware(version, blob, publish)
            except ValueError as e:
                return self.send_json(400, {"error": str(e)})
        return self.send_json(200, meta)

    def do_POST(self):
        global state, config, usage, usage_hook, notify_token_sha
        p = self.route()
        if p == "/firmware/upload":
            if not self.authed():
                return
            return self.upload_firmware()
        if p == "/notify" and not token_ok(self.headers.get("Authorization", "")) \
                and notify_token_ok(self.headers.get("Authorization", "")):
            # token restrito (n8n): só pode criar notificação
            try:
                b = self.body()
            except Exception:
                return self.send_json(400, {"error": "invalid json"})
            if not isinstance(b, dict):
                return self.send_json(400, {"error": "object expected"})
            with lock:
                code, res = notify_add(b)
            if code == 200:
                print("[notify] #%s %s via token restrito" % (res.get("id"), b.get("source")), flush=True)
            return self.send_json(code, res)
        if p not in ("/state", "/tap", "/config", "/reaction", "/firmware/publish", "/firmware/status", "/ota",
                     "/usage", "/usage/refresh", "/usage/webhook", "/notify", "/notify/ack", "/notify/clear", "/notify/token"):
            return self.send_json(404, {"error": "not found"})
        if not self.authed():
            return
        try:
            b = self.body()
        except Exception:
            return self.send_json(400, {"error": "invalid json"})
        if not isinstance(b, dict):
            return self.send_json(400, {"error": "object expected"})
        with lock:
            if p == "/notify":
                code, res = notify_add(b)
                if code == 200:
                    print("[notify] #%s %s (%s)" % (res.get("id"), b.get("source"), "dup" if res.get("duplicate") else "nova"), flush=True)
                return self.send_json(code, res)
            if p == "/notify/ack":
                try:
                    nid = int(b.get("id"))
                except (TypeError, ValueError):
                    return self.send_json(400, {"error": "id inválido"})
                reason = str(b.get("reason") or "tap")[:16]
                found = notify_ack(nid, reason)
                notify_prune()
                return self.send_json(200, {"ok": True, "acked": found, "notify": notify_next()})
            if p == "/notify/token":
                if b.get("clear"):
                    notify_token_sha = ""
                    save("notify_token.json", {})
                    return self.send_json(200, {"ok": True, "notify_token": None})
                import secrets
                tok = "nt_" + secrets.token_urlsafe(32)
                notify_token_sha = hashlib.sha256(tok.encode()).hexdigest()
                save("notify_token.json", {"sha256": notify_token_sha, "created_at": int(time.time())})
                # aparece só nesta resposta; o servidor guarda só o hash
                return self.send_json(200, {"ok": True, "notify_token": tok})
            if p == "/notify/clear":
                notifs.clear()
                save_notify()
                return self.send_json(200, {"ok": True})
            if p == "/state":
                e = str(b.get("expression", "idle"))
                if e not in EXPR:
                    return self.send_json(400, {"error": "unknown expression"})
                s = {"expression": e, "text": str(b.get("text", ""))[:200]}
                if b.get("until") not in (None, "", 0):
                    s["until"] = b["until"]
                elif b.get("seconds"):
                    s["until"] = int(time.time() + float(b["seconds"]))
                state = s
                save("state.json", state)
                return self.send_json(200, current_state())
            if p == "/firmware/publish":
                v = str(b.get("version", "")).strip()
                if v not in fwdb["versions"] or not os.path.exists(fw_path(v)):
                    return self.send_json(404, {"error": "versão não encontrada"})
                fwdb["versions"][v]["published_at"] = int(time.time())
                fwdb["latest"] = v
                save_fwdb()
                return self.send_json(200, firmware_overview())
            if p == "/ota":
                fwdb["ota_id"] = int(fwdb.get("ota_id") or 0) + 1
                save_fwdb()
                return self.send_json(200, {"ota_id": fwdb["ota_id"], "latest": firmware_latest()})
            if p == "/firmware/status":
                dev = str(b.get("device") or self.headers.get("X-Sunny-Device") or "").strip()
                st = str(b.get("status", "")).strip()
                if st not in OTA_STATUS:
                    return self.send_json(400, {"error": "status desconhecido"})
                d = note_device(dev, str(b.get("fw") or self.headers.get("X-Sunny-FW") or ""), str(b.get("partition") or ""))
                if d is None:
                    return self.send_json(400, {"error": "device inválido"})
                ev = {"status": st, "version": str(b.get("version", ""))[:16],
                      "detail": str(b.get("detail", ""))[:200], "at": int(time.time())}
                try:
                    ev["pct"] = max(0, min(100, int(b.get("pct") or 0)))
                except (TypeError, ValueError):
                    pass
                d["ota"] = ev
                d["history"] = (d.get("history") or [])[-19:] + [ev]
                save_devices(force=True)
                return self.send_json(200, {"ok": True})
            if p == "/tap":
                t = {k: b.get(k) for k in ("event", "x", "y", "device", "uptime_ms", "fw")}
                t["received_at"] = int(time.time())
                if t.get("fw"):
                    note_device(str(t.get("device") or ""), str(t["fw"]))
                out = {"ok": True}
                if t.get("event") == "usage_refresh":
                    _code, res = request_usage_refresh("placa")
                    t["result"] = res.get("usage_refresh")
                    out.update({k: v for k, v in res.items() if k != "error"})
                    out["usage"] = usage_for_state()
                taps.append(t)
                save("taps.json", list(taps))
                return self.send_json(200, out)
            if p == "/usage":
                try:
                    pct = float(b.get("pct"))
                except (TypeError, ValueError):
                    return self.send_json(400, {"error": "pct inválido"})
                if pct != pct or pct < 0 or pct > 1000:
                    return self.send_json(400, {"error": "pct inválido"})
                try:
                    resets = parse_time(b.get("resets_at"), usage.get("resets_at"))
                    upd = parse_time(b.get("updated_at"), int(time.time()))
                except (ValueError, TypeError):
                    return self.send_json(400, {"error": "data inválida (use ISO 8601 ou epoch)"})
                usage = {"pct": round(pct, 1), "resets_at": resets, "updated_at": upd,
                         "received_at": round(time.time(), 3)}
                save_usage()
                return self.send_json(200, usage_overview())
            if p == "/usage/refresh":
                code, res = request_usage_refresh(str(b.get("source") or "página")[:20])
                res["usage"] = usage_for_state()
                return self.send_json(code, res)
            if p == "/usage/webhook":
                if b.get("clear"):
                    usage_hook = {}
                    save("usage_webhook.json", usage_hook)
                    return self.send_json(200, hook_public())
                new = dict(usage_hook)
                url = str(b.get("url") or "").strip()
                if url:
                    scheme = r"^https?://" if os.environ.get("SUNNY_ALLOW_HTTP_HOOK") == "1" else r"^https://"
                    if not re.match(scheme + r"[^\s]{4,2000}$", url):
                        return self.send_json(400, {"error": "a URL precisa começar com https://"})
                    new["url"] = url
                key = str(b.get("key") or "").strip()
                if key:
                    if len(key) > 4000 or any(c in key for c in "\r\n"):
                        return self.send_json(400, {"error": "chave inválida"})
                    new["key"] = key
                if "header_name" in b:
                    hn = str(b.get("header_name") or "").strip() or DEFAULT_HOOK_HEADER
                    if not HEADER_RE.match(hn):
                        return self.send_json(400, {"error": "nome de cabeçalho inválido"})
                    new["header_name"] = hn
                if "header_format" in b:
                    hf = str(b.get("header_format") or "").strip() or DEFAULT_HOOK_FORMAT
                    if "{key}" not in hf or len(hf) > 200 or any(c in hf for c in "\r\n"):
                        return self.send_json(400, {"error": "o formato precisa ter {key}"})
                    new["header_format"] = hf
                usage_hook = new
                save("usage_webhook.json", usage_hook)
                return self.send_json(200, hook_public())
            if p == "/config":
                if "accent" in b and not ACCENT_RE.match(str(b.get("accent", "")).strip()):
                    return self.send_json(400, {"error": "invalid accent"})
                if "theme" in b and str(b.get("theme", "")).strip().lower() not in THEMES | {"escuro", "claro"}:
                    return self.send_json(400, {"error": "invalid theme"})
                config = normalize_config(b, keep_reaction=False)
                save("config.json", current_config())
                return self.send_json(200, current_config())
            name = str(b.get("name", "")).strip()
            name = REACTION_ALIASES.get(name, name)
            if name not in REACTION_NAMES:
                return self.send_json(400, {"error": "unknown reaction"})
            rid = int((config.get("reaction") or {}).get("id", 0) or 0) + 1
            config["reaction"] = {"name": name, "id": rid}
            save("config.json", current_config())
            return self.send_json(200, current_config())


if __name__ == "__main__":
    load()
    ThreadingHTTPServer(("0.0.0.0", int(os.environ.get("PORT", "8080"))), H).serve_forever()
