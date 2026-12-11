import csv
import json
from datetime import datetime
from http.server import BaseHTTPRequestHandler, HTTPServer

CSV_FILE = "log_sensor.csv"


class SensorHandler(BaseHTTPRequestHandler):
    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length).decode("utf-8")
        waktu = datetime.now().strftime("%H:%M:%S")

        try:
            data = json.loads(body)
            siklus = data.get("siklus", "-")
            status = data.get("status", "DATA")
            jarak = data.get("jarak_cm")
            info = data.get("info", "")

            if jarak is not None:
                print(f"[{waktu}] [Siklus #{siklus}] STATUS: {status:<14} | Jarak: {jarak:.2f} cm | {info}")
                with open(CSV_FILE, "a", newline="") as f:
                    csv.writer(f).writerow([datetime.now().strftime("%Y-%m-%d %H:%M:%S"), jarak])
            else:
                print(f"[{waktu}] [Siklus #{siklus}] STATUS: {status:<14} | {info}")
        except Exception as e:
            print(f"[{waktu}] Raw: {body} (err: {e})")

        resp = b"OK"
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(resp)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(resp)

    def log_message(self, format, *args):
        pass  # Matikan log HTTP bawaan biar terminal bersih


if __name__ == "__main__":
    with open(CSV_FILE, "a", newline="") as f:
        if f.tell() == 0:
            csv.writer(f).writerow(["timestamp", "jarak_cm"])

    server = HTTPServer(("0.0.0.0", 8000), SensorHandler)
    print("Server aktif di port 8000 (menyimpan jarak valid ke log_sensor.csv)...")
    server.serve_forever()
