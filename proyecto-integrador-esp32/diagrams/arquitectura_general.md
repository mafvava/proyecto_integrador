
flowchart TB
    PC["COMPUTADORA<br/>Interfaz HMI<br/>Python + Tkinter + Matplotlib"]

    BRIDGE["ESP32<br/>PUENTE DE COMUNICACIÓN<br/>TCP: 4211"]

    STATION["ESP32-S3<br/>ESTACIÓN AUTÓNOMA<br/>TCP: 4210"]

    subgraph SENSORES["ADQUISICIÓN DE VARIABLES"]
        MAX["MAX6675 + Termopar<br/>Temperatura de semillas/café"]
        DHT["DHT22<br/>Temperatura y humedad ambiental"]
    end

    subgraph ACTUADORES["CONTROL DE ACTUADORES"]
        HEATER["Relevador<br/>Calefactor"]
        MOTOR["Relevador<br/>Motor"]
        FAN["Relevador<br/>Ventilador"]
    end

    LCD["Pantalla LCD<br/>Visualización local"]
    TELEGRAM["Telegram<br/>Notificaciones"]

    PC <-->|"Wi-Fi / TCP"| BRIDGE
    BRIDGE <-->|"Wi-Fi / TCP"| STATION

    MAX --> STATION
    DHT --> STATION

    STATION --> HEATER
    STATION --> MOTOR
    STATION --> FAN
    STATION --> LCD
    STATION -.-> TELEGRAM

    classDef computer fill:#dbeafe,stroke:#2563eb,color:#172554
    classDef bridge fill:#ede9fe,stroke:#7c3aed,color:#2e1065
    classDef station fill:#dcfce7,stroke:#16a34a,color:#14532d
    class PC computer
    class BRIDGE bridge
    class STATION station
