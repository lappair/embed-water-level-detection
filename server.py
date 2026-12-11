import csv
import json
from datetime import datetime
from http.server import BaseHTTPRequestHandler, HTTPServer

CSV_FILE = "log_sensor.csv"

class SensorHandler(BaseHTTPRequestHandler):
    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length).decode("utf-8")
        waktu = datetime.now().strftime("%Y-%m-%d %H:%M:%S")

        try:
            data = json.loads(body)
            jarak = data.get("jarak_cm")
            print(f"[{waktu}] Jarak: {jarak} cm")

            with open(CSV_FILE, "a", newline="") as f:
                writer = csv.writer(f)
                writer.writerow([waktu, jarak])
        except Exception as e:
            print(f"[{waktu}] Raw: {body} (err: {e})")

        self.send_response(200)
        self.end_headers()
        self.wfile.write(b"OK")

    def log_message(self, format, *args):
        pass  # Matikan log HTTP bawaan biar terminal bersih

if __name__ == "__main__":
    with open(CSV_FILE, "a", newline="") as f:
        if f.tell() == 0:
            csv.writer(f).writerow(["timestamp", "jarak_cm"])

    server = HTTPServer(("0.0.0.0", 8000), SensorHandler)
    print("Server aktif di port 8000 (menyimpan ke log_sensor.csv)...")
    server.serve_forever()