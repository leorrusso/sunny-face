# n8n → rosto da Sunny (notificações)

## O que já existia no n8n (19/11/2026)
Credenciais (só nomes): **Gmail account** (gmailOAuth2), **Microsoft Outlook account** (microsoftOutlookOAuth2Api),
OpenAI, Postgres, Inter, Asaas, Supabase, Notion, Firefly, webhooks com header auth.
**Não existe credencial de Microsoft Teams** — Teams fica para depois (precisa de uma credencial nova, que não foi criada).
A credencial do Outlook é usada pelos fluxos de NFS-e/IPTU para *enviar*; a caixa sophon.solutions foi para a Hostinger
em 17/11, então um gatilho no Outlook provavelmente não receberia nada. Por isso o teste usa o **Gmail**.

## Situação em 19/11/2026 (BRT)

Workflow criado e, no começo, o gatilho do Gmail falhou com
**"Request had insufficient authentication scopes"** (a credencial "Gmail account"
existente não tinha permissão de leitura). O fluxo foi desativado e a credencial
não foi alterada. Em seguida o Leo reconectou o Gmail no n8n com permissão de
leitura. Pendente: confirmar o disparo real (e-mail na aba Principal → placa).

**Não existe credencial de Microsoft Teams** no n8n — fica para depois.

## Workflow (inativo)
`sunny-notify-email-gmail.workflow.json` (id no n8n: ver `workflow_id.txt`)
- **Gmail Trigger** (credencial existente "Gmail account"), a cada minuto, só Caixa de entrada / Principal
  (`category:primary -from:me`).
- **Code**: monta `{source:"email", title:<remetente>, text:<assunto>, ttl_s:25, priority:"high" se IMPORTANT/STARRED,
  dedup_key:"gmail:<id>"}`.
- **HTTP Request** `POST <SERVER_URL>/notify` com `Authorization: Bearer <token restrito>`
  (3 tentativas; erro não derruba o fluxo).

No arquivo o header HTTP usa o placeholder `<NOTIFY_TOKEN>` (troque pelo token restrito de `POST /notify/token`). O token restrito só cria notificação (não lê estado, não mexe em
firmware). Gerar/trocar (invalida o anterior): `POST /notify/token` com o token principal; apagar: `{"clear":true}`.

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
  -d '{"source":"email","title":"Carleone Peças","text":"Pedido confirmado","ttl_s":20}'
```
Na box: `sunny-face --notify email "Carleone Peças" "Pedido confirmado" 20`.

## Desligar
n8n → workflow "Sunny rosto: e-mail (Gmail) → notificação na placa" → Inactive
(ou `POST /api/v1/workflows/<id>/deactivate`). Para cortar só o acesso: `POST /notify/token {"clear":true}`.
