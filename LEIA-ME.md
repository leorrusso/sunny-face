# Sunny – rosto (placa redonda Waveshare ESP32-S3-Touch-LCD-1.28)

Este é o firmware do "rosto" da Sunny: dois olhos animados que piscam sozinhos e mudam de expressão
(parada, feliz, pensando, ouvindo, falando, dormindo, triste). Ainda não tem alto-falante, então o que
ela "falaria" aparece escrito embaixo dos olhos.


> **Neste repositório:** as prévias PNG (`preview/*.png`) e os binários de `flash/` (incluindo o firmware 0.6.0) **não estão versionados**. Gere as prévias com `firmware/tools/preview.py` e `firmware/tools/preview_notify.py`. Compile o firmware com PlatformIO (veja o README.md). O `boot_app0.bin` sai do pacote do Arduino-ESP32 na hora do flash.
Prévia de todas as expressões: `preview/todas.png` (uma imagem por expressão na mesma pasta).

## 1. Gravar na placa (sem instalar nada)

Há dois arquivos em `flash/`:

- **`sunny-rosto-<versão>-app.bin`** — só o programa, vai na posição **0x10000**. Use este para **atualizar** uma placa que já está configurada: o Wi-Fi, a URL e o token (partição NVS, 0x9000–0xE000) ficam intactos.
- **`sunny-rosto-<versão>-merged.bin`** — imagem completa (bootloader + tabela de partições + boot_app0 + programa), vai na posição **0x0**. Serve para a primeira gravação. Mesmo sem “Erase all”, esse arquivo **apaga a configuração salva**, porque a região da NVS no arquivo está preenchida com 0xFF.

**Atualizar (recomendado, se o Wi-Fi já está configurado)**

1. Ligue a placa no computador pelo cabo USB-C (precisa ser um cabo que passe dados, não só carga). Se a placa não aparecer, segure **BOOT** enquanto conecta o cabo (ou segure BOOT, aperte e solte **RESET**, depois solte o BOOT).
2. No **Chrome ou Edge do computador**, abra a página oficial da Espressif: https://espressif.github.io/esptool-js/
3. Clique em **Connect** e escolha a porta (algo como “USB Single Serial” ou “CH343”).
4. **Não marque Erase all** — isso apaga o Wi-Fi e o token.
5. Em **Flash Address** coloque `0x10000`, escolha `sunny-rosto-app.bin` e clique em **Program**.
6. Quando terminar, aperte o botão **RESET** da placa (ou tire e coloque o cabo).

**Opção com o botão “Gravar a Sunny”:** a pasta `flash/` tem `index.html` + `manifest.json` no padrão ESP Web Tools. Essa página grava **só o programa em 0x10000** (não apaga o Wi-Fi). Só funciona publicada em HTTPS (ou em localhost). Também não escolha apagar tudo.

**Primeira gravação (ou se quiser começar do zero)**

No esptool-js, Flash Address `0x0`, arquivo `sunny-rosto-merged.bin`. Depois configure o Wi-Fi de novo no portal.

**Opção por linha de comando** (para quem já tem Python):

```
pip install esptool
# atualizar, preserva Wi-Fi / URL / token:
esptool --chip esp32s3 --baud 921600 write-flash 0x10000 sunny-rosto-app.bin
# primeira gravação (apaga a NVS):
esptool --chip esp32s3 --baud 921600 write-flash 0x0 sunny-rosto-merged.bin
```

(versões antigas do esptool usam `esptool.py ... write_flash` no lugar de `write-flash`)

Se a placa não for reconhecida: segure o botão **BOOT**, aperte e solte o **RESET**, depois solte o BOOT e tente de novo.
No Windows pode ser preciso o driver do CH343 (a Waveshare indica na wiki).

## 2. Configurar o Wi-Fi (só na primeira vez)

1. Ao ligar sem Wi-Fi salvo, a tela mostra **"Wi-Fi: conecte em Sunny-XXXX"**.
2. No celular, entre na rede Wi-Fi **Sunny-XXXX** (é aberta, sem senha). A página de configuração abre sozinha;
   se não abrir, acesse `http://192.168.4.1`.
