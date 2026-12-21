"""Explicit download helper. A scrate build never downloads fonts."""

from hashlib import sha256
from urllib.request import Request, urlopen

from .fonts import FALLBACKS, PRIMARY, font_dir

SOURCE = "https://raw.githubusercontent.com/adobe-fonts/source-han-sans/release/OTF/SimplifiedChinese/"
NOTO = "https://github.com/satbyy/go-noto-universal/releases/download/v7.0/"
FILES = [
    (
        SOURCE,
        PRIMARY,
        16529832,
        "f1d8611151880c6c336aabeac4640ef434fa13cbfbf1ffe82d0a71b2a5637256",
    ),
    (
        NOTO,
        FALLBACKS[0],
        14700060,
        "882afbab965608c2d2bc627fd8016b962aa5a6be2d358f9de24a7b5967c5632e",
    ),
    (
        NOTO,
        FALLBACKS[1],
        10364616,
        "07e24101c936b67581c5c44a7582adbd616ab4f9da88a5cec855d2eaf68e7578",
    ),
]


def fetch(folder, base, name, size, digest):
    path = folder / name
    if path.exists():
        if sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f"Unexpected font at {path}, refusing to overwrite")
        return
    data = bytearray()
    while len(data) < size:
        start = len(data)
        request = Request(
            base + name,
            headers={"Range": f"bytes={start}-{min(start + 524288, size) - 1}"},
        )
        with urlopen(request, timeout=60) as response:
            chunk = response.read(size + 1)
        if not chunk:
            raise ValueError(f"Truncated download: {name}")
        data.extend(chunk)
    if len(data) != size or sha256(data).hexdigest() != digest:
        raise ValueError(f"Checksum mismatch: {name}")
    path.write_bytes(data)


if __name__ == "__main__":
    folder = font_dir()
    folder.mkdir(parents=True, exist_ok=True)
    for entry in FILES:
        print(folder / entry[1], flush=True)
        fetch(folder, *entry)
