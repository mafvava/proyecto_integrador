
flowchart TB
    ESP["ESP32-S3<br/>ESTACIÓN AUTÓNOMA"]

    subgraph SENSOR["SENSORES"]
        MAX["MAX6675<br/>Módulo termopar"]
        DHT["DHT22<br/>Temperatura y humedad"]
    end

    subgraph DISPLAY["PANTALLA"]
        LCD["ST7789<br/>Pantalla LCD"]
    end

    subgraph ACTUADORES["SALIDAS DE CONTROL"]
        R1["GPIO 4<br/>Relevador calefactor"]
        R2["GPIO 5<br/>Relevador motor"]
        R3["GPIO 6<br/>Relevador ventilador"]
    end

    ESP -->|"GPIO 8 - SCK<br/>GPIO 9 - CS<br/>GPIO 10 - SO"| MAX
    ESP -->|"GPIO 11 - DATA"| DHT

    ESP -->|"GPIO 38 - SCK<br/>GPIO 39 - MOSI<br/>GPIO 21 - CS<br/>GPIO 45 - DC<br/>GPIO 40 - RST<br/>GPIO 46 - BL"| LCD

    ESP --> R1
    ESP --> R2
    ESP --> R3

    style ESP fill:#dcfce7,stroke:#16a34a,color:#14532d
    style MAX fill:#dbeafe,stroke:#2563eb,color:#172554
    style DHT fill:#dbeafe,stroke:#2563eb,color:#172554
    style LCD fill:#ede9fe,stroke:#7c3aed,color:#2e1065
