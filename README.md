# ESP32 IR Remote V2

Controle remoto infravermelho para um projetor doméstico. O celular fala com um
**ESP32-C3 SuperMini** por **Bluetooth LE**, e o ESP32 transmite o código NEC pelo LED IR.

```
Celular (PWA, Web Bluetooth) ──BLE──▶ ESP32-C3 ──GPIO 4──▶ LED IR ──▶ Projetor
```

- O controle não usa Wi-Fi, roteador, servidor nem internet. O Wi-Fi do ESP32 fica **desligado**.
- A interface é uma PWA estática em `docs/`, publicada pelo GitHub Pages. O GitHub Pages
  só entrega os arquivos por HTTPS; depois do primeiro carregamento ela funciona offline.
- O Wi-Fi só é ligado em **modo de manutenção** (logs, diagnóstico e OTA), que você ativa pela PWA.

> A V1 dizia "ESP32-S3". O hardware real é um **ESP32-C3 SuperMini** (RISC-V, núcleo único).

## Hardware

| Item | Valor |
|---|---|
| Placa | ESP32-C3 SuperMini, alimentada por USB |
| LED IR | GPIO 4 → resistor de 220 Ω → LED (sem transistor nesta revisão) |
| Botão BOOT | GPIO 9; o firmware só o lê depois do boot |

