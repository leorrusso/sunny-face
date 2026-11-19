# Sunny – rosto (ESP32-S3)

Firmware, servidor e integração n8n do **rosto da Sunny**: uma placa [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28) (tela redonda 1,28", toque, Wi-Fi) que mostra expressões, um relógio, o anel de uso semanal do Grok Bot e notificações de e-mail, Teams ou do próprio Grokbot.

O servidor é um app Flask-less em Python (só biblioteca padrão, `http.server`) rodando no Coolify. A placa consulta o estado pela rede, recebe firmware novo por OTA e confirma avisos com um toque.

O manual detalhado está em [`LEIA-ME.md`](LEIA-ME.md). Este README resume o projeto, a arquitetura, como compilar e como testar — **sem senhas, tokens ou URLs secretas**.

## Arquitetura

```
Gmail / Teams / Grokbot
        │
        ▼
      n8n  ──POST /notify──►  servidor (fila)
                                │
                     GET /state (a cada 3 s)
                                │
                                ▼
                     ESP32-S3 (tela de notificação)
                                │
                     toque / timeout / swipe
                                ▼
                           POST /notify/ack
```

1. Um workflow n8n (ou um `curl` / o CLI `sunny-face --notify`) faz `POST /notify` no servidor.
2. O servidor guarda o aviso numa fila (até 10 itens, com prioridade e `dedup_key`).
3. A placa consulta `GET /state` a cada 3 s; se houver `notify`, abre a tela (ícone + título + texto, anel do tempo).
4. Toque (ou o fim do `ttl_s`) manda `POST /notify/ack` e a próxima da fila aparece.

Wi-Fi, URL do servidor e token **não ficam no código**. A placa abre um portal cativo (`Sunny-XXXX`, `http://192.168.4.1`) na primeira vez. Veja o modelo em [`firmware/include/config.example.h`](firmware/include/config.example.h) — o `config.h` real está no `.gitignore`.

## Pastas

| Caminho | Conteúdo |
| --- | --- |
| `firmware/` | PlatformIO (env `sunny-face`), fontes, `tools/` (`release.sh`, `preview_notify.py`, `preview.py`, `gen_crt_bundle.py`) |
| `server/` | `app.py`, testes, `Dockerfile` |
| `n8n/` | Workflow Gmail → `/notify`, README e registro de testes 0.6.0 |
| `.github/workflows/firmware-ota.yml` | CI: compila e, se houver secrets, publica + OTA |

**Não versionado** (veja `.gitignore`): `flash/` e qualquer `*.bin` (incluindo o firmware 0.6.0), `backup/`, `.env`, `.secrets`, `firmware/.pio/`, as prévias PNG em `preview/` (gere com `firmware/tools/preview.py` e `firmware/tools/preview_notify.py`). O bundle `firmware/data/cert/x509_crt_bundle.bin` também é gerado na hora da compilação.

## Endpoints do servidor

Todos autenticados com `Authorization: Bearer <TOKEN>`, salvo `/health` (aberto). A URL base é o valor configurado na placa / nos secrets (`<SERVER_URL>`).

| Método | Caminho | Função |
| --- | --- | --- |
| `GET` | `/health` | Saúde do processo |
| `GET`/`POST` | `/state` | Estado do rosto (expressão, texto, uso, `notify`, firmware) |
| `POST` | `/tap` | Toque da placa; `event=usage_refresh` no toque duplo |
| `POST` | `/notify` | Enfileira um aviso (`source`, `title`, `text`, `ttl_s`, `priority`, `dedup_key`) |
| `GET` | `/notify` | Fila + últimas confirmações |
| `POST` | `/notify/ack` | Confirma (`id`, `reason`: `tap` \| `timeout` \| `swipe`) |
| `POST` | `/notify/clear` | Limpa a fila |
| `POST` | `/notify/token` | Gera (ou `{"clear":true}` apaga) um **token restrito** que só cria aviso — use no n8n |
| `GET` | `/firmware` | Versões, publicada, placas |
| `POST` | `/firmware/upload?version=a.b.c&publish=1&sha256=...` | Envia o `.bin` da app (corpo `octet-stream`) |
| `POST` | `/firmware/publish` | Publica uma versão já enviada |
| `POST` | `/ota` | Pede para a placa conferir o firmware agora |
| `GET`/`POST` | `/usage`, `/usage/refresh` | Anel de uso semanal |

Na box, o helper `sunny-face` fala com esses mesmos endpoints (`--publish`, `--ota`, `--notify`, `--get`, `--usage`, …), lendo `SUNNY_FACE_URL` e `SUNNY_FACE_TOKEN` do ambiente.

## Como compilar e gravar

Requisitos: Python 3, [PlatformIO](https://platformio.org/) (`pip install platformio cryptography`).

```bash
# bundle de CAs (o .bin não entra no git)
python firmware/tools/gen_crt_bundle.py -i firmware/tools/cacrt_all.pem
mkdir -p firmware/data/cert
mv x509_crt_bundle firmware/data/cert/x509_crt_bundle.bin

cd firmware
pio run
# binário da app: .pio/build/sunny-face/firmware.bin
```

A versão é `-DSUNNY_FW_VERSION` em `firmware/platformio.ini` (hoje `0.6.0`), com fallback em `firmware/VERSION`.

### OTA (recomendado, se a placa já tem Wi-Fi)

Com o helper, depois de compilar:

```bash
sunny-face --publish firmware/.pio/build/sunny-face/firmware.bin 0.6.0
sunny-face --ota
```

`--publish` só aceita um app ESP32 (byte mágico `0xE9`) que contenha a string da versão. A placa pega a versão publicada no próximo poll (ou imediatamente após `--ota`).

### Flash por cabo

Atualizar (preserva Wi-Fi / URL / token na NVS):

```bash
# app em 0x10000; boot_app0.bin em 0xE000 (vem do pacote Arduino-ESP32)
esptool --chip esp32s3 --baud 921600 write-flash \
  0xE000 boot_app0.bin \
  0x10000 firmware/.pio/build/sunny-face/firmware.bin
```

O `boot_app0.bin` fica em `~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin` depois do primeiro `pio run`. O script `firmware/tools/release.sh <a.b.c>` troca a versão, compila e monta também a imagem *merged* (primeira gravação em `0x0`, que apaga a NVS). Sem os bins no git, gere-os localmente antes de usar o esptool-js ou o `release.sh`.

## Como testar uma notificação

Substitua os placeholders. O token restrito (`POST /notify/token`) só cria aviso; o token principal vale para tudo.

```bash
curl -X POST <SERVER_URL>/notify \
  -H "Authorization: Bearer <NOTIFY_TOKEN>" \
  -H "Content-Type: application/json" \
  -d '{"source":"email","title":"Teste","text":"Olá da fila","ttl_s":20}'
```

A placa deve mostrar o aviso em até 3 s. Um toque fecha e manda o ack. Testes do servidor (sem placa): `python3 -m unittest server/test_app.py` (um caso que usa `flash/*.bin` é pulado se o arquivo não existir).

O workflow n8n está em `n8n/sunny-notify-email-gmail.workflow.json` (credencial só pelo nome `Gmail account`; URL `<SERVER_URL>/notify`; header `Authorization: Bearer <NOTIFY_TOKEN>`). Importe no n8n, preencha os placeholders e ative. Detalhes em `n8n/README.md`.

## GitHub Actions (firmware → OTA)

O workflow [`.github/workflows/firmware-ota.yml`](.github/workflows/firmware-ota.yml) roda em **push na `main` que altere `firmware/**`** e também por **workflow_dispatch**.

1. Gera o bundle de certificados, compila com PlatformIO e anexa `sunny-rosto-<versão>-app.bin` como artifact.
2. **Se** os secrets `SUNNY_FACE_URL` e `SUNNY_FACE_TOKEN` existirem, consulta `GET /firmware`. Só então faz o mesmo que `sunny-face --publish` + `--ota` (`POST /firmware/upload?version=…&publish=1&sha256=…` e `POST /ota`), e **somente se aquela versão ainda não existir** no servidor.
3. **Sem os secrets**, o job só compila e termina com sucesso — não falha.

Os secrets **não são criados por este repositório**. Cadastre você mesmo em **Settings → Secrets and variables → Actions**:

- **Secret** `SUNNY_FACE_URL` — URL base do servidor, sem barra no final (o mesmo valor de `<SERVER_URL>`).
- **Secret** `SUNNY_FACE_TOKEN` — token principal do servidor (o de publicação/OTA, não o restrito do `/notify`).

### Como desligar o auto-OTA

- Crie a **variable** de repositório `AUTO_OTA` com o valor `false`. Nos pushes, o workflow continua compilando e anexando o artifact, mas não publica nem dispara OTA.
- Ou use só o **workflow_dispatch** (Actions → Firmware OTA → Run workflow) e deixe `publish_ota` desmarcado para só compilar. Marque `publish_ota` quando quiser publicar na mão (ainda exige os dois secrets e uma versão nova).

## Etapas concluídas

- **0.3.x** — OTA com rollback do bootloader, upload/publicação no servidor.
- **0.4.0** — watchface (relógio), troca por gesto de arrastar.
- **0.5.0** — anel de uso semanal no rosto, toque duplo → refresh via webhook da rotina.
- **0.6.0** (19/11/2026, America/Sao_Paulo) — tela de notificações, endpoints `/notify`, firmware gravado na placa por OTA, servidor com `/notify` redeployado no Coolify.
- Reconexão do Gmail no n8n **com permissão de leitura**, feita pelo Leo.

## Pendências

- Confirmar o disparo real **Gmail → n8n → /notify → placa** (e-mail de teste na aba Principal).
- Credencial do **Microsoft Teams** ainda não existe no n8n.
- Bateria LiPo, solda do microfone MS4030, servos SG90 quando chegarem.
- Câmera OV2640: disputa em aberto no AliExpress.

## Licença e origem

Projeto pessoal do Leonardo Russo. O firmware usa LovyanGFX, WiFiManager e ArduinoJson; o gerador de certificados é o utilitário da Espressif (Apache 2.0).
