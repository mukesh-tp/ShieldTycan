import os
from flask import Flask
from pymongo import MongoClient
from flask_cors import CORS
import struct

app = Flask(__name__)
CORS(app)  # Enable CORS for your Flask app

MONGO_URI = os.environ.get("MONGO_URI", "mongodb+srv://<user>:<password>@<cluster-url>/")
ENCRYPTION_KEY = os.environ.get("SHIELDTYCAN_KEY", "changeme")

client = MongoClient(MONGO_URI)
db = client["sensor"]
collection = db["data"]

@app.route("/api/sensor-data", methods=["GET"])
def get_sensor_data():
    sensor_data = list(collection.find())
    if len(sensor_data)>10:
        sensor_data = sensor_data[-10:]
    for i in sensor_data:
        i["_id"] = str(i["_id"])
    return {"data" : sensor_data}

@app.route("/api/decryption/<data>", methods=["GET"])
def decrypt(data):
    key = ENCRYPTION_KEY
    length = len(key)
    data_bytes = struct.pack('f', float(data)/1000000000000000000)  # 'f' represents single-precision floating-point format
    plaintext = bytearray()
    for i in range(len(data_bytes)):
        plaintext.append(data_bytes[i] ^ ord(key[i % length]))
    return (struct.unpack('f', bytes(plaintext))[0])*30

if __name__ == "__main__":
    app.run(debug=True)
