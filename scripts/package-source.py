#!/usr/bin/env python3
"""Bundle the public corresponding source, without local notes or build products."""
import hashlib
import json
from pathlib import Path
import sys
import zipfile

root = Path(__file__).resolve().parent.parent
paths = (root / "SOURCE_FILES.txt").read_text().splitlines()
if len(paths) != len(set(paths)):
    raise SystemExit("Duplicate corresponding-source path")
destination = Path(sys.argv[1])
destination.parent.mkdir(parents=True, exist_ok=True)
manifest = {}
with zipfile.ZipFile(destination, "w", zipfile.ZIP_DEFLATED) as archive:
    for relative in paths:
        path = root / relative
        if path.is_symlink() or not path.is_file() or not path.resolve().is_relative_to(root):
            raise SystemExit(f"Invalid corresponding-source path: {relative}")
        data = path.read_bytes()
        manifest[relative] = hashlib.sha256(data).hexdigest()
        info = zipfile.ZipInfo("shengke/" + relative, (2026, 11, 30, 0, 0, 0))
        info.compress_type = zipfile.ZIP_DEFLATED
        info.external_attr = ((0o100755 if path.stat().st_mode & 0o111 else 0o100644) << 16)
        archive.writestr(info, data)
    info = zipfile.ZipInfo("shengke/SOURCE_SHA256.json", (2026, 11, 30, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o100644 << 16
    archive.writestr(info, json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
print(f"Bundled corresponding source: {len(paths)} public files")
