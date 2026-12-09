"""Ký và đóng gói bản cập nhật firmware (OTA) cho đồng hồ ECG.

Cách dùng:
  python tools/release.py keygen              # 1 lần: tạo khoá, ghi khoá công khai vào src/ota_key.h
  pio run -e supermini                        # build firmware (nhớ tăng FW_VERSION trong src/config.h)
  python tools/release.py sign                # sinh release/manifest.json + release/firmware.bin
  -> tải 2 file đó lên GitHub Release (tag v<version>), đánh dấu "Latest".

Khoá riêng: keys/ota_private.pem trong thư mục dự án (đã .gitignore – repo CÔNG KHAI, KHÔNG được commit,
KHÔNG gửi thư mục dự án kèm thư mục keys/ cho người khác). Bản sao lưu: %USERPROFILE%/.ecg_watch/.
Mất khoá riêng = không phát hành được bản mới qua OTA (phải nạp lại bằng USB với khoá mới).
Chuỗi ký phải khớp src/net.cpp: "ecgwatch-fw|<version>|<size>|<sha256 hex>".
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import sys

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEY_DIR = os.path.join(ROOT, "keys")   # .gitignore: keys/ và *.pem
KEY_PATH = os.path.join(KEY_DIR, "ota_private.pem")
KEY_H = os.path.join(ROOT, "src", "ota_key.h")
CONFIG_H = os.path.join(ROOT, "src", "config.h")
FW_BIN = os.path.join(ROOT, ".pio", "build", "supermini", "firmware.bin")
OUT = os.path.join(ROOT, "release")
SIGN_PREFIX = "ecgwatch-fw|"
sys.stdout.reconfigure(encoding="utf-8")


def read_config(name):
    s = open(CONFIG_H, encoding="utf-8").read()
    m = re.search(r'#define\s+%s\s+"([^"]+)"' % name, s)
    return m.group(1) if m else None


def write_pubkey_header(pub):
    raw = pub.public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
    rows = ",\n    ".join(", ".join(f"0x{b:02x}" for b in raw[i:i + 13]) for i in range(0, len(raw), 13))
    open(KEY_H, "w", encoding="utf-8", newline="\n").write(
        "#pragma once\n// SINH TỰ ĐỘNG bởi tools/release.py keygen – khoá CÔNG KHAI ECDSA P-256 (không bí mật)\n"
        "// Firmware chỉ nhận bản cập nhật ký bằng khoá riêng tương ứng.\n#include <stdint.h>\n\n"
        f"static const uint8_t OTA_PUBKEY[65] = {{\n    {rows}\n}};\n")


def keygen(force):
    if os.path.exists(KEY_PATH) and not force:
        print(f"Đã có khoá: {KEY_PATH} (dùng --force để tạo khoá MỚI – bản cũ trên đồng hồ sẽ không nhận OTA ký bằng khoá mới)")
        key = serialization.load_pem_private_key(open(KEY_PATH, "rb").read(), None)
    else:
        os.makedirs(KEY_DIR, exist_ok=True)
        key = ec.generate_private_key(ec.SECP256R1())
        with open(KEY_PATH, "wb") as f:
            f.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))
        print(f"Đã tạo khoá riêng: {KEY_PATH}  <- SAO LƯU file này, không commit")
    write_pubkey_header(key.public_key())
    print(f"Đã ghi khoá công khai: {KEY_H}")


def sign(repo, fw_path):
    if not os.path.exists(KEY_PATH):
        sys.exit("Chưa có khoá riêng. Chạy: python tools/release.py keygen")
    if not os.path.exists(fw_path):
        sys.exit(f"Không thấy {fw_path}. Build trước: pio run -e supermini")
    ver = read_config("FW_VERSION")
    repo = repo or read_config("OTA_GH_REPO")
    if not repo or repo.startswith("OWNER/"):
        sys.exit("Chưa đặt repo GitHub: dùng --repo owner/ten-repo (và OTA_GH_REPO trong platformio.ini)")
    data = open(fw_path, "rb").read()
    if data[0] != 0xE9:
        sys.exit("firmware.bin không phải ảnh ESP32 hợp lệ")
    sha = hashlib.sha256(data).hexdigest()
    msg = f"{SIGN_PREFIX}{ver}|{len(data)}|{sha}".encode()
    key = serialization.load_pem_private_key(open(KEY_PATH, "rb").read(), None)
    r, s = decode_dss_signature(key.sign(msg, ec.ECDSA(hashes.SHA256())))
    sig = r.to_bytes(32, "big").hex() + s.to_bytes(32, "big").hex()
    # tự kiểm lại bằng khoá công khai đang nằm trong firmware (ota_key.h)
    raw = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", open(KEY_H, encoding="utf-8").read()))
    pub = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), raw)
    if pub.public_numbers() != key.public_key().public_numbers():
        sys.exit("Khoá công khai trong src/ota_key.h KHÔNG khớp khoá riêng -> đồng hồ sẽ từ chối bản này")
    manifest = {
        "version": ver,
        "size": len(data),
        "sha256": sha,
        "url": f"https://github.com/{repo}/releases/download/v{ver}/firmware.bin",
        "sig": sig,
    }
    os.makedirs(OUT, exist_ok=True)
    shutil.copyfile(fw_path, os.path.join(OUT, "firmware.bin"))
    json.dump(manifest, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
    print(json.dumps(manifest, indent=1))
    print(f"\nTải 2 file trong {OUT} lên GitHub Release tag v{ver} (đánh dấu Latest), ví dụ:\n"
          f"  gh release create v{ver} release/firmware.bin release/manifest.json --repo {repo} --title v{ver}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    k = sub.add_parser("keygen"); k.add_argument("--force", action="store_true")
    s = sub.add_parser("sign"); s.add_argument("--repo"); s.add_argument("--bin", default=FW_BIN)
    a = ap.parse_args()
    keygen(a.force) if a.cmd == "keygen" else sign(a.repo, a.bin)
