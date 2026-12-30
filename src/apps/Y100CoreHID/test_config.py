"""Small, synthetic fixtures only. No local user profile is used."""
import copy
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def device(vid, pid, ignore):
    return {"identifiers": {"vendor_id": vid, "product_id": pid, "is_keyboard": True}, "ignore": ignore}


sample = {
    "selected": True,
    "name": "Windows Keyboard for Mac",
    "virtual_hid_keyboard": {"keyboard_type_v2": "ansi"},
    "devices": [device(1452, 591, True), device(9741, 4227, True), device(6493, 8310, False)],
}


def validate(profile, expected):
    with TemporaryDirectory() as tmp:
        path = Path(tmp) / "profile.json"
        path.write_text(json.dumps({"profiles": [profile]}))
        rc = subprocess.run([sys.argv[1], "--validate", path], stdout=subprocess.DEVNULL).returncode
        if rc != (0 if expected else 1):
            raise RuntimeError(f"unexpected validation result {rc}")


validate(sample, True)
validate({**sample, "selected": False}, False)
validate({**sample, "name": "Default profile"}, False)
validate({**sample, "ignore_pointing_device_events_by_default": False}, False)
for index in range(3):
    modified = copy.deepcopy(sample)
    del modified["devices"][index]
    validate(modified, False)
    modified = copy.deepcopy(sample)
    modified["devices"][index]["ignore"] ^= True
    validate(modified, False)
    modified = copy.deepcopy(sample)
    modified["devices"].append(modified["devices"][index])
    validate(modified, False)
print("13 configuration checks passed")
