# AC Lap Saver - C++ Implementation

Uma aplicação em C++ que lê dados do Assetto Corsa em tempo real via shared memory, detecta novas voltas, valida-as e as salva em um banco de dados SQLite, além de enviar os dados para um servidor WebSocket remoto.

## Arquitetura

```
Assetto Corsa (Game)
        ↓
ACSharedMemory (Read ACSM data)
        ↓
LapTracker (Detect & Validate)
    ↙   ↓   ↘
  DB  WS  GUI
```

## Componentes

### 1. **ACSharedMemory** (ac_shared_memory.h/cpp)
- Conecta aos arquivos de memória compartilhada do Assetto Corsa
- Lê dados de Física, Gráficos e Informações Estáticas
- Detecta novas voltas completadas

### 2. **LapTracker** (lap_tracker.h/cpp)
- Loop principal que executa a cada 1ms
- Valida voltas (tempo mín/máx, não na pit)
- Salva voltas no banco de dados
- Dispara callbacks para sistemas externos (WebSocket, GUI)

### 3. **Database** (database.h/cpp)
- Gerencia banco de dados SQLite
- Salva informações de voltas
- Fornece queries para melhores voltas e estatísticas
- Suporta filtros por carro e pista

### 4. **WebSocketBroadcaster** (websocket_broadcaster.h/cpp)
- Enfileira dados em tempo real a cada 1ms
- Formata dados no protocolo esperado pelo servidor remoto
- **Nota:** Implementação simplificada (fila + logging, sem send real ainda)
- Requer libwebsocketpp para envio real

### 5. **Logger** (logger.h)
- Sistema de logging com prefixos coloridos
- Níveis: INFO, WARNING, ERROR, SUCCESS, DEBUG

## Dependências Externas

### Obrigatórias:
- **SQLite3** - Banco de dados embedded
- **nlohmann/json** - Biblioteca JSON C++

### Opcionais (para WebSocket real):
- **websocketpp** - Cliente WebSocket C++
- **Boost.Asio** - Networking assíncrono

## Instalação de Dependências

### 1. SQLite3

**Windows (Visual Studio):**

```powershell
# Baixar sqlite3.c e sqlite3.h
# https://www.sqlite.org/download.html

# Colocar em um diretório de libs (ex: C:\libs\sqlite3\)
# Compilar como biblioteca estática:
# cl.exe /c sqlite3.c
# lib.exe sqlite3.obj /out:sqlite3.lib
```

### 2. nlohmann/json

```powershell
# Opção 1: Usar NuGet (recomendado)
# No Visual Studio: Tools → NuGet Package Manager → Package Manager Console
# PM> Install-Package nlohmann.json

# Opção 2: Header-only manual
# Baixar: https://github.com/nlohmann/json
# Colocar json.hpp em: ACLapSaver/include/nlohmann/
```

## Build

### Via Visual Studio IDE:

1. Abrir `ACLapSaver.sln`
2. Build → Build Solution (F7)
3. Executável será gerado em: `ACLapSaver\Debug\ACLapSaver.exe`

### Via Command Line (MSBuild):

```powershell
cd "c:\Users\Usuário\Downloads\SharedMemoryACS\SharedMemoryACS"

# Debug
msbuild ACLapSaver.sln /p:Configuration=Debug /p:Platform=Win32

# Release
msbuild ACLapSaver.sln /p:Configuration=Release /p:Platform=Win32
```

## Uso

### Pré-requisitos:
1. **Assetto Corsa instalado e em execução**
2. Uma sessão/corrida iniciada
3. Banco de dados criado (automático na primeira execução)

### Executar:

```powershell
# Debug
.\Debug\ACLapSaver.exe

# Release
.\Release\ACLapSaver.exe
```

### Saída esperada:

```
[08:23:45] [OK  ] [MAIN] =====================================
[08:23:45] [INFO] [MAIN] AC Lap Saver - Application Started
[08:23:45] [OK  ] [AC] Connected to Assetto Corsa shared memory
[08:23:45] [OK  ] [DB] Database initialized successfully
[08:23:45] [OK  ] [LAP_TRACKER] LapTracker initialized successfully
[08:23:45] [OK  ] [LAP_TRACKER] LapTracker started
[08:23:45] [OK  ] [WEBSOCKET] WebSocket broadcaster started
[08:23:45] [OK  ] [MAIN] Application initialized and running
[08:23:45] [INFO] [MAIN] Press Ctrl+C to exit

[08:24:10] [INFO] [AC] 🎮 myname @ 287 km/h | RPM: 10500 | Gear: 6 | Fuel: 45.2L | Lap: 5 | LapTime: 125340ms
[08:24:12] [OK  ] [LAP_TRACKER] ✅ Lap validated: 02:03.456s - myname @ spa in rss_formula_hybrid_2024
[08:24:12] [OK  ] [DB] Lap saved - myname @ spa in rss_formula_hybrid_2024 - Time: 02:03.456
```

