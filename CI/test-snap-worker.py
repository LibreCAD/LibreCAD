"""Check a real closed Area request under the installed LibreCAD Snap profile."""

import subprocess
import cbor2


# Match the inward circle case in lc_offsetworkerclient_tests.cpp. The CLI
# selects the transport. The CBOR envelope carries the request schema version.
origin = [0., 0., 0., True]
bounds = [[-2., -2., 0., True], [2., 2., 0., True]]
circle = [2, [7, [origin, 2.]]]
budget = [[4096, 4096, 135168], 0, 0, 540672]
area = [circle, [False, False, None], bounds, origin, None, 1., 1,
        False, False, budget, 1, 0, 0]
header = [12, [1, 11, 13, 17], 5]
request = cbor2.dumps([*header, area])

# Use the app's command chain and confinement without exposing a worker command.
# Separate any desktop launcher output from the binary response.
output = subprocess.check_output(
    ["snap", "run", "--shell", "librecad", "-c",
     'printf "worker-ready:"; exec "$SNAP/usr/bin/LibreCADOffsetWorker" --protocol=8'],
    input=len(request).to_bytes(4, "big") + request, timeout=120)
_, marker, frame = output.partition(b"worker-ready:")
if not marker or len(frame) < 5 or int.from_bytes(frame[:4], "big") != len(frame) - 4:
    raise SystemExit(f"Invalid worker frame: {output[:160]!r}")
reply = cbor2.loads(frame[4:])
if reply[:4] != [*header, 0] or reply[4][5] != [[3, [7, [origin, 1.]]]]:
    raise SystemExit(f"Expected a radius-1 circle, got {reply!r}")
print("Confined Area offset returned a radius-1 circle")