3. Toque em **Configure WiFi**, escolha a rede de casa, digite a senha dela e preencha:
   - **URL base do endpoint**: por exemplo `<SERVER_URL>` (o endereço de reserva, se houver, continua valendo). Deixe vazio para manter a URL já salva.
   - **Token**: a chave de acesso do endpoint. Deixe vazio para manter a que já está salva; escreva `-` para apagar.
4. Salve. A placa reinicia a conexão e passa a usar sua rede.

Tudo fica salvo na memória da própria placa, nada fica escrito no código.
Para mudar depois: **segure o dedo na tela por 4 segundos** e o portal Sunny-XXXX abre de novo (fica aberto até 10 minutos).

## 3. Como ela se comporta

- **Toque rápido na tela**: ela reage (~2,6 s) e avisa o servidor (`POST /tap`). Desde a 0.4.0 a reação sai na soltura do dedo (ou após 220 ms segurando parado), para não confundir com o arrasto. A cada toque a reação muda, nesta ordem: `happy`, `surprised`, `giggle`, `wink`, `hearts`, `dizzy`, `tongue`, `angry`, `yawn` (e recomeça). Segurar 4 s continua abrindo o portal (a reação não atrapalha esse gesto).
- **Sem internet ou servidor fora do ar**: volta para a cara neutra e aparece um ícone de Wi-Fi riscado no topo.
- **Sem URL configurada**: mostra "Falta a URL. Segure 4s p/ configurar".
- Ela pergunta o estado ao servidor a cada 3 segundos (`GET /state`), inclusive um objeto opcional `config` (cor, tema, relógio e reação remota). Mudanças valem no próximo poll, sem gravar a placa de novo.
- **Arrastar para o lado (esquerda ou direita)** troca o rosto pela **watchface** (relógio); arrastar de novo volta ao rosto. A troca desliza (~0,3 s). A última tela escolhida fica salva e volta depois de reiniciar. Arrasto não conta como toque (não reage, não manda `POST /tap`) e não abre o portal.
- **Arrastar para cima ou para baixo** (desde a 0.8.0), no rosto ou no relógio, abre a tela de **bolas**. O critério é o mesmo do arrasto de lado: mais de 60 px, mais vertical que horizontal, em menos de 0,9 s. Na tela de bolas, outro arrasto (qualquer direção) volta para a tela anterior. Toque ali não reage e não manda `POST /tap`. Inclinar a placa faz as bolas rolarem (acelerômetro); sacudir espalha. A hora `HH:MM` fica no centro. Detalhes na seção 11.
- **Watchface** (desde a 0.4.0): hora grande `HH:MM` (dois-pontos na cor de destaque, pulsando a cada segundo), anel dos segundos correndo suave na borda com um pontinho na ponta, 12 marcas das horas, dia e data em pt-BR (`qua, 18 nov`), olhinhos da Sunny em miniatura no topo (seguem a expressão do servidor e piscam) e ícone de Wi-Fi embaixo (cor de destaque = online, cinza = conectando, riscado = offline). Segue tema claro/escuro e cor de destaque do `config`. Sem hora do NTP ainda: `--:--` e "acertando a hora...".
  - **Recado novo** (`text` diferente do último) enquanto está no relógio ou nas bolas: o rosto aparece sozinho para mostrar a legenda inteira, por até 15 s (mínimo 4 s; volta antes se o texto sumir/expirar) e depois desliza de volta. Se o texto continuar valendo, o relógio mostra uma linha dele embaixo da data.
  - **Reação remota** (`config.reaction`) no relógio ou nas bolas: o rosto aparece, faz a reação e volta (~2,8 s).
  - **Toque duplo no relógio** (desde a 0.8.1; na 0.7.0 e 0.8.0 era um toque só) abre a previsão do tempo. Um toque sozinho no relógio não abre nada e não manda `/tap`. O segundo toque começa até 400 ms depois de soltar o primeiro, a até 60 px. Não interfere no toque do rosto, no toque duplo do uso, no ack da notificação nem no arrasto. Segurar 4 s parado continua abrindo o portal.
  - **Modo sono** (desde a 0.8.2): depois de 1 min sem toque e sem mexer a placa, o brilho cai bastante e aparece a carinha dormindo. Detalhes na seção 12.
  - Portal, "Falta a URL" e atualização OTA sempre aparecem no rosto.
  - Prévias: `preview/watch_light.png`, `preview/watch_dark.png`, `preview/watch_recado.png`, `preview/watch_offline.png` (folha: `preview/watch.png`).