Sem transistor, o alcance é limitado pela corrente do GPIO. A PCB com driver está em [Melhorias futuras](#melhorias-futuras).

## Estrutura

```
firmware/ir_remote/    sketch Arduino (abre direto na Arduino IDE)
  ir_remote.ino        setup/loop e console serial
  config.h             pinos, tempos e contrato BLE (UUIDs, opcodes, status)
  ir_codes.h           os 15 códigos NEC capturados (a ordem = índice BLE)
  ir_engine.*          fila de IR e transmissão (único arquivo que inclui IRremote.hpp)
  ble_server.*         servidor GATT NimBLE, pareamento e bonding
  maintenance.*        Wi-Fi STA sob demanda, HTTP com Basic Auth e OTA
  logging.*            logs em memória (buffer circular)
  secrets.example.h    modelo; copie para secrets.h (ignorado pelo Git)
docs/                  PWA (GitHub Pages)
scripts/               setup.sh, build.sh, flash.sh, ota.sh (versões fixadas em common.sh)
```

## Versões fixadas

| Dependência | Versão |
|---|---|
| Arduino CLI | 1.x (testado com 1.5.1) |
| Arduino Core ESP32 | 3.3.12 |
| IRremote | 4.7.1 |
| NimBLE-Arduino | 2.6.0 |

FQBN: `esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=min_spiffs`

- `CDCOnBoot=cdc`: o `Serial` sai pela USB nativa do C3 (logs e console).
- `min_spiffs`: duas partições de app de 1,9 MB, com OTA. A tabela padrão (1,25 MB por app)
  não comporta Wi-Fi + BLE com folga.

As bibliotecas são instaladas em `.arduino/` dentro do repositório (ignorado pelo Git), para não
conflitar com `~/Arduino/libraries`.

## Build e gravação (Linux)

```sh
./scripts/setup.sh                 # instala o core e as bibliotecas; cria secrets.h
$EDITOR firmware/ir_remote/secrets.h
./scripts/build.sh                 # compila em build/ir_remote/
./scripts/flash.sh /dev/ttyACM0    # grava via USB
```

- `build.sh` recusa compilar se `secrets.h` ainda tiver `CHANGE_ME`.
- Binário para OTA: `build/ir_remote/ir_remote.ino.bin`.
- Imagem completa para USB: `build/ir_remote/ir_remote.ino.merged.bin`.
- **Os `.bin` contêm os segredos.** Não publique nem anexe a issues/releases.
- Monitor serial: `arduino-cli monitor -p /dev/ttyACM0 -c baudrate=115200`.
- Sem permissão na porta: `sudo usermod -aG dialout $USER` e faça login de novo.

### Arduino IDE

Abra `firmware/ir_remote/ir_remote.ino`. Instale o core "esp32" 3.3.12, IRremote 4.7.1 e
NimBLE-Arduino 2.6.0 pelo gerenciador. Em Ferramentas, escolha: placa "ESP32C3 Dev Module",
USB CDC On Boot "Enabled", Flash Size "4MB" e Partition Scheme "Minimal SPIFFS (1.9MB APP with OTA)".

### Da V1 para a V2: a primeira gravação tem de ser via USB

A V1 usa a tabela de partições padrão (apps de 0x140000 = 1.310.720 bytes). A V2 precisa da
`min_spiffs`, e o OTA não altera a tabela de partições. Por isso a primeira gravação da V2 tem de ser feita com
`flash.sh`. Depois dela, o OTA funciona normalmente. A partição NVS fica no mesmo endereço.

## Segredos

`firmware/ir_remote/secrets.h` (fora do Git, `chmod 600`):

| Macro | Uso |
|---|---|
| `WIFI_SSID`, `WIFI_PASS` | rede doméstica, usada só na manutenção |
| `MAINT_USER`, `MAINT_PASS` | HTTP Basic Auth das páginas de manutenção |
| `BLE_PASSKEY` | PIN de 6 dígitos do pareamento Bluetooth |

Nenhum segredo vai para `docs/`. O PIN não aparece no JavaScript.

## Primeiro pareamento

1. Grave o firmware e ligue o ESP32. Nos primeiros **2 minutos** após o boot, a **janela de pareamento**
   fica aberta. Ela também fica sempre aberta enquanto não houver nenhum dispositivo pareado.
2. No celular Android, abra a PWA no **Chrome** com o Bluetooth e a localização ligados.
3. Toque em **Conectar** e escolha `ESP32-IR-Remote`.
4. O Android pede um PIN: digite o `BLE_PASSKEY`.
5. O vínculo (bond) fica salvo no ESP32 e no celular. As próximas conexões são criptografadas e não pedem o PIN.

Para parear outro celular depois, abra a janela de novo de uma destas formas:

- toque rápido no botão **BOOT** (abre por 2 min);
- reinicie a placa (abre por 2 min após o boot);
- envie `pair` no console USB.

Para remover todos os pareamentos, **segure o BOOT por 5 s** ou envie `unpair` pelo USB. Depois, apague
também o pareamento antigo nas configurações de Bluetooth do celular.

O BOOT só é lido depois que o firmware inicia. Segurá-lo **durante o reset** continua entrando no
bootloader, como sempre.

### Como a autenticação funciona

- O ESP32 se declara "DisplayOnly" com passkey fixo. Assim o celular faz pareamento
  **Passkey Entry** (autenticado, proteção contra MITM), e o usuário digita o PIN.
- O bonding é persistente e fica na NVS.
- As características de comando e de status exigem um link **criptografado e autenticado**. Pareamento
  "Just Works" não dá acesso. O firmware ainda confere o estado de segurança em cada comando e
  desconecta um link que não se autentica.
- Fora da janela de pareamento, um pareamento novo falha: o firmware responde com um passkey aleatório.
  Celulares já pareados reconectam normalmente. Por isso o firmware **não** chama `setSecurityPasskey()`:
  no NimBLE 2.6.0, isso faria a biblioteca ignorar o callback `onPassKeyDisplay()`.
- Um link que não se autentica em 30 s é desconectado.
- Só são aceitos pareamentos **LE Secure Connections**: o pareamento legado é recusado. Um bond não autenticado
  (Just Works), que o NimBLE grava mesmo assim, é apagado na hora. Com a memória de bonds cheia (3), um bond novo
  só substitui o mais antigo se for autenticado e feito dentro da janela.
- Depois de **3 pareamentos falhos** (tentativas de adivinhar o PIN), o pareamento fica travado até um toque no BOOT,
  o comando `pair` pelo USB ou um reinício.
- `unpair` (ou BOOT por 5 s) também desconecta os celulares conectados naquele momento.

Limitação: um PIN fixo é menos forte que um PIN aleatório exibido em tela. Isso é aceitável para um
projetor doméstico. Para reforçar, troque o PIN se ele vazar e mantenha a janela de pareamento curta.

## Uso diário

Abra a PWA instalada e toque em **Conectar**. A conexão fica aberta. Se cair, a PWA reconecta sozinha
enquanto estiver visível. Quando o navegador oferece `getDevices()`, a PWA tenta
reconectar ao abrir.

Cada toque envia **um** comando e mostra duas confirmações:

- **aceito**: o ESP32 colocou o comando na fila;
- **enviado**: o LED emitiu o quadro IR.

Não há retorno do projetor, então "enviado" não garante que ele recebeu o comando. Comandos com falha
**não** são reenviados automaticamente (Power e Mute alternam o estado).

## Manutenção Wi-Fi e OTA

1. Na PWA, abra **Manutenção** e toque em **Ativar manutenção Wi-Fi**.
2. O ESP32 conecta à rede em modo Station e nunca cria um Access Point. O status mostra o estado e o IP.
3. Toque em **Abrir painel de manutenção** (`http://IP/`). O Chrome avisa que a página "não é segura" e pede o login
   `MAINT_USER`/`MAINT_PASS`.
4. Páginas disponíveis: `/` (resumo), `/health` (JSON), `/logs`, `/api/logs`, `/ota`.
5. Para atualizar, rode `./scripts/ota.sh esp32-ir.local` (ou o IP). O script compila se precisar e envia o firmware
   para `/update` com o login de manutenção, sem expor a senha na linha de comando. Também dá para enviar
   `build/ir_remote/ir_remote.ino.bin` pela página `/ota`. O ESP32 reinicia sozinho no fim.

O modo de manutenção desliga sozinho após **10 min sem requisições HTTP autenticadas**, mas nunca durante um OTA.
Uma aba aberta em `/logs`, que recarrega a cada 3 s, conta como uso e mantém a manutenção ligada. Um upload que
trava por 60 s é abortado. Você também pode desligar a manutenção manualmente pela PWA. Durante um OTA o pedido é recusado.
O "concluído" do pedido de ligar só indica que a conexão Wi-Fi **começou**. Acompanhe o estado e o IP pelo status. Se não conectar em 30 s, o estado vira "falhou" e o Wi-Fi desliga. A API HTTP de
controle IR da V1 foi removida: o controle é só por BLE.

**Limitação do Basic Auth sem TLS:** a senha trafega em Base64 (legível) na rede local. Use só em
rede confiável e com uma senha exclusiva para isso. O Wi-Fi fica desligado fora da manutenção.

### Alternativa via USB

Console serial a 115200 baud. Comandos: `help`, `status`, `logs`, `pair`, `unpair`, `maint on`, `maint off`, `reboot`.
Se nada mais funcionar, grave de novo com `./scripts/flash.sh`.

## PWA no GitHub Pages

O deploy é feito pelo workflow [`.github/workflows/pages.yml`](.github/workflows/pages.yml). Ele roda a cada push
no `main` que altere `docs/` e também pode ser disparado à mão (Actions → "Deploy PWA to GitHub Pages" → Run workflow).
O workflow:

1. valida `app.js`, `sw.js` e o manifesto;
2. troca o nome do cache do service worker pelo hash do commit, para os apps instalados receberem a versão nova
   (não é preciso alterar `CACHE` à mão);
3. publica só a pasta `docs/`; firmware, scripts e README não vão para o site.

Configuração (uma vez só):

1. Faça push do repositório para o GitHub.
2. Em **Settings → Pages → Build and deployment**, escolha **Source: GitHub Actions**.
3. Rode o workflow ou faça um push em `docs/`. A URL aparece no job e no ambiente `github-pages`.
4. Abra `https://<usuario>.github.io/<repo>/` no Chrome Android e use **Instalar app** /
   **Adicionar à tela inicial**.

Todos os caminhos são relativos, então a PWA funciona em subdiretório. O service worker guarda todos os
arquivos no primeiro acesso. Depois disso, a PWA abre sem internet.

Requisitos do Web Bluetooth: Chrome/Edge no Android, Windows, macOS ou ChromeOS, sempre por HTTPS. O Safari no iOS e o
Firefox não suportam.

## Protocolo BLE

A fonte da verdade é `firmware/ir_remote/config.h`, espelhada em `docs/app.js`.

| | UUID | Propriedades |
|---|---|---|
| Serviço | `e34217b6-9628-4e1f-8628-75432bd1ed25` | |
| Command | `c6cdc29b-c6c1-4d87-a851-f03bf767bf07` | write com resposta, criptografado e autenticado |
| Event | `625f328c-38af-4185-b255-28cd7f77bf48` | notify (só para quem enviou o comando) |
| Status | `f5a4da14-53a8-4b71-976d-b5926be0c320` | read (autenticado) + notify |

**Command**: 3 bytes `[op, seq, arg]`. `seq` é escolhido pelo cliente (0–255) e ecoado no Event.

| op | Significado | arg |
|---|---|---|
| `0x01` | enviar IR | índice em `ir_codes.h` (0–14) |
| `0x02` | ligar manutenção | — |
| `0x03` | desligar manutenção | — |

**Event**: 3 bytes `[seq, status, arg]`.

| status | Significado |
|---|---|
| `0x00` | aceito (na fila; ainda não transmitido) |
| `0x01` | concluído (quadro IR emitido / pedido de manutenção processado) |
| `0x80` | requisição inválida |
| `0x81` | código IR desconhecido |
| `0x82` | ocupado (fila cheia; comando descartado e informado) |
| `0x83` | não autorizado |
| `0x84` | falha na transmissão IR |
| `0x85` | falha na manutenção |

**Status**: 14 bytes little-endian: `u8 versão`, `u8 estado da manutenção` (0 desligada, 1 conectando,
2 ligada, 3 falhou), `u8[4] IPv4`, `u16 segundos até desligar`, `u32 uptime em s`, `u8 profundidade da fila`,
`u8 flags` (bit0: janela de pareamento aberta; bit1: OTA em andamento).

Todos os pacotes cabem no MTU padrão (23 bytes, ou seja, 20 de payload).

**Índices IR**: 0 power, 1 mute, 2 back, 3 play_pause, 4 forward, 5 select, 6 up, 7 down, 8 left,
9 right, 10 source, 11 menu, 12 exit, 13 vol_up, 14 vol_down. Todos usam NEC, endereço `0x57B8`, sem repetições.

### Fila e temporização

- A fila do ESP32 tem 4 posições. Quando ela está cheia, o comando é recusado com "ocupado", em vez de
  acumular comandos velhos.
- Entre dois quadros, o ESP32 respeita o período do NEC (110 ms do início de um ao início do próximo). Não há cooldown artificial.
- A PWA serializa as operações GATT e mantém no máximo 3 comandos pendentes. Além disso, ela recusa o toque e avisa.
- Os callbacks BLE só validam o comando e o colocam na fila. A transmissão IR e o Wi-Fi rodam no `loop()`.

## Resultado da compilação (core 3.3.12, sem avisos do nosso código)

```
Sketch uses 1308129 bytes (66%) of program storage space. Maximum is 1966080 bytes.
Global variables use 52208 bytes (15%) of dynamic memory, leaving 275472 bytes for local variables.
```

O tamanho, 1,31 MB, ultrapassaria o slot de 1.310.720 bytes da tabela padrão assim que o código crescesse ~3 KB.
Por isso foi adotada a `min_spiffs`.

## Validação no hardware real (v2.0.0)

Confirmado em uso no dispositivo real (ESP32-C3 SuperMini e projetor):

- os atrasos percebidos na V1 foram eliminados;
- não há mais perda de comandos;
- não há mais acionamentos duplicados;
- o pareamento Bluetooth persiste após desligar completamente a alimentação;
- o circuito IR original, sem transistor, funciona de forma satisfatória.

Também validados: gravação via USB, pareamento com PIN e envio dos comandos IR.

Sem registro de validação específica: manutenção Wi-Fi e OTA (inclusive a coexistência com BLE), botão BOOT
(toque curto e 5 s) e uso offline da PWA instalada.

## Limitações conhecidas

- **Alcance do IR:** o LED é alimentado direto pelo GPIO (220 Ω, sem transistor), o que limita a corrente.
- **Sem retorno do projetor:** "enviado" confirma a emissão do quadro IR, não a recepção.
- **PIN BLE fixo:** menos forte que um PIN aleatório exibido em tela.
- **Manutenção sem TLS:** o Basic Auth trafega legível na rede local; use só em rede confiável.
- **Navegadores:** sem Web Bluetooth no iOS (Safari) e no Firefox.
- **Binários:** os `.bin` contêm os segredos, por isso nenhuma release os distribui.
- **Códigos fixos:** os 15 códigos NEC são de um projetor específico e ficam em `ir_codes.h`.

## Melhorias futuras

- **PCB com driver a transistor** para o LED IR, com mais corrente de pulso e mais alcance.
- Validar e registrar manutenção/OTA, botão BOOT e uso offline da PWA.

As mudanças de cada versão estão no [CHANGELOG.md](CHANGELOG.md).

## V1

A V1 (servidor HTTP no ESP32) foi removida da árvore. Ela tinha credenciais em texto puro e nunca foi
versionada. O código e os binários dela estão arquivados fora do repositório, em
`../v1-backup-transmit_pwa_ota.tar.gz`. Para voltar à V1, grave o `transmit_pwa_ota.ino.merged.bin`
desse arquivo via USB, porque a V1 usa a tabela de partições padrão.
