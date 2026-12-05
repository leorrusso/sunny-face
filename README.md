# Sunny – rosto (ESP32-S3)

## English

Sunny's face is firmware for a [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28) board, plus a small Python state/notification server and an n8n example workflow. The round 1.28" display shows expressions, a watch face, tilt-controlled balls, a weekly Grok Bot usage ring, and notifications (email, Teams, or Grok Bot). The board polls the server, receives firmware over OTA, and acknowledges alerts with a tap.

Wi-Fi, the server URL, and access tokens stay in the board's NVS (captive portal), not in this repository. For local experiments you can copy [`firmware/include/config.example.h`](firmware/include/config.example.h) to `firmware/include/config.h`; that file is gitignored. GitHub Actions can compile and publish an OTA when repository secrets are set; without them the workflow only builds.

The detailed manual is in Portuguese in [`LEIA-ME.md`](LEIA-ME.md). The rest of this README is also in Portuguese. Licensed under the MIT License (see [`LICENSE`](LICENSE)).

## Português

Firmware, servidor e integração n8n do **rosto da Sunny**: uma placa [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28) (tela redonda 1,28", toque, acelerômetro, Wi-Fi) que mostra expressões, um relógio, bolas que rolam com a inclinação, o anel de uso semanal do Grok Bot e notificações de e-mail, Teams ou do próprio Grokbot.

O servidor é um app Flask-less em Python (só biblioteca padrão, `http.server`), pensado para rodar em um container (Docker, Coolify ou equivalente). A placa consulta o estado pela rede, recebe firmware novo por OTA e confirma avisos com um toque.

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

Toque no relógio ──GET /weather──► servidor (Open-Meteo, cache ~10 min)
```

1. Um workflow n8n (ou um `curl` / o CLI `sunny-face --notify`) faz `POST /notify` no servidor.
2. O servidor guarda o aviso numa fila (até 10 itens, com prioridade e `dedup_key`).
3. A placa consulta `GET /state` a cada 3 s; se houver `notify`, abre a tela (ícone + título + texto, anel do tempo).
4. Toque (ou o fim do `ttl_s`) manda `POST /notify/ack` e a próxima da fila aparece.

**Gesto da previsão (0.8.1):** um **toque duplo** parado no **relógio** abre a tela do tempo. Um toque só no relógio não abre mais (desde a 0.7.0 um toque bastava; ele se misturava com outros gestos). O segundo toque começa até 400 ms depois de soltar o primeiro e a até 60 px dele — o mesmo critério do toque duplo do uso no rosto. Não manda `POST /tap` e não reage. O toque no rosto (reação), o toque duplo no rosto (atualizar o uso), o toque na notificação (ack) e o arrasto horizontal (troca rosto/relógio) continuam iguais. Outro toque, depois de meio segundo, ou cerca de 20 s, volta ao relógio. Arrastar com o tempo na tela só fecha a previsão e fica no relógio — não abre as bolas. É preciso arrastar de novo, na vertical, para chegar nelas.

**Gesto das bolas (0.8.0):** com o **rosto** ou o **relógio** na tela, um arrasto **vertical** (para cima ou para baixo) abre a quarta tela. O critério é o mesmo do arrasto horizontal: mais de 60 px, mais vertical do que horizontal, em menos de 0,9 s. O arrasto horizontal **continua só alternando** rosto e relógio, nos dois sentidos. Na tela de bolas, outro arrasto — horizontal ou vertical — volta para a tela de onde você veio (depois de reiniciar em cima das bolas, volta para o relógio). Esse arrasto não conta como toque: não reage e não manda `POST /tap`.

Na tela, umas bolas coloridas rolam dentro do círculo conforme a inclinação da placa (acelerômetro QMI8658, que até a 0.7.0 não era ligado). A hora `HH:MM` fica no meio, no mesmo estilo do relógio (dois-pontos na cor de destaque). Desde a **0.8.1** inclinar a placa — sem sacudir — faz as bolas deslizarem para o lado que ficou mais baixo; a gravidade da 0.8.0 estava girada 90° (em pé, as bolas iam para a direita). Sacudir ainda espalha. Com a luz acesa, o acelerômetro é lido o tempo todo nesta tela; quando as bolas já assentaram a física para, e qualquer mudança de inclinação (~1°) acorda no mesmo quadro. Toque nessa tela não faz nada. Segurar 4 s ainda abre o portal. A última tela, inclusive as bolas, fica salva e volta depois de reiniciar. Recado novo ou reação remota ainda trazem o rosto por cima e depois devolvem as bolas.

**Modo sono (0.8.2):** depois de **1 minuto** sem toque e sem um movimento relevante da placa, o brilho desce com um fade suave (~0,7 s) para um nível bem baixo (`BL_SLEEP`, hoje 18 de 255; `BACKLIGHT_IDLE_MS` e `BL_SLEEP` ficam no topo de `firmware/src/main.cpp`) e aparece a carinha dormindo: olhos fechados, respiração lenta e um `zZz` discreto, num fundo quase preto para não iluminar o quarto. O relógio via NTP, o `GET /state` a cada 3 s e o OTA continuam. A carinha dormindo é redesenhada a cerca de 10 fps. Se `BL_SLEEP` for `0`, a luz apaga de vez e o desenho para, como opção.

Acorda, voltando ao brilho 200 e à tela que estava (rosto, relógio ou bolas), com:

- **Toque.** O contato que acorda não reage, não manda `POST /tap`, não abre a previsão, não confirma notificação e não conta como arrasto. Solte e toque de novo para a ação. Segurar 4 s continua abrindo o portal — no toque seguinte, não nesse.
- **Notificação nova** (`notify` no `/state`). Também reinicia o minuto se a placa já estava acordada, para dar tempo de ler.
- **Pegar ou mexer a placa.** O giroscópio segue desligado. O acelerômetro fica ligado o tempo todo (dezenas de µA, uma leitura a cada 120 ms — pouco perto do LED). A pose parada é a referência: cerca de 14° fora dela, em duas leituras, ou um tranco de 0,5 g, contam. O ruído com a placa quieta na mesa fica em torno de 3° e não acorda. Uma pegada lenta também conta, porque a inclinação vai somando até passar dos 14°. Uma pose que já passou disso e fica parada cerca de 0,6 s vira a nova referência (senão a placa não dormiria na mão). Um desvio menor, parado uns 8 s, também vira referência, para um empurrãozinho de cada vez não acabar acordando sozinho. Um deslize em velocidade constante, sem inclinar e sem tranco, pode não contar: acelerômetro não mede velocidade. Sem o QMI8658, toque e notificação continuam acordando. Sacudir dormindo só acorda; as bolas espalham com a placa acordada.

A expressão `sleeping` que o servidor manda (olhos baixos e `zZ` na cor de destaque, no tema normal) não é essa carinha: o modo sono não troca a expressão salva. Portal, "Falta a URL" e OTA ficam no brilho normal.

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
| `GET` | `/weather` | Previsão sob demanda (cache curto; a placa pede ao abrir a tela) |

Na box, o helper `sunny-face` fala com esses mesmos endpoints (`--publish`, `--ota`, `--notify`, `--get`, `--usage`, …), lendo `SUNNY_FACE_URL` e `SUNNY_FACE_TOKEN` do ambiente.

### Previsão (`GET /weather`)

Mesma autenticação do `GET /state` (o token restrito do `/notify` **não** serve). A placa chama ao tocar no relógio; o servidor busca na hora e guarda a resposta por `WEATHER_CACHE_S` (padrão 600 s, 10 min) para não martelar a API. Não há polling nem workflow n8n.

| Variável | Padrão | Função |
| --- | --- | --- |
| `WEATHER_LAT` | `-23.6036` | Latitude (Cotia, SP) |
| `WEATHER_LON` | `-46.9192` | Longitude (Cotia, SP) |
| `WEATHER_PROVIDER` | `open-meteo` | `open-meteo` (sem chave) ou `openweather` |
| `OPENWEATHER_API_KEY` | vazio | Só se o provedor for `openweather`. Nunca no git |
| `WEATHER_PLACE` | `Cotia` | Nome curto devolvido no JSON |
| `WEATHER_TIMEZONE` | `America/Sao_Paulo` | Dia local do Open-Meteo (mín/máx) |
| `WEATHER_CACHE_S` | `600` | Cache em memória, 0–3600 s. `0` desliga |

A resposta (exemplo) é pequena, para a placa:

```json
{"ok":true,"temp":26,"temp_min":18,"temp_max":30,"condition":"storm","label":"Tempestade","place":"Cotia","provider":"open-meteo","cached":false}
```

`condition` é um destes: `clear` (Sol), `partly` (Sol e nuvens), `cloudy` (Nublado), `fog` (Neblina), `drizzle` (Garoa), `rain` (Chuva), `snow` (Neve), `storm` (Tempestade). Códigos WMO do Open-Meteo e ids do OpenWeather são mapeados para esse conjunto. No Open-Meteo, mín/máx são os do dia; no OpenWeather vêm de `main.temp_min` / `temp_max` do tempo atual. Se a chave do OpenWeather faltar, a resposta é `503` com `error: openweather_key_missing`. Provedor desconhecido: `400`. API fora: `502` com `error: weather_unavailable` — a placa mostra "sem previsão agora" (também enquanto o servidor no ar ainda não tiver este endpoint).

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

A versão é `-DSUNNY_FW_VERSION` em `firmware/platformio.ini` (hoje `0.8.2`), com fallback em `firmware/VERSION`.

### OTA (recomendado, se a placa já tem Wi-Fi)

Com o helper, depois de compilar:

```bash
sunny-face --publish firmware/.pio/build/sunny-face/firmware.bin 0.8.2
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
- **0.7.0** — terceira tela: previsão do tempo. Toque no relógio pede `GET /weather` (Open-Meteo em Cotia, cache de 10 min). O servidor precisa ser redeployado para o endpoint existir; até lá a placa mostra "sem previsão agora".
- **0.8.0** — quarta tela: bolas que rolam com a inclinação (QMI8658). Arrasto vertical a partir do rosto ou do relógio; outro arrasto volta. O arrasto horizontal entre rosto e relógio não muda.
- **0.8.1** — eixos do QMI8658 alinhados à tela (a 0.8.0 mandava a gravidade 90° para o lado) e a inclinação acorda as bolas na hora. No relógio, a previsão abre com toque duplo; um toque só não abre mais.
- **0.8.2** — modo sono depois de 1 min sem toque e sem movimento relevante: brilho bem baixo (fade suave) e carinha dormindo (olhos fechados, respiração lenta, `zZz`). Acorda com toque (esse toque não dispara ação), notificação nova ou ao mexer a placa, de volta ao brilho 200 e à tela de antes. NTP, poll e OTA seguem. `BL_SLEEP = 0` apaga de vez.

## Pendências

- Confirmar o disparo real **e-mail → n8n → /notify → placa**.
- Credencial de **Microsoft Teams** no n8n, se quiser avisos do Teams.
- Bateria LiPo, solda do microfone MS4030, servos SG90 (opcional, corpo).
- Câmera OV2640 (opcional, para o corpo) ainda não integrada.

## Licença e origem

Código deste repositório sob a [licença MIT](LICENSE), Copyright (c) 2026 Leonardo Russo. O firmware usa LovyanGFX, WiFiManager e ArduinoJson; o gerador de certificados é o utilitário da Espressif (Apache 2.0).
