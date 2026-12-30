#!/usr/bin/env python3
"""Mutation run for the Electrum-protocol backend (ports/chain/electrum).

Each entry of MUTANTS below is a deliberate small fault in electrum.c or
electrum_parse.c: (NAME, FILE, OLD, NEW). OLD must occur exactly once in
FILE. Each mutant is applied to a scratch copy (never to the source tree),
the mutated file is compiled and linked with the rest (compiled once), and
chain_test_electrum is run. A mutant the tests do not notice is a survivor;
one that does not compile tests nothing and is reported apart. TRIAGE holds
the survivors examined and found equivalent, with the reason.

usage: python3 -I ports/chain/electrum/tests/mutate_electrum.py [-j N] [NAME...]
Exits 1 if any untriaged mutant survived or any did not compile.
Standard library only; needs a C compiler and libcrypto.
"""
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
EL = os.path.dirname(HERE)
PORT = os.path.dirname(EL)
CC = os.environ.get("CC", "cc")
LIB = ["chain.c", "headers.c", "verify.c", "json.c", "esplora.c", "multi.c", "watch.c", "chainw.c",
       "guard.c"]
OURS = ["electrum/electrum.c", "electrum/electrum_parse.c", "electrum/tests/fake_electrum.c",
        "electrum/tests/test_electrum.c"]
INC = ["-I", "include", "-I", "electrum/include"]
CFLAGS = ["-std=gnu11", "-O1", "-w"]

