import os
from pymongo import MongoClient
import struct

ENCRYPTION_KEY = os.environ.get("SHIELDTYCAN_KEY", "changeme")

# Define the decrypt function
def decrypt(data):
    key = ENCRYPTION_KEY
    length = len(key)
    data_bytes = struct.pack('f', float(data)/1000000000000000000)  # 'f' represents single-precision floating-point format
    plaintext = bytearray()
    for i in range(len(data_bytes)):
        plaintext.append(data_bytes[i] ^ ord(key[i % length]))
    return (struct.unpack('f', bytes(plaintext))[0])

# MongoDB Configuration
mongo_uri = os.environ.get("MONGO_URI", "mongodb+srv://<user>:<password>@<cluster-url>/")
mongo_db_name = "sensor"  # Update with your MongoDB database name
mongo_collection_name = "data"  # Update with your desired collection name

# Connect to MongoDB
client = MongoClient(mongo_uri)
db = client[mongo_db_name]
collection = db[mongo_collection_name]

# Open a change stream on the collection
with collection.watch() as stream:
    print("Listening for changes...")
    for change in stream:
        if change['operationType'] == 'insert':  # Check if the change is an insert operation
            field_value = change['fullDocument'].get('gateway/temperature_humidity', {}).get('data', None)
            if field_value is not None:
                decrypted_value = decrypt(field_value)
                print("Decrypted value:", decrypted_value)