- Prévia das reações: `preview/reacoes.png`. Tema escuro: `preview/todas_dark.png` e `preview/reacoes_dark.png`.
- **Anel do uso semanal** (desde a 0.5.0, só no rosto): anel fino na borda (raio 114–118) mostrando a % do uso
  semanal do Grok Bot, enchendo no sentido horário a partir do topo. Cor de destaque abaixo de 75%, âmbar
  (`#F59E0B`) de 75 a 90%, vermelho (`#EF4444`) a partir de 90%, sobre um trilho discreto. Um "8%" pequeno aparece
  embaixo (y 210; y 196 quando o relógio está ligado) só quando não há legenda. Sem dado do servidor ou offline: sem anel.
  Durante o OTA o anel de progresso ocupa o lugar.
  - **Toque duplo no rosto** (2º toque começando até 400 ms depois de soltar o 1º, a até 60 px dele) pede uma leitura
    nova: manda `POST /tap` com `"event":"usage_refresh"`. O 1º toque reage normalmente (sem atraso); o 2º não reage.
    Enquanto atualiza, o anel "respira", um cometa corre no trilho e aparece "atualizando uso..." (até o servidor
    receber o `/usage` novo, no máximo 5 min). Se o servidor recusar: "uso: tente em N min" (limite de 10 min),
    "uso: falta o webhook" ou "uso: sem resposta" por 3,5 s. Triplo toque não vira dois pedidos.
  - Arrasto, watchface, segurar 4 s e OTA não mudaram. A watchface não mostra a % (ficaria poluído).
  - Prévias: `preview/usage_ring.png` (folha), `preview/usage_ring_light.png`, `preview/usage_ring_dark.png`.

## 4. Ligação do microfone MS4030 (ainda não ativado no firmware)

O microfone vai no conector pequeno de 6 pinos (SH1.0) da placa. Os pinos livres são 15, 16, 17, 18, 21 e 33.

| Microfone | Placa |
|---|---|
| VDD | 3V3 (nunca no 5 V) |
| GND | GND |
| SCK | GPIO15 |
| WS | GPIO16 |
| SD | GPIO17 |
| L/R (se tiver) | GND |

Confira a ordem física dos fios do conector pela serigrafia ou esquema da Waveshare antes de ligar.
Sobram os GPIO 18 e 21 para os dois servos SG90 e o GPIO 33 livre. Não dá para ligar microfone, 2 servos
**e** o teclado de 6 teclas ao mesmo tempo nesses pinos (a não ser que o teclado seja USB ou I2C).
Os servos precisam de fonte 5 V separada (com o GND ligado junto), não do 3V3 da placa.

## 5. O que o servidor (VPS) precisa ter – só especificação, nada foi criado

URL base configurada na placa, por exemplo `<SERVER_URL>` (o endereço de reserva, se houver, continua valendo). Com ela a placa chama:

**`GET {base}/state`** – a cada ~3 s
- Cabeçalhos enviados: `Authorization: Bearer <token>` (se houver), `Accept: application/json`, `X-Sunny-Device: Sunny-XXXX`
- Resposta `200` com JSON (até 4 KB):

```json
{
  "expression": "happy",
  "text": "Oi Leo! Seu DAS vence dia 20.",
  "until": 1763500000,
  "config": {
    "accent": "#7C5CFF",
    "theme": "light",
    "clock": false,
    "reaction": { "name": "dizzy", "id": 1 }
  }
}
```

- `expression`: `idle`, `happy`, `thinking`, `listening`, `talking`, `sleeping`, `sad`
  (também aceita `neutro`, `feliz`, `pensando`, `ouvindo`, `falando`, `dormindo`, `triste`). Valor desconhecido vira `idle`.
- `usage` (desde o servidor de 18/11/2026; a placa usa a partir da 0.5.0):
  `{"pct": 8.2, "resets_at": 1795612020, "updated_at": 1795049923, "refreshing": false}` — `pct` é `null` se nunca
  recebeu leitura. Datas em segundos desde 1970.