E = "electrum/electrum.c"
P = "electrum/electrum_parse.c"
MUTANTS = [
    ("el-header-pow", E, "  if (gz_header_check_pow(out, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;\n  return GZ_CHAIN_OK;\n}\n\n/* The server's block 0", "  return GZ_CHAIN_OK;\n}\n\n/* The server's block 0"),
    ("el-tip-pow", E, "  if (gz_header_check_pow(header, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;\n  el->notified_height = h;\n  r = el_chain_sync", "  el->notified_height = h;\n  r = el_chain_sync"),
    ("el-merkle-verify", E, "  if (!gz_merkle_verify(txid, &proof, header)) return GZ_CHAIN_BAD_PROOF;\n", ""),
    ("el-above-tip", E, "if (height == 0 || height > tip.height) return GZ_CHAIN_MALFORMED;", "if (height == 0) return GZ_CHAIN_MALFORMED;"),
    ("el-merkle-height", E, "  if (proof->block_height != height) return GZ_CHAIN_MALFORMED; /* not the block asked about */\n", ""),
    ("el-vcache-block", E, "memcmp(v->txid, txid, GZ_HASH_LEN) == 0 &&\n        memcmp(v->block, block, GZ_HASH_LEN) == 0)", "memcmp(v->txid, txid, GZ_HASH_LEN) == 0)"),
    ("el-status-match", E, "if (*count > 0 && memcmp(mine, status, GZ_HASH_LEN) == 0) return GZ_CHAIN_OK;", "if (*count > 0) return GZ_CHAIN_OK;"),
    ("el-status-null", E, "      if (*count == 0) return GZ_CHAIN_OK;", "      return GZ_CHAIN_OK;"),
    ("el-utxo-in-history", E, "    if (!listed) return GZ_CHAIN_MALFORMED;\n", ""),
    ("el-utxo-height-match", E, "h->height == (int32_t)u->height;", "true;"),
    ("el-reply-id", E, "    if (m->id != id) {", "    if (0) {"),
    ("el-notify-bound", E, "if (notes >= EL_NOTIFY_MAX || !el_notify(el, text, m)) {", "if (!el_notify(el, text, m)) {"),
    ("el-notify-unknown", E, "    sub_status(s, has, status);\n    return true;\n  }\n  return false;", "    sub_status(s, has, status);\n    return true;\n  }\n  return true;"),
    ("el-notify-unsubscribed", E, "if (s == NULL) return false; /* never subscribed */", "if (s == NULL) return true;"),
    ("el-line-cap", E, "        if (scanned > cap) return GZ_CHAIN_TOO_LARGE;\n", ""),
    ("el-buffer-cap", E, "if (el->rx_len > cap || el->rx_len >= el->rx_cap) return GZ_CHAIN_TOO_LARGE;", "if (el->rx_len >= el->rx_cap) return GZ_CHAIN_TOO_LARGE;"),
    ("el-deadline", E, "    if (now >= deadline) return GZ_CHAIN_UNREACHABLE;\n", ""),
    ("el-drop-after-error", E, "  el_drop(el);\n  return r;\n}\n\nstatic gz_chain_result el_subscribe_one", "  return r;\n}\n\nstatic gz_chain_result el_subscribe_one"),
    ("el-broadcast-once", E, "    if (!repeatable && el->maybe_acted) return r; /* the server may have acted on it */\n", ""),
    ("el-broadcast-txid", E, "!gz_el_parse_hash(line, &el->toks[m.value], got) || memcmp(got, want, GZ_HASH_LEN) != 0", "!gz_el_parse_hash(line, &el->toks[m.value], got)"),
    ("el-already-known-shown", E, "        (st.state == GZ_TX_MEMPOOL || st.state == GZ_TX_CONFIRMED)) {\n      memcpy(out->txid, want", "        true) {\n      memcpy(out->txid, want"),
    ("el-package-version", E, "  if (el->minor < GZ_EL_PROTO_PACKAGE_MINOR) {", "  if (0) {"),
    ("el-package-no-method", E, "    if (m.error_code == EL_METHOD_NOT_FOUND) {", "    if (0) {"),
    ("el-mainnet-broadcast", E, "if (el->cfg.network == GZ_NET_MAINNET || !gz_txid_from_raw(raw, raw_len, want)) {", "if (!gz_txid_from_raw(raw, raw_len, want)) {"),
    ("el-mainnet-package", E, "if (el->cfg.network == GZ_NET_MAINNET || !gz_txid_from_raw(parent, parent_len, ptx) ||", "if (!gz_txid_from_raw(parent, parent_len, ptx) ||"),
    ("el-last-shape", E, " || !last_shape(id, &last))", ")"),
    ("el-last-shape-eq", E, "if (memcmp(p->nodes[k], h, GZ_HASH_LEN) != 0) return false; /* a real right neighbour */", "(void)0;"),
    ("el-depth-floor", E, "if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_BAD_PROOF; /* fewer than the depth says */", "if (r == GZ_CHAIN_NOT_FOUND) { lo = 0; hi = 1; }"),
    ("el-coinbase-branch", E, "  if (!gz_merkle_verify(cb, &proof, header)) return GZ_CHAIN_BAD_PROOF;\n  uint32_t d = proof.depth", "  uint32_t d = proof.depth"),
    ("el-count", E, "    count = lo + 1;", "    count = lo;"),
    ("el-tls-rule", E, "  if (!cfg->tls && !gz_host_is_loopback(host)) return GZ_CHAIN_INVALID_ARG;\n", ""),
    ("el-fetch-txid", E, "memcmp(check, txid, GZ_HASH_LEN) != 0) {\n    /* what was decoded", "0) {\n    /* what was decoded"),
    ("el-fetch-clear", E, "    memset(buf, 0, written < cap ? written : cap);\n", ""),
    ("el-header-local", E, "  memcpy(header, got, GZ_HEADER_LEN);\n  memcpy(hash, got_hash, GZ_HASH_LEN);\n  if (el->nhc", "  if (el->nhc"),
    ("el-outspend-vout", E, "if (pvout != vout || memcmp(prev, txid, GZ_HASH_LEN) != 0) continue;", "if (memcmp(prev, txid, GZ_HASH_LEN) != 0) continue;"),
    ("el-outspend-unspent-listed", E, "if (memcmp(el->utxos[i].txid, txid, GZ_HASH_LEN) == 0 && el->utxos[i].vout == vout)", "if (memcmp(el->utxos[i].txid, txid, GZ_HASH_LEN) == 0)"),
    ("el-outspend-contradiction", E, "  /* neither unspent nor spent by anything it lists */\n  return GZ_CHAIN_MALFORMED;", "  return GZ_CHAIN_OK;"),
    ("el-resubscribe", E, "    r = el_subscribe_one(el, &el->subs[i]);", "    r = GZ_CHAIN_OK;"),
    ("el-sub-changed", E, "(has && memcmp(s->status, status, GZ_HASH_LEN) != 0)) s->changed = true;", "(has && memcmp(s->status, status, GZ_HASH_LEN) != 0)) {}"),
    ("el-history-confirmed", E, "    if (el->hist[i].height > 0) {\n      out->confirmed_txs++;", "    if (el->hist[i].height >= 0) {\n      out->confirmed_txs++;"),
    ("el-claimed", E, "out->claimed_confirmations = tip_height - height + 1;", "out->claimed_confirmations = tip_height - height;"),
    ("el-locate-confirmed", E, "      if (el->hist[i].height > 0) {\n        *where = EL_TX_CONFIRMED;", "      if (el->hist[i].height >= 0) {\n        *where = EL_TX_CONFIRMED;"),
    ("el-locate-unlisted", E, "  return too_large ? GZ_CHAIN_TOO_LARGE : GZ_CHAIN_MALFORMED;", "  return GZ_CHAIN_OK;"),
    ("el-fee-skip", E, "    if (!has) continue;\n", ""),
    ("el-sort", E, "  qsort(out, nu, sizeof *out, output_cmp);\n", ""),
    ("el-take-clears", E, "    el->subs[i].changed = false;\n", ""),
    ("el-version-checked", E, "if (m.kind != GZ_EL_RESULT || !gz_el_parse_version(line, el->toks, m.value, el->software, &minor)) {", "if (m.kind != GZ_EL_RESULT) {"),
    ("pa-jsonrpc", P, "  if (!has_ver) return false;\n", ""),
    ("pa-result-xor-error", P, "if (has_method || has_params || has_result == has_error) return false;", "if (has_method || has_params) return false;"),
    ("pa-error-message", P, "if (!has_code || !has_message) return false;", "if (!has_code) return false;"),
    ("pa-error-extra", P, "        } else {\n          return false;\n        }\n        j = val->next;", "        }\n        j = val->next;"),
    ("pa-extra-key", P, "      has_params = true;\n    } else {\n      return false;\n    }", "      has_params = true;\n    }"),
    ("pa-version-max", P, "mi > GZ_EL_PROTO_MAX_MINOR", "mi > 9"),
    ("pa-version-min", P, "if (mi < GZ_EL_PROTO_MIN_MINOR || ", "if ("),
    ("pa-version-size", P, "if (!tok_is(a, GZ_JSON_ARRAY) || a->size != 2) return false;", "if (!tok_is(a, GZ_JSON_ARRAY) || a->size < 2) return false;"),
    ("pa-utxo-money", P, "if (!gz_json_u64(s, val, &u.value) || u.value > GZ_MAX_MONEY)", "if (!gz_json_u64(s, val, &u.value))"),
    ("pa-utxo-dup", P, "    if (twice) return GZ_EL_LIST_MALFORMED;\n  }\n  return GZ_EL_LIST_OK;\n}\n\nstatic int hash_cmp", "  }\n  return GZ_EL_LIST_OK;\n}\n\nstatic int hash_cmp"),
    ("pa-utxo-keys", P, "if (!tok_is(o, GZ_JSON_OBJECT) || o->size != 4) return GZ_EL_LIST_MALFORMED;", "if (!tok_is(o, GZ_JSON_OBJECT) || o->size < 4) return GZ_EL_LIST_MALFORMED;"),
    ("pa-hist-order", P, "if (in_mempool || h.height < last) return GZ_EL_LIST_MALFORMED;", "if (h.height < last) return GZ_EL_LIST_MALFORMED;"),
    ("pa-hist-fee", P, "  if (has_fee && height > 0) return GZ_EL_LIST_MALFORMED; /* a fee only for a mempool entry */\n", ""),
    ("pa-hist-neg", P, "height < -1 || ", ""),
    ("pa-fee-max", P, "  if (v > GZ_FEE_MAX_SAT_PER_KVB) return false;\n  *has_rate = true;", "  *has_rate = true;"),
    ("pa-fee-roundup", P, "(m % f) != 0 || dropped ? 1 : 0", "dropped ? 1 : 0"),
    ("pa-fee-tiny", P, "    v = 1; /* a positive amount below one satoshi per kvB, rounded up */", "    v = 0;"),
    ("pa-fee-negative", P, "  if (p[0] == '-') {", "  if (0) {"),
    ("pa-fee-string", P, "  if (!tok_is(t, GZ_JSON_NUMBER)) return false;\n  const char *p = s + t->start;\n  size_t n = tok_len(t), i = 0;", "  const char *p = s + t->start;\n  size_t n = tok_len(t), i = 0;"),
    ("pa-fee-scale", P, "  x += 8; /* bitcoin per kB", "  x += 7; /* bitcoin per kB"),
    ("pa-status-form", P, "\"%s:%ld:\"", "\"%s:%ld\""),
    ("pa-package-contradiction", P, "  if (pk.success && (pk.parent_failed || pk.child_failed)) return false;\n", ""),
    ("pa-header-hex", P, "  return gz_hex_decode(s + t->start, tok_len(t), header, GZ_HEADER_LEN, &n) && n == GZ_HEADER_LEN;", "  (void)gz_hex_decode(s + t->start, tok_len(t), header, GZ_HEADER_LEN, &n);\n  return true;"),
    ("pa-header-note-keys", P, "if (!tok_is(o, GZ_JSON_OBJECT) || o->size != 2) return false;\n  bool has_h = false, has_hex = false;", "if (!tok_is(o, GZ_JSON_OBJECT)) return false;\n  bool has_h = false, has_hex = false;"),
    ("pa-tx-output-index", P, "    if (i == vout) {", "    if (i + 1 == vout) {"),
    # piece 2: every coin held to its transaction (M1)
    ("el2-coin-check", E, "    r = el_check_coin(el, u, script, script_len, &is_cb);\n", "    r = GZ_CHAIN_OK;\n"),
    ("el2-coin-withheld", E, "  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_MALFORMED; /* Kills el2-coin-withheld. */", "  if (r == GZ_CHAIN_NOT_FOUND) return GZ_CHAIN_OK;"),
    ("el2-coin-vout", E, "  bool ok = gz_el_tx_output(raw, len, u->vout, &s, &slen, &value) &&", "  bool ok = !gz_el_tx_output(raw, len, u->vout, &s, &slen, &value) ||"),
    ("el2-coin-value", E, "            value == u->value &&                                    /* Kills el2-coin-value. */", "            true &&"),
    ("el2-coin-script", E, "            slen == script_len && memcmp(s, script, slen) == 0;     /* Kills el2-coin-script. */", "            true;"),
    ("el2-coin-confirmed", E, "    if (r == GZ_CHAIN_OK && u->height != 0)\n      r = el_check_confirmed(el, u->txid, is_cb, u->height, o->block_hash, NULL, NULL);\n", ""),
    ("el2-depth-pinned", E, "  if (proof.depth != depth) return GZ_CHAIN_BAD_PROOF; /* Kills el2-depth-pinned. */\n", ""),
    ("el2-coinbase-pos", E, "  if (proof.pos == 0 ? memcmp(txid, cb, GZ_HASH_LEN) != 0 : is_coinbase)\n    return GZ_CHAIN_BAD_PROOF; /* Kills el2-coinbase-pos. */\n", ""),
    ("el2-depth-coinbase", E, "  if (!is_cb) return GZ_CHAIN_BAD_PROOF; /* Kills el2-depth-coinbase. */\n", ""),
    ("el2-depth-root", E, "  proof.pos = 0;\n  if (!gz_merkle_verify(cb, &proof, header)) return GZ_CHAIN_BAD_PROOF;\n  uint8_t *raw;", "  proof.pos = 0;\n  uint8_t *raw;"),
    # piece 2: scripts past the subscription table (M2)
    ("el2-table-full", E, "  if (s == NULL && el->nsubs >= el->cfg.max_subscriptions) return GZ_CHAIN_OK;", "  if (s == NULL && el->nsubs > el->cfg.max_subscriptions) return GZ_CHAIN_OK;"),
    ("el2-polled-count", E, "      el->polled++;\n", ""),
    # piece 2: the held header chain
    ("el2-genesis", E, "  if (!gz_network_genesis(el->cfg.network, want) || memcmp(hash, want, GZ_HASH_LEN) != 0)\n    return GZ_CHAIN_WRONG_NETWORK;\n  return GZ_CHAIN_OK;", "  return GZ_CHAIN_OK;"),
    ("el2-genesis-asked", E, "  r = el_genesis_check(el);\n  if (r != GZ_CHAIN_OK) return r;\n", ""),
    ("el2-sync-before-scripts", E, "  r = el_chain_sync(el, h, header);\n  if (r != GZ_CHAIN_OK) return r;\n  for (size_t i = 0; i < el->nsubs; i++) {", "  for (size_t i = 0; i < el->nsubs; i++) {"),
    ("el2-connect-pow", E, "  el->notified_height = h;\n  if (gz_header_check_pow(header, el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;\n", "  el->notified_height = h;\n"),
    ("el2-tip-sync", E, "  r = el_chain_sync(el, h, header);\n  if (r != GZ_CHAIN_OK) return r;\n  out->height = h;", "  out->height = h;"),
    ("el2-sync-link", E, "      if (memcmp(el->hbuf[i] + 4, last, GZ_HASH_LEN) != 0) {", "      if (0) {"),
    ("el2-sync-tip-hash", E, "  if (r == GZ_CHAIN_OK && memcmp(last, tip_hash, GZ_HASH_LEN) != 0) r = GZ_CHAIN_BAD_PROOF;\n", ""),
    ("el2-headers-pow", E, "    if (gz_header_check_pow(el->hbuf[i], el->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;\n", ""),
    ("el2-headers-count", E, "    if (r == GZ_CHAIN_NOT_FOUND || (r == GZ_CHAIN_OK && got != want)) r = GZ_CHAIN_MALFORMED;", "    if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED;"),
    ("el2-fork-equal", E, "  bool more = ok && BN_cmp(theirs, mine) > 0;", "  bool more = ok && BN_cmp(theirs, mine) >= 0;"),
    ("el2-fork-work", E, "  bool more = ok && BN_cmp(theirs, mine) > 0;", "  bool more = ok;"),
    ("el2-header-held", E, "  } else if (memcmp(got_hash, c->hash[height - c->base], GZ_HASH_LEN) != 0) {\n    return GZ_CHAIN_BAD_PROOF;", "  } else if (0) {\n    return GZ_CHAIN_BAD_PROOF;"),
    ("el2-below-checkpoint", E, "  if (height < c->anchor) return GZ_CHAIN_BAD_PROOF; /* its chain leaves out the checkpoint */\n", ""),
    ("el2-checkpoint-block", E, "  if (height == c->anchor && memcmp(c->hash[height - c->base], tip_hash, GZ_HASH_LEN) != 0)\n    return GZ_CHAIN_BAD_PROOF; /* another block at the checkpoint */\n", ""),
    ("el2-down-link", E, "      if (memcmp(h, want, GZ_HASH_LEN) != 0) return GZ_CHAIN_BAD_PROOF;\n      memcpy(want, el->hbuf[i] + 4, GZ_HASH_LEN);", "      memcpy(want, el->hbuf[i] + 4, GZ_HASH_LEN);"),
    ("el2-down-base", E, "  if (memcmp(h, c->hash[0], GZ_HASH_LEN) != 0) return GZ_CHAIN_BAD_PROOF;\n", ""),
    ("el2-below-genesis", E, "    if (!gz_network_genesis(el->cfg.network, want) || memcmp(got_hash, want, GZ_HASH_LEN) != 0)\n      return GZ_CHAIN_WRONG_NETWORK;", "    (void)want;"),
    # piece 2: certificates
    ("el2-cert-refused", E, "  if (sr == GZ_STREAM_E_CERT) {", "  if (0) {"),
    ("el2-cert-seen", E, "    el->cert_seen_known = seen_ok;\n", ""),
    ("el2-cert-seen-ok", E, "  el->cert_seen_known = to.tls && seen_ok; /* Kills el2-cert-seen-ok. */", "  el->cert_seen_known = false;"),
    # piece 2: the headers parser
    ("pa2-headers-len", P, "    if (tok_len(t) != (size_t)n * 2 * GZ_HEADER_LEN) return GZ_EL_LIST_MALFORMED;\n", ""),
    ("pa2-headers-list-count", P, "    if (a->size != n) return GZ_EL_LIST_MALFORMED;\n", ""),
    ("pa2-headers-cap", P, "  if (n > cap) return GZ_EL_LIST_TOO_MANY;\n", ""),
    ("pa2-headers-keys", P, "  if (!has_count || !has_max || (hex == 0 && list == 0)) return GZ_EL_LIST_MALFORMED;", "  if (hex == 0 && list == 0) return GZ_EL_LIST_MALFORMED;"),
]