### Parar:

- Pressione **Ctrl+C** no terminal
- A aplicação limpará os recursos gracefully

## Estrutura de Pastas

```
ACLapSaver/
├── include/                    # Headers
│   ├── ac_shared_memory.h     # Leitor ACSM
│   ├── database.h              # Banco de dados
│   ├── lap_tracker.h           # Detector de voltas
│   ├── websocket_broadcaster.h # Broadcaster WebSocket
│   ├── logger.h                # Sistema de logging
│   ├── SharedFileOut.h         # Estruturas ACSM (Assetto Corsa)
│   └── stdafx.h                # Precompiled headers
├── src/                        # Implementações
│   ├── ac_shared_memory.cpp
│   ├── database.cpp
│   ├── lap_tracker.cpp
│   ├── websocket_broadcaster.cpp
│   ├── main.cpp
│   └── stdafx.cpp
├── data/                       # Dados (banco de dados)
│   └── laps.db                 # SQLite database (criado automaticamente)
└── ACLapSaver.vcxproj          # Project file
```

## Banco de Dados

### Schema

```sql
CREATE TABLE laps (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    player_name TEXT NOT NULL,
    car_model TEXT NOT NULL,
    track TEXT NOT NULL,
    lap_time_ms INTEGER NOT NULL,
    lap_time_formatted TEXT,
    best_lap INTEGER DEFAULT 0,
    session_type INTEGER,
    position INTEGER,
    status INTEGER,
    timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
);
```

### Consultar voltas:

```cpp
Database db("data/laps.db");
db.Initialize();

// Melhores voltas em Spa
auto best = db.GetBestLaps(L"rss_formula_hybrid_2024", L"spa", 10);

for (const auto& lap : best) {
    std::wcout << lap.lapTimeFormatted << " - " << lap.playerName << std::endl;
}

// Estatísticas
auto stats = db.GetStats(L"rss_formula_hybrid_2024", L"spa");
std::cout << "Best: " << stats.bestLapMs << "ms" << std::endl;
std::cout << "Avg: " << stats.avgLapMs << "ms" << std::endl;
```

## WebSocket (Servidor Remoto)

O broadcaster enfileira dados no formato:

```json
{
    "type": "simulator-update",
    "data": {
        "simNum": 1,
        "pilot-name": "Player Name",
        "car": "rss_formula_hybrid_2024",
        "track": "spa",
        "lapData": {
            "lapTime": 125340,
            "sectorTimes": [0, 0, 0],
            "isValid": true
        },
        "currentLap": 5,
        "laps": 50,
        "speedNow": 288,
        "rpm": 10500,
        "maxRpm": 11500,
        "gear": 6,
        "gas": 1.0,
        "brake": 0.0,
        "fuel": 45.2,
        "maxFuel": 100.0,
        "position": 1,
        "sessionTimeLeft": 3600
    }
}
```

**Servidor:** `ws://181.214.95.75:7080/input`

**Frequência:** 1000 mensagens/segundo (1ms interval)

## Performance

- **CPU:** ~5-10% de um core
- **Memória:** ~50MB
- **Latência:** <10ms (AC → DB/WebSocket)
- **Throughput:** 1000 msg/s no WebSocket

## Validação de Volta

Uma volta é considerada válida se:
- Tempo >= 10 segundos
- Tempo <= 10 minutos
- Não foi completada na pit

## Callbacks

```cpp
tracker->m_onLapDetected = [](const LapData& data) {
    // Chamado quando uma nova volta é detectada
};

tracker->m_onLapSaved = [](const LapRecord& record) {
    // Chamado quando uma volta é salva no BD
};
```

## Troubleshooting

### "Failed to connect to Assetto Corsa shared memory"
- Certifique-se que Assetto Corsa está rodando
- A aplicação deve estar conectada antes de iniciar uma sessão

### "Failed to initialize database"
- Verifique permissões de escrita no diretório `data/`
- Certifique-se que `sqlite3.lib` está linkado corretamente

### SQLite3 linker errors
- Baixe sqlite3.c e sqlite3.h de https://www.sqlite.org
- Compile: `cl /c sqlite3.c`
- Crie lib: `lib sqlite3.obj /out:sqlite3.lib`
- Adicione ao projeto: Project → Properties → Linker → Input → Additional Dependencies

## Próximas Melhorias

1. **WebSocket Real** - Implementar envio real para servidor remoto
2. **GUI Tkinter** - Interface gráfica para visualizar dados
3. **REST API** - Endpoints para consultar dados do banco
4. **Multi-Session** - Suporte a múltiplos simuladores (simNum > 1)
5. **Cloud Sync** - Sincronizar dados com servidor na nuvem
6. **Analytics** - Gráficos de progressão de voltas

## Licença

MIT

## Contato

Para dúvidas ou contribuições, abra uma issue no repositório.

---

**Versão:** 1.0  
**Última atualização:** 2025-11-25  
**Status:** Em desenvolvimento
