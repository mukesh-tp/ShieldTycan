# ShieldTycan

A distributed IoT sensor network built on ESP32 nodes that elects its own leader, aggregates and encrypts sensor readings at the edge, and exposes them through a REST API backed by MongoDB.

## Overview

Multiple ESP32 nodes, each with a DHT11 temperature/humidity sensor, communicate over ESP-NOW and run a Bully algorithm to elect a leader with no fixed coordinator. Followers broadcast their readings to the elected leader over ESP-NOW; the leader aggregates them, encrypts the result with a shared XOR stream cipher, and publishes it over MQTT to a gateway topic. The leader also broadcasts periodic heartbeats — if followers stop hearing them, they assume the leader is down and trigger a new election, so the mesh recovers automatically from a leader failure. A Python backend listens for new data via a MongoDB change stream, decrypts it, and serves it over a Flask REST API for consumption by a dashboard or client.

```
[ESP32 Node] --ESP-NOW--> [ESP32 Leader] --encrypt--> [MQTT Gateway] --> [MongoDB Atlas]
     ^  election/heartbeat/data                                              |
     |________________________|                                      change stream
                                                                              v
                                                                [Flask REST API] --> client
```

## Features

- Bully algorithm leader election over ESP-NOW (no fixed coordinator, highest node ID wins)
- Heartbeat-based failure detection with automatic re-election if the leader goes down
- Sensor data aggregation at the leader node before transmission
- Lightweight XOR stream-cipher encryption for data in transit
- Real-time ingestion via MongoDB change streams
- REST API for querying recent sensor readings and decrypting payloads

## Tech Stack

- **Firmware:** C++ (Arduino framework), ESP32, DHT11, ESP-NOW (mesh election/data), MQTT/PubSubClient (leader-to-gateway uplink)
- **Backend:** Python, Flask, Flask-CORS, PyMongo
- **Database:** MongoDB Atlas

## Repository Structure

```
.
├── esp.ino              # ESP32 firmware: Bully leader election over ESP-NOW, sensing, encryption, MQTT uplink
├── Backend/
│   ├── app.py           # Flask REST API (serves sensor data + decryption endpoint)
│   ├── a.py             # MongoDB change-stream listener/decryptor
│   ├── requirements.txt
│   └── .env.example
└── README.md
```

## Getting Started

### Backend

```bash
cd Backend
python3 -m venv venv
source venv/bin/activate
pip install -r requirements.txt
cp .env.example .env   # fill in your MongoDB URI and shared encryption key
python app.py
```

The API will be available at `http://localhost:5000`:

- `GET /api/sensor-data` — returns the 10 most recent sensor readings
- `GET /api/decryption/<data>` — decrypts a raw encrypted payload

### Firmware

1. Open `esp.ino` in the Arduino IDE with ESP32 board support installed (tested against esp32 core 3.3.11).
2. Install the `PubSubClient` and `DHT sensor library` dependencies (ESP-NOW ships with the ESP32 core, no extra library needed).
3. Fill in `ssid`, `password`, `mqtt_server`, and `key` (must match `SHIELDTYCAN_KEY` in the backend `.env`).
4. Flash to each ESP32 node, assigning a unique `espId` per device — all nodes must join the same WiFi network so they land on the same channel for ESP-NOW to reach each other.

Leader election runs automatically: every node calls an election on boot, the highest `espId` wins, and the leader broadcasts a heartbeat every 5s. If followers miss a heartbeat for 15s they assume the leader is down and re-elect.

## Security Note

This project uses a simple XOR cipher for data obfuscation, not production-grade encryption — it was built for a proof-of-concept IoT setup. All credentials (Mongo URI, WiFi, encryption key) are read from environment variables / placeholders and must be supplied per deployment.