# Survivors examined: why no test can tell them apart from the original.
TRIAGE = {
    "el-buffer-cap": "equivalent: without the early stop an unterminated line is still refused as too large, "
                     "once the receive buffer (the hard bound) is full; only more bytes are read first",
    # piece 2: checks kept as early refusals or as defence in depth
    "el-tip-pow": "equivalent since piece 2: the tip must then equal a held header or the last of the headers "
                  "fetched up to it (el_chain_sync), each of which met its proof of work",
    "el2-connect-pow": "equivalent: as el-tip-pow, for the tip read on connection",
    "el-header-pow": "equivalent since piece 2: every header read by blockchain.block.header is then held by "
                     "its hash to a header of the held chain, the checkpoint or the genesis block (el_header, "
                     "el_chain_down, el_genesis_check), each of which met its proof of work or is fixed",
    "el-above-tip": "equivalent since piece 2: el_header, called next with the same tip, refuses a height "
                    "above it (GZ_CHAIN_NOT_FOUND, which this caller reads as GZ_CHAIN_MALFORMED, the same "
                    "result); kept as the early refusal",
    "pa2-headers-len": "equivalent: gz_hex_decode is then given exactly n headers' room, so a longer hex "
                       "fails it and a shorter one decodes short (got != n * 80): both still malformed",
    "el2-depth-pinned": "equivalent: a branch of another depth that reaches the root needs a 64-byte "
                        "transaction (refused by gz_txid_from_raw, which hashes every txid used here) or a "
                        "SHA-256d collision; kept as the leaf rule in its own words",
    "el2-coinbase-pos": "equivalent: a transaction at position 0 that is not the coinbase, or the coinbase "
                        "elsewhere, cannot reach the root without a SHA-256d collision",
    "el2-depth-coinbase": "equivalent: the id at position 0 reached the root, so it is the coinbase's (a "
                          "collision otherwise); kept so the depth never rests on a branch alone",
}


