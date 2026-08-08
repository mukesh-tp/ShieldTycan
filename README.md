# ShieldTycan

A distributed IoT sensor network built on ESP32 nodes that elects its own leader, aggregates and encrypts sensor readings at the edge, and exposes them through a REST API backed by MongoDB.

## Overview

Multiple ESP32 nodes, each with a DHT11 temperature/humidity sensor, run a lightweight consensus-based leader election algorithm. Follower nodes publish their readings over MQTT to the elected leader, which aggregates the data, encrypts it with a shared XOR cipher, and forwards it to a gateway topic. A Python backend listens for new data via a MongoDB change stream, decrypts it, and serves it over a Flask REST API for consumption by a dashboard or client.

```
[ESP32 Node] --MQTT--> [ESP32 Leader] --encrypt--> [MQTT Gateway] --> [MongoDB Atlas]
                                                                            |
                                                                     change stream
                                                                            v
                                                              [Flask REST API] --> client
```

## Features

- Consensus-based leader election among ESP32 nodes (no fixed coordinator)
- Sensor data aggregation at the leader node before transmission
- Lightweight XOR-based encryption for data in transit
- Real-time ingestion via MongoDB change streams
- REST API for querying recent sensor readings and decrypting payloads

## Tech Stack

- **Firmware:** C++ (Arduino framework), ESP32, DHT11, MQTT (PubSubClient)
- **Backend:** Python, Flask, Flask-CORS, PyMongo
- **Database:** MongoDB Atlas

## Repository Structure

```
.
├── esp.ino              # ESP32 firmware: leader election, sensing, encryption, MQTT
├── Backend/
│   ├── app.py           # Flask REST API (serves sensor data + decryption endpoint)
│   ├── a.py             # MongoDB change-stream listener/decryptor
│   ├── requirements.txt
│   └── .env.example
└── README.md
```

## My Contribution

I built the entire backend (`Backend/app.py`, `Backend/a.py`): the MongoDB integration, the change-stream-based ingestion pipeline, the decryption logic, and the Flask REST API. The ESP32 firmware (leader election, sensing, and edge encryption) was built by my teammate.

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

1. Open `esp.ino` in the Arduino IDE with ESP32 board support installed.
2. Install the `PubSubClient` and `DHT sensor library` dependencies.
3. Fill in `ssid`, `password`, `mqtt_server`, and `key` (must match `SHIELDTYCAN_KEY` in the backend `.env`).
4. Flash to each ESP32 node, assigning a unique `espId` per device.

## Security Note

This project uses a simple XOR cipher for data obfuscation, not production-grade encryption — it was built for a proof-of-concept IoT setup. All credentials (Mongo URI, WiFi, encryption key) are read from environment variables / placeholders and must be supplied per deployment.
