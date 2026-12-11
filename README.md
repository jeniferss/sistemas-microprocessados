# Bóia Conectada — Sistemas Microprocessados

Projeto acadêmico de Sistemas Microprocessados (UFABC), adaptado da proposta Bóia Conectada v2.2. Um ESP32 com sensor inercial identifica perturbações, toma decisões localmente e comunica seu estado por MQTT a uma infraestrutura hospedada na Oracle Cloud. Uma central de parede emite avisos sonoros; um painel permite acompanhar o funcionamento e ajustar a sensibilidade; um serviço Python encaminha alarmes ao Telegram.

> **Atenção:** este é um protótipo educacional, não um equipamento de segurança certificado. Não deve ser utilizado como único meio de prevenir acidentes ou proteger pessoas. Não há buzzer físico; a indicação local é luminosa. O áudio da central depende do navegador, da rede e do equipamento de som, e a entrega de notificações remotas não é garantida.

## Sumário

- [1. Visão geral e arquitetura](#1-visão-geral)
- [2. Hardware, processamento de sinais e máquina de estados](#2-hardware-e-processamento-de-sinais)
- [3. MQTT, heartbeat, telemetria e observabilidade](#3-contrato-mqtt-e-observabilidade)
- [4. Preparar o ambiente](#4-preparar-o-ambiente-de-reprodução)
- [5. Gerar chave SSH](#5-gerar-a-chave-ssh-no-windows)
- [6. Criar VPS Oracle Cloud e alias SSH](#6-criar-a-vps-na-oracle-cloud-infrastructure-oci)
- [7. Instalar infraestrutura e firewall](#7-instalar-a-infraestrutura-na-vps)
- [8. Certificados TLS](#8-configurar-certificados-tls-do-mqtt)
- [9. Credenciais, ACLs e Mosquitto](#9-configurar-usuários-e-acls-do-mosquitto)
- [10. Nginx, WebSocket e acesso seguro](#10-configurar-nginx-e-o-websocket-mqtt)
- [11. Publicar os frontends](#11-publicar-os-dois-frontends)
- [12. Arduino IDE e firmware](#12-preparar-o-arduino-ide-e-enviar-o-firmware)
- [13. Operar central e painel](#13-operar-central-e-painel)
- [14. Criar o bot Telegram](#14-criar-o-bot-telegram)
- [15. Notificador, `.env` e systemd](#15-subir-o-notificador-python-na-vps)
- [16. Validação integrada e testes](#16-validação-integrada-checklist)
- [17. Diagnóstico](#17-diagnóstico-de-problemas-comuns)
- [18. Segurança e limitações](#18-operação-segurança-e-limitações)
- [19. Referências](#19-referências-e-base-da-documentação)

## 1. Visão geral

O objetivo é detectar movimentos acima dos limites definidos para a bóia e informar a ocorrência a diferentes consumidores, sem depender de uma conexão à internet para executar a lógica de detecção.

<!-- Substitua o caminho abaixo pela foto real da montagem e remova este comentário. -->
![Foto da montagem do hardware — inserir imagem do ESP32, MPU, LED e botão](docs/images/hardware.jpeg)

*Figura 1 — Espaço reservado para a fotografia da montagem física.*

O sistema foi dividido em quatro partes: firmware, central de parede, painel de monitoramento e notificador. O broker Mosquitto é a infraestrutura de mensagens que conecta as partes; o Nginx disponibiliza as páginas e encaminha conexões WebSocket.

### 1.1 Arquitetura atual

```mermaid
flowchart LR
    subgraph HW[Hardware e firmware ESP32]
        MPU[MPU-6050 / MPU-6500] -->|I2C| AQ[Aquisição 50 Hz]
        AQ --> PROC[Calibração e RMS]
        PROC --> FSM[Máquina de estados]
        BTN[Botão GPIO 5] --> FSM
        FSM --> LED[LED externo GPIO 18 e LED da placa]
        FSM --> SNAP[Snapshot sincronizado]
        SNAP --> NET[Tarefa Wi-Fi e MQTT]
        NET -->|Fila de comandos| FSM
    end
    subgraph OCI[VPS Oracle Cloud - Ubuntu]
        MQ[Mosquitto]
        NG[Nginx HTTP / HTTPS]
        STATIC[Arquivos estáticos em /var/www/html/v2]
        PY[Notifier Python - cliente MQTT WS]
        NG -->|Arquivos HTML CSS JS| STATIC
        NG <-->|WS 127.0.0.1:9001| MQ
        PY <-->|WS local /mqtt via Nginx| NG
    end
    NET <-->|MQTT TLS TCP 8883| MQ
    CENTRAL[Central de parede - navegador] <-->|HTTP e WS ou HTTPS e WSS| NG
    DASH[Painel de monitoramento - navegador] <-->|HTTP e WS ou HTTPS e WSS| NG
    PY -->|HTTPS Bot API| TG[Telegram]
```

O diagrama mostra a implantação proposta para reproduzir a arquitetura do código final: ESP32 conectado diretamente ao Mosquitto por TLS e notificador executado na mesma VPS, acessando o WebSocket via Nginx. O ZIP contém o código dos serviços, não um export da configuração efetivamente aplicada na VPS.

| Componente | Responsabilidade |
| --- | --- |
| MPU | Mede aceleração e velocidade angular nos três eixos. |
| Firmware ESP32 | Processa sinais, detecta perturbações, controla LEDs e botão e produz mensagens MQTT. |
| Mosquitto | Recebe publicações e distribui mensagens aos clientes inscritos; autentica usuários e aplica ACLs. |
| Nginx | Serve HTML/CSS/JS e faz proxy do endpoint `/mqtt` para o listener WebSocket local. |
| Central de parede | Supervisiona a bóia, toca sirene/aviso técnico, publica seu heartbeat e envia comandos. |
| Painel de monitoramento | Exibe saúde, estado, eventos, último JSON completo e permite alterar thresholds quando desarmado. |
| Notifier | Assina exclusivamente `/alarm` e envia mensagem pela API HTTPS do Telegram. |

O navegador utiliza WebSocket porque não abre uma conexão MQTT TCP comum diretamente. O notificador também é um **cliente MQTT sobre WebSocket**, não um servidor WebSocket. Não é preciso desenvolver outro servidor, abrir uma porta Python ou instalar Node-RED.

### 1.2 Estrutura do repositório

```text
sistemas-microprocessados/
├── README.md                         # este documento
├── services/
│   ├── firmware/
│   │   ├── firmware.ino               # ponto de entrada Arduino
│   │   ├── config.example.h           # modelo versionável
│   │   ├── config.h                   # configuração local (segredo)
│   │   └── src/
│   │       ├── domain/                # estados, thresholds, snapshot
│   │       ├── hardware/              # MPU, LED, botão
│   │       ├── processing/            # calibração e RMS
│   │       ├── network/               # Wi-Fi, MQTT, heartbeat e tópicos
│   │       └── tasks/                 # aquisição e comunicação
│   ├── shared/
│   │   ├── base.css
│   │   └── mqtt-loader.js
│   ├── wall-station/
│   │   ├── wall-station.html
│   │   ├── wall-station.css
│   │   └── wall-station.js
│   ├── monitoring-dashboard/
│   │   ├── monitoring-dashboard.html
│   │   ├── monitoring.css
│   │   └── monitoring-dashboard.js
│   └── notifier/
│       ├── notifier.py
│       ├── .env.example
│       ├── .env                        # configuração local (segredo)
│       ├── pyproject.toml
│       ├── uv.lock
│       └── tests/test_notifier.py
├── scripts/                           # testes JS e ferramentas de desenvolvimento
├── package.json
└── package-lock.json
```

A pasta `src/` pertence ao sketch Arduino e deve ser mantida inteira. Os arquivos `.h` declaram interfaces, os `.cpp` implementam as funcionalidades, e `firmware.ino` inicia os componentes. Separar módulos ajuda a ler e testar o código sem transformar toda a aplicação em um único arquivo gigante.

## 2. Hardware e processamento de sinais

### 2.1 Materiais

- ESP32 DevKit com módulo ESP32-WROOM-32 (dois núcleos), cabo USB de dados.
- Módulo MPU-6050 (o firmware também aceita identidade MPU-6500), protoboard e jumpers.
- LED externo e resistor em série, por exemplo 220 Ω ou 330 Ω.
- Botão de pressão, alimentação USB e uma rede Wi-Fi de 2,4 GHz.
- Computador ou dispositivo com navegador e alto-falante para a central.

Faça a montagem com a alimentação desligada. Confira a pinagem do módulo físico; use lógica de 3,3 V no ESP32 e não aplique 5 V diretamente aos seus GPIOs.

| Componente | Ligação |
| --- | --- |
| MPU VCC | 3V3, se compatível com o módulo utilizado |
| MPU GND | GND do ESP32 |
| MPU SDA | GPIO 21 |
| MPU SCL | GPIO 22 |
| MPU AD0 | GND (endereço I2C `0x68`) |
| LED externo | GPIO 18 → resistor → ânodo; cátodo → GND |
| Botão | GPIO 5 ↔ botão ↔ GND (`INPUT_PULLUP`) |
| LED da placa | `LED_BUILTIN` quando definido, senão GPIO 2; depende da placa física |

O botão é ativo em nível baixo. Um toque curto solicita `ARM`; manter pressionado por pelo menos 1 s solicita `ACK`. O firmware exige 30 ms de estabilidade para reduzir efeitos de contato (debounce). GPIO 5 é um pino de strapping do ESP32: não mantenha o botão pressionado durante o boot; se houver problema de inicialização, confira a placa e a ligação.

### 2.2 Aquisição, calibração e RMS

```mermaid
flowchart LR
    A[MPU - acelerômetro e giroscópio] --> B[DLPF interno aprox. 10 Hz]
    B --> C[Leitura I2C a cada 20 ms]
    C --> D[Conversão para unidades físicas]
    D --> E[Calibração em repouso]
    E --> F[Janela RMS de 50 amostras]
    F --> G[Thresholds e histerese]
    G --> H[Confirmação de 3 s]
    H --> I[Estado e alarme]
```

- A aquisição usa `SAMPLE_MS = 20` (50 Hz nominais), I2C de 100 kHz e leitura coerente de 14 bytes. A configuração usa acelerômetro ±4 g e giroscópio ±500 °/s.
- O filtro digital passa-baixa (DLPF) é configurado no próprio MPU (`CONFIG=5`, aproximadamente 10 Hz). Não é um filtro implementado em Python ou no navegador.
- Na inicialização, mantenha o sensor parado por aproximadamente 6 segundos: 300 amostras. O algoritmo de Welford calcula média e variância sem armazenar todas as amostras. Uma calibração incompatível com repouso leva a `FALHA`.
- A janela móvel RMS usa 50 amostras (aproximadamente 1 s), atualizada a cada leitura. As somas dos quadrados são atualizadas incrementalmente, sem recalcular toda a janela.

Para aceleração, calcula-se `u = sqrt(ax² + ay² + az²)/g0 - referenceG`, com `g0 = 9,80665 m/s²`. O RMS de `u` mede a variação da magnitude em relação à referência de repouso, em g; não equivale à aceleração absoluta em um único eixo. Para o giroscópio, subtraem-se os offsets dos três eixos e calcula-se `sqrt(média(gx_corr² + gy_corr² + gz_corr²))` em °/s. A temperatura do MPU não participa da detecção.

### 2.3 Parâmetros da versão final

| Parâmetro | Valor | Onde alterar |
| --- | --- | --- |
| Threshold A | 0,15 g (faixa 0,03–1,00 g) | `src/domain/thresholds.h` ou painel |
| Threshold W | 30 °/s (faixa 5–300 °/s) | `src/domain/thresholds.h` ou painel |
| Fator de histerese | 0,6 | `src/domain/thresholds.h` |
| Estabilização após ARM | 3 s | `SETTLE_MS` |
| Confirmação de alarme | **3 s** | `CONFIRM_MS` |
| Teste do LED | 2 s | `TEST_MS` |
| Janela RMS | 50 amostras | `src/processing/rms.h` |
| Intervalo de aquisição | 20 ms | `src/tasks/sensor_task.cpp` |
| Heartbeat da bóia | 5 s | `src/tasks/network_task.cpp` |
| Timeout da central no ESP32 | 10 s | `config.h` (`CENTRAL_TIMEOUT_MS`) |

O detector entra em suspeita quando `a_rms_g >= threshold_a` **OU** `w_rms_dps >= threshold_w`. Sai da suspeita quando **ambos** estão abaixo dos thresholds multiplicados por 0,6 (com os padrões: 0,09 g e 18 °/s). Se estiver entre os limiares, permanece em suspeita, mas reinicia a contagem de confirmação quando a condição alta deixa de ser verdadeira. Para confirmar um alarme, a condição alta precisa persistir continuamente por 3 s. A janela RMS também influencia o atraso observado; não confunda esse tempo com a latência total da detecção.

Thresholds alterados remotamente ficam na RAM; reinicializar restaura os padrões compilados. Os valores padrão não são limites validados para segurança real.

### 2.4 Máquina de estados do firmware

```mermaid
stateDiagram-v2
    [*] --> CALIBRANDO
    CALIBRANDO --> DESARMADO: calibração válida
    CALIBRANDO --> FALHA: calibração inválida
    DESARMADO --> ESTABILIZANDO: ARM e sensor OK
    ESTABILIZANDO --> VIGIANDO: 3 s e janela cheia
    VIGIANDO --> SUSPEITA: A ou W acima/igual ao limiar
    SUSPEITA --> VIGIANDO: ambos abaixo de 60% dos limiares
    SUSPEITA --> SUSPEITA: faixa de histerese / reinício da confirmação
    SUSPEITA --> ALARME: condição alta contínua por 3 s
    ESTABILIZANDO --> DESARMADO: DISARM
    VIGIANDO --> DESARMADO: DISARM
    SUSPEITA --> DESARMADO: DISARM
    ALARME --> DESARMADO: ACK
    DESARMADO --> FALHA: falha do sensor
    ESTABILIZANDO --> FALHA: falha do sensor
    VIGIANDO --> FALHA: falha do sensor
    SUSPEITA --> FALHA: falha do sensor
    ALARME --> FALHA: falha do sensor / mantém alarme
    FALHA --> FALHA: ACK limpa alarme latente, não a falha
    FALHA --> CALIBRANDO: reinicialização
    note right of ALARME
        Alarme fica retido até ACK.
        DISARM não apaga o alarme.
    end note
```

| Estado | LED externo (sem teste/alarme latente) | Significado |
| --- | --- | --- |
| CALIBRANDO | Alterna a cada 250 ms | Calcula referência do sensor. |
| DESARMADO | Apagado | Mede, mas não dispara por movimento. |
| ESTABILIZANDO | Alterna a cada 250 ms | Espera o movimento de armar passar. |
| VIGIANDO | Aceso | Detecção ativa. |
| SUSPEITA | Alterna a cada 100 ms | Condição possivelmente anormal. |
| ALARME | Aceso | Alarme latente, LED da placa também aceso quando disponível. |
| FALHA | Dois pulsos em um ciclo de 2 s | Falha exige reinicialização; ACK não corrige sensor. |

`TEST` força o LED externo aceso por 2 s, sem disparar o alarme MQTT. Teste ou alarme latente prevalecem sobre o padrão do LED. A central oferece comandos mais restritos que o firmware (por exemplo, DISARM pela interface só em VIGIANDO; TEST pela interface só em DESARMADO). Perder Wi-Fi ou a central não é, por si só, uma transição para ALARME.

### 2.5 Concorrência e responsabilidades

```mermaid
flowchart TB
    subgraph AQ[Loop Arduino - aquisição]
        S[Sensor a cada 20 ms] --> R[RMS e detector]
        R --> X[Snapshot mais recente]
        R --> ACK[Fila ACK - 8 entradas]
        CMD[Fila comandos - 8 entradas] --> R
    end
    subgraph NET[FreeRTOS - tarefa mqtt no núcleo 0]
        W[Wi-Fi e NTP] --> M[MQTT TLS]
        M --> CMD
        ACK --> M
        X -->|Cópia em seção crítica| M
        M --> H[Estado da sessão e heartbeat da central]
    end
    H --> R
```

A tarefa de rede pode bloquear durante reconexões sem paralisar o loop de aquisição. Os comandos e ACKs passam por filas FreeRTOS de oito entradas; o snapshot é protegido por seção crítica. A tarefa de rede é fixada ao núcleo 0; o loop Arduino roda no núcleo definido pelo core Arduino-ESP32 (normalmente núcleo 1 na placa dual-core). `gap_count` conta intervalos de aquisição superiores a 30 ms e não é um contador de pacotes perdidos na internet.

## 3. Contrato MQTT e observabilidade

### 3.1 Tópicos

Prefixo padrão: `sm/g01/boia01`. Todos os sufixos da tabela são relativos a ele.

| Sufixo | Produtor | Consumidor | Quando | Retain |
| --- | --- | --- | --- | --- |
| `heartbeat` | ESP32 | central, painel | 5 s sem evento; também na conexão e mudança de estado/alarme | Não |
| `telemetry` | ESP32 | painel | conexão/reconexão, mudança de estado/alarme, mudança efetiva de threshold | Não |
| `state` | ESP32 | painel | conexão e mudança de estado/alarme | Sim |
| `alarm` | ESP32 | central, painel, notifier | conexão e mudança de estado/alarme (`0`/`1`) | Sim |
| `status` | ESP32/broker | central, painel | conexão (`online`), Last Will (`offline`) | Sim |
| `ack` | ESP32 | central, painel (log) | resultado de comando remoto | Não |
| `cmd` | central | ESP32 | solicitação `ARM`, `DISARM`, `ACK`, `TEST` | Não |
| `set/threshold_a` | painel | ESP32 | alterar aceleração; número textual | Não |
| `set/threshold_w` | painel | ESP32 | alterar rotação; número textual | Não |
| `central/hb` | central | ESP32 | 2 s enquanto operacional | Não |

O firmware usa PubSubClient: publica QoS 0 e assina os comandos com QoS 0; registra Last Will com QoS 1. Os frontends publicam e assinam com QoS 0. O notifier solicita QoS 1 na assinatura, mas isso não eleva a garantia de uma publicação original QoS 0. Retain guarda o último valor de um tópico, não um histórico. Nunca use retain para comandos ou heartbeats.

### 3.2 Por que um heartbeat lightweight?

O ESP32 lê o MPU 50 vezes por segundo, mas não é necessário transmitir cada amostra. A versão anterior transmitia o snapshot completo periodicamente. Na versão final, `mqttPublishHeartbeat()` e `mqttPublishTelemetry()` possuem serializações diferentes.

Heartbeat é uma mensagem curta de **liveness e saúde operacional**. A telemetria completa é um **snapshot de contexto para observabilidade orientada a eventos**: registra os indicadores e condições no momento em que o sistema muda de estado, alarme ou configuração. A separação reduz tráfego durante períodos estáveis, preservando informações úteis para investigar o que ocorreu.

Exemplo de heartbeat (`9` campos, valores fictícios):

```json
{"boot_id":"a8f219bc04e372da","seq":152,"uptime_ms":760000,"state":"VIGIANDO","alarm":false,"event_count":2,"gap_count":0,"sensor_ok":true,"central_ok":true}
```

Exemplo de telemetria (`16` campos, valores fictícios):

```json
{"boot_id":"a8f219bc04e372da","seq":153,"uptime_ms":760000,"state":"VIGIANDO","a_rms_g":0.0054,"w_rms_dps":0.23,"alarm":false,"event_count":2,"gap_count":0,"sensor_ok":true,"window_ready":true,"threshold_a":0.1500,"threshold_w":30.00,"central_ok":true,"central_age_ms":1250,"fault":""}
```

| Campo | Finalidade |
| --- | --- |
| `boot_id` | Identificador aleatório de 16 caracteres hexadecimais para esta execução; detecta reboot. |
| `seq` | Sequência compartilhada das publicações JSON do boot. |
| `uptime_ms` | Instante da aquisição do snapshot em milissegundos desde o boot; detecta aquisição congelada. |
| `state`, `alarm` | Estado operacional e alarme latente. |
| `event_count` | Número de alarmes confirmados desde o boot. |
| `gap_count` | Diagnóstico de atrasos na aquisição. |
| `sensor_ok`, `central_ok` | Saúde da leitura do sensor e presença da central. |
| `a_rms_g`, `w_rms_dps` | RMS no snapshot do evento; `null` se inválido. |
| `window_ready` | Janela RMS completa. |
| `threshold_a`, `threshold_w` | Configuração efetivamente aplicada. |
| `central_age_ms` | Idade do último heartbeat da central; `null` quando ainda não há um válido na sessão. |
| `fault` | Descrição da falha ou string vazia. |

Os últimos sete campos (a partir de `a_rms_g`) são exclusivos da telemetria. Não há campo `buzzer_mode` na versão final. Um novo `seq` sem avanço de `uptime_ms` não prova que a aquisição está funcionando. O heartbeat não depende de relógios sincronizados entre o navegador e o ESP32 para medir a atualidade; a idade é medida localmente por quem recebe.

```mermaid
sequenceDiagram
    participant E as ESP32
    participant M as Mosquitto
    participant C as Central
    participant D as Painel
    participant N as Notifier
    E->>M: status online (retain)
    E->>M: alarm, state (retain)
    E->>M: heartbeat leve
    M-->>C: heartbeat
    M-->>D: heartbeat
    E->>M: telemetry completa
    M-->>D: snapshot de contexto
    loop Sem eventos, a cada 5 s
        E->>M: heartbeat leve
        M-->>C: heartbeat
        M-->>D: heartbeat
    end
    loop Central operacional, a cada 2 s
        C->>M: central/hb
        M-->>E: heartbeat da central
    end
    Note over E: Transição para ALARME
    E->>M: alarm 1 (retain)
    M-->>C: aciona sirene
    M-->>N: encaminha alerta ao Telegram
    E->>M: state ALARME (retain)
    E->>M: heartbeat leve imediato
    E->>M: telemetry completa do evento
    M-->>D: estado e contexto
```

O código publica `alarm`, `state`, heartbeat e telemetria nessa ordem ao conectar ou detectar mudança de estado/alarme. Esse heartbeat imediato reinicia o intervalo de 5 s; uma alteração isolada de threshold publica telemetria sem reiniciar necessariamente o timer do heartbeat. Os dados são o snapshot mais recente: não existe uma fila durável de todas as transições durante uma desconexão.

**Estimativa de tráfego.** Os exemplos compactos acima têm cerca de 157 e 285 bytes, respectivamente (o tamanho varia com os valores). Em 24 h estáveis, `86400 / 5 = 17.280` heartbeats. São cerca de 2,71 MB/dia de payload leve, contra 4,92 MB/dia se o JSON completo fosse transmitido na mesma frequência; aproximadamente 45% de redução no payload periódico. Não inclui cabeçalhos MQTT, TCP/IP, TLS, WebSocket, ACKs, eventos, tráfego da central nem distribuição a assinantes. Em repouso, a central ainda envia até 43.200 heartbeats por dia (2 s). Medir o tráfego real exige captura ou métricas na VPS.

**Limite da observabilidade atual:** o painel mostra o último JSON de telemetria e mantém até 100 entradas no log em memória do navegador. Não existe banco de dados, histórico durável, solicitação de telemetria sob demanda ou streaming adaptativo implementado. Se o painel conectar depois da última transição, poderá ver a bóia online e ainda não ter um JSON completo; aguarde a próxima mudança de estado ou de threshold. Se for necessário auditoria histórica, acrescente futuramente um consumidor dedicado para persistir eventos com horário de recebimento, `boot_id`, `seq`, e política de retenção. Não trate o histórico atual como prova de que todos os eventos foram entregues.

### 3.3 Estados da central e do painel

A central tem fases de conexão `idle`, `connecting`, `connected`, além de condições operacionais calculadas separadamente. Não confundir com os sete estados do detector.

```mermaid
stateDiagram-v2
    [*] --> Desativada
    Desativada --> Conectando: Ativar central e liberar áudio
    Conectando --> Aguardando: MQTT conectado e SUBACK
    Aguardando --> Operacional: 2 heartbeats válidos com progresso
    Operacional --> Desatualizada: sem progresso por 12 s
    Desatualizada --> SemComunicacao: sem progresso por 15 s
    Operacional --> Conectando: conexão MQTT fechada
    Aguardando --> SemComunicacao: timeout ou status offline
    Desatualizada --> Operacional: heartbeat novo e válido
    SemComunicacao --> Aguardando: reconexão / reset da supervisão
    Operacional --> Desativada: desconectar manualmente
    Conectando --> Desativada: desconectar manualmente
    Aguardando --> Desativada: desconectar manualmente
    SemComunicacao --> Desativada: desconectar manualmente
```

Diagrama conceitual das condições de supervisão (não um enum adicional). Em qualquer fase ativada, `alarm=1` recebido pode acionar o alarme; o som de alarme tem prioridade sobre aviso técnico. A central não apaga o alarme conhecido só porque houve perda de rede, ACK ou `/alarm=0`: exige heartbeat novo e progressivo confirmando alarme falso. Desconexão manual limpa o estado local. A central tenta reconectar a cada 3 s, solicita nova assinatura e exige progresso novamente. A sirene alterna 880/1320 Hz a cada 400 ms; o aviso técnico usa 660 Hz a cada 3 s, com vibração quando suportada. A condição operacional de envio de heartbeat requer assinatura ativa, dois heartbeats progressivos, dados recentes, status diferente de offline, áudio liberado e aba visível. Não prova que o alto-falante realmente emite som; teste-o fisicamente.

Heartbeat da central (exemplo):

```json
{"t":1796688000000,"audio":true}
```

O ESP32 aceita esse contrato de dois campos e considera a central ausente após 10 s sem recebimento válido, ou após perder a sessão. A idade é calculada no ESP32, não a partir de `t`. O painel usa timeout de 12 s, exibe o último heartbeat e a idade da telemetria separadamente, aceita alterações de thresholds só quando o estado recente for DESARMADO e não possui reconexão automática (clique em Conectar novamente). O resultado aplicado vem na telemetria; ACKs aparecem no log. O envio dos dois thresholds é independente, não uma transação atômica.

### 3.4 Estado do notificador Telegram

```mermaid
stateDiagram-v2
    [*] --> Inativo
    Inativo --> Pendente: recebe 1
    Pendente --> Notificado: API aceita envio
    Pendente --> Pendente: falha / nova tentativa após 10 s
    Notificado --> Notificado: outro 1 / ignora duplicata
    Pendente --> Inativo: recebe 0 / cancela tentativas futuras
    Notificado --> Inativo: recebe 0
```

O MQTT roda no thread principal e o envio HTTPS em um worker. O serviço assina apenas `/alarm`, aceita exatamente `0` ou `1`, tenta novamente enquanto o alarme estiver ativo e evita duplicatas em memória para a mesma geração observada. A API aceitar o envio não comprova leitura. Reiniciar o processo perde a deduplicação; um `1` retido pode gerar nova notificação. Uma solicitação HTTP já em andamento não é cancelada pelo `0`. Não notifica falta de heartbeat, sensor em falha nem ausência da central, pois esses tópicos não são assinados.

## 4. Preparar o ambiente de reprodução

O passo a passo a seguir usa Windows/PowerShell no computador local e Ubuntu 24.04 LTS na VPS. O projeto não exige Docker, Kubernetes, Node-RED ou banco de dados. Para o firmware, use Arduino IDE 2.x, plataforma ESP32 da Espressif e biblioteca PubSubClient. Para o notificador, Python >= 3.11 e `uv`. Node.js é opcional para os testes e linters do repositório, não para servir os frontends.

**Convenções:** `IP_PUBLICO_DA_VPS` deve ser trocado pelo IP real, `meu-dominio.example` pelo domínio real se usar HTTPS. `minha-vps` é o alias SSH criado abaixo. Execute comandos rotulados PowerShell no PC; Bash no terminal da VPS. Nunca copie segredos do ZIP para um repositório público. O ZIP final inclui `config.h` preenchido e `.env` vazio; use os modelos e gere credenciais próprias. Se credenciais reais já foram compartilhadas, faça sua rotação.

## 5. Gerar a chave SSH no Windows

Antes de criar a VPS, abra PowerShell:

```powershell
ssh -V
New-Item -ItemType Directory -Force "$HOME\.ssh" | Out-Null
ssh-keygen -t ed25519 -a 64 -C "boia-oci" -f "$HOME\.ssh\boia_oci"
```

Escolha uma passphrase para proteger a chave privada. Se o arquivo já existir, não sobrescreva sem confirmar que é a chave correta. Se `ssh` não existir, instale o recurso opcional OpenSSH Client nas configurações do Windows.

- `boia_oci` é a chave **privada**, fica no seu PC.
- `boia_oci.pub` é a chave **pública**, será adicionada à instância.

Veja somente a pública:

```powershell
Get-Content "$HOME\.ssh\boia_oci.pub"
```

## 6. Criar a VPS na Oracle Cloud Infrastructure (OCI)

1. Entre em <https://cloud.oracle.com/> e escolha região e compartment onde poderá criar recursos.
2. Em **Networking → Virtual Cloud Networks**, crie uma VCN (exemplo CIDR `10.0.0.0/16`) com uma subnet pública (exemplo `10.0.0.0/24`), Internet Gateway ativo e uma route table com destino `0.0.0.0/0` para o Internet Gateway. O assistente de VCN com conectividade à internet também pode criar esses recursos. A subnet deve permitir IP público.
3. Em **Compute → Instances → Create instance**, dê um nome, por exemplo `boia-vps`. Escolha a imagem Canonical Ubuntu 24.04 LTS (a reprodução também pode funcionar em outras versões, mas Python >= 3.11 é necessário).
4. Selecione um shape compatível com a sua conta. Uma VM pequena é suficiente para uma demonstração com poucos clientes. Selecione um shape elegível a Always Free apenas se o console indicar disponibilidade e custo aceitável (ex.: A1 Flex, se disponível e dentro da cota). Não há garantia de capacidade ou gratuidade; revise estimativa de custos, limites e armazenamento antes de criar.
5. Na configuração de rede, selecione a VCN e a subnet pública; habilite a atribuição de IPv4 público. Se disponível e adequado, utilize IP reservado para não precisar reconfigurar firmware e certificado quando o IP mudar; confira custos e cotas.
6. Em **Add SSH keys**, escolha enviar/colar a chave pública gerada anteriormente. Não envie a chave privada.
7. Finalize a criação, espere a instância ficar Running e copie o endereço público apresentado em Primary VNIC/Instance access.

### 6.1 Firewall da OCI

Em Networking, abra a VCN e a Security List associada à subnet, ou um Network Security Group associado à VNIC. Configure regras de entrada **stateful**, protocolo TCP, porta de origem qualquer, porta de destino exata.

| Porta | Origem recomendada | Uso |
| --- | --- | --- |
| 22 | IP público do administrador `/32` | SSH/SCP/túnel |
| 8883 | IP(s) de saída da rede do ESP32; se dinâmicos, `0.0.0.0/0` com TLS e autenticação | MQTT seguro do dispositivo |
| 80 | Apenas IPs de teste se precisar de HTTP direto; público se necessário para validação ACME HTTP-01 | HTTP e proxy `/mqtt` |
| 443 | Redes autorizadas ou público se o serviço HTTPS for necessário | HTTPS/WSS |
| 1883 | Não abrir na OCI | MQTT local, somente loopback |
| 9001 | Não abrir na OCI | WebSocket interno, somente loopback |

Mantenha a saída necessária para DNS, sincronização de relógio, downloads de pacotes e API Telegram (HTTPS). Em um laboratório, a regra stateful de saída padrão costuma ser suficiente. Revise regras preexistentes: permitir em uma Security List ampla não é anulado por uma NSG mais restrita. Não abra todas as portas. Para uso sem domínio, prefira túnel SSH para os frontends; não é necessário abrir 80 ou 443 na OCI nesse cenário.

### 6.2 Criar o atalho SSH

PowerShell:

```powershell
notepad "$HOME\.ssh\config"
```

Salve o arquivo sem extensão `.txt`, preservando outros aliases existentes:

```sshconfig
Host minha-vps
    HostName IP_PUBLICO_DA_VPS
    User ubuntu
    IdentityFile ~/.ssh/boia_oci
    IdentitiesOnly yes
    ServerAliveInterval 30
    ServerAliveCountMax 3
```

Verifique a fingerprint de host por um canal confiável (console da instância ou administrador) ao conectar pela primeira vez. Depois:

```powershell
ssh minha-vps
```

O usuário `ubuntu` é o padrão das imagens Ubuntu da OCI. Se precisar verificar acesso TCP antes:

```powershell
Test-NetConnection IP_PUBLICO_DA_VPS -Port 22
```

Para enviar arquivos, `scp arquivo minha-vps:/tmp/` usa a mesma configuração SSH. Para baixar, `scp minha-vps:/caminho/arquivo .`.

## 7. Instalar a infraestrutura na VPS

Bash (após `ssh minha-vps`):

```bash
sudo apt update
sudo apt install -y mosquitto mosquitto-clients nginx openssl curl ca-certificates python3 python3-venv
python3 --version
sudo systemctl enable mosquitto nginx
```

Confirme `python3` >= 3.11. Ubuntu 24.04 fornece Python 3.12 por padrão. Não altere o Python do sistema de forma manual.

### 7.1 Firewall do Ubuntu

A OCI controla a chegada dos pacotes à VM; o firewall do Ubuntu é outra camada. Uma regra aberta em apenas uma delas pode não funcionar. Confira primeiro:

```bash
sudo iptables -L INPUT -n -v --line-numbers
sudo ufw status
sudo ss -lntp
```

As imagens OCI Ubuntu frequentemente possuem regras iptables e um REJECT no final. Se esse for seu caso (UFW inativo), permita o MQTT TLS antes desse REJECT, preservando SSH e as demais regras existentes:

```bash
sudo iptables -C INPUT -p tcp --dport 8883 -m conntrack --ctstate NEW -j ACCEPT || \
  sudo iptables -I INPUT 1 -p tcp --dport 8883 -m conntrack --ctstate NEW -j ACCEPT
```

Se for publicar HTTP/HTTPS diretamente, permita apenas as portas correspondentes (o exemplo pressupõe que a filtragem de origem já ocorre na OCI):

```bash
sudo iptables -C INPUT -p tcp --dport 80 -m conntrack --ctstate NEW -j ACCEPT || \
  sudo iptables -I INPUT 1 -p tcp --dport 80 -m conntrack --ctstate NEW -j ACCEPT
sudo iptables -C INPUT -p tcp --dport 443 -m conntrack --ctstate NEW -j ACCEPT || \
  sudo iptables -I INPUT 1 -p tcp --dport 443 -m conntrack --ctstate NEW -j ACCEPT
```

Para persistir as regras em um ambiente administrado por iptables, confira se `netfilter-persistent` já está instalado; se não, `sudo apt install iptables-persistent`. Em seguida:

```bash
sudo netfilter-persistent save
```

Se o servidor já usa UFW ativo, administre pelo UFW, por exemplo `sudo ufw allow 8883/tcp`, e abra 80/443 apenas se necessário. Não habilite UFW por cima das regras da OCI sem planejar a migração; não faça flush de iptables nem feche a sessão SSH antes de testar uma segunda conexão. As regras acima são exemplos para uma VM dedicada, não um script universal de firewall.

## 8. Configurar certificados TLS do MQTT

O firmware valida o certificado do servidor usando `CA_CERT`. Não utilize `setInsecure()`. Para reproduzir sem domínio, pode-se criar uma CA privada e um certificado de servidor com SAN contendo o IP público da VPS. A CA abaixo é específica para o laboratório; em ambiente real mantenha sua chave privada fora da VPS e planeje renovação.

Bash na VPS, entre em um diretório protegido (o `sudo -i` abre um shell root; saia dele ao finalizar):

```bash
sudo -i
umask 077
mkdir -p /root/boia-pki
cd /root/boia-pki
IP_VPS=IP_PUBLICO_DA_VPS  # substitua antes de executar os comandos seguintes
```

Crie a CA (será solicitada uma passphrase para proteger a chave da CA):

```bash
openssl genrsa -aes256 -out ca.key 3072
openssl req -x509 -new -sha256 -key ca.key -days 3650 \
  -subj '/CN=Boia Lab CA' \
  -addext 'basicConstraints=critical,CA:TRUE' \
  -addext 'keyUsage=critical,keyCertSign,cRLSign' -out ca.crt
```

Crie a chave e a solicitação do servidor. A chave do servidor não tem passphrase para permitir a inicialização automática do Mosquitto e deve ficar protegida por permissões.

```bash
openssl genrsa -out server.key 2048
openssl req -new -key server.key -out server.csr -subj "/CN=$IP_VPS"
cat > server.ext <<EXT
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=IP:$IP_VPS
EXT
openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key \
  -CAcreateserial -out server.crt -days 365 -sha256 -extfile server.ext
openssl verify -CAfile ca.crt server.crt
openssl x509 -in server.crt -noout -dates -ext subjectAltName
```

Se `MQTT_HOST` for um nome DNS, inclua `DNS:seu-dominio` no SAN (por exemplo `subjectAltName=IP:$IP_VPS,DNS:mqtt.seu-dominio`), e use o mesmo nome no firmware. Se o IP mudar, emita novo certificado compatível com o novo endereço; não desative a verificação. Renove antes do vencimento.

Instale os arquivos usados pelo Mosquitto e disponibilize apenas o certificado público da CA para download via SCP:

```bash
install -d -o root -g mosquitto -m 0750 /etc/mosquitto/certs
install -o root -g mosquitto -m 0644 ca.crt /etc/mosquitto/certs/ca.crt
install -o root -g mosquitto -m 0644 server.crt /etc/mosquitto/certs/server.crt
install -o root -g mosquitto -m 0640 server.key /etc/mosquitto/certs/server.key
install -o ubuntu -g ubuntu -m 0644 ca.crt /home/ubuntu/boia-ca.crt
exit
```

No PowerShell, baixe o certificado:

```powershell
scp minha-vps:/home/ubuntu/boia-ca.crt .\boia-ca.crt
```

O ESP32 precisa do conteúdo de `ca.crt`, não de `server.key` nem de `ca.key`. A CA privada é independente de um certificado público HTTPS utilizado futuramente pelo Nginx.

## 9. Configurar usuários e ACLs do Mosquitto

### 9.1 Criar credenciais

Na VPS, se for uma instalação nova, crie o arquivo somente se ainda não existir. Não utilize `-c` sobre um arquivo que já contenha usuários.

```bash
if ! sudo test -f /etc/mosquitto/passwd; then
  sudo install -o root -g mosquitto -m 0640 /dev/null /etc/mosquitto/passwd
fi
sudo mosquitto_passwd /etc/mosquitto/passwd boia01
sudo mosquitto_passwd /etc/mosquitto/passwd central
sudo mosquitto_passwd /etc/mosquitto/passwd painel
sudo mosquitto_passwd /etc/mosquitto/passwd notifier
sudo chown root:mosquitto /etc/mosquitto/passwd
sudo chmod 640 /etc/mosquitto/passwd
```

Cada comando solicita a senha e a confirmação. Use senhas distintas e fortes. O arquivo passwd contém hashes, não a senha em texto simples. Para redefinir uma senha, repita o comando sem `-c` e atualize o respectivo cliente.

### 9.2 Criar a ACL

ACL (Access Control List) define quem pode publicar ou receber mensagens em cada tópico. A autenticação responde "quem é o cliente?"; a autorização responde "o que ele pode fazer?".

```bash
if sudo test -f /etc/mosquitto/aclfile; then
  sudo cp -p /etc/mosquitto/aclfile /etc/mosquitto/aclfile.bak
fi
sudo nano /etc/mosquitto/aclfile
```

Conteúdo para os quatro usuários da versão final (comentários em inglês). Se a VPS já hospeda outros projetos, preserve seus blocos e substitua os antigos destes quatro usuários. Remova permissões amplas antigas que contrariem a separação proposta.

```conf
# ============================================================
# BUOY - ESP32 DEVICE
# ============================================================
user boia01

# Write permissions - Device health, state and event snapshots
topic write sm/g01/boia01/heartbeat
topic write sm/g01/boia01/telemetry
topic write sm/g01/boia01/state
topic write sm/g01/boia01/alarm
topic write sm/g01/boia01/status
topic write sm/g01/boia01/ack

# Read permissions - Commands, configuration and wall station health
topic read sm/g01/boia01/cmd
topic read sm/g01/boia01/set/threshold_a
topic read sm/g01/boia01/set/threshold_w
topic read sm/g01/boia01/central/hb

# ============================================================
# WALL STATION - LOCAL ALARM AND DEVICE CONTROL
# ============================================================
user central

# Read permissions - Device heartbeat, alarm, status and acknowledgements
topic read sm/g01/boia01/heartbeat
topic read sm/g01/boia01/alarm
topic read sm/g01/boia01/status
topic read sm/g01/boia01/ack

# Write permissions - Device commands and station heartbeat
topic write sm/g01/boia01/cmd
topic write sm/g01/boia01/central/hb

# ============================================================
# MONITORING DASHBOARD - MONITORING AND CONFIGURATION
# ============================================================
user painel

# Read permissions - Health, telemetry and command results
topic read sm/g01/boia01/heartbeat
topic read sm/g01/boia01/telemetry
topic read sm/g01/boia01/state
topic read sm/g01/boia01/alarm
topic read sm/g01/boia01/status
topic read sm/g01/boia01/ack

# Write permissions - Threshold configuration only
topic write sm/g01/boia01/set/threshold_a
topic write sm/g01/boia01/set/threshold_w

# ============================================================
# NOTIFIER - TELEGRAM ALERT SERVICE
# ============================================================
user notifier

# Read permissions - Alarm notifications only
topic read sm/g01/boia01/alarm

# No write permissions granted
```

Salve (`Ctrl+O`, Enter, `Ctrl+X`). Ajuste as permissões:

```bash
sudo chown root:mosquitto /etc/mosquitto/aclfile
sudo chmod 640 /etc/mosquitto/aclfile
```

A ACL final é mais restrita que a V2 anterior: a central não consome `/telemetry` no JS final, e o painel só publica thresholds, não `/cmd`. Ambos assinam o wildcard do próprio prefixo (`sm/g01/boia01/#`); com a ACL padrão por arquivo, o Mosquitto filtra as mensagens entregues de acordo com as permissões. O notifier assina o tópico exato. Se houver plugins de autorização adicionais, valide seu comportamento.

### 9.3 Configurar os listeners

Confira a configuração existente:

```bash
sudo cat /etc/mosquitto/mosquitto.conf
sudo ls -l /etc/mosquitto/conf.d/
```

No Ubuntu, o arquivo principal costuma incluir `/etc/mosquitto/conf.d`. Preserve o include, o log, a persistência e demais opções do pacote; não duplique listeners ou diretivas de autenticação já existentes. Para uma instalação nova, crie `broker.conf`; para a existente, faça backup antes de substituir.

```bash
sudo nano /etc/mosquitto/conf.d/broker.conf
```

```conf
# Shared authentication and authorization
per_listener_settings false
allow_anonymous false
password_file /etc/mosquitto/passwd
acl_file /etc/mosquitto/aclfile

# Local MQTT for diagnosis
listener 1883 127.0.0.1
protocol mqtt

# External MQTT over TLS for ESP32
listener 8883 0.0.0.0
protocol mqtt
cafile /etc/mosquitto/certs/ca.crt
certfile /etc/mosquitto/certs/server.crt
keyfile /etc/mosquitto/certs/server.key
require_certificate false

# Internal MQTT over WebSocket, exposed only through Nginx
listener 9001 127.0.0.1
protocol websockets
```

`require_certificate false` significa que os clientes não precisam de certificado individual (mTLS); a conexão 8883 continua criptografada e exige usuário/senha. Os clientes validam o certificado do servidor usando a CA. Este exemplo usa a configuração tradicional de ACL/password file do Mosquitto do Ubuntu; versões futuras podem recomendar plugins específicos. Preserve `persistence true` se quiser que o broker persista valores retidos conforme sua política de gravação; isso não cria um log histórico.

### 9.4 Aplicar e validar

```bash
sudo systemctl restart mosquitto
sudo systemctl status mosquitto --no-pager
sudo ss -lntp | grep -E ':(1883|8883|9001)\b'
sudo journalctl -u mosquitto -n 50 --no-pager
```

Esperado: 1883 e 9001 acessíveis apenas por loopback; 8883 acessível por IPv4 externo. Se o restart falhar, consulte os logs antes de abrir novas portas. Em algumas versões/builds do Mosquitto, WebSocket depende de suporte libwebsockets; confirme que o listener iniciou.

Teste local de assinatura:

```bash
read -rsp 'Senha do painel: ' MQTT_PASS; echo
mosquitto_sub -h 127.0.0.1 -p 1883 -u painel -P "$MQTT_PASS" \
  -t 'sm/g01/boia01/#' -v -d
# Ctrl+C para sair
unset MQTT_PASS
```

`CONNACK` bem-sucedido e `SUBACK` indicam autenticação e assinatura. Mensagens dependem de um ESP32 conectado ou valores retidos. A opção `-P` pode expor a senha temporariamente na lista de processos; use apenas em terminal de administração confiável (não cole a senha literal no histórico).

Teste TLS na própria VPS substituindo o IP por aquele do SAN (o servidor precisa ser alcançável por esse endereço; se não houver hairpin, teste de outro computador com mosquitto-clients):

```bash
openssl s_client -connect IP_PUBLICO_DA_VPS:8883 \
  -CAfile /etc/mosquitto/certs/ca.crt \
  -verify_ip IP_PUBLICO_DA_VPS -verify_return_error </dev/null
```

Esperado: `Verify return code: 0 (ok)`. Se usar DNS, troque `-verify_ip` por `-verify_hostname seu-dominio` e adicione `-servername seu-dominio`. A verificação TLS não valida credenciais MQTT; são etapas distintas.

Depois de editar somente senhas/ACLs, `sudo systemctl reload mosquitto` normalmente recarrega esses arquivos. Para alterações de listeners, use restart; todos os clientes serão temporariamente desconectados. Para acompanhar erros, `sudo journalctl -u mosquitto -f` ou `sudo tail -f /var/log/mosquitto/mosquitto.log` se o log estiver nesse arquivo.

## 10. Configurar Nginx e o WebSocket MQTT

Na VPS, crie um site para servir os arquivos estáticos e encaminhar `/mqtt`. Se já existe um site que atende à bóia, aproveite-o e adicione ou corrija somente o bloco `location /mqtt`; não crie dois servidores default para a mesma porta. Para uma VPS nova dedicada:

```bash
sudo nano /etc/nginx/sites-available/boia
```

```nginx
server {
    listen 80 default_server;
    server_name _;
    root /var/www/html;
    index index.html;

    location / {
        try_files $uri $uri/ =404;
    }

    location = /mqtt {
        proxy_pass http://127.0.0.1:9001/;
        proxy_http_version 1.1;
        proxy_set_header Upgrade $http_upgrade;
        proxy_set_header Connection "upgrade";
        proxy_set_header Host $host;
        proxy_read_timeout 120s;
        proxy_send_timeout 120s;
        proxy_buffering off;
    }
}
```

O `proxy_pass` com `/` final reescreve o caminho `/mqtt` para `/` no listener local. As portas 1883 e 9001 não precisam ser acessíveis diretamente pela internet. O Nginx não substitui o broker; apenas transporta os frames WebSocket.

Habilite o site. Em uma instalação nova, desabilite somente o link do site default distribuído pelo pacote (não faça isso se ele hospedar outros serviços que você deseja manter):

```bash
sudo ln -sfn /etc/nginx/sites-available/boia /etc/nginx/sites-enabled/boia
sudo rm -f /etc/nginx/sites-enabled/default
sudo nginx -t
sudo systemctl enable --now nginx
sudo systemctl reload nginx
```

`nginx -t` deve retornar que a sintaxe e o teste da configuração são bem-sucedidos. Não aplique reload se houver erro.

Teste um upgrade WebSocket local, sem senha MQTT:

```bash
curl -i --http1.1 --max-time 5 \
  -H 'Connection: Upgrade' \
  -H 'Upgrade: websocket' \
  -H 'Sec-WebSocket-Version: 13' \
  -H 'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==' \
  -H 'Sec-WebSocket-Protocol: mqtt' \
  http://127.0.0.1/mqtt
```

Esperado: `HTTP/1.1 101 Switching Protocols` (curl pode atingir o timeout porque não é um cliente MQTT completo). Isso testa apenas o upgrade, não o login. Um `404` indica possível rota errada; um `502` indica que o Nginx não conseguiu comunicar-se com o upstream. Consulte `sudo tail -n 50 /var/log/nginx/error.log`.

### 10.1 Acesso seguro aos frontends: escolha uma opção

**Opção A — túnel SSH (recomendada para reproduzir em laboratório sem domínio).** As páginas e o MQTT WebSocket circulam dentro do túnel criptografado; não é necessário expor a porta 80 na OCI. Em outro PowerShell, mantenha este comando aberto:

```powershell
ssh -N -L 127.0.0.1:8080:127.0.0.1:80 minha-vps
```

No navegador use `http://localhost:8080/v2/...`; nos formulários MQTT escolha `ws`, host `localhost`, porta `8080`, path `/mqtt` (o painel já fixa o path). O trecho `127.0.0.1:8080` limita o túnel ao próprio computador. Ao alterar o protocolo, o formulário pode trocar a porta automaticamente; ajuste a porta depois de selecionar o protocolo. O ESP32 continua conectando diretamente em 8883, não passa pelo túnel. O notificador na VPS usa o endpoint local `ws://127.0.0.1/mqtt`, sem túnel adicional.

**Opção B — HTTPS/WSS público (recomendada para acesso remoto permanente).** Requer domínio real, DNS A apontando para a VPS e portas necessárias acessíveis. O Nginx deve receber esse domínio em `server_name`. Uma opção no Ubuntu é instalar Certbot com integração Nginx, emitir um certificado público e habilitar redirecionamento HTTP→HTTPS:

```bash
sudo apt install -y certbot python3-certbot-nginx
# Antes do comando abaixo, ajuste server_name no arquivo do Nginx e valide nginx -t.
sudo certbot --nginx -d meu-dominio.example
sudo nginx -t
sudo systemctl reload nginx
sudo certbot renew --dry-run
```

Substitua o domínio de exemplo antes de executar; siga os requisitos da autoridade certificadora e as instruções atuais do Certbot. Garanta que o bloco HTTPS continue incluindo `/mqtt`. No navegador use `https://meu-dominio.example/v2/...`, e no formulário `wss`, host `meu-dominio.example`, porta `443`, path `/mqtt`. Uma página HTTPS bloqueia WebSocket inseguro (mixed content). O certificado público do Nginx é independente da CA privada do MQTT TLS 8883.

Se redirecionar todo o tráfego HTTP para HTTPS, o notifier também deve usar `wss://meu-dominio.example/mqtt` (ou um listener Nginx exclusivamente local configurado para WS); não dependa de redirecionamento na abertura do WebSocket. Para o caminho WSS público, o serviço usa a confiança de certificados do sistema via `ssl.create_default_context()`.

**Opção C — HTTP/WS direto pelo IP (somente laboratório controlado).** É a configuração padrão de host e porta dos HTML/JS originais. Use `http://IP_PUBLICO_DA_VPS/v2/...` e `ws`, IP público, porta `80`, `/mqtt` apenas em ambiente de teste isolado. HTTP/WS pela internet não criptografa as credenciais MQTT nem o conteúdo das mensagens. Para uso habitual, adote A ou B.

## 11. Publicar os dois frontends

Os dois frontends são estáticos, sem etapa de build. Preserve `shared/` no mesmo nível de `wall-station/` e `monitoring-dashboard/`, pois as páginas usam `../shared/base.css` e `../shared/mqtt-loader.js`. Os CSS e JS de cada página usam caminhos relativos locais.

### 11.1 Enviar somente os arquivos públicos

Abra PowerShell na raiz do repositório descompactado (`sistemas-microprocessados/`), onde existe a pasta `services/`:

```powershell
Get-ChildItem .\services
ssh minha-vps 'mkdir -p ~/boia-web-deploy'
scp -r .\services\shared .\services\wall-station .\services\monitoring-dashboard minha-vps:boia-web-deploy/
```

Na VPS:

```bash
sudo mkdir -p /var/www/html/v2
sudo cp -r ~/boia-web-deploy/shared ~/boia-web-deploy/wall-station \
  ~/boia-web-deploy/monitoring-dashboard /var/www/html/v2/
sudo chown -R root:root /var/www/html/v2/shared \
  /var/www/html/v2/wall-station /var/www/html/v2/monitoring-dashboard
sudo find /var/www/html/v2/{shared,wall-station,monitoring-dashboard} -type d -exec chmod 755 {} +
sudo find /var/www/html/v2/{shared,wall-station,monitoring-dashboard} -type f -exec chmod 644 {} +
```

Não copie `services/firmware`, `services/notifier`, `.git`, `.env`, `config.h` nem `node_modules` para `/var/www/html`. A raiz pública deve conter apenas assets que podem ser baixados pelo navegador.

### 11.2 Disponibilizar MQTT.js localmente

O ZIP não contém `mqtt.min.js`. Cada página primeiro tenta carregá-lo de sua própria pasta; se não estiver disponível, `shared/mqtt-loader.js` tenta a CDN jsDelivr na versão 5.10.1. Para reduzir a dependência externa durante o uso e evitar um 404 inicial, faça o download na VPS:

```bash
curl -fL https://cdn.jsdelivr.net/npm/mqtt@5.10.1/dist/mqtt.min.js -o /tmp/boia-mqtt.min.js
sudo install -m 644 /tmp/boia-mqtt.min.js /var/www/html/v2/wall-station/mqtt.min.js
sudo install -m 644 /tmp/boia-mqtt.min.js /var/www/html/v2/monitoring-dashboard/mqtt.min.js
```

Em ambiente de produção, valide a integridade da dependência segundo seu processo de supply chain. Se preferir o fallback, mantenha acesso à CDN no navegador.

### 11.3 Estrutura e URLs

```text
/var/www/html/v2/
├── shared/
│   ├── base.css
│   └── mqtt-loader.js
├── wall-station/
│   ├── wall-station.html
│   ├── wall-station.css
│   ├── wall-station.js
│   └── mqtt.min.js
└── monitoring-dashboard/
    ├── monitoring-dashboard.html
    ├── monitoring.css
    ├── monitoring-dashboard.js
    └── mqtt.min.js
```

A central estará em `/v2/wall-station/wall-station.html` e o painel em `/v2/monitoring-dashboard/monitoring-dashboard.html`. Não foi criado `index.html` no diretório V2; use as URLs completas. O endpoint MQTT permanece `/mqtt`, não `/v2/mqtt`.

Valide os arquivos a partir da VPS (se HTTP foi redirecionado, teste pelo domínio HTTPS):

```bash
for path in shared/base.css shared/mqtt-loader.js \
  wall-station/wall-station.html wall-station/wall-station.css wall-station/wall-station.js \
  wall-station/mqtt.min.js \
  monitoring-dashboard/monitoring-dashboard.html monitoring-dashboard/monitoring.css \
  monitoring-dashboard/monitoring-dashboard.js monitoring-dashboard/mqtt.min.js; do
  curl -s -o /dev/null -w "%{http_code} $path\n" "http://127.0.0.1/v2/$path"
done
```

Todos devem retornar 200 no modo HTTP. Se alterar somente arquivos HTML/CSS/JS, basta repetir a cópia; não precisa reiniciar o Nginx. Abra as ferramentas do navegador (F12 → Network) para conferir 404, JavaScript e WebSocket. Use Ctrl+F5 se houver cache antigo.

### 11.4 Ajustar endereço padrão se desejar

Os dois frontends contêm um IP de demonstração predefinido. Não é necessário editar código para conectar a outra VPS: preencha host, porta e protocolo no formulário. Para tornar os defaults permanentes, altere o valor inicial em `wall-station.html` e o trecho ao final de `wall-station.js`, e em `monitoring-dashboard.html` e a função `defaults()` de `monitoring-dashboard.js`. O dashboard fixa `BASE = "sm/g01/boia01"`; a central possui campo editável de prefixo. Se mudar o prefixo, atualize também firmware, ACLs e variável `MQTT_TOPIC` do notifier.

Nunca coloque senhas padrão no JavaScript, no HTML ou no URL. Os formulários devem receber as credenciais dos respectivos usuários em tempo de execução.

## 12. Preparar o Arduino IDE e enviar o firmware

### 12.1 Instalar a plataforma ESP32

1. Instale o Arduino IDE 2.x em <https://www.arduino.cc/en/software>.
2. Abra **File → Preferences** (Arquivo → Preferências). Em *Additional Boards Manager URLs*, adicione a URL estável da Espressif, preservando outras URLs:

   ```text
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```

3. Abra **Tools → Board → Boards Manager**. Pesquise por `esp32` e instale a plataforma **esp32 by Espressif Systems**. Registre a versão utilizada para reprodução futura; o repositório não fixa a versão do core Arduino.
4. Abra **Library Manager**, procure **PubSubClient** (Nick O'Leary) e instale. `Wire`, `WiFi`, `WiFiClientSecure` e FreeRTOS vêm com o core ESP32; não precisa instalar uma biblioteca externa do MPU porque o código acessa seus registradores diretamente.
5. Conecte a placa via cabo USB de dados. Em **Tools → Board**, escolha **ESP32 Dev Module** para um DevKit WROOM-32 genérico (ou o perfil exato da sua placa). Escolha a porta COM correta em **Tools → Port**. Se não aparecer, verifique cabo e driver USB-UART (CP210x ou CH340 conforme o hardware). Em ESP32-WROOM-32 normalmente o upload usa USB-UART; não escolha ESP32-S2/C3 ou opção single-core.

### 12.2 Abrir o sketch correto

Abra `services/firmware/firmware.ino` pelo Arduino IDE, mantendo o nome da pasta `firmware` e todo o diretório `src/` dentro dela. O IDE compila os `.cpp` da pasta `src` recursivamente. Não abra um `.cpp` isolado nem mova apenas o `.ino` para outro diretório.

No PowerShell, na raiz do projeto, crie um `config.h` próprio a partir do modelo. Se já existe um arquivo local que deseja manter, faça backup fora do repositório antes de substituí-lo:

```powershell
Copy-Item .\services\firmware\config.example.h .\services\firmware\config.h
notepad .\services\firmware\config.h
```

### 12.3 Configurar o `config.h`

Edite os placeholders abaixo; os valores são exemplos, não credenciais reais:

```cpp
#pragma once

#define WIFI_SSID "NOME_DA_REDE_2G4"
#define WIFI_PASSWORD "SENHA_WIFI"
#define MQTT_HOST "IP_PUBLICO_DA_VPS"
#define MQTT_PORT 8883
#define MQTT_USER "boia01"
#define MQTT_PASSWORD "SENHA_MQTT_DA_BOIA"
#define MQTT_PREFIX "sm/g01/boia01"
#define MQTT_CLIENT_ID "boia-01"
#define CENTRAL_TIMEOUT_MS 10000

static const char CA_CERT[] = R"EOF(
-----BEGIN CERTIFICATE-----
SUBSTITUIR_PELO_CONTEUDO_REAL_DA_CA
-----END CERTIFICATE-----
)EOF";
```

Abra `boia-ca.crt` que baixou na etapa de TLS. Substitua o bloco inteiro entre `R"EOF(` e `)EOF"` pelo PEM completo, incluindo as linhas BEGIN/END uma única vez. Não copie a chave privada. `MQTT_HOST` não contém `https://`, `mqtt://`, porta ou `/mqtt`. Se o dispositivo for outro ESP32, use client ID exclusivo e defina um prefixo correspondente com novas ACLs. Dois clientes com o mesmo ID derrubam a sessão um do outro.

O firmware usa Wi-Fi 2,4 GHz com SSID e senha. Para testar com hotspot de celular, habilite a opção de compatibilidade 2,4 GHz; rede institucional com portal cativo ou WPA Enterprise não está implementada. Permita saída TCP 8883 e NTP (UDP 123) na rede do ESP32. A placa precisa sincronizar seu relógio antes da validação TLS.

### 12.4 Compilar, carregar e testar

1. Clique em **Verify** (✓) e confira erros de compilação. Se ocorrer `PubSubClient.h: No such file or directory`, instale a biblioteca correta.
2. Clique em **Upload**. Se o WROOM não entrar automaticamente em modo de gravação, siga a sequência BOOT/EN da placa (em muitos DevKits, manter BOOT até iniciar a conexão de upload resolve). Solte BOOT depois do início. Não mantenha o botão do projeto pressionado durante reset.
3. Abra **Serial Monitor** em **115200 baud**. Pressione EN/RESET se necessário, deixando o sensor parado durante os primeiros 6 s.
4. Procure identificação MPU e os registros de calibração, conexão Wi-Fi, sincronização NTP e conexão MQTT. Exemplos de mensagens esperadas (valores ilustrativos):

   ```text
   [MPU] WHO_AM_I=0x68 (MPU-6050)
   Mantenha o sensor parado durante 6 s de calibracao.
   [Wi-Fi] OK. IP: 192.168.x.x
   Calibrado: ref=1.0000 g; bias=(...)
   [MQTT] Conectando a IP_PUBLICO_DA_VPS:8883
   [MQTT] Conectado!
   [MQTT] sm/g01/boia01/heartbeat | DESARMADO | sensor=OK
   ```

A ordem dos logs de calibração e Wi-Fi pode variar porque as tarefas são independentes. O log com `/heartbeat` não significa que somente heartbeat foi publicado naquela iteração: em transições também há telemetria e estado/alarme. Se houver falha de calibração, corrija a montagem/repouso e reinicie.

Confirme os tópicos no broker com `mosquitto_sub` como usuário `painel`, usando o comando da seção 9.4.

### 12.5 Onde alterar parâmetros de detecção

- `src/hardware/mpu6050.h`: pinos I2C e escalas; se modificar escalas, mantenha os registradores e fatores de conversão coerentes.
- `src/hardware/led.h` e `button.h`: GPIOs.
- `src/processing/rms.h`: janela RMS.
- `src/domain/thresholds.h`: padrões, faixas, fator de histerese e tempos de confirmação/estabilização.
- `src/tasks/network_task.cpp`: `HEARTBEAT_MS`.

Para experimentar sensibilidade, altere primeiro thresholds pelo painel quando DESARMADO; não é preciso recompilar para esse teste. Alterar a frequência de amostragem, DLPF, janela ou timeout exige avaliar novamente a detecção e a compatibilidade entre os consumidores. Não aumente o heartbeat da bóia para 15 s mantendo o timeout da central em 12 s, por exemplo.

## 13. Operar central e painel

Abra a URL completa de cada frontend conforme o modo de acesso escolhido na seção 10.1. Para o túnel SSH:

- Central: <http://localhost:8080/v2/wall-station/wall-station.html>
- Painel: <http://localhost:8080/v2/monitoring-dashboard/monitoring-dashboard.html>

| Campo | Central | Painel |
| --- | --- | --- |
| Protocolo | `ws` | `ws` |
| Host | `localhost` | `localhost` |
| Porta | `8080` | `8080` |
| Path | `/mqtt` | fixo `/mqtt` |
| Usuário | `central` | `painel` |
| Senha | senha própria da central | senha própria do painel |
| Prefixo | `sm/g01/boia01` | fixo no JavaScript |

No modo WSS, substitua protocolo, host e porta conforme a seção 10.1. Não utilize a conta `boia01` em nenhum frontend.

**Central:** clique em ativar para liberar o áudio e conectar ao MQTT. Aguarde dois heartbeats progressivos (em repouso, podem levar aproximadamente 5–10 s dependendo do instante da conexão). Mantenha a aba visível, o navegador ativo e a máquina sem suspensão. Confira volume e saída de som; use o teste do LED pelo comando TEST quando desarmado. A página solicita wake lock quando disponível, mas o suporte depende do navegador/contexto; não é garantia de funcionamento contínuo. O botão de reconhecimento ACK solicita o encerramento do alarme, que só será refletido com confirmação do firmware por heartbeat.

**Painel:** clique em conectar e acompanhe heartbeat, estado, sensor e central. A telemetria completa é orientada a eventos; aguarde uma mudança de estado para visualizar o JSON. O histórico exibido no navegador é volátil. Para testar alteração de thresholds, deixe DESARMADO, informe valores nas faixas e aplique. Confira o ACK (`accepted:SET_A`, `accepted:SET_W`) no log e a telemetria com os novos valores. Um ACK de formato/filas pode indicar erro (`rejected:format`, `rejected:queue_full`); um `rejected:SET_A`/`SET_W` indica que o detector não aceitou a mudança. O painel não implementa botão de ARM/DISARM nem precisa de permissão `/cmd`.

## 14. Criar o bot Telegram

O Telegram é um canal de alerta remoto complementar. A central de parede é responsável pelo aviso sonoro local no navegador; o notificador não participa do detector nem controla o ESP32.

### 14.1 Criar token e chat ID

1. No Telegram, abra o bot oficial **@BotFather**.
2. Envie `/newbot`, escolha nome e username (normalmente termina em `bot`) e guarde o token retornado em local seguro.
3. Abra a conversa com seu novo bot e clique **Start** ou envie `/start`. O bot não pode iniciar arbitrariamente uma conversa privada sem essa interação.
4. Obtenha o `chat_id` usando `getUpdates` da Bot API. Para um grupo, adicione o bot ao grupo e envie um comando dirigido a ele; o ID do grupo pode ser negativo.

Na VPS, para um bot novo sem webhook configurado, rode este exemplo interativo. Ele não grava o token no histórico nem imprime a resposta inteira:

```bash
python3 - <<'PY'
import getpass, json
from urllib.request import urlopen

token = getpass.getpass('Token do bot: ')
try:
    with urlopen(f'https://api.telegram.org/bot{token}/getUpdates', timeout=20) as r:
        data = json.load(r)
    for update in data.get('result', []):
        msg = update.get('message', {})
        chat = msg.get('chat', {})
        if 'id' in chat:
            print('chat_id:', chat['id'], '| tipo:', chat.get('type'))
except Exception:
    print('Falha ao consultar Bot API; confira token, rede e webhook.')
PY
```

Se não aparecer ID, envie outra mensagem ao bot e repita. `getUpdates` não funciona enquanto houver webhook ativo; não remova webhook de outro sistema sem autorização. Use um bot exclusivo para este projeto. Não publique a URL com o token, prints de credenciais ou o arquivo `.env`. Se o token vazar, revogue-o pelo BotFather.

## 15. Subir o notificador Python na VPS

### 15.1 Enviar os arquivos do serviço

Na raiz local do projeto, PowerShell:

```powershell
ssh minha-vps 'mkdir -p ~/boia-notifier-deploy'
scp .\services\notifier\notifier.py .\services\notifier\pyproject.toml .\services\notifier\uv.lock .\services\notifier\.env.example minha-vps:boia-notifier-deploy/
scp -r .\services\notifier\tests minha-vps:boia-notifier-deploy/
```

Envie apenas o modelo de ambiente, não copie o `.env` local. O notificador não pertence à raiz pública do Nginx. Na VPS, crie seu diretório e uma conta de sistema dedicada à execução:

```bash
sudo install -d -o ubuntu -g ubuntu -m 0755 /opt/boia-notifier
cp ~/boia-notifier-deploy/{notifier.py,pyproject.toml,uv.lock,.env.example} /opt/boia-notifier/
cp -r ~/boia-notifier-deploy/tests /opt/boia-notifier/
if ! id boia-notifier >/dev/null 2>&1; then
  sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin boia-notifier
fi
cd /opt/boia-notifier
```

`ubuntu` é o usuário de deploy neste exemplo; `boia-notifier` é o usuário Linux de execução, distinto do usuário MQTT `notifier`. Se já houver uma instalação, preserve o `.env` e não sobrescreva o diretório sem backup.

### 15.2 Instalar dependências com uv

O projeto utiliza `pyproject.toml` (dependências e requisito Python >= 3.11) e `uv.lock` (versões fixadas). O Python padrão do Ubuntu 24.04 atende ao requisito. Instale `uv` no usuário de deploy conforme a documentação oficial; por exemplo:

```bash
curl -LsSf https://astral.sh/uv/install.sh -o /tmp/uv-install.sh
less /tmp/uv-install.sh  # inspecione o instalador; q para sair
sh /tmp/uv-install.sh
export PATH="$HOME/.local/bin:$PATH"
uv --version
cd /opt/boia-notifier
umask 022
uv sync --locked --no-dev --python /usr/bin/python3
```

O comando cria `.venv` local e instala o `paho-mqtt` conforme o lockfile. O uso do Python do sistema evita depender de um interpretador localizado dentro da home privada de `ubuntu`. A biblioteca padrão Python é usada para HTTPS/Telegram, portanto não é necessário instalar Flask, FastAPI, `requests` ou um servidor WebSocket. Se o lockfile não puder ser resolvido, verifique versão do uv e acesso ao PyPI antes de alterar as versões; não regenere automaticamente o lockfile de uma entrega que deseja reproduzir.

### 15.3 Criar o arquivo de configuração `.env`

Ainda na VPS:

```bash
cd /opt/boia-notifier
if [ ! -e .env ]; then
  (umask 077; cp .env.example .env)
fi
chmod 600 .env
nano .env
```

Preencha exatamente as variáveis do código final:

```dotenv
MQTT_WS_URL=ws://127.0.0.1/mqtt
MQTT_TOPIC=sm/g01/boia01/alarm
MQTT_USERNAME=notifier
MQTT_PASSWORD="SENHA_MQTT_DO_NOTIFIER"
TELEGRAM_BOT_TOKEN="TOKEN_FORNECIDO_PELO_BOTFATHER"
TELEGRAM_CHAT_ID="ID_DO_CHAT"
```

A primeira linha é para Nginx HTTP ativo no loopback, sem redirecionamento. Se a VPS usa HTTPS/WSS com redirecionamento, utilize `MQTT_WS_URL=wss://meu-dominio.example/mqtt`. Se preferir conectar diretamente ao listener WebSocket local do Mosquitto, o equivalente é `ws://127.0.0.1:9001/`; o código aceita essa URL e assim o serviço não depende do proxy HTTP. Não use `mqtt://`, porta 1883 ou porta 8883 com este cliente, pois ele foi implementado com `transport="websockets"`. Use valores corretamente escapados no arquivo de ambiente; prefira senhas fortes com caracteres ASCII que não gerem ambiguidades de quoting entre dotenv e systemd.

O `notifier.py` lê `os.environ`: **ele não carrega `.env` sozinho**. Para desenvolvimento use o argumento `--env-file` do uv; para execução contínua use `EnvironmentFile` no systemd, como abaixo. Não publique o `.env` nem o coloque sob `/var/www/html`.

### 15.4 Executar em primeiro plano

```bash
cd /opt/boia-notifier
uv run --locked --no-dev --env-file .env python notifier.py
```

Saída esperada quando o MQTT aceitar a conexão:

```text
INFO Conectado; assinatura solicitada em sm/g01/boia01/alarm
```

O serviço pode receber o último alarme retido imediatamente após assinar. Um `1` ativa o worker de envio; se a API aceitar, registra `Telegram confirmou o envio`. Encerre com Ctrl+C antes de iniciar a unidade systemd para não duplicar notificações com dois processos.

### 15.5 Executar continuamente com systemd

Crie uma unidade de serviço. Ela utiliza o interpretador da `.venv` já criada e injeta o `.env` sem depender de um terminal SSH aberto:

```bash
sudo nano /etc/systemd/system/boia-notifier.service
```

```ini
[Unit]
Description=Boia Conectada - Telegram Alarm Notifier
Wants=network-online.target
After=network-online.target mosquitto.service nginx.service

[Service]
Type=simple
User=boia-notifier
Group=boia-notifier
WorkingDirectory=/opt/boia-notifier
EnvironmentFile=/opt/boia-notifier/.env
Environment=PYTHONUNBUFFERED=1
Environment=PYTHONDONTWRITEBYTECODE=1
ExecStart=/opt/boia-notifier/.venv/bin/python /opt/boia-notifier/notifier.py
Restart=on-failure
RestartSec=5s
KillSignal=SIGINT
TimeoutStopSec=30s
NoNewPrivileges=true
PrivateTmp=true

[Install]
WantedBy=multi-user.target
```

O systemd lê o EnvironmentFile como administrador e entrega as variáveis ao processo; o arquivo pode permanecer 0600, pertencente ao usuário `ubuntu`. O usuário do serviço precisa de acesso de leitura/execução ao código e ao ambiente virtual, não de permissão para publicar no MQTT nem para acessar o `.env` diretamente. Confirme que o interpretador funciona sob esse usuário:

```bash
sudo -u boia-notifier /opt/boia-notifier/.venv/bin/python -c 'import paho.mqtt.client; print("MQTT OK")'
sudo systemctl daemon-reload
sudo systemctl enable --now boia-notifier
sudo systemctl status boia-notifier --no-pager
sudo journalctl -u boia-notifier -f
```

`enable` configura inicialização automática; `--now` inicia o serviço neste momento. Fechar SSH não encerra o serviço. O `Restart=on-failure` reinicia em falhas do processo; o Paho também tenta reconectar ao broker com atraso entre 1 e 60 s.

Após alterar `.env`, reinicie o serviço (as variáveis são lidas no início):

```bash
sudo systemctl restart boia-notifier
sudo journalctl -u boia-notifier -n 50 --no-pager
```

Após editar apenas a unidade `.service`, use `sudo systemctl daemon-reload` antes do restart. Para atualizar código, pare o serviço, envie os arquivos novamente, preserve `.env`, execute `uv sync --locked --no-dev --python /usr/bin/python3` no diretório e inicie o serviço.

## 16. Validação integrada (checklist)

Realize os ensaios em bancada, sem pessoas dependendo da bóia como proteção. Combine previamente o teste de sirene/Telegram com os envolvidos. Evite simular alarmes publicando manualmente `/alarm` no prefixo real; valide com o hardware ou um ambiente MQTT isolado de teste.

| Etapa | Procedimento | Resultado esperado |
| --- | --- | --- |
| Infraestrutura | `systemctl status` e `ss -lntp` | Mosquitto/Nginx ativos; listeners corretos |
| TLS | Teste OpenSSL com a CA e SAN | Certificado válido para o host/IP |
| WebSocket | Upgrade HTTP e login no frontend | 101 e assinatura aceita |
| Calibração | Reinicie ESP32 parado | CALIBRANDO → DESARMADO após ~6 s |
| Heartbeat | Assine o tópico, sem movimento relevante | JSON de 9 campos aproximadamente a cada 5 s |
| Telemetria | Faça ARM ou outra transição válida | JSON de 16 campos junto do heartbeat de evento |
| Central | Ative e libere áudio | Dois heartbeats progressivos; `/central/hb` a cada 2 s quando operacional |
| Thresholds | Altere no painel em DESARMADO | ACK e JSON com valores aplicados |
| Estabilização | Envie ARM na central | ESTABILIZANDO → VIGIANDO após 3 s, janela pronta |
| Alarme | Produza movimento controlado acima do limiar por tempo suficiente | SUSPEITA → ALARME; LED, sirene, Telegram |
| Retenção | Pare o movimento, sem ACK | Alarme permanece ativo |
| Reconhecimento | Envie ACK | DESARMADO; alarme falso; sirene para após heartbeat confirmatório |
| Perda da central | Oculte a aba ou desative áudio/central | ESP32 deixa de considerar heartbeat válido e `central_ok` fica falso após timeout |
| Perda de conexão do ESP32 | Desconecte a rede em teste | Heartbeats param; central avisa falha técnica, preservando alarme conhecido |
| Reconexão | Restabeleça rede | `status online`, heartbeat e snapshot do estado atual |
| Notifier | Novo evento de alarme em bancada | Uma notificação por ativação observada; outro `1` não duplica enquanto processo ativo |
| Permissões | Teste os usuários conforme ACL | Central sem alteração de threshold; notifier sem escrita e sem acesso à telemetria |

Para observar mensagens do painel no terminal da VPS:

```bash
read -rsp 'Senha do painel: ' MQTT_PASS; echo
mosquitto_sub -h 127.0.0.1 -p 1883 -u painel -P "$MQTT_PASS" \
  -t 'sm/g01/boia01/#' -F '%I %t %p'
# Ctrl+C; depois:
unset MQTT_PASS
```

`%I` inclui timestamp de recebimento do cliente, útil para medir intervalos. O usuário `painel` não recebe `central/hb` pela ACL mínima proposta; para validar a chegada desse tópico, observe `central_ok` no heartbeat do ESP32 e, se necessário, crie temporariamente um usuário de diagnóstico com leitura específica e remova-o após o teste. Não relaxe permissões do notifier.

Para testar a assinatura específica do notifier:

```bash
read -rsp 'Senha do notifier: ' MQTT_PASS; echo
mosquitto_sub -h 127.0.0.1 -p 1883 -u notifier -P "$MQTT_PASS" \
  -t 'sm/g01/boia01/alarm' -v
# Ctrl+C; depois:
unset MQTT_PASS
```

O esperado é receber `0` ou `1`. A permissão de leitura de um tópico não implica escrita. Um SUBACK bem-sucedido para um wildcard não prova acesso a todos os tópicos; confirme a entrega efetiva. Com MQTT 3.1.1/QoS 0, uma publicação negada pode não produzir erro visível no cliente; confira broker e ausência de entrega. Teste negativas em ambiente de teste, não envie comandos perigosos a uma bóia armada.

### 16.1 Testes automatizados do repositório

Com Node.js instalado, na raiz do repositório, execute:

```bash
node scripts/test-monitoring-auth.cjs
node scripts/test-monitoring-heartbeat.cjs
node scripts/test-wall-auth.cjs
node scripts/test-wall-station.cjs
```

Esses scripts verificam comportamentos dos frontends em ambiente simulado. Para linters e formatação, instale as dependências de desenvolvimento (`npm ci`, `npm run lint`, `npm run format` — este último modifica arquivos). Não é necessário Node.js na VPS para as páginas funcionarem.

No diretório `services/notifier` local ou `/opt/boia-notifier` na VPS:

```bash
uv run --locked --no-dev python -m unittest discover -s tests -v
```

Os testes unitários do notifier exercitam transições e deduplicação em memória sem chamar Telegram. Não substituem teste ponta a ponta. Registre versões de Arduino core, PubSubClient, sistema operacional e firmware/commit na documentação de cada ensaio.

## 17. Diagnóstico de problemas comuns

| Sintoma | O que verificar |
| --- | --- |
| SSH timeout | IP público, VCN/subnet/route table, regras OCI 22, firewall do Ubuntu. |
| SSH permission denied | Usuário `ubuntu`, chave correta, chave pública cadastrada, alias. |
| Mosquitto não inicia | `journalctl -u mosquitto`, listeners duplicados, sintaxe, acesso do usuário mosquitto a passwd/ACL/certificados. |
| ESP32 não conecta ao Wi-Fi | SSID/senha, 2,4 GHz, hotspot, portal cativo ou WPA Enterprise não suportado. |
| `[NTP] Aguardando sincronizacao` | DNS e UDP 123 da rede do ESP32, hora do sistema. |
| MQTT `rc=-2` | Testar conectividade TCP 8883 da mesma rede, OCI, firewall, SAN, CA, validade do certificado; não desativar TLS para contornar. |
| MQTT credenciais recusadas | Usuário correto, senha redefinida, reload/restart do broker. |
| `WHO_AM_I` falha | SDA/SCL, GND comum, alimentação 3,3 V, AD0/endereço 0x68, cabo/conexão do MPU. |
| `calibracao_invalida` | Deixar sensor em repouso; corrigir montagem e reiniciar. |
| HTTP 404 nos frontends | Pasta `v2`, caminho completo, case-sensitive, CSS/JS compartilhados no mesmo nível. |
| WS 404 / 502 | `location = /mqtt`, upstream em 9001, `nginx -t`, logs, reload do Nginx. |
| Página HTTPS não conecta | Use `wss` e porta 443; certificado HTTPS válido. |
| Página sem MQTT.js | Arquivo local ou CDN disponível; ver console e Network. |
| Heartbeat recebido, mas painel sem telemetria | Comportamento esperado até transição/alteração de threshold ou reconexão da bóia; telemetria não é retida. |
| Central não envia heartbeat | Dois heartbeats progressivos, SUBACK, estado da conexão, aba visível e áudio liberado. |
| Threshold não muda | ESP32 desarmado, faixa válida, ACL de escrita, heartbeat recente; confira ACK e snapshot posterior. |
| Notifier sem alertas | `.env` carregado, token/chat ID, usuário `notifier`, tópico, WS/WSS, alarme `1` e logs. |
| Telegram repetiu mensagem após restart | Deduplicação é em memória; valor retido `1` reativa a entrega. |

Comandos úteis na VPS:

```bash
sudo ss -lntp
sudo systemctl status mosquitto nginx boia-notifier --no-pager
sudo journalctl -u mosquitto -n 80 --no-pager
sudo journalctl -u boia-notifier -n 80 --no-pager
sudo nginx -t
sudo tail -n 50 /var/log/nginx/error.log
sudo iptables -L INPUT -n -v --line-numbers
```

No PowerShell, preferencialmente conectado à mesma rede Wi-Fi do ESP32:

```powershell
Test-NetConnection IP_PUBLICO_DA_VPS -Port 8883
Test-NetConnection IP_PUBLICO_DA_VPS -Port 22
```

Esses testes verificam TCP, não autenticação nem TLS. Se o teste de 8883 falhar antes do handshake, investigar a rede e as regras de entrada primeiro. A causa pode ser bloqueio na rede de origem, Security List/NSG ou firewall local.

## 18. Operação, segurança e limitações

- Use credenciais independentes por serviço e ACLs específicas. Rotacione senhas com `mosquitto_passwd /etc/mosquitto/passwd USUARIO` (com sudo, sem `-c`), atualize clientes e recarregue o broker. Para a bóia, altere `config.h` e regrave o firmware; para o notifier, altere `.env` e reinicie o serviço.
- Faça backup seguro de configurações, CA/certificados e dados de implantação. Preserve chaves privadas fora da raiz web e fora do Git. `.gitignore` não remove segredos já commitados; revise histórico e rotacione se necessário.
- Mantenha HTTPS/WSS ou túnel SSH para acesso aos frontends; o MQTT do ESP32 usa TLS 8883. Planeje a renovação do certificado privado e, se aplicável, do HTTPS.
- A VPS, o broker e a central no navegador são pontos de falha. Não existe sirene física autônoma na montagem. A detecção local e LEDs não dependem de conexão, mas o alerta remoto depende.
- QoS 0, snapshots mais recentes e deduplicação volátil não garantem entrega de cada transição, exatamente uma notificação, ou trilha de auditoria. Após perda de rede, o sistema sincroniza o estado atual, não necessariamente todos os eventos ocorridos offline.
- O notifier atual só reage ao alarme binário e não confirma freshness por heartbeat. Um `1` retido pode ser antigo; o bot solicita verificação do local e não deve ser usado como prova de um evento atual.
- O heartbeat lightweight reduz tráfego sem sacrificar diagnóstico básico de aquisição. Telemetria orientada a eventos serve como log operacional de contexto, não como série temporal contínua. Futuras melhorias possíveis: persistência durável dos eventos, alertas de indisponibilidade separados, telemetria sob demanda e testes de falhas sistemáticos. Nenhuma dessas extensões faz parte do código final entregue.

## 19. Referências e base da documentação

Comportamento do firmware, frontends e notificador: arquivos da versão final `sistemas-microprocessados (3).zip`, em particular `thresholds.h`, `state_machine.cpp`, `network_task.cpp`, `mqtt_client.cpp`, `heartbeat.cpp`, `wall-station.js`, `monitoring-dashboard.js`, `notifier.py` e `.env.example`. Os valores e contratos descritos correspondem a esse código, não aos exemplos de versões anteriores. As configurações de OCI, Nginx, Mosquitto, certificados e systemd deste guia são uma receita de reprodução proposta, não arquivos exportados da VPS.

Referências oficiais para instalação e configuração:

- [Oracle Cloud — Creating an Instance](https://docs.oracle.com/en-us/iaas/Content/Compute/Tasks/launchinginstance.htm)
- [Oracle Cloud — Launching Your First Linux Instance](https://docs.oracle.com/en-us/iaas/Content/Compute/tutorials/first-linux-instance/overview.htm)
- [Oracle Cloud — Exemplo de firewall Ubuntu e netfilter-persistent](https://docs.oracle.com/en-us/iaas/Content/developer/apache-on-ubuntu/01oci-ubuntu-apache-summary.htm)
- [Mosquitto — mosquitto.conf](https://mosquitto.org/man/mosquitto-conf-5.html)
- [Mosquitto — mosquitto_passwd](https://mosquitto.org/man/mosquitto_passwd-1.html)
- [Nginx — WebSocket proxying](https://nginx.org/en/docs/http/websocket.html)
- [Certbot — instruções de instalação](https://certbot.eff.org/instructions)
- [Espressif — Arduino ESP32 installation](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)
- [uv — Locking and syncing](https://docs.astral.sh/uv/concepts/projects/sync/)
- [uv — Configuration files e dotenv](https://docs.astral.sh/uv/concepts/configuration-files/)
- [Telegram — From BotFather to Hello World](https://core.telegram.org/bots/tutorial)
- [Telegram — Bot API](https://core.telegram.org/bots/api)

**Escopo de validação desta documentação:** leitura estática do ZIP e execução dos quatro testes JavaScript incluídos (concluídos sem erros no ambiente de análise). Não houve acesso à conta OCI, implantação real, compilação/upload na placa ou envio de mensagens Telegram. Os testes Python dependem de paho-mqtt, ausente no ambiente de análise. O checklist é o roteiro para validação real após implantação.
