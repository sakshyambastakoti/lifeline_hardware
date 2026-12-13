"""
Serial CSV Logger for LifeLine RF Field Test (RX Logger).
Usage:
    python log_serial.py COM5
    python log_serial.py COM5 my_dipole_test.csv
"""
import sys
import datetime
import serial

if len(sys.argv) < 2:
    print("Usage: python log_serial.py <COM_PORT> [output_file.csv]")
    sys.exit(1)

port = sys.argv[1]
out_path = sys.argv[2] if len(sys.argv) >= 3 else f"rf_test_{datetime.datetime.now().strftime('%Y%m%d_%H%M%S')}.csv"

print(f"Listening on {port} @ 115200 baud -> saving to {out_path}")
print("Press Ctrl+C to stop.\n")

with serial.Serial(port, 115200, timeout=1) as ser, open(out_path, "w", encoding="utf-8", buffering=1) as f:
    try:
        while True:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            if line:
                print(line)
                f.write(line + "\n")
    except KeyboardInterrupt:
        print(f"\nSaved log to {out_path}")