- `text` (opcional): frase curta, até ~40 caracteres (o resto é cortado com "...").
- `until` (opcional): até quando vale essa expressão. Pode ser número (segundos desde 1970, aceita milissegundos)
  ou texto ISO em UTC, ex. `"2026-11-18T19:30:00Z"`. Depois disso a placa volta para `idle` sem texto.
- `config` (opcional): ajustes de aparência e reações remotas, aplicados ao vivo no próximo poll (~3 s), sem regravar a placa.
  O objeto inteiro e cada campo são opcionais. Campo omitido **mantém o último valor** (no arranque: `accent` `#7C3AED`,
  `theme` `"light"`, `clock` `false`, sem reação). Para voltar ao padrão, envie o valor padrão de propósito.
  - `accent`: cor de destaque em hex, `"#RRGGBB"` ou `"RRGGBB"` (ex.: `"#7C5CFF"`). Inválido é ignorado.
  - `theme`: `"light"` (fundo off-white, desenho atual) ou `"dark"` (fundo quase preto, traços claros).
    Também aceita `"escuro"`. Outros valores viram `light`. Comparação sem diferenciar maiúsculas.
  - `clock`: `true` ou `false` (também aceita `1`/`0`). Se `true`, mostra a hora atual em `HH:MM` bem pequena
    embaixo da tela, **só na expressão `idle` e quando não há legenda**. O relógio usa NTP (`pool.ntp.org`,
    `time.google.com`) com fuso `<-03>3` (America/Sao_Paulo, UTC−3, sem horário de verão).
  - `reaction`: objeto `{"name": "<reacao>", "id": <inteiro>}`. Quando o `id` **muda** em relação ao último
    visto, a placa toca essa reação uma vez (~2,6 s) e depois volta ao estado do servidor. O `id` é só um
    contador de disparo (não é o índice da reação). O mesmo `id` nos polls seguintes não repete. No primeiro
    estado depois de ligar, o `id` é só registrado, sem tocar (para não repetir a última no boot).
    `name` desconhecido é ignorado (o `id` mesmo assim é consumido, para não ficar tentando de novo).
    Nomes oficiais: `happy`, `surprised`, `giggle`, `wink`, `hearts`, `dizzy`, `tongue`, `angry`, `yawn`.
  - `view` (opcional, desde a 0.4.0): `"face"` ou `"watch"` (também `"relogio"`). Só vale quando o valor **muda**
    em relação ao último visto (o primeiro depois de ligar só é registrado), para não brigar com o arrasto do Leo.
    O servidor atual não manda esse campo; a placa funciona sem ele.
    Apelidos em pt-BR também valem: `feliz`, `surpresa`, `risadinha`, `piscadela`, `amor`/`coracao`/`love`,
    `tontinha`/`espiral`, `lingua`, `brava`/`puff`/`raiva`, `bocejo`.
- Qualquer resposta diferente de 200, JSON inválido ou demora acima de 2,5 s conta como falha; 2 falhas seguidas = modo offline.

**`POST {base}/tap`** – quando tocam na tela
- Mesmos cabeçalhos + `Content-Type: application/json`
- Corpo: `{"event":"tap","x":120,"y":98,"device":"Sunny-XXXX","uptime_ms":123456}`
- A resposta é ignorada.

Requisitos: HTTPS com certificado público normal (Let's Encrypt serve; a placa confere o certificado com a lista de
autoridades da Mozilla embutida). `http://` também funciona, mas só use em rede local. O servidor deve recusar
pedidos sem o token certo (401).

## 6. Para quem for mexer no código

- Projeto PlatformIO em `firmware/` (arduino-esp32 2.0.17, LovyanGFX, WiFiManager, ArduinoJson).
- Compilar: `pio run` dentro de `firmware/`. Gerar as prévias: `python3 firmware/tools/preview.py preview`.
- O desenho fica em `firmware/src/face.cpp`; `firmware/tools/preview.py` copia as mesmas medidas (se mudar um, mude o outro). A previsão está em `firmware/src/weather_view.cpp`.
- Prévia das reações de toque: `preview/reacoes.png`. Tema escuro: `preview/todas_dark.png`.
- Gesto de arrasto (0.4.0, `src/main.cpp`): rastreia início/fim do dedo (|dx| ≥ 60 px, |dx| > 1,5·|dy|, < 900 ms);
  reforço pelo registrador de gesto do CST816S (0x01: 0x03/0x04 esquerda/direita, só conta se mudou durante o
  toque e |dx| ≥ 25 px). Toque = movimento ≤ 28 px e < 800 ms. Tela escolhida salva na NVS `sunny-ui/view`.