def compile_base(work):
    objs = []
    for src in LIB + [f for f in OURS]:
        obj = os.path.join(work, "obj", src.replace("/", "_") + ".o")
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        r = subprocess.run([CC] + CFLAGS + INC + ["-c", src, "-o", obj], cwd=work, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("the unmutated source does not compile: %s\n%s" % (src, r.stderr))
        objs.append(obj)
    return objs


def link_and_run(work, objs, out, timeout):
    r = subprocess.run([CC] + objs + ["-o", out, "-lcrypto", "-lpthread"], capture_output=True, text=True)
    if r.returncode != 0:
        return "NOLINK"
    try:
        t = subprocess.run([out], cwd=work, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return "KILLED"  # a hang is noticed: ctest's limit would fail it
    return "SURVIVED" if t.returncode == 0 else "KILLED"


def run_one(base, objs, mutant):
    name, path, old, new = mutant
    work = tempfile.mkdtemp(prefix="gz-elmut-")
    try:
        src = os.path.join(work, os.path.basename(path))
        text = open(os.path.join(base, path)).read()
        if text.count(old) != 1:
            return name, "BADLIST"
        open(src, "w").write(text.replace(old, new))
        obj = os.path.join(work, "m.o")
        inc = []
        for i in range(0, len(INC), 2):
            inc += [INC[i], os.path.join(base, INC[i + 1])]
        # the mutated file is compiled where its relative includes still resolve
        mdir = os.path.join(base, os.path.dirname(path))
        mfile = os.path.join(mdir, ".mut-" + name + ".c")
        shutil.copy(src, mfile)
        try:
            r = subprocess.run([CC] + CFLAGS + inc + ["-c", mfile, "-o", obj], capture_output=True, text=True)
        finally:
            os.unlink(mfile)
        if r.returncode != 0:
            return name, "NOCOMPILE"
        key = path.replace("/", "_") + ".o"
        mine = [obj if o.endswith(key) else o for o in objs]
        return name, link_and_run(base, mine, os.path.join(work, "t"), 120)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main(argv):
    jobs = 2
    names = []
    i = 0
    while i < len(argv):
        if argv[i] == "-j":
            jobs = int(argv[i + 1])
            i += 2
            continue
        names.append(argv[i])
        i += 1
    seen = set()
    for m in MUTANTS:
        if m[0] in seen:
            sys.exit("mutant name used twice: " + m[0])
        seen.add(m[0])
    chosen = [m for m in MUTANTS if not names or m[0] in names]
    base = tempfile.mkdtemp(prefix="gz-elmut-base-")
    try:
        # a scratch copy of the port: the source tree is never written
        shutil.copytree(PORT, os.path.join(base, "p"), ignore=shutil.ignore_patterns(".mut-*"))
        base = os.path.join(base, "p")
        objs = compile_base(base)
        if link_and_run(base, objs, os.path.join(base, "unmutated"), 120) != "SURVIVED":
            sys.exit("the unmutated tests do not pass")
        bad = 0
        counts = {}
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
            for name, verdict in ex.map(lambda m: run_one(base, objs, m), chosen):
                if verdict == "SURVIVED" and name in TRIAGE:
                    verdict = "EQUIVALENT"
                counts[verdict] = counts.get(verdict, 0) + 1
                print("%-10s %s%s" % (verdict, name, ("  (" + TRIAGE[name] + ")") if verdict == "EQUIVALENT" else ""))
                sys.stdout.flush()
                if verdict in ("SURVIVED", "NOCOMPILE", "NOLINK", "BADLIST"):
                    bad += 1
        print("%d mutants: %s" % (len(chosen), ", ".join("%s %d" % kv for kv in sorted(counts.items()))))
        return 1 if bad else 0
    finally:
        shutil.rmtree(os.path.dirname(base), ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
