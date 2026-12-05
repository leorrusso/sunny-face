# Testes do protótipo de notificações (19/11/2026, BRT)
- server/test_app.py: 17 testes OK (inclui fluxo /notify, ack, dedup, fila de 10, token restrito).
- Local (python3 app.py, porta 18099, token de teste): sem token 401; POST email 200 id 1; repetido -> duplicate; teams high
  vem primeiro em /state; ack 2 devolve a próxima (id 1); ack 1 -> notify null; source inválido 400.
- Deploy do servidor: /health ok; /notify sem token 401; webhook do uso continua configurado; POST /notify de teste aparece em /state.
- OTA 0.5.0 -> 0.6.0: downloading -> installed -> ok.
- POST /notify (grokbot, ttl 10 s) -> a placa confirmou com ack "timeout" cerca de 14 s depois (pegou no poll e mostrou 10 s).
- Workflow n8n de e-mail criado para teste. O gatilho do Gmail exigiu permissão de leitura (scope); reconecte a credencial com leitura e confirme com um e-mail na caixa principal.
