"""Test the installed checker's IORegistry parser with synthetic snapshots."""
from pathlib import Path
import subprocess

code = Path(__file__).with_name("check.command").read_text()
parser = code.split("function y100_health_snapshot() {", 1)[1].split("/usr/bin/awk '", 1)[1].split("\n  '", 1)[0]

healthy = '''+-o IOHIDResourceDeviceUserClient
 | "IOHIDUserDeviceDebugState" = {"HandleReportCount"=8,"SetReportCount"=2,"SetReportCompletedCount"=2}
 +-o IOHIDUserDevice
   | "Product" = "Karabiner CoreHID VirtualHIDKeyboard"
   | "SerialNumber" = "pqrs.org:Karabiner-CoreHID-VirtualHIDKeyboard"
   +-o IOHIDInterface
     +-o AppleHIDKeyboardEventDriver
       | "HIDEventServiceProperties" = {"HIDCapsLockLED"="Inhibit"}
'''
other = healthy.replace("pqrs.org:", "other:")
late = healthy.replace("Inhibit", "Auto")
cases = [
    (healthy, True),
    (other + healthy, True),
    (healthy + healthy, False),
    (late, False),
    (other + late, False),
    (late + other, False),
    (healthy.replace('Count"=8', 'Count"=0'), False),
    (healthy.replace('CompletedCount"=2', 'CompletedCount"=1'), False),
    (healthy.replace('{"Handle', '{"SetReportTimeoutCount"=1,"Handle'), False),
    (healthy.replace('{"Handle', '{"SetReportDroppedCount"=1,"Handle'), False),
]
for i, (sample, expected) in enumerate(cases):
    status = subprocess.run(["/usr/bin/awk", parser], input=sample, text=True).returncode
    assert status == int(not expected), (i, status)
print(f"{len(cases)} diagnostic checks passed")
