# n8n → rosto da Sunny (notificações)

Importe `sunny-notify-email-gmail.workflow.json` no seu n8n, associe uma credencial de e-mail (Gmail ou equivalente) e aponte o nó HTTP para o seu servidor. Tokens e URLs não entram no repositório: use os placeholders e o token restrito gerado pelo próprio servidor.

## Workflow

O JSON de exemplo contém:

- **Gmail Trigger** (ou outro gatilho de e-mail): consulta a caixa, por exemplo `category:primary -from:me`.
- **Code**: monta `{source:"email", title:<remetente>, text:<assunto>, ttl_s:25, priority:"high" se IMPORTANT/STARRED, dedup_key:"gmail:<id>"}`.
- **HTTP Request** `POST <SERVER_URL>/notify` com `Authorization: Bearer <NOTIFY_TOKEN>` (3 tentativas; erro não derruba o fluxo).

No arquivo o header HTTP usa o placeholder `<NOTIFY_TOKEN>` (troque pelo token restrito de `POST /notify/token`). O token restrito só cria notificação (não lê estado, não mexe em firmware). Gerar/trocar (invalida o anterior): `POST /notify/token` com o token principal; apagar: `{"clear":true}`.

Se o gatilho do Gmail falhar com *insufficient authentication scopes*, reconecte a credencial com permissão de leitura e teste de novo.

## Exemplo de nó HTTP Request (qualquer outro fluxo: Teams, Grok Bot, alertas)
```
Method: POST
URL: <SERVER_URL>/notify
Headers: Authorization = Bearer <NOTIFY_TOKEN>
Body (JSON):
{
  "source": "teams",            // teams | email | grokbot | generic
  "title": "{{ $json.from }}",  // até 60 caracteres
  "text": "{{ $json.preview }}",// até 160 caracteres (a tela mostra ~3 linhas)
  "ttl_s": 20,                  // tempo na tela (3–600)
  "priority": "normal",         // low | normal | high (high = anel vermelho, vem antes na fila)
  "dedup_key": "{{ $json.id }}" // opcional: evita repetir o mesmo aviso
}
```
Teste por curl (simulando o n8n):
```
curl -X POST <SERVER_URL>/notify -H "Authorization: Bearer <TOKEN>" \
  -H "Content-Type: application/json" \
  -d '{"source":"email","title":"Loja Exemplo","text":"Pedido confirmado","ttl_s":20}'
```
Na box: `sunny-face --notify email "Loja Exemplo" "Pedido confirmado" 20`.

## Desligar

No n8n, desative o workflow importado (ou `POST /api/v1/workflows/<WORKFLOW_ID>/deactivate`). Para cortar só o acesso: `POST /notify/token {"clear":true}`.
