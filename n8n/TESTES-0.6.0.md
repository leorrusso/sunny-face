# Testes do protótipo de notificações (19/11/2026, BRT)
- server/test_app.py: 17 testes OK (inclui fluxo /notify, ack, dedup, fila de 10, token restrito).
- Local (python3 app.py, porta 18099, token de teste): sem token 401; POST email 200 id 1; repetido -> duplicate; teams high
  vem primeiro em /state; ack 2 devolve a próxima (id 1); ack 1 -> notify null; source inválido 400.
- 12:06 deploy Coolify (deployment q17xsg88iym3y1px4b4rkieq) finished; /health ok; /notify sem token 401; webhook do uso
  continua configurado; POST /notify de teste aparece em /state.
- 12:08 OTA 0.5.0 -> 0.6.0: downloading -> installed -> ok (Sunny-58DE em app0, fw 0.6.0).
- 12:08:38 POST /notify (grokbot, ttl 10 s) -> placa confirmou com ack "timeout" 14 s depois (pegou no poll e mostrou 10 s).
- 12:09 workflow n8n LW6YCccvzEkkVxJl criado+ativado; Gmail Trigger: "insufficient authentication scopes"; desativado 12:11.
