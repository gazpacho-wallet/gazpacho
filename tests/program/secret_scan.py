"""The secret scan's search (spec/diagnostics.md 8.3, DG-T2), shared by
diag_secrets.py and diag_complete.py.

The secrets come from the processes' --test-secrets-out pipes, by their
registry kind (tools/secret-kinds.txt). A corpus is bytes: a file as written,
or a text (a trace, an output, an API answer) as UTF-8. In every corpus the
scan looks for each secret
  - as raw bytes, by every 8-byte window, also XORed with any one repeated
    byte;
  - as hex, lower or upper case, forwards or byte-reversed, by every 8-byte
    window (16 hex digits);
  - as base64 and as URL-safe base64, padded or not, by every 12 bytes that
    fall on a base64 group, at each of the three alignments a secret can
    have inside a longer encoding (16 characters);
  - as the big- and little-endian unsigned 64-bit decimal of every 8-byte
    window; and as any decimal number of 13 to 20 digits whose low 6 bytes,
    in either byte order, are a 6-byte window of a secret (a secret's bytes
    made into an integer with its top bits cleared or cut, as a counter or
    an id might be);
and the words by every three consecutive words. Windows of fewer than three
distinct bytes are skipped (they are in everything). A text form is looked
for in the text of a file too (its bytes read as Latin-1), so a file holding
a secret's hex or base64 is found like a trace that does.

A hit names where and the kind, never the secret.
"""
import base64
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REP = 0x0101010101010101
HEX_RUN = re.compile(r"[0-9a-fA-F]{16,}")
B64_RUN = re.compile(r"[A-Za-z0-9+/_\-]{16,}")
DEC_RUN = re.compile(r"[0-9]{8,}")
ENCODINGS = ("raw", "hex", "HEX", "base64", "base64url", "decimal63")
LOW48 = (1 << 48) - 1


def registry():
    """{kind: scenario} from tools/secret-kinds.txt."""
    out = {}
    with open(os.path.join(ROOT, "tools", "secret-kinds.txt")) as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                k, scen = line.split()[:2]
                out[k] = scen
    return out


def norm(w):
    """An 8-byte window XORed with its first byte repeated: equal for w and w ^ (k*8)."""
    return int.from_bytes(w, "big") ^ (w[0] * REP)


def encode(secret, enc):
    if enc == "raw":
        return secret
    if enc == "hex":
        return secret.hex().encode()
    if enc == "HEX":
        return secret.hex().upper().encode()
    if enc == "base64":
        return base64.b64encode(secret)
    if enc == "base64url":
        return base64.urlsafe_b64encode(secret).rstrip(b"=")
    if enc == "decimal63":   # the first 8 bytes as an integer, its top bit cleared
        return str(int.from_bytes(secret[:8], "big") & ((1 << 63) - 1)).encode()
    raise ValueError(enc)


