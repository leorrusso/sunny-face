# Notification prototype tests (2026-11-19, BRT)

- server/test_app.py: 17 tests OK (includes the /notify flow, ack, dedup, queue of 10, restricted token).
- Local (python3 app.py, port 18099, test token): no token 401; POST email 200 id 1; repeated -> duplicate; teams high
  comes first in /state; ack 2 returns the next one (id 1); ack 1 -> notify null; invalid source 400.
- Server deploy: /health ok; /notify without token 401; usage webhook still configured; test POST /notify shows up in /state.
- OTA 0.5.0 -> 0.6.0: downloading -> installed -> ok.
- POST /notify (grokbot, ttl 10 s) -> the board acknowledged with ack "timeout" about 14 s later (picked it up on the poll and showed it for 10 s).
- n8n email workflow created for testing. The Gmail trigger required read permission (scope); reconnect the credential with read access and confirm with an email in the main inbox.
