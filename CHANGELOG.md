# Changelog

## [2.0.0] - 2026-12-12

Primeira versão publicada da V2, validada no hardware real (ESP32-C3 SuperMini).

### Corrigido em relação à V1

- Atrasos perceptíveis entre o toque e a ação.
- Perda de comandos.
- Acionamentos duplicados.

### Alterado

- O controle passou de um servidor HTTP no ESP32 para Bluetooth LE (NimBLE); não precisa de Wi-Fi nem de roteador.
- A interface passou a ser uma PWA (Web Bluetooth) publicada no GitHub Pages, com service worker para uso offline.
- O Wi-Fi fica desligado e só é ligado sob demanda, em modo de manutenção.
- Tabela de partições `min_spiffs`: **a primeira gravação a partir da V1 tem de ser via USB**.

### Adicionado

- Fila de IR limitada, que respeita o período do NEC e informa quando está ocupada.
- Confirmações "aceito" e "enviado" para cada comando, sem reenvio automático.
- Pareamento com PIN, LE Secure Connections e bond persistente.
- Modo de manutenção com logs, diagnóstico e OTA, protegido por Basic Auth.
- Scripts de setup, build, gravação e OTA, com versões de dependências fixadas.

### Removido

- API HTTP de controle IR da V1.

### Segurança

- Segredos ficam em `secrets.h`, fora do Git. Nenhum binário é distribuído, pois os `.bin` contêm os segredos.

[2.0.0]: https://github.com/Gcastelo01/esp32-ir-control/releases/tag/v2.0.0