class Scanner:
    def __init__(self, secrets, words=()):
        """secrets: [(kind, bytes)]; words: [(kind, "w1 w2 ...")]."""
        self.raw, self.hex, self.b64, self.dec = {}, {}, {}, {}
        self.dec_lens = set()
        self.six = {}
        self.tri = {}
        for kind, s in secrets:
            for i in range(0, len(s) - 5):
                if len(set(s[i:i + 6])) > 2:
                    self.six.setdefault(s[i:i + 6], set()).add(kind)
            for i in range(0, len(s) - 7):
                w = s[i:i + 8]
                if len(set(w)) <= 2:
                    continue
                self.raw.setdefault(norm(w), set()).add(kind)
                self.hex.setdefault(w.hex(), set()).add(kind)
                self.hex.setdefault(w[::-1].hex(), set()).add(kind)
                for d in (str(int.from_bytes(w, "big")), str(int.from_bytes(w, "little"))):
                    self.dec.setdefault(d, set()).add(kind)
                    self.dec_lens.add(len(d))
            for shift in range(3):
                b = s[shift:]
                full = len(b) // 3 * 3
                enc = base64.b64encode(b[:full]).decode()
                for j in range(0, len(enc) - 15, 4):
                    piece = b[j // 4 * 3:j // 4 * 3 + 12]
                    if len(set(piece)) > 2:
                        self.b64.setdefault(enc[j:j + 16], set()).add(kind)
        for kind, ws in words:
            parts = ws.split(" ")
            for i in range(0, len(parts) - 2):
                self.tri.setdefault(" ".join(parts[i:i + 3]), set()).add(kind)

    def find(self, data):
        """The kinds found in one corpus (bytes), each with the form it was found in."""
        found = set()
        for p in range(0, len(data) - 7):
            n = int.from_bytes(data[p:p + 8], "big") ^ (data[p] * REP)
            for k in self.raw.get(n, ()):
                found.add((k, "raw"))
        text = data.decode("latin-1")
        for m in HEX_RUN.finditer(text):
            run = m.group(0).lower()
            for i in range(0, len(run) - 15):
                for k in self.hex.get(run[i:i + 16], ()):
                    found.add((k, "hex"))
        for m in B64_RUN.finditer(text):
            run = m.group(0).replace("-", "+").replace("_", "/")
            for i in range(0, len(run) - 15):
                for k in self.b64.get(run[i:i + 16], ()):
                    found.add((k, "base64"))
        if self.dec:
            for m in DEC_RUN.finditer(text):
                run = m.group(0)
                for i in range(len(run)):
                    for L in self.dec_lens:
                        if i + L <= len(run):
                            for k in self.dec.get(run[i:i + L], ()):
                                found.add((k, "decimal"))
            for m in DEC_RUN.finditer(text):
                run = m.group(0)
                for i in range(len(run) - 12):
                    for L in range(13, 21):
                        if i + L > len(run):
                            break
                        v = int(run[i:i + L])
                        if v >> 64:
                            continue
                        low = (v & LOW48).to_bytes(6, "big")
                        for k in self.six.get(low, set()) | self.six.get(low[::-1], set()):
                            found.add((k, "decimal"))
        for tri, ks in self.tri.items():
            if tri in text:
                found |= {(k, "three words") for k in ks}
        return found

    def scan(self, corpora_text, corpora_raw, exempt=None):
        """Hits [(where, kind, form)]. exempt(where, kind) -> True for a corpus that holds a kind by design."""
        hits = []
        for where, txt in corpora_text:
            hits += [(where, k, f) for k, f in self.find(txt.encode("utf-8")) if not (exempt and exempt(where, k))]
        for where, data in corpora_raw:
            for k, f in self.find(data):
                if not (exempt and exempt(where, k)):
                    hits.append((where, k, f))
        return sorted(set(hits))


def write_controls(folder, fake):
    """Files in a scanned folder, each holding `fake` in one encoding inside
    other bytes, at an offset that differs per file (so every base64
    alignment is used). [(relative path in folder, encoding)]."""
    os.makedirs(folder, exist_ok=True)
    out = []
    for i, enc in enumerate(ENCODINGS):
        name = "control-%s.%s" % (enc, "bin" if enc == "raw" else "txt")
        pre = b"x" * (i + 1) if enc != "raw" else bytes(range(7, 7 + i + 3))
        body = pre + b"{\"v\":\"" + encode(fake, enc) + b"\"}\n" + b"tail"
        with open(os.path.join(folder, name), "wb") as f:
            f.write(body)
        out.append((name, enc))
    return out


def in_memory_controls(secrets):
    """One corpus per reported kind and encoding, holding the first secret of
    that kind inside other bytes: [(name, kind, bytes)]. Each must be found
    as its kind: the scan sees every kind, at its real length, in every
    encoding, without writing a secret anywhere."""
    first = {}
    for kind, s in secrets:
        if len(s) >= 8 and len(set(s)) > 2:
            first.setdefault(kind, s)
    out = []
    for kind, s in sorted(first.items()):
        for i, enc in enumerate(ENCODINGS):
            out.append(("control %s %s" % (kind, enc), kind, b"q" * (i + 1) + b"=" + encode(s, enc) + b";"))
    return out