- Watchface em `Face::drawWatch` (`src/face.cpp`), espelhada em `watch_frame` do `tools/preview.py`. A transição usa
  um segundo sprite na PSRAM (cópia do último quadro); sem PSRAM a troca é seca.
- Teste no QEMU: compilar com `-DSUNNY_QEMU` (desliga o PWM da luz de fundo, que o QEMU não emula).
- Microfone: `firmware/include/mic_placeholder.h` (só documentação e reserva de pinos).
- A lista de certificados raiz está em `firmware/data/cert/x509_crt_bundle.bin` (gerada por `firmware/tools/gen_crt_bundle.py` a partir de `cacrt_all.pem` da Espressif).

## 7. Atualização pela rede (OTA) — desde a 0.3.0

- O servidor anuncia a versão publicada dentro do `GET /state`: `"firmware": {"id": n, "version", "size", "sha256", "url"}`
  (também em `GET /firmware/latest`). A placa manda a própria versão no cabeçalho `X-Sunny-FW` em todo pedido
  (e no campo `fw` do `/tap`).
- A placa confere no primeiro estado depois de ligar, a cada 10 minutos, e na hora quando o `id` muda (botão
  **Atualizar agora** da página, ou `sunny-face --ota`). Só instala versão **maior** que a atual (a.b.c).
- Download por HTTPS com o token, gravado direto na partição livre (app0/app1, 6400K cada). Só troca a partição
  de boot se o tamanho e o SHA-256 baterem e o `Update.end()` validar a imagem. Na tela: cara "pensando",
  "Atualizando... NN%" e um anel de progresso. Depois reinicia.
