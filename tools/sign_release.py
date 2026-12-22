"""Sign a complete release folder before zipping. Keep the private key offline."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

def sign(folder, version, channel, key):
    folder = Path(folder).resolve()
    key = Path(key).resolve()
    if folder in key.parents or not re.fullmatch(r"[0-9]{1,6}(?:\.[0-9]{1,6}){2,3}", version):
        raise ValueError("请检查版本号，私钥必须在发布目录之外")
    files = {}
    for item in sorted(folder.rglob("*")):
        if item.is_symlink():
            raise ValueError("发布目录不能包含符号链接")
        name = item.relative_to(folder).as_posix()
        if item.is_file() and (name in ("AIOA.exe", "config/fields.json") or
                               item.suffix.lower() in (".dll", ".qm")):
            files[name] = hashlib.sha256(item.read_bytes()).hexdigest()
    if "AIOA.exe" not in files or "config/fields.json" not in files:
        raise ValueError("缺少程序或字段配置")
    data = json.dumps(dict(version=version, channel=channel, files=files), sort_keys=True).encode()
    sig = subprocess.check_output(["openssl", "dgst", "-sha256", "-sign", str(key)], input=data)
    (folder / "update.json").write_bytes(data)
    (folder / "update.sig").write_bytes(sig)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder")
    parser.add_argument("version")
    parser.add_argument("channel", choices=["Windows-x64", "Win7-x64"])
    parser.add_argument("key")
    sign(**vars(parser.parse_args()))
