#!/usr/bin/env python3
"""Mutation run for the own-node backend (ports/chain/ownnode).

Each entry of MUTANTS below is a deliberate small fault in ownnode.c or
ownnode_parse.c: (NAME, FILE, OLD, NEW). OLD must occur exactly once in
FILE. Each mutant is applied to a scratch copy of the port (never to the
source tree), the mutated file is compiled and linked with the rest
(compiled once), and chain_test_ownnode then chain_test_ownnode_reorg are
run. A mutant the tests do not
notice is a survivor; one that does not compile tests nothing and is
reported apart. TRIAGE holds the survivors examined, with the reason.

usage: python3 -I ports/chain/ownnode/tests/mutate_ownnode.py [-j N] [NAME...]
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
ON = os.path.dirname(HERE)
PORT = os.path.dirname(ON)
CC = os.environ.get("CC", "cc")
LIB = ["chain.c", "headers.c", "verify.c", "json.c", "esplora.c", "multi.c", "watch.c", "chainw.c", "guard.c",
       "source.c", "source_cred.c"]  # source_cred.c: the checked credential read test_ownnode calls
MAINS = ["ownnode/tests/test_ownnode.c", "ownnode/tests/test_ownnode_reorg.c"]
OURS = ["ownnode/ownnode.c", "ownnode/ownnode_parse.c", "ownnode/tests/fake_node.c"] + MAINS
INC = ["-I", "include", "-I", "ownnode/include"]
CFLAGS = ["-std=gnu11", "-O1", "-w"]

O = "ownnode/ownnode.c"
P = "ownnode/ownnode_parse.c"
MUTANTS = [
    # connecting: the network, the node, the credential
    ("on-mainnet", O, "  if (strcmp(ci->chain, \"main\") == 0) {", "  if (0) {"),
    ("on-chain-name", O, "  if (strcmp(ci->chain, chain_name(b->cfg.network)) != 0) {", "  if (0) {"),
    ("on-genesis", O, "  if (!gz_network_genesis(b->cfg.network, want) || memcmp(g, want, GZ_HASH_LEN) != 0) {", "  if (!gz_network_genesis(b->cfg.network, want)) {"),
    ("on-sticky", O, "  if (b->wrong_network) return GZ_CHAIN_WRONG_NETWORK;\n  if (b->connected)", "  if (b->connected)"),
    ("on-version", O, "  if (version < GZ_OWNNODE_MIN_VERSION) {", "  if (0) {"),
    ("on-ibd", O, "  if (ci.ibd) {", "  if (0) {"),
    ("on-recheck-chain", O, "  if (r == GZ_CHAIN_OK) r = check_chain(b, &ci);\n  if (r != GZ_CHAIN_OK) {\n    b->connected", "  if (r != GZ_CHAIN_OK) {\n    b->connected"),
    ("on-warmup", O, "    if (r == GZ_CHAIN_OK && rep->is_error && rep->err_code == RPC_IN_WARMUP) {", "    if (0) {"),
    ("on-401-reread", O, "      if (b->cookie_path[0] != '\\0' && !reread) {", "      if (0) {"),
    ("on-401-loop", O, "        reread = true;\n", ""),
    ("on-403", O, "    if (status == 403) {", "    if (0) {"),
    ("on-status-200", O, "    if (status != 200) {\n      r = GZ_CHAIN_MALFORMED;", "    if (0) {\n      r = GZ_CHAIN_MALFORMED;"),
    ("on-write-once", O, "      if (io != GZ_RPC_IO_CONNECT && kind == CALL_WRITE) break;\n", ""),
    ("on-backoff", O, "        backoff = backoff > 15000 ? 30000 : backoff * 2;\n", ""),
    ("on-cookie-colon", O, " && strchr(tmp, ':') != NULL;", ";"),
    # fix round 2 of the chain sources wiring (review c M2): every read of the cookie checked
    ("on-cookie-hook", O, "  if (b->cookie_path[0] != '\\0' && b->read_cookie != NULL) {", "  if (0) {"),
    ("on-cookie-mode", O, " && sb.st_uid == geteuid() && (sb.st_mode & 077) == 0 &&", " && sb.st_uid == geteuid() &&"),
    ("on-cookie-nofollow", O, "open(b->cookie_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC", "open(b->cookie_path, O_RDONLY | O_CLOEXEC"),
    ("on-create-remote", O, "(gz_host_is_loopback(b->host) || cfg->allow_remote);", "true;"),
    ("on-create-mainnet", O, "|| cfg->network == GZ_NET_MAINNET) return GZ_CHAIN_INVALID_ARG;", ") return GZ_CHAIN_INVALID_ARG;"),
    ("on-create-one-cred", O, "  if (ok) ok = cookie != pass;\n", ""),
    # headers and blocks
    ("on-header-hash", O, "  if (memcmp(got, hash, GZ_HASH_LEN) != 0) return GZ_CHAIN_BAD_PROOF;\n  if (gz_header_check_pow", "  if (gz_header_check_pow"),
    ("on-header-pow", O, "  if (gz_header_check_pow(h, b->cfg.network) != GZ_POW_OK) return GZ_CHAIN_BAD_PROOF;\n", ""),
    ("on-block-header-match", O, "  if (len < GZ_HEADER_LEN || memcmp(raw, header, GZ_HEADER_LEN) != 0) {", "  if (len < GZ_HEADER_LEN) {"),
    ("on-block-root-code", O, "    r = rr == GZ_ON_READ_BAD_ROOT ? GZ_CHAIN_BAD_PROOF : GZ_CHAIN_MALFORMED;", "    r = GZ_CHAIN_MALFORMED;"),
    ("on-cache-height", O, "    if (e->used && e->height == height && memcmp(e->b.hash, hash, GZ_HASH_LEN) == 0) {", "    if (e->used && memcmp(e->b.hash, hash, GZ_HASH_LEN) == 0) {"),
    ("on-cache-hash", O, "    if (e->used && e->height == height && memcmp(e->b.hash, hash, GZ_HASH_LEN) == 0) {", "    if (e->used && e->height == height) {"),
    ("on-pruned-early", O, "  if (pruned_below(b, height)) return needs_other(b, GZ_OWNNODE_WHY_PRUNED);\n  uint8_t header", "  uint8_t header"),
    ("on-pruned-error", O, "    if (rep.err_code == RPC_MISC_ERROR && (b->info.pruned || strstr(rep.err_msg, \"pruned\") != NULL)) {", "    if (0) {"),
    ("on-pruned-below", O, "  return b->info.pruned && height < b->info.prune_height;", "  return b->info.pruned && height + 1 < b->info.prune_height;"),
    # the search
    ("on-range-pruned", O, "    *complete = false;\n    *why = GZ_OWNNODE_WHY_PRUNED;", "    *why = GZ_OWNNODE_WHY_PRUNED;"),
    ("on-range-limit", O, "  if (*lo <= *hi && *hi - *lo + 1u > b->cfg.max_scan_blocks) {", "  if (0) {"),
    ("on-incomplete", O, "      if (!complete) return needs_other(b, why);\n      return GZ_CHAIN_OK;", "      return GZ_CHAIN_OK;"),
    ("on-memo-active", O, "    if (yes) {\n      f->found = true;\n      f->height = m->height;", "    if (1) {\n      f->found = true;\n      f->height = m->height;"),
    # the search walks parent hashes from the call's tip; a miss is reused only under the same hash
    ("on-walk-parent", O, "    memcpy(cur, blk->header + 4, GZ_HASH_LEN); /* the parent */\n", ""),
    ("on-walk-stop-hash", O, "    if (stop_hash != NULL && h == stop_h && memcmp(cur, stop_hash, GZ_HASH_LEN) == 0) break;", "    if (stop_hash != NULL && h == stop_h) break;"),
    ("on-walk-stop-off", O, "    if (stop_hash != NULL && h == stop_h && memcmp(cur, stop_hash, GZ_HASH_LEN) == 0) break;", "    if (0) break;"),
    ("on-memo-top-hash", O, "        memcpy(m->hi_hash, b->info.best, GZ_HASH_LEN);\n", ""),
    ("on-memo-reuse-lo", O, "    bool reuse = m != NULL && !m->found && m->lo <= lo;", "    bool reuse = m != NULL && !m->found;"),
    # a call answers only from a tip seen before and after it (settle)
    ("on-settle-moved", O, "  if (!same) {\n    *done = false;", "  if (0) {\n    *done = false;"),
    ("on-settle-onmoved", O, "  if (r == ON_MOVED) {\n    *done = false;\n    return r;\n  }\n", ""),
    ("on-settle-malformed", O, "      r != GZ_CHAIN_MALFORMED && r != GZ_CHAIN_BAD_PROOF)", "      r != GZ_CHAIN_BAD_PROOF)"),
    ("on-settle-tries", O, "#define ON_SETTLE_TRIES 4", "#define ON_SETTLE_TRIES 1"),
    ("on-moving-malformed", O, "  if (!b->tip_moved) return GZ_CHAIN_MALFORMED;\n", ""),
    ("on-status-reset", O, "    memset(out, 0, sizeof *out);\n    gz_chain_result r = ready(b);\n    if (r != GZ_CHAIN_OK) return r;\n    bool done;\n    r = settle(b, tx_status_try(", "    gz_chain_result r = ready(b);\n    if (r != GZ_CHAIN_OK) return r;\n    bool done;\n    r = settle(b, tx_status_try("),
    ("on-outspend-reset", O, "    memset(out, 0, sizeof *out);\n    gz_chain_result r = ready(b);\n    if (r != GZ_CHAIN_OK) return r;\n    bool done;\n    r = settle(b, outspend_try(", "    gz_chain_result r = ready(b);\n    if (r != GZ_CHAIN_OK) return r;\n    bool done;\n    r = settle(b, outspend_try("),
    ("on-raw-giveup-clear", O, "  *len = 0;\n  return moving(b);", "  return moving(b);"),
    ("on-outputs-giveup-clear", O, "  *count = 0;\n  return moving(b);", "  return moving(b);"),
    ("on-scan-tip", O, "  if (scan_height != b->info.blocks || memcmp(scan_best, b->info.best, GZ_HASH_LEN) != 0) {", "  if (0) {"),
    ("on-history-link", O, "    if (h > lo && memcmp(blk->header + 4, parent, GZ_HASH_LEN) != 0) {", "    if (0) {"),
    ("on-history-tip", O, "    if (h == hi && memcmp(blk->hash, b->info.best, GZ_HASH_LEN) != 0) {", "    if (0) {"),
    # M1: "no such output" only from an index or a search from block 0
    ("on-birthday", O, "    if (!b->st.txindex && b->cfg.history_floor > 0) {", "    if (0) {"),
    ("on-birthday-index", O, "    if (!b->st.txindex && b->cfg.history_floor > 0) {", "    if (b->cfg.history_floor > 0) {"),
    ("on-birthday-floor", O, "    if (!b->st.txindex && b->cfg.history_floor > 0) {", "    if (!b->st.txindex) {"),
    # the wiring's fix round 4 (rev415g/h finding 1): the index is confirmed for each answer
    ("on-index-stale", O, "  if (r == GZ_CHAIN_OK) r = read_txindex(b);", "  if (r == GZ_CHAIN_OK && !b->st.txindex) r = read_txindex(b);"),
    # rev415j finding 1: a snapshot-loaded node's index is below the tip
    ("on-index-height", O, "  b->st.txindex = txi && best >= tip;", "  b->st.txindex = txi;"),
    ("on-index-height-edge", O, "  b->st.txindex = txi && best >= tip;", "  b->st.txindex = txi && best + 1u >= tip;"),
    ("on-index-height-above", O, "  b->st.txindex = txi && best >= tip;", "  b->st.txindex = txi && best > tip;"),
    ("pa-index-height", P, "  if (!tok_u32(&j, member(&j, v, \"best_block_height\"), GZ_MAX_HEIGHT, &best)) return GZ_CHAIN_MALFORMED;\n", "  best = GZ_MAX_HEIGHT;\n"),
    ("on-index-words", O, "      if (index_said_nowhere(&rep)) return GZ_CHAIN_OK;", "      if (1) return GZ_CHAIN_OK;"),
    ("on-index-words-prefix", O, "  return strncmp(rep->err_msg, said, sizeof said - 1) == 0;", "  return strncmp(rep->err_msg, said, 16) == 0;"),
    ("on-index-fallback-flag", O, "      b->st.txindex = false;\n      by_index = false;", "      by_index = false;"),
    ("on-401-reconnect", O, "        b->connected = false; /* a node that started again: nothing read from the old one holds */\n", ""),
    ("on-503-reconnect", O, "      r = GZ_CHAIN_UNREACHABLE;\n      b->connected = false; /* it started again */\n      break;", "      r = GZ_CHAIN_UNREACHABLE;\n      break;"),
    ("on-warmup-reconnect", O, "      r = GZ_CHAIN_UNREACHABLE;\n      b->connected = false; /* it started again */\n    }", "      r = GZ_CHAIN_UNREACHABLE;\n    }"),
    ("on-txindex-active", O, "    if (!active) return GZ_CHAIN_MALFORMED; /* the index names a block off the chain */\n", ""),
    ("on-txindex-inblock", O, "    if (pos < 0) return GZ_CHAIN_BAD_PROOF; /* the block does not hold it */\n", ""),
    ("on-spend-vout", O, "        if (in->prev_vout == vout && memcmp(in->prev_txid, txid, GZ_HASH_LEN) == 0) {", "        if (memcmp(in->prev_txid, txid, GZ_HASH_LEN) == 0) {"),
    ("on-scan-stop", O, "    if (h == lo) break;\n", "    if (h == lo || h == hi) break;\n"),
    # the calls
    ("on-reorg-count", O, "    if (!yes) b->st.reorgs++;", "    (void)yes;"),
    ("on-tip-header", O, "  r = get_header(b, b->info.best, header);\n  if (r == GZ_CHAIN_NOT_FOUND) r = GZ_CHAIN_MALFORMED;\n  if (r != GZ_CHAIN_OK) return r;\n  /* Following", "  /* Following"),
    ("on-claimed-conf", O, "  out->claimed_confirmations = b->info.blocks - f.height + 1u;", "  out->claimed_confirmations = b->info.blocks - f.height;"),
    ("on-raw-txid", O, "  if (!gz_txid_from_raw(buf, n, got) || memcmp(got, txid, GZ_HASH_LEN) != 0) {", "  if (!gz_txid_from_raw(buf, n, got)) {"),
    ("on-coin-block", O, "    if (u[i].has_block && memcmp(bh, u[i].block_hash, GZ_HASH_LEN) != 0) {", "    if (0) {"),
    ("on-coin-mempool-spent", O, "    if (!unspent) continue; /* spent in the mempool */", "    (void)unspent;"),
    ("on-mempool-unspent", O, "        if (!unspent) continue;\n        bool dup", "        bool dup"),
    ("on-outputs-cap", O, "        if (n >= lim) {", "        if (0) {"),
    ("on-history-incomplete", O, "  if (!complete) return needs_other(b, why);\n  uint8_t sh[GZ_HASH_LEN];", "  uint8_t sh[GZ_HASH_LEN];"),
    ("on-history-spend", O, "      for (; ii < blk->n_ins && blk->ins[ii].tx == t; ii++)\n        for (size_t c = 0; c < ncoins && !hit; c++)", "      for (; ii < blk->n_ins && blk->ins[ii].tx == t; ii++)\n        for (size_t c = 0; c < 0 && !hit; c++)"),
    ("on-spender-checked", O, "    if (!hit) return GZ_CHAIN_MALFORMED; /* the named spender does not spend it */\n", ""),
    ("on-neither", O, "  if (!sp.found) return GZ_CHAIN_MALFORMED; /* neither unspent nor spent anywhere */", "  if (!sp.found) return GZ_CHAIN_OK;"),
    ("on-output-exists", O, "  if (!exists) return GZ_CHAIN_OK; /* no such output */\n", ""),
    ("on-broadcast-txid", O, "    if (r == GZ_CHAIN_OK && memcmp(got, txid, GZ_HASH_LEN) != 0) r = GZ_CHAIN_MALFORMED;", ""),
    ("on-already-shown", O, "    if (r == GZ_CHAIN_OK && s.state != GZ_TX_UNKNOWN) {", "    if (r == GZ_CHAIN_OK) {"),
    ("on-fee-param", O, "  fee_param(b->cfg.max_fee_rate_sat_per_kvb, fee, sizeof fee);\n  char *params = malloc(2 * len + 64);", "  fee_param(b->cfg.max_fee_rate_sat_per_kvb * 10, fee, sizeof fee);\n  char *params = malloc(2 * len + 64);"),
    ("on-package-missing", O, "  if (r == GZ_CHAIN_UNSUPPORTED || (r == GZ_CHAIN_OK && rep.is_error && rep.err_code == RPC_METHOD_NOT_FOUND)) {", "  if (r == GZ_CHAIN_UNSUPPORTED) {"),
    ("on-package-success", O, "  bool ok = strcmp(msg, \"success\") == 0 && ps.listed && ps.ok && cs.listed && cs.ok;", "  bool ok = ps.listed && ps.ok && cs.listed && cs.ok;"),
    # the parsers
    ("pa-env-id", P, "  if (len < pre + suf + 1 || memcmp(s + len - suf, suffix, suf) != 0) return GZ_CHAIN_MALFORMED;", "  if (len < pre + suf + 1) return GZ_CHAIN_MALFORMED;"),
    ("pa-env-newline", P, "  if (len > 0 && s[len - 1] == '\\n') len--;", "  while (len > 0 && s[len - 1] == '\\n') len--;"),
    ("pa-env-error-keys", P, "t[0].type != GZ_JSON_OBJECT || t[0].size != 2)", "t[0].type != GZ_JSON_OBJECT)"),
    ("pa-amount-decimals", P, "    if (fd == 0 || fd > 8) return false;", "    if (fd == 0 || fd > 9) return false;"),
    ("pa-amount-max", P, "  if (v > GZ_MAX_MONEY) return false;\n  *sat = v;", "  *sat = v;"),
    ("pa-uint-leading-zero", P, "  if (len > 1 && s[0] == '0') return false;\n  uint64_t v = 0;", "  uint64_t v = 0;"),
    ("pa-chain-pruned-height", P, "    if (c.prune_height > c.blocks + 1u) return GZ_CHAIN_MALFORMED;\n", ""),
    ("pa-chain-no-prune-height", P, "  } else if (ph != 0) {", "  } else if (0) {"),
    ("pa-scan-success", P, "  if (!tok_bool(&j, member(&j, 0, \"success\"), &ok) || !ok) goto done;", "  if (!tok_bool(&j, member(&j, 0, \"success\"), &ok)) goto done;"),
    ("pa-scan-height", P, "    if (u.height > height) goto done; /* a coin above the scan's own tip */\n", ""),
    ("pa-scan-script", P, "    if (bl != script_len || memcmp(buf, script, bl) != 0) goto done; /* another script's coin */\n", ""),
    ("pa-scan-dup", P, "      if (memcmp(out[m].txid, u.txid, GZ_HASH_LEN) == 0 && out[m].vout == u.vout) goto done;\n", ""),
    ("pa-scan-cap", P, "  if (t[a].size > cap) {\n    r = GZ_CHAIN_TOO_LARGE;", "  if (0) {\n    r = GZ_CHAIN_TOO_LARGE;"),
    ("pa-fee-max", P, "rate == 0 || rate > GZ_FEE_MAX_SAT_PER_KVB || b == 0)", "rate == 0 || b == 0)"),
    ("pa-fee-blocks", P, "member(&j, 0, \"blocks\"), 1008, &b)", "member(&j, 0, \"blocks\"), 100000, &b)"),
    ("pa-minfee-max", P, "  if (!tok_amount(&j, member(&j, 0, \"mempoolminfee\"), &rate) || rate > GZ_FEE_MAX_SAT_PER_KVB)", "  if (!tok_amount(&j, member(&j, 0, \"mempoolminfee\"), &rate))"),
    ("pa-spending-txid", P, "  if (!tok_hash(&j, member(&j, 1, \"txid\"), h) || memcmp(h, txid, GZ_HASH_LEN) != 0)\n    return GZ_CHAIN_MALFORMED;\n  if (!tok_u32(&j, member(&j, 1, \"vout\")", "  if (!tok_hash(&j, member(&j, 1, \"txid\"), h))\n    return GZ_CHAIN_MALFORMED;\n  if (!tok_u32(&j, member(&j, 1, \"vout\")"),
    ("pa-rawtx-same", P, "  if (!same) goto done;\n", ""),
    ("pa-pkg-txid", P, "  if (j->t[e].type != GZ_JSON_OBJECT || !tok_hash(j, member(j, e, \"txid\"), h) ||\n      memcmp(h, txid, GZ_HASH_LEN) != 0) {", "  if (j->t[e].type != GZ_JSON_OBJECT || !tok_hash(j, member(j, e, \"txid\"), h)) {"),
    ("pa-pkg-unsent", P, "    else return GZ_CHAIN_MALFORMED; /* a transaction that was not sent */", "    else continue;"),
    ("pa-block-coinbase-first", P, "    if (block && cb != (i == 0)) return GZ_ON_READ_MALFORMED;\n", ""),
    ("pa-block-leftover", P, "  if (r.pos != len) return GZ_ON_READ_MALFORMED;\n", ""),
    ("pa-block-root", P, "    if (memcmp(root, h.merkle_root, GZ_HASH_LEN) != 0) {", "    if (0) {"),
    ("pa-varint-canonical", P, "    if (x < 0xfd) return false;\n", ""),
    ("pa-witness-flag", P, "    if (r->p[r->pos + 1] != 0x01) return false;\n", ""),
    ("pa-merkle-odd", P, "    if (sib >= n) sib = idx; /* the last of an odd row is paired with itself */\n", ""),
    ("pa-txid-locktime", P, "            EVP_DigestUpdate(c, r->p + lock_at, 4) == 1 && EVP_DigestFinal_ex(c, h1, &hl) == 1 &&", "            EVP_DigestFinal_ex(c, h1, &hl) == 1 &&"),
]

# Survivors examined: why no test can tell them apart from the original.
TRIAGE = {
    "on-cache-height": "equivalent: a block hash names one block at one height, and every height passed "
                       "with a hash comes from the node's own getblockhash or getblockheader for that hash, "
                       "so a cache hit by hash alone is always at the same height",
    "on-outputs-cap": "kept for when it survives: its only plain-build kill is a crash from heap corruption, "
                      "which depends on memory layout; the final count check still refuses the list "
                      "(GZ_CHAIN_TOO_LARGE); without the in-loop check the list is written past its end, "
                      "which test_mutant_kills provokes (three unconfirmed coins over a cap of two) and "
                      "AddressSanitizer reports as a heap overflow (README.md, Mutants)",
}


def compile_base(work):
    objs = []
    for src in LIB + OURS:
        obj = os.path.join(work, "obj", src.replace("/", "_") + ".o")
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        r = subprocess.run([CC] + CFLAGS + INC + ["-c", src, "-o", obj], cwd=work, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("the unmutated source does not compile: %s\n%s" % (src, r.stderr))
        objs.append(obj)
    return objs


def link_and_run(work, objs, out, timeout):
    """Each test program (chain_test_ownnode, then chain_test_ownnode_reorg);
    killed as soon as one fails."""
    mains = [m.replace("/", "_") + ".o" for m in MAINS]
    for i, main_obj in enumerate(mains):
        mine = [o for o in objs if not any(o.endswith(m) for m in mains) or o.endswith(main_obj)]
        exe = "%s.%d" % (out, i)
        r = subprocess.run([CC] + mine + ["-o", exe, "-lcrypto", "-lpthread"], capture_output=True, text=True)
        if r.returncode != 0:
            return "NOLINK"
        try:
            t = subprocess.run([exe], cwd=work, capture_output=True, text=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            return "KILLED"  # a hang is noticed: ctest's limit would fail it
        if t.returncode != 0:
            return "KILLED"
    return "SURVIVED"


def run_one(base, objs, mutant):
    name, path, old, new = mutant
    work = tempfile.mkdtemp(prefix="gz-onmut-")
    try:
        text = open(os.path.join(base, path)).read()
        if text.count(old) != 1:
            return name, "BADLIST"
        obj = os.path.join(work, "m.o")
        inc = []
        for i in range(0, len(INC), 2):
            inc += [INC[i], os.path.join(base, INC[i + 1])]
        # compiled beside the original, so its relative includes resolve
        mfile = os.path.join(base, os.path.dirname(path), ".mut-" + name + ".c")
        with open(mfile, "w") as f:
            f.write(text.replace(old, new))
        try:
            r = subprocess.run([CC] + CFLAGS + inc + ["-c", mfile, "-o", obj], capture_output=True, text=True)
        finally:
            os.unlink(mfile)
        if r.returncode != 0:
            return name, "NOCOMPILE"
        key = path.replace("/", "_") + ".o"
        mine = [obj if o.endswith(key) else o for o in objs]
        return name, link_and_run(base, mine, os.path.join(work, "t"), 300)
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
    top = tempfile.mkdtemp(prefix="gz-onmut-base-")
    try:
        # a scratch copy of the port: the source tree is never written
        base = os.path.join(top, "p")
        shutil.copytree(PORT, base, ignore=shutil.ignore_patterns(".mut-*"))
        objs = compile_base(base)
        if link_and_run(base, objs, os.path.join(base, "unmutated"), 300) != "SURVIVED":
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
        shutil.rmtree(top, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