- **Rollback de verdade (bootloader):** o arduino-esp32 2.0.17 já vem com `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  e o bootloader dele tem essa lógica (testado no QEMU: imagem nova sobe `PENDING_VERIFY`, reinício sem validar
  volta para a anterior e ela fica marcada como inválida). O firmware sobrescreve `verifyRollbackLater()` e só marca
  a imagem como válida depois que a tela subiu **e** um `GET /state` deu certo. Se não der em 3 min (fora do portal),
  ele mesmo pede o rollback. A versão que voltou fica marcada como ruim (não tenta de novo sozinha; o botão força).
- Status vai para `POST /firmware/status`: `downloading`, `installed`, `ok`, `failed`, `rolled_back`, `up_to_date`, `skipped`.
- **Cuidado ao gravar pelo cabo depois de um OTA:** se a placa estiver rodando da `app1`, gravar só em `0x10000`
  não muda nada (o boot continua na app1). Nesse caso grave também `flash/boot_app0.bin` em `0xE000` (zera a
  escolha de partição sem apagar Wi-Fi/token), junto com o app em `0x10000`.

**Publicar uma versão nova**

```
firmware/tools/release.sh 0.3.1                 # compila e gera flash/sunny-rosto-0.3.1-app.bin
sunny-face --publish flash/sunny-rosto-0.3.1-app.bin 0.3.1      # envia e publica (a placa pega em até 10 min)
sunny-face --publish <bin> <versão> --no-publish                # só envia; publica depois com --release <versão>
sunny-face --ota                                                # pede para a placa conferir agora
sunny-face --fw                                                 # versões, placas e último status de OTA
```

O servidor recusa binário sem o byte mágico 0xE9, maior que 6400K, ou que não contenha a string da versão.
Guarda as últimas 6 versões em `/data/firmware`.

**Deploy do servidor (Coolify, app `sunny-face`):** o `server/Dockerfile` leva o `app.py` em gzip+base64 numa linha
`RUN` (o Docker não aceita linha acima de 64 KB, por isso o gzip desde 18/11/2026). Para atualizar: gerar o Dockerfile
(`gzip -9 -n -c app.py | base64 -w0`), gravar na coluna `applications.dockerfile` do Coolify e enfileirar o deploy
(`queue_application_deployment`, force_rebuild). O volume `/data` é preservado; backups em `backup/data-before-*.tgz`.

## 8. Uso semanal (anel no rosto) — desde a 0.5.0

Servidor (todos com `Authorization: Bearer <token>`):

- `POST /usage` `{"pct": 8.2, "resets_at": "2026-11-25T10:07:00-03:00", "updated_at": <opcional>}` grava em
  `/data/usage.json`. Datas: ISO 8601 (sem fuso = Brasília) ou epoch (s ou ms). `resets_at` omitido mantém o anterior;
  `updated_at` omitido = agora. Encerra o "atualizando".
- `GET /usage` → uso, `next_refresh_at`, situação do webhook (`configured`, nome do cabeçalho e formato — **nunca**
  a URL nem a chave) e as últimas 20 chamadas ao webhook (status HTTP, tempo, origem, trecho da resposta sem segredos).
- `POST /usage/refresh` (botão **Atualizar uso agora** da página) ou `POST /tap` com `"event":"usage_refresh"` (toque
  duplo na placa) pedem uma leitura nova: o servidor faz `POST` na URL do webhook da rotina com o corpo
  `{"source":"sunny-face","reason":"manual"}` e o cabeçalho configurado (padrão `Authorization: Bearer <chave>`).
  Respostas: `202 started`, `429 rate_limited` (`retry_in` em s), `409 not_configured`.
  - Limite: depois de uma chamada que deu certo (HTTP 2xx), só outra após 10 min. Se a chamada falhar, pode tentar
    de novo em 30 s (para conseguir depurar o cabeçalho). `usage.refreshing` fica `true` até chegar um `/usage`
    novo, a chamada falhar, ou passar 5 min.
- `POST /usage/webhook` `{"url": "https://...", "key": "...", "header_name": "Authorization", "header_format": "Bearer {key}"}`
  guarda em `/data/usage_webhook.json` (só escrita; campos vazios mantêm o que já está salvo; `{"clear": true}` apaga).
  `header_format` precisa ter `{key}`. Exemplos: `X-Api-Key` + `{key}`; `Authorization` + `Bearer {key}`.
  Na página: card **Uso semanal do Grok Bot** → "Webhook da rotina" (mostra só "configurado ✓").

CLI na box: `sunny-face --usage 8.2 2026-11-25T10:07:00-03:00`, `sunny-face --usage-get`, `sunny-face --usage-refresh`.

A rotina externa (1x por dia + quando o webhook chamar) lê o uso e chama `sunny-face --usage <pct> <resets_at>`.

## 9. Notificações (Teams / e-mail / Grok Bot) — desde a 0.6.0

**Placa:** quando o `/state` traz `notify`, a tela troca (desliza) para a notificação: ícone por fonte (envelope azul
= e-mail, "T" roxo-azulado = Teams, olhinhos roxos = Grok Bot, sininho verde = aviso), nome da fonte, título em negrito
(até 2 linhas) e texto (até 3 linhas), quebrados para caber no círculo. O ícone "pula" ao chegar, o texto sobe, um halo
pulsa e o anel da borda esvazia até o fim do `ttl_s`. Prioridade `high`: anel vermelho e halo mais rápido. Bolinha
vermelha com número = mais avisos na fila. **Toque (ou arrasto) fecha**; sem toque some sozinha no fim do tempo. Os dois
mandam `POST /notify/ack` e a próxima da fila aparece. Vale por cima do rosto e do relógio; não aparece durante portal,
OTA ou "Falta a URL". Prévias: `preview/notificacoes.png`, `preview/notify_chegada.png`, `preview/notify_*.png`
(`firmware/tools/preview_notify.py`).

**Servidor** (todos com `Authorization: Bearer <token>`):
- `POST /notify` `{"source":"teams|email|grokbot|generic","title":"...","text":"...","ttl_s":20,"priority":"low|normal|high","dedup_key":"..."}`
  → `{"ok":true,"id":N,"pending":n}`. Apelidos aceitos (`outlook`, `gmail` → email). Título até 60, texto até 160
  caracteres. Fila de 10 (sai a mais antiga de menor prioridade); cada aviso espera a placa até 1 h. `dedup_key`
  repetido devolve o mesmo id (`duplicate:true`).
- `GET /state` inclui `notify` (a próxima: maior prioridade, depois a mais antiga) ou `null` — a placa já consulta a
  cada 3 s, então não há requisição extra.
- `POST /notify/ack` `{"id":N,"reason":"tap|timeout|swipe"}` → responde já com a próxima.
- `GET /notify` (fila + últimas 30 confirmadas), `GET /notify/next`, `POST /notify/clear`.
- `POST /notify/token` gera um **token restrito** que só pode fazer `POST /notify` (para o n8n; o servidor guarda só o
  hash em `/data/notify_token.json`). `{"clear":true}` apaga.

CLI: `sunny-face --notify <fonte> "<título>" ["texto"] [ttl_s] [prioridade]`, `--notify-get`, `--notify-clear`.
n8n: `n8n/README.md` e `n8n/sunny-notify-email-gmail.workflow.json`.

## 10. Previsão do tempo — desde a 0.7.0

**Gesto.** Com o relógio na tela, um **toque duplo** parado abre a previsão (desde a 0.8.1). O segundo toque começa até 400 ms depois de soltar o primeiro e a até 60 px dele; cada toque segue o critério de sempre (movimento ≤ 28 px e < 800 ms, sem ser arrasto e sem ser o segurar de 4 s). Um toque só não abre. A placa faz `GET /weather` quando o duplo completa — não consulta no poll de 3 s.

O toque no rosto continua sendo a reação (`POST /tap`), o segundo toque rápido no rosto continua pedindo o uso, o toque na notificação continua confirmando, e o arrasto horizontal continua trocando rosto e relógio. O arrasto vertical, que desde a 0.8.0 abre as bolas, com a previsão aberta só fecha a previsão — não troca de tela.

Para voltar: outro toque (o segundo de um toque duplo, dentro de 500 ms, é ignorado para a tela não piscar) ou cerca de 20 s. Arrastar fecha a previsão e **fica no relógio**. Notificação nova, portal, "Falta a URL" e OTA também fecham.

**Na tela.** Ícone simples (sol, sol e nuvens, nuvem, neblina, garoa, chuva, neve, raio), temperatura grande, rótulo em pt-BR e, quando o servidor manda, mín/máx do dia. Enquanto busca: "buscando o tempo...". Se o endpoint não existir ainda (servidor antigo), a rede falhar ou a API não responder: "sem previsão agora". O anel da borda esvazia até o fim do tempo na tela.

**Servidor.** `GET /weather` com o mesmo `Authorization: Bearer <token>` do `/state`. Busca na hora (Open-Meteo por padrão, sem chave, em Cotia: latitude `-23.6036`, longitude `-46.9192`) e cacheia cerca de 10 min. Variáveis: `WEATHER_LAT`, `WEATHER_LON`, `WEATHER_PROVIDER` (`open-meteo` ou `openweather`), `OPENWEATHER_API_KEY` (só no ambiente, nunca no git), `WEATHER_PLACE`, `WEATHER_TIMEZONE`, `WEATHER_CACHE_S`. Detalhes e o formato do JSON estão no `README.md`.

## 11. Bolas por inclinação — desde a 0.8.0

Quarta tela. O QMI8658 (acelerômetro no mesmo I2C do toque, GPIO6/GPIO7) não era inicializado até a 0.8.0. O giroscópio continua desligado. Desde a 0.8.2 o acelerômetro também fica ligado no modo sono, para a placa acordar quando é mexida (seção 12). Com a placa acordada, a gravidade das bolas só entra em cena enquanto esta tela está na frente.

**Como chegar.** No rosto ou no relógio, arraste o dedo para cima ou para baixo. A tela desliza na vertical (~0,3 s). Arrastar para o lado continua só trocando rosto e relógio. Com a previsão ou uma notificação aberta, o arrasto apenas fecha essa camada, como antes.

**Como voltar.** Qualquer arrasto na tela de bolas volta para a tela de onde você veio. Se a placa reiniciou já nas bolas, o arrasto volta para o relógio. A escolha fica na memória da placa.

**Na tela.** Sete bolas coloridas rolam dentro do círculo, batem na borda e umas nas outras, e contornam a hora no centro (`HH:MM`, dois-pontos na cor de destaque — sem hora do NTP ainda, `--:--`). Seguem o tema claro/escuro e a cor de destaque. Desde a **0.8.1** a gravidade aponta para o lado que ficou mais baixo: na 0.8.0 o eixo vertical do sensor era lido como horizontal (em pé, as bolas iam para a direita). Inclinar basta — não precisa sacudir. Sacudir ainda joga as bolas para fora. Com a luz acesa, o sensor é lido o tempo todo com esta tela na frente; quando elas param e a inclinação não muda (~1°), a física para e a imagem só é redesenhada quando o minuto (ou o piscar dos dois-pontos) muda. Uma inclinação nova acorda no mesmo quadro. Toque parado não faz nada. Segurar 4 s abre o portal. Portal, "Falta a URL" e OTA continuam aparecendo no rosto; recado novo e reação remota também trazem o rosto e depois devolvem as bolas.

## 12. Modo sono — desde a 0.8.2

Depois de **1 minuto** sem toque e sem um movimento relevante, a placa dorme em vez de ficar com a luz alta. O brilho desce num fade suave (~0,7 s) até um nível bem baixo e discreto no escuro, ainda legível, e entra a carinha dormindo: olhos fechados tranquilos, a cabeça sobe e desce numa respiração lenta (~4 s) e um `zZz` sobe devagar. O fundo é quase preto, para o quarto não clarear. A carinha é redesenhada a cerca de 10 quadros por segundo; o toque, o acelerômetro, a consulta ao servidor e o OTA não esperam esse quadro.

Para mudar o prazo, altere `BACKLIGHT_IDLE_MS` no topo de `firmware/src/main.cpp` (hoje `60000`). O brilho dormindo é `BL_SLEEP` (hoje `18`, numa escala em que acordada é `200`). Se `BL_SLEEP` for `0`, a luz apaga de vez e o desenho para — a imagem fica congelada até alguém acordar.

A luz usa o PWM que a placa já tinha (pino 2). Continuam funcionando o relógio (o NTP não para; ao acordar, a hora já está certa), a consulta ao servidor a cada 3 s e o OTA. Ao acordar, o brilho volta suave para 200 e reaparece a tela que estava: rosto, relógio ou bolas. O modo sono não troca a expressão que o servidor mandou. A expressão `sleeping` / "dormindo" do `/state` continua sendo a de sempre (olhos baixos e `zZ` na cor de destaque, no tema claro ou escuro).

**O que acorda** (e, se a placa já estava acordada, o que reinicia o minuto):

- **Toque.** O dedo que acorda não faz mais nada: não reage, não manda `/tap`, não abre a previsão, não confirma notificação e não vale como arrasto. Solte e toque outra vez para a ação. O segurar de 4 s que abre o portal é nesse toque seguinte.
- **Notificação nova** chegando no `GET /state` (`notify`). Reinicia o minuto mesmo acordada, para dar tempo de ler o aviso.
- **Pegar ou mexer a placa.** O acelerômetro QMI8658 fica ligado (o giroscópio continua desligado). Uma leitura a cada 120 ms. A pose em que a placa está parada é a referência. Conta como movimento cerca de 14° fora dessa pose, em duas leituras seguidas, ou um tranco de 0,5 g numa leitura só. Com a placa quieta na mesa a variação fica em torno de 3° e ela não acorda sozinha. Uma pegada lenta também conta: os graus vão somando até passar dos 14°. Se a pose nova já passou disso e você fica parado cerca de 0,6 s, ela vira a referência — senão a placa nunca dormiria na mão. Um desvio menor, deixado parado uns 8 s, também vira referência, para empurrõezinhos não acabarem acordando sozinhos. Um deslize bem devagar, sem inclinar e sem tranco, pode não contar: o acelerômetro não vê velocidade constante.

O sensor ligado o tempo todo gasta dezenas de µA. O LED no brilho baixo gasta bem menos do que nos 200. Por isso a 0.8.2 não desliga o acelerômetro ao dormir: o que se economizaria é pouco, e a placa deixaria de perceber que foi pega. Na tela de bolas a leitura da gravidade continua sendo a de sempre (a cada quadro, acordada); o sono só reaproveita essa amostra, para não atrapalhar o "sacudir espalha". Sacudir dormindo só acorda e não espalha as bolas — a física está pausada. Sem o chip na placa, toque e notificação continuam acordando; mexer não faz nada.

Portal, "Falta a URL" e OTA não entram no modo sono: ficam no brilho normal. Toque, arrasto, toque duplo, previsão, bolas e notificações se comportam como na 0.8.1 enquanto a placa está acordada.
