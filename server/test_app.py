#!/usr/bin/env python3
import json, os, tempfile, threading, time, unittest, urllib.request, urllib.error, importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parent

def load_app(data_dir, token, port):
    os.environ["DATA_DIR"] = data_dir
    os.environ["SUNNY_FACE_TOKEN"] = token
    os.environ["PORT"] = str(port)
    # reload fresh module
    spec = importlib.util.spec_from_file_location("sunny_app", ROOT / "app.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod

class ServerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.token = "test-token-xyz"
        cls.port = 18080
        # find free port
        import socket
        s = socket.socket(); s.bind(("127.0.0.1", 0)); cls.port = s.getsockname()[1]; s.close()
        cls.mod = load_app(cls.tmp.name, cls.token, cls.port)
        cls.httpd = cls.mod.ThreadingHTTPServer(("127.0.0.1", cls.port), cls.mod.H)
        cls.thread = threading.Thread(target=cls.httpd.serve_forever, daemon=True)
        cls.thread.start()
        time.sleep(0.15)
        cls.base = f"http://127.0.0.1:{cls.port}"

    @classmethod
    def tearDownClass(cls):
        cls.httpd.shutdown()
        cls.tmp.cleanup()

    def req(self, path, method="GET", body=None, token=None, headers=None):
        h = {"Accept": "application/json"}
        if token is not None:
            h["Authorization"] = f"Bearer {token}"
        if body is not None:
            data = json.dumps(body).encode()
            h["Content-Type"] = "application/json"
        else:
            data = None
        if headers:
            h.update(headers)
        r = urllib.request.Request(self.base + path, data=data, headers=h, method=method)
        try:
            with urllib.request.urlopen(r, timeout=3) as res:
                raw = res.read()
                ctype = res.headers.get("Content-Type", "")
                payload = json.loads(raw) if "json" in ctype else raw
                return res.status, payload, res.headers
        except urllib.error.HTTPError as e:
            raw = e.read()
            try:
                payload = json.loads(raw)
            except Exception:
                payload = raw
            return e.code, payload, e.headers

    def test_health_open(self):
        code, body, _ = self.req("/health")
        self.assertEqual(code, 200)
        self.assertEqual(body, {"ok": True})

    def test_page_at_root_and_config(self):
        for path in ("/", "/config", "/index.html"):
            code, body, headers = self.req(path)
            self.assertEqual(code, 200, path)
            self.assertIn("text/html", headers.get("Content-Type"))
            html = body.decode() if isinstance(body, bytes) else body
            self.assertIn("Rosto da Sunny", html)
            self.assertIn("dizzy", html)

    def test_state_requires_auth(self):
        code, body, _ = self.req("/state")
        self.assertEqual(code, 401)
        code, body, _ = self.req("/state", token="wrong-token-xyz")
        self.assertEqual(code, 401)

    def test_state_includes_config(self):
        code, body, _ = self.req("/state", token=self.token)
        self.assertEqual(code, 200)
        self.assertIn(body["expression"], self.mod.EXPR)
        self.assertIn("text", body)
        cfg = body["config"]
        self.assertRegex(cfg["accent"], r"^#[0-9A-F]{6}$")
        self.assertIn(cfg["theme"], ("light", "dark"))
        self.assertIsInstance(cfg["clock"], bool)
        self.assertIn("name", cfg["reaction"])
        self.assertIsInstance(cfg["reaction"]["id"], int)

    def test_config_and_reaction_persist(self):
        code, body, _ = self.req("/config", "POST", {
            "accent": "#2563eb", "theme": "dark", "clock": False
        }, token=self.token)
        self.assertEqual(code, 200)
        self.assertEqual(body["accent"], "#2563EB")
        self.assertEqual(body["theme"], "dark")
        self.assertFalse(body["clock"])
        code, r1, _ = self.req("/reaction", "POST", {"name": "wink"}, token=self.token)
        self.assertEqual(code, 200)
        self.assertEqual(r1["reaction"]["name"], "wink")
        self.assertGreaterEqual(r1["reaction"]["id"], 1)
        code, r2, _ = self.req("/reaction", "POST", {"name": "wink"}, token=self.token)
        self.assertEqual(r2["reaction"]["id"], r1["reaction"]["id"] + 1)
        # config still in GET /state, reaction not wiped
        code, st, _ = self.req("/state", token=self.token)
        self.assertEqual(st["config"]["accent"], "#2563EB")
        self.assertEqual(st["config"]["theme"], "dark")
        self.assertFalse(st["config"]["clock"])
        self.assertEqual(st["config"]["reaction"]["name"], "wink")
        self.assertEqual(st["config"]["reaction"]["id"], r2["reaction"]["id"])
        # saved on disk
        with open(os.path.join(self.tmp.name, "config.json")) as f:
            disk = json.load(f)
        self.assertEqual(disk["accent"], "#2563EB")

    def test_unknown_reaction(self):
        code, body, _ = self.req("/reaction", "POST", {"name": "not-a-face"}, token=self.token)
        self.assertEqual(code, 400)

    def test_reaction_alias_and_officials(self):
        code, body, _ = self.req("/reaction", "POST", {"name": "amor"}, token=self.token)
        self.assertEqual(code, 200)
        self.assertEqual(body["reaction"]["name"], "hearts")
        for name in ("happy","surprised","giggle","wink","hearts","dizzy","tongue","angry","yawn"):
            code, body, _ = self.req("/reaction", "POST", {"name": name}, token=self.token)
            self.assertEqual(code, 200, name)
            self.assertEqual(body["reaction"]["name"], name)

    def test_state_post_and_expiry_keeps_config(self):
        self.req("/config", "POST", {"accent": "#DB2777", "theme": "light", "clock": True}, token=self.token)
        code, body, _ = self.req("/state", "POST", {
            "expression": "happy", "text": "oi", "seconds": 2
        }, token=self.token)
        self.assertEqual(code, 200)
        self.assertEqual(body["expression"], "happy")
        self.assertEqual(body["text"], "oi")
        self.assertIn("until", body)
        self.assertEqual(body["config"]["accent"], "#DB2777")
        # expire
        with self.mod.lock:
            self.mod.state["until"] = int(time.time()) - 5
        code, body, _ = self.req("/state", token=self.token)
        self.assertEqual(body["expression"], "idle")
        self.assertEqual(body["text"], "")
        self.assertEqual(body["config"]["accent"], "#DB2777")

    def test_taps(self):
        code, body, _ = self.req("/tap", "POST", {
            "event": "tap", "x": 10, "y": 20, "device": "Sunny-TEST", "uptime_ms": 9
        }, token=self.token)
        self.assertEqual(code, 200)
        code, body, _ = self.req("/taps", token=self.token)
        self.assertTrue(any(t.get("device") == "Sunny-TEST" for t in body["taps"]))

    def test_pt_aliases_and_invalid_accent(self):
        code, body, _ = self.req("/state", "POST", {"expression": "feliz", "text": "oi"}, token=self.token)
        self.assertEqual(code, 200)
        self.assertEqual(body["expression"], "feliz")
        code, body, _ = self.req("/config", "POST", {"accent": "purple"}, token=self.token)
        self.assertEqual(code, 400)

    def raw(self, path, method="GET", data=None, token=None, headers=None):
        h = {}
        if token is not None:
            h["Authorization"] = f"Bearer {token}"
        if headers:
            h.update(headers)
        r = urllib.request.Request(self.base + path, data=data, headers=h, method=method)
        try:
            with urllib.request.urlopen(r, timeout=10) as res:
                return res.status, res.read(), res.headers
        except urllib.error.HTTPError as e:
            return e.code, e.read(), e.headers

    def test_firmware_flow(self):
        import hashlib
        fake = b"\xe9" + b"\x00" * 100 + b"0.9.1\x00" + os.urandom(5000)
        sha = hashlib.sha256(fake).hexdigest()
        # no token
        code, _, _ = self.raw("/firmware/upload?version=0.9.1", "POST", fake)
        self.assertEqual(code, 401)
        code, _, _ = self.raw("/firmware/latest", token=None)
        self.assertEqual(code, 401)
        # wrong version / no magic byte / version not in the binary
        code, b, _ = self.raw("/firmware/upload?version=abc", "POST", fake, token=self.token)
        self.assertEqual(code, 400)
        code, b, _ = self.raw("/firmware/upload?version=0.9.1", "POST", b"\x00" + fake[1:], token=self.token)
        self.assertEqual(code, 400)
        code, b, _ = self.raw("/firmware/upload?version=0.9.2", "POST", fake, token=self.token)
        self.assertEqual(code, 400)
        code, b, _ = self.raw("/firmware/upload?version=0.9.1&sha256=" + "0"*64, "POST", fake, token=self.token)
        self.assertEqual(code, 400)
        # upload without publishing
        code, b, _ = self.raw("/firmware/upload?version=0.9.1&publish=0&sha256=" + sha, "POST", fake, token=self.token)
        self.assertEqual(code, 200, b)
        meta = json.loads(b)
        self.assertEqual(meta["sha256"], sha)
        self.assertFalse(meta["published"])
        code, body, _ = self.req("/state", token=self.token)
        self.assertNotIn("version", body["firmware"])
        # publish
        code, body, _ = self.req("/firmware/publish", "POST", {"version": "0.9.1"}, token=self.token)
        self.assertEqual(code, 200)
        code, body, _ = self.req("/firmware/latest", token=self.token)
        self.assertEqual(body["version"], "0.9.1")
        self.assertEqual(body["size"], len(fake))
        code, body, _ = self.req("/state", token=self.token, headers={"X-Sunny-Device": "Sunny-TEST", "X-Sunny-FW": "0.3.0"})
        fw = body["firmware"]
        self.assertEqual(fw["version"], "0.9.1")
        self.assertEqual(fw["sha256"], sha)
        self.assertEqual(fw["url"], "/firmware/download/0.9.1")
        id0 = fw["id"]
        # download
        code, data, hdr = self.raw("/firmware/download/0.9.1", token=self.token)
        self.assertEqual(code, 200)
        self.assertEqual(data, fake)
        self.assertEqual(int(hdr["Content-Length"]), len(fake))
        code, _, _ = self.raw("/firmware/download/0.9.1")
        self.assertEqual(code, 401)
        code, _, _ = self.raw("/firmware/download/9.9.9", token=self.token)
        self.assertEqual(code, 404)
        # button
        code, body, _ = self.req("/ota", "POST", {}, token=self.token)
        self.assertEqual(body["ota_id"], id0 + 1)
        code, body, _ = self.req("/state", token=self.token)
        self.assertEqual(body["firmware"]["id"], id0 + 1)
        # board status
        code, body, _ = self.req("/firmware/status", "POST", {"device": "Sunny-TEST", "fw": "0.3.0", "partition": "app0",
            "status": "rolled_back", "version": "0.9.1", "detail": "x"}, token=self.token)
        self.assertEqual(code, 200)
        code, body, _ = self.req("/firmware/status", "POST", {"device": "Sunny-TEST", "status": "hack"}, token=self.token)
        self.assertEqual(code, 400)
        code, body, _ = self.req("/firmware", token=self.token)
        d = body["devices"]["Sunny-TEST"]
        self.assertEqual(d["fw"], "0.3.0")
        self.assertEqual(d["partition"], "app0")
        self.assertEqual(d["ota"]["status"], "rolled_back")
        self.assertEqual(body["latest"]["version"], "0.9.1")
        # persistence
        self.assertTrue(os.path.exists(os.path.join(self.tmp.name, "firmware", "sunny-rosto-0.9.1.bin")))
        idx = json.load(open(os.path.join(self.tmp.name, "firmware", "index.json")))
        self.assertEqual(idx["latest"], "0.9.1")
        devs = json.load(open(os.path.join(self.tmp.name, "devices.json")))
        self.assertIn("Sunny-TEST", devs)
        # reload from disk
        with self.mod.lock:
            self.mod.fwdb = {"latest": None, "ota_id": 0, "versions": {}}
            self.mod.devices = {}
            self.mod.load()
            self.assertEqual(self.mod.fwdb["latest"], "0.9.1")
            self.assertIn("Sunny-TEST", self.mod.devices)

    def test_real_firmware_bin_accepted(self):
        p = ROOT.parent / "flash" / "sunny-rosto-0.3.0-app.bin"
        if not p.exists():
            self.skipTest("bin 0.3.0 ausente")
        code, b, _ = self.raw("/firmware/upload?version=0.3.0&publish=0", "POST", p.read_bytes(), token=self.token)
        self.assertEqual(code, 200, b)
        code, b, _ = self.raw("/firmware/upload?version=0.3.1&publish=0", "POST", p.read_bytes(), token=self.token)
        self.assertEqual(code, 400)  # wrong version for that binary

    def test_page_has_firmware_card(self):
        code, body, _ = self.req("/")
        self.assertIn(b"Atualizar agora", body)

    def test_usage_flow_and_webhook(self):
        import http.server
        got = []
        class Hook(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a): pass
            def do_POST(self):
                n = int(self.headers.get("Content-Length") or 0)
                got.append((dict(self.headers), json.loads(self.rfile.read(n))))
                code = 200 if len(got) == 1 else 401
                self.send_response(code); self.send_header("Content-Type", "application/json"); self.end_headers()
                self.wfile.write(b'{"ok":true}')
        hs = http.server.HTTPServer(("127.0.0.1", 0), Hook)
        threading.Thread(target=hs.serve_forever, daemon=True).start()
        hook_url = "http://127.0.0.1:%d/hook/SECRETPATH" % hs.server_address[1]
        try:
            # no auth
            self.assertEqual(self.req("/usage")[0], 401)
            self.assertEqual(self.req("/usage", "POST", {"pct": 5})[0], 401)
            # seed
            code, b, _ = self.req("/usage", "POST", {"pct": 8.2, "resets_at": "2026-11-25T10:07:00-03:00"}, token=self.token)
            self.assertEqual(code, 200, b)
            self.assertEqual(b["usage"]["pct"], 8.2)
            self.assertEqual(b["usage"]["resets_at"], 1795612020)
            self.assertFalse(b["usage"]["refreshing"])
            code, st, _ = self.req("/state", token=self.token)
            self.assertEqual(st["usage"]["pct"], 8.2)
            self.assertIn("refreshing", st["usage"])
            self.assertEqual(self.req("/usage", "POST", {"pct": "x"}, token=self.token)[0], 400)
            self.assertEqual(self.req("/usage", "POST", {"pct": 3, "resets_at": "amanhã"}, token=self.token)[0], 400)
            # no webhook -> 409
            code, b, _ = self.req("/usage/refresh", "POST", {}, token=self.token)
            self.assertEqual(code, 409)
            # http rejected without the flag
            os.environ.pop("SUNNY_ALLOW_HTTP_HOOK", None)
            self.assertEqual(self.req("/usage/webhook", "POST", {"url": hook_url, "key": "K"}, token=self.token)[0], 400)
            os.environ["SUNNY_ALLOW_HTTP_HOOK"] = "1"
            self.assertEqual(self.req("/usage/webhook", "POST", {"header_format": "sem chave"}, token=self.token)[0], 400)
            self.assertEqual(self.req("/usage/webhook", "POST", {"header_name": "X Bad"}, token=self.token)[0], 400)
            code, b, _ = self.req("/usage/webhook", "POST", {"url": hook_url, "key": "KEY-123",
                                  "header_name": "X-Sender-Key", "header_format": "{key}"}, token=self.token)
            self.assertEqual(code, 200, b)
            self.assertTrue(b["configured"])
            # never returns secrets
            for path in ("/usage", "/state", "/"):
                _, body, _ = self.req(path, token=self.token)
                raw = body if isinstance(body, bytes) else json.dumps(body).encode()
                self.assertNotIn(b"SECRETPATH", raw)
                self.assertNotIn(b"KEY-123", raw)
            # request from the page
            code, b, _ = self.req("/usage/refresh", "POST", {"source": "teste"}, token=self.token)
            self.assertEqual(code, 202, b)
            self.assertTrue(b["usage"]["refreshing"])
            for _ in range(40):
                if got: break
                time.sleep(0.05)
            time.sleep(0.2)
            h, body = got[0]
            self.assertEqual(body, {"source": "sunny-face", "reason": "manual"})
            self.assertEqual(h.get("X-Sender-Key"), "KEY-123")
            _, ov, _ = self.req("/usage", token=self.token)
            self.assertEqual(ov["log"][-1]["status"], 200)
            self.assertTrue(ov["usage"]["refreshing"])
            # rate limit (1 every 10 min), also from the board
            code, b, _ = self.req("/usage/refresh", "POST", {}, token=self.token)
            self.assertEqual(code, 429)
            code, b, _ = self.req("/tap", "POST", {"event": "usage_refresh", "device": "Sunny-TEST", "fw": "0.5.0"}, token=self.token)
            self.assertEqual(code, 200)
            self.assertEqual(b["usage_refresh"], "rate_limited")
            # a new /usage ends the "updating" state
            code, b, _ = self.req("/usage", "POST", {"pct": 9.0}, token=self.token)
            self.assertFalse(b["usage"]["refreshing"])
            self.assertEqual(b["usage"]["resets_at"], 1795612020)  # keeps the previous one
            # after 10 min: board requests, webhook fails (401) -> refreshing clears, log keeps the status
            with self.mod.lock:
                self.mod.usage_meta["last_ok_at"] -= 700
                self.mod.usage_meta["last_attempt_at"] -= 700
            code, b, _ = self.req("/tap", "POST", {"event": "usage_refresh", "device": "Sunny-TEST", "fw": "0.5.0"}, token=self.token)
            self.assertEqual(b["usage_refresh"], "started", b)
            self.assertTrue(b["usage"]["refreshing"])
            for _ in range(40):
                if len(got) > 1: break
                time.sleep(0.05)
            time.sleep(0.2)
            _, ov, _ = self.req("/usage", token=self.token)
            self.assertEqual(ov["log"][-1]["status"], 401)
            self.assertEqual(ov["log"][-1]["source"], "placa")
            self.assertFalse(ov["usage"]["refreshing"])
            # a failure does not hold for 10 min, only 30 s
            self.assertLess(ov["next_refresh_at"] - time.time(), 31)
            # persistence
            self.mod.usage = {}; self.mod.usage_hook = {}
            self.mod.load()
            self.assertEqual(self.mod.usage["pct"], 9.0)
            self.assertTrue(self.mod.hook_configured())
            # remove
            code, b, _ = self.req("/usage/webhook", "POST", {"clear": True}, token=self.token)
            self.assertFalse(b["configured"])
        finally:
            hs.shutdown()
            os.environ.pop("SUNNY_ALLOW_HTTP_HOOK", None)

    def test_page_has_usage_card(self):
        code, body, _ = self.req("/")
        self.assertIn("Atualizar uso agora".encode(), body)

    def test_notify_flow(self):
        self.req("/notify/clear", "POST", {}, token=self.token)
        code, b, _ = self.req("/notify", "POST", {"source": "email", "title": "x"})
        self.assertEqual(code, 401)
        code, b, _ = self.req("/notify", "POST", {"source": "fax", "title": "x"}, token=self.token)
        self.assertEqual(code, 400)
        code, b, _ = self.req("/notify", "POST", {"source": "email", "title": "", "text": ""}, token=self.token)
        self.assertEqual(code, 400)
        code, b, _ = self.req("/notify", "POST", {"source": "Outlook", "title": "Nova mensagem de Ana",
                              "text": "Reunião   movida\npara 15h", "ttl_s": 1, "dedup_key": "m1"}, token=self.token)
        self.assertEqual(code, 200); id1 = b["id"]
        code, b, _ = self.req("/notify", "POST", {"source": "email", "title": "dup", "dedup_key": "m1"}, token=self.token)
        self.assertTrue(b["duplicate"]); self.assertEqual(b["id"], id1)
        code, b, _ = self.req("/notify", "POST", {"source": "teams", "title": "Leo", "text": "urgente",
                              "priority": "high"}, token=self.token)
        id2 = b["id"]
        code, st, _ = self.req("/state", token=self.token)
        self.assertEqual(st["notify"]["id"], id2)          # high priority first
        self.assertEqual(st["notify"]["pending"], 2)
        code, b, _ = self.req("/notify/ack", "POST", {"id": id2}, token=self.token)
        self.assertTrue(b["acked"]); self.assertEqual(b["notify"]["id"], id1)
        self.assertEqual(b["notify"]["source"], "email")
        self.assertEqual(b["notify"]["text"], "Reunião movida para 15h")
        self.assertEqual(b["notify"]["ttl_s"], 3)           # minimum 3 s
        code, b, _ = self.req("/notify/ack", "POST", {"id": id1, "reason": "timeout"}, token=self.token)
        code, st, _ = self.req("/state", token=self.token)
        self.assertIsNone(st["notify"])
        code, ov, _ = self.req("/notify", token=self.token)
        self.assertEqual([e["reason"] for e in ov["recent"]][-2:], ["tap", "timeout"])
        # dedup also applies after the ack
        code, b, _ = self.req("/notify", "POST", {"source": "email", "title": "dup", "dedup_key": "m1"}, token=self.token)
        self.assertTrue(b["duplicate"])
        for i in range(15):
            self.req("/notify", "POST", {"source": "generic", "title": "n%d" % i}, token=self.token)
        code, ov, _ = self.req("/notify", token=self.token)
        self.assertEqual(len(ov["pending"]), 10)
        self.req("/notify/clear", "POST", {}, token=self.token)

    def test_notify_restricted_token(self):
        code, b, _ = self.req("/notify/token", "POST", {}, token=self.token)
        self.assertEqual(code, 200); nt = b["notify_token"]
        self.assertTrue(nt.startswith("nt_"))
        code, b, _ = self.req("/notify", "POST", {"source": "email", "title": "via n8n"}, token=nt)
        self.assertEqual(code, 200)
        for path, method in (("/state", "GET"), ("/notify", "GET"), ("/notify/ack", "POST"), ("/state", "POST")):
            code, _, _ = self.req(path, method, {} if method == "POST" else None, token=nt)
            self.assertEqual(code, 401, path)
        code, b, _ = self.req("/notify/token", "POST", {"clear": True}, token=self.token)
        code, b, _ = self.req("/notify", "POST", {"source": "email", "title": "x"}, token=nt)
        self.assertEqual(code, 401)
        self.req("/notify/clear", "POST", {}, token=self.token)

    def test_weather_codes_and_endpoint(self):
        cases_wmo = [
            (0, "clear", "Sol"), (1, "partly", "Sol e nuvens"), (2, "partly", "Sol e nuvens"),
            (3, "cloudy", "Nublado"), (45, "fog", "Neblina"), (48, "fog", "Neblina"),
            (51, "drizzle", "Garoa"), (57, "drizzle", "Garoa"),
            (61, "rain", "Chuva"), (67, "rain", "Chuva"), (80, "rain", "Chuva"), (82, "rain", "Chuva"),
            (71, "snow", "Neve"), (86, "snow", "Neve"),
            (95, "storm", "Tempestade"), (96, "storm", "Tempestade"), (99, "storm", "Tempestade"),
            (999, "cloudy", "Nublado"),
        ]
        for code, cond, label in cases_wmo:
            self.assertEqual(self.mod.map_wmo(code), (cond, label), code)
        cases_owm = [
            (200, "storm", "Tempestade"), (232, "storm", "Tempestade"),
            (300, "drizzle", "Garoa"), (321, "drizzle", "Garoa"),
            (500, "rain", "Chuva"), (531, "rain", "Chuva"),
            (600, "snow", "Neve"), (622, "snow", "Neve"),
            (701, "fog", "Neblina"), (741, "fog", "Neblina"),
            (771, "storm", "Tempestade"), (781, "storm", "Tempestade"),
            (800, "clear", "Sol"), (801, "partly", "Sol e nuvens"), (802, "partly", "Sol e nuvens"),
            (803, "cloudy", "Nublado"), (804, "cloudy", "Nublado"),
            (999, "cloudy", "Nublado"),
        ]
        for code, cond, label in cases_owm:
            self.assertEqual(self.mod.map_owm(code), (cond, label), code)
        self.assertEqual(self.mod._round_c(26.5), 27)
        self.assertEqual(self.mod._round_c(26.4), 26)
        self.assertEqual(self.mod._round_c(-1.5), -2)
        self.assertEqual(self.mod._round_c(0), 0)

        saved = {k: os.environ.get(k) for k in (
            "WEATHER_LAT", "WEATHER_LON", "WEATHER_PROVIDER", "WEATHER_PLACE",
            "WEATHER_TIMEZONE", "WEATHER_CACHE_S", "OPENWEATHER_API_KEY")}

        def restore_env():
            for k, v in saved.items():
                if v is None:
                    os.environ.pop(k, None)
                else:
                    os.environ[k] = v

        calls = []

        class FakeResp:
            def __init__(self, payload, status=200):
                self._raw = payload if isinstance(payload, bytes) else json.dumps(payload).encode()
                self.status = status
            def __enter__(self):
                return self
            def __exit__(self, *a):
                return False
            def read(self, n=-1):
                return self._raw

        def fake_urlopen(req, timeout=0):
            calls.append(req.full_url)
            url = req.full_url
            if "open-meteo" in url and "weather_code=95" in url:
                pass
            payload = getattr(fake_urlopen, "payload", None)
            if payload is None:
                raise urllib.error.URLError("timed out")
            if getattr(fake_urlopen, "boom", False):
                raise urllib.error.URLError("timed out appid=super-secret-key")
            return FakeResp(payload)

        orig = self.mod._urlopen
        self.mod._urlopen = fake_urlopen
        self.mod._weather_cache = {"at": 0.0, "key": "", "body": None}
        try:
            self.assertEqual(self.req("/weather")[0], 401)
            self.assertEqual(self.req("/weather", token="wrong")[0], 401)
            code, tok, _ = self.req("/notify/token", "POST", {}, token=self.token)
            self.assertEqual(code, 200)
            self.assertEqual(self.req("/weather", token=tok["notify_token"])[0], 401)
            self.req("/notify/token", "POST", {"clear": True}, token=self.token)

            os.environ.pop("WEATHER_LAT", None)
            os.environ.pop("WEATHER_LON", None)
            os.environ["WEATHER_PROVIDER"] = "open-meteo"
            os.environ.pop("WEATHER_PLACE", None)
            os.environ.pop("OPENWEATHER_API_KEY", None)
            self.mod._weather_cache = {"at": 0.0, "key": "", "body": None}
            fake_urlopen.payload = {
                "current": {"temperature_2m": 26.4, "weather_code": 95},
                "daily": {"temperature_2m_min": [18.2], "temperature_2m_max": [29.6]},
            }
            fake_urlopen.boom = False
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 200, body)
            self.assertTrue(body["ok"])
            self.assertEqual(body["temp"], 26)
            self.assertEqual(body["temp_min"], 18)
            self.assertEqual(body["temp_max"], 30)
            self.assertEqual(body["condition"], "storm")
            self.assertEqual(body["label"], "Tempestade")
            self.assertEqual(body["place"], "Cotia")
            self.assertEqual(body["provider"], "open-meteo")
            self.assertFalse(body["cached"])
            self.assertEqual(len(calls), 1)
            self.assertIn("latitude=-23.6036", calls[0])
            self.assertIn("longitude=-46.9192", calls[0])
            self.assertIn("America", calls[0])
            self.assertNotIn("appid", calls[0])
            code, body, _ = self.req("/weather", token=self.token)
            self.assertTrue(body["cached"])
            self.assertEqual(body["condition"], "storm")
            self.assertEqual(len(calls), 1)

            self.mod._weather_cache["at"] = time.time() - 1000
            fake_urlopen.payload = {
                "current": {"temperature_2m": 0.0, "weather_code": 0},
                "daily": {"temperature_2m_min": [-1.5], "temperature_2m_max": [0.4]},
            }
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 200, body)
            self.assertEqual(body["temp"], 0)
            self.assertEqual(body["temp_min"], -2)
            self.assertEqual(body["temp_max"], 0)
            self.assertEqual(body["condition"], "clear")
            self.assertFalse(body["cached"])
            self.assertEqual(len(calls), 2)

            os.environ["WEATHER_CACHE_S"] = "0"
            os.environ["WEATHER_LAT"] = "-23.5"
            os.environ["WEATHER_PLACE"] = "Casa"
            fake_urlopen.payload = {
                "current": {"temperature_2m": 26.5, "weather_code": 2},
                "daily": {"temperature_2m_min": [None], "temperature_2m_max": []},
            }
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(body["temp"], 27)
            self.assertEqual(body["condition"], "partly")
            self.assertEqual(body["label"], "Sol e nuvens")
            self.assertIsNone(body["temp_min"])
            self.assertIsNone(body["temp_max"])
            self.assertEqual(body["place"], "Casa")
            self.assertFalse(body["cached"])
            self.assertIn("latitude=-23.5000", calls[-1])
            code, body, _ = self.req("/weather", token=self.token)
            self.assertFalse(body["cached"])
            self.assertEqual(len(calls), 4)

            fake_urlopen.boom = True
            os.environ["WEATHER_PROVIDER"] = "open-meteo"
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 502)
            self.assertFalse(body["ok"])
            self.assertEqual(body["error"], "weather_unavailable")
            self.assertNotIn("super-secret-key", json.dumps(body))

            fake_urlopen.payload = {"not": "weather"}
            fake_urlopen.boom = False
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 502)

            os.environ["WEATHER_PROVIDER"] = "nope"
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 400)
            self.assertEqual(body["error"], "weather_provider")

            os.environ["WEATHER_PROVIDER"] = "openweather"
            os.environ.pop("OPENWEATHER_API_KEY", None)
            before = len(calls)
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 503)
            self.assertEqual(body["error"], "openweather_key_missing")
            self.assertEqual(len(calls), before)

            os.environ["OPENWEATHER_API_KEY"] = "super-secret-key"
            os.environ["WEATHER_LAT"] = "-23.6036"
            os.environ["WEATHER_LON"] = "-46.9192"
            os.environ["WEATHER_PLACE"] = "Cotia"
            os.environ["WEATHER_CACHE_S"] = "600"
            self.mod._weather_cache = {"at": 0.0, "key": "", "body": None}
            fake_urlopen.payload = {
                "main": {"temp": 21.2, "temp_min": 17.5, "temp_max": 24.0},
                "weather": [{"id": 500, "main": "Rain"}],
            }
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 200, body)
            self.assertEqual(body["condition"], "rain")
            self.assertEqual(body["label"], "Chuva")
            self.assertEqual(body["temp"], 21)
            self.assertEqual(body["temp_min"], 18)
            self.assertEqual(body["temp_max"], 24)
            self.assertEqual(body["provider"], "openweather")
            self.assertIn("appid=super-secret-key", calls[-1])
            self.assertNotIn("super-secret-key", json.dumps(body))
            self.assertNotIn("super-secret-key", json.dumps(self.mod._weather_cache))
            # invalid coordinate falls back to the Cotia default
            os.environ["WEATHER_LAT"] = "abc"
            os.environ["WEATHER_CACHE_S"] = "0"
            code, body, _ = self.req("/weather", token=self.token)
            self.assertEqual(code, 200, body)
            self.assertIn("lat=-23.6036", calls[-1])
        finally:
            self.mod._urlopen = orig
            self.mod._weather_cache = {"at": 0.0, "key": "", "body": None}
            restore_env()


if __name__ == "__main__":
    unittest.main(verbosity=2)
