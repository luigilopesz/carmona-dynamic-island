# python test/make_latest.py <island.exe> <version> <out>: the latest.json that a release carries (src/update.cpp).
import hashlib, json, pathlib, re, sys

program, version, out = sys.argv[1:]
if not re.fullmatch(r"[0-9]{1,4}(\.[0-9]{1,4}){2}", version):
    sys.exit("the version is three numbers with dots, such as 0.1.1")
data = pathlib.Path(program).read_bytes()
asset = {"name": "island.exe", "size": len(data), "digest": "sha256:" + hashlib.sha256(data).hexdigest()}
pathlib.Path(out).write_text(json.dumps({"tag_name": "v" + version, "assets": [asset]}, separators=(",", ":")))
