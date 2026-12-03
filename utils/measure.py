
import re
import serial
import time

PORT = "COM3"
BAUD = 115200
SAMPLES = 31

timestamps = []
ticks_list = []
previous = None
total_ticks = 0

with serial.Serial(PORT, BAUD, timeout=10) as ser:
    ser.reset_input_buffer()
    print("Collecting mtime samples...")

    while len(ticks_list) < SAMPLES:
        line = ser.readline()
        host_time = time.perf_counter_ns()

        match = re.search(rb"mtime\s*=\s*(\d+)", line)
        if not match:
            continue

        raw = int(match.group(1))

        if previous is None:
            total_ticks = raw
        else:
            delta = (raw - previous) & 0xFFFFFFFF

            if delta >= 100_000_000:
                raise RuntimeError(
                    f"Unexpected mtime jump: {delta}. "
                    "Check for reset or missing samples."
                )

            total_ticks += delta

        previous = raw
        timestamps.append(host_time)
        ticks_list.append(total_ticks)

        print(f"{len(ticks_list):02d}/{SAMPLES}: mtime={raw}")

# Linear regression: mtime = frequency * host_time + offset
t0 = timestamps[0]
x = [(t - t0) / 1e9 for t in timestamps]
y = ticks_list

x_mean = sum(x) / len(x)
y_mean = sum(y) / len(y)

numerator = sum((a - x_mean) * (b - y_mean)
                for a, b in zip(x, y))
denominator = sum((a - x_mean) ** 2 for a in x)

frequency = numerator / denominator

print("\n========== CPU Clock Measurement ==========")
print(f"Elapsed time : {x[-1]:.6f} s")
print(f"Total ticks  : {y[-1] - y[0]}")
print(f"CPU frequency: {frequency / 1e6:.6f} MHz")
print("===========================================")
