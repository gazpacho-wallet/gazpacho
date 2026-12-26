/*
 * gz-chain: ask chain servers by hand and see each server's answer next to
 * the combined verdict. For manual use and for the walkthroughs.
 *
 *   gz-chain [--network NET] [--server URL | --electrum SETTINGS | --node SETTINGS]...
 *            [--confirmations N] [--proxy URL] COMMAND [ARGS]
 *
 * Exit status: 0 the command produced an answer that servers of at least two
 * operators gave alike (for `proof`: and the transaction is confirmed and
 * every check passed; for `broadcast` and `package`: a server took it; for
 * `package --probe`: every server said whether it has a package endpoint);
 * 1 no such answer; 2 bad usage or a refused request.
 *
 * Built a second time as gz-chain-test (GZ_CHAIN_TOOL_TEST, tests only, never
 * installed), it also takes --test-regtest: the local test chain, for the
 * regtest half of plan S12. It needs --server; regtest has no public
 * servers. The program's own rule is the same (gazpacho-test --test-regtest,
 * P4.6): regtest is allowed only in a test build.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/chain.h"
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_http.h"
#include "gazpacho/chain_multi.h"
#include "gazpacho/chain_source.h"
#include "gazpacho/chain_electrum.h"

#define MAX_OUTPUTS 256

/* The servers listed in docs/CHAIN-SERVERS.md, per network, each with its
 * operator named, so the count of operators never rests on the host-name
 * rule of thumb. */
typedef struct server_entry {
  const char *url;
  const char *operator_id;
} server_entry;

#define MEMPOOL_SPACE "mempool.space"
#define BLOCKSTREAM "blockstream.info"
static const server_entry DEFAULT_SIGNET[] = {{"https://mempool.space/signet/api", MEMPOOL_SPACE},
                                              {"https://blockstream.info/signet/api", BLOCKSTREAM},
                                              {NULL, NULL}};
static const server_entry DEFAULT_TESTNET4[] = {
    {"https://mempool.space/testnet4/api", MEMPOOL_SPACE},
    {"https://blockstream.info/testnet4/api", BLOCKSTREAM},
    {NULL, NULL}};
static const server_entry DEFAULT_TESTNET3[] = {{"https://blockstream.info/testnet/api", BLOCKSTREAM},
                                                {NULL, NULL}};
static const server_entry DEFAULT_MAINNET[] = {{"https://mempool.space/api", MEMPOOL_SPACE},
                                               {"https://blockstream.info/api", BLOCKSTREAM},
                                               {NULL, NULL}};

static const server_entry *default_servers(gz_network n) {
  switch (n) {
    case GZ_NET_SIGNET: return DEFAULT_SIGNET;
    case GZ_NET_TESTNET4: return DEFAULT_TESTNET4;
    case GZ_NET_TESTNET3: return DEFAULT_TESTNET3;
    case GZ_NET_MAINNET: return DEFAULT_MAINNET;
    case GZ_NET_REGTEST: break; /* no public servers */
    case GZ_NET_INVALID: break;
  }
  return DEFAULT_SIGNET;
}

static void usage(FILE *to) {
  fprintf(to,
          "usage: gz-chain [--network signet|testnet4|testnet|mainnet]\n"
          "                [--server URL [--operator NAME]]... [--confirmations N]\n"
          "                [--electrum HOST:PORT[,tls=on|off][,pin=HEX] [--operator NAME]]...\n"
          "                [--node HOST:PORT,cookie=PATH|user=NAME,password-file=PATH\n"
          "                        [--operator NAME]]...\n"
          "                [--bitcoind-datadir DIR] [--proxy socks5h://HOST:PORT] COMMAND\n"
          "\n"
          "commands:\n"
          "  tip                    best block height and hash\n"
          "  tx TXID                what the servers claim about a transaction (unchecked)\n"
          "  script HEX             unspent outputs paying this scriptPubKey\n"
          "  outspend TXID VOUT     is this output spent, and by what\n"
          "  proof TXID             check a confirmation: transaction, header, Merkle proof,\n"
          "                         coinbase, and N linked headers (default 6)\n"
          "  fee                    the servers' fee estimates and the rate that would be used\n"
          "  broadcast HEX          send a transaction (refused on mainnet)\n"
          "  package PARENT CHILD   send a parent and its child as one package, POST\n"
          "                         /txs/package (Bitcoin Core 28 or later behind the\n"
          "                         server); refused on mainnet\n"
          "  package --probe        ask each server whether it has a package endpoint, by\n"
          "                         sending a body that is not a package: 400 means yes,\n"
          "                         404 no. Nothing is broadcast\n"
          "\n"
#ifdef GZ_CHAIN_TOOL_TEST
          "test build: --test-regtest uses the local test chain (Bitcoin Core regtest)\n"
          "and needs --server.\n"
          "\n"
#endif
          "The network defaults to signet. Without --server, the servers listed in\n"
          "docs/CHAIN-SERVERS.md for the network are used, each with its operator named.\n"
          "Addresses must be https, except http for a server on this machine (localhost,\n"
          "127.0.0.1, [::1]). --operator names who runs the server given just before it\n"
          "(lowercase letters, digits, '.', '-'); without it the operator is guessed from\n"
          "the host name, and all of this machine's names are one operator.\n"
          "--proxy sends every request to a server off this machine through a SOCKS5\n"
          "proxy that resolves names itself (Tor: socks5h://127.0.0.1:9050); only\n"
          "socks5h is accepted. Without it no proxy is used: the proxy environment\n"
          "variables (http_proxy, https_proxy, ALL_PROXY) are ignored.\n"
          "--electrum asks an Electrum server, over TLS unless tls=off (plain TCP only\n"
          "on this machine). Its key is asked for every time: without pin= the key it\n"
          "shows is printed and the server is refused; check the key with its operator\n"
          "and give it as pin=HEX. A server showing another key than the pin is refused.\n"
          "--node asks your own Bitcoin Core node over its RPC: the cookie file, or a\n"
          "user and a file holding the password (closed to other users). A password is\n"
          "never given on the command line. The file must be yours, closed to others,\n"
          "a cookie of Bitcoin Core's form or one password line, and inside\n"
          "--bitcoind-datadir DIR or ~/.bitcoin; a node on another machine needs\n"
          "remote=yes and tls=on. Electrum and nodes are refused on mainnet.\n"
          "Settings are the program's chain source settings (spec/local-api.md 20.3.1).\n"
          "\n"
          "What the verdict means: every server is first checked to be on the network\n"
          "named. For tip, tx, script, outspend and proof, an answer is given only when\n"
          "servers of at least two different operators give it and none contradicts it\n"
          "about confirmed data. That shows the servers say the same thing; it does not\n"
          "show they are right. Fee estimates are opinions and are never an agreed fact.\n"
          "A broadcast succeeds when any one server takes the transaction; a package\n"
          "when any one server takes both. Each server's own result is shown.\n");
}

typedef struct app {
  gz_network network;
  uint32_t want_confirmations;
  bool probe; /* package --probe */
  const char *proxy; /* NULL: none */
  const char *datadir; /* --bitcoind-datadir; NULL: none */
  size_t n;
  const char *urls[GZ_MULTI_MAX_SERVERS];
  const char *operators[GZ_MULTI_MAX_SERVERS]; /* NULL: from the host name */
  /* --electrum and --node: the parsed settings (kind GZ_SOURCE_NONE for a
   * --server), their address for the report, and their transports */
  gz_source_spec specs[GZ_MULTI_MAX_SERVERS];
  char addrs[GZ_MULTI_MAX_SERVERS][GZ_SOURCE_URL_MAX + 16];
  gz_source_link links[GZ_MULTI_MAX_SERVERS];
  gz_chain servers[GZ_MULTI_MAX_SERVERS];
  gz_chain multi;
  gz_http http;
} app;

static void print_hash(const uint8_t h[GZ_HASH_LEN]) {
  char hex[2 * GZ_HASH_LEN + 1];
  gz_hash_to_hex(h, hex);
  fputs(hex, stdout);
}

/* Prints the verdict line and returns the exit status for it. */
static int verdict_line(const app *a, gz_chain_result r) {
  const gz_multi_report *rep = gz_multi_last_report(&a->multi);
  printf("verdict: %s", gz_chain_result_name(r));
  switch (r) {
    case GZ_CHAIN_OK:
      printf(" (servers of %zu operators give this answer)\n", rep ? rep->operator_count : 0);
      if (rep != NULL && rep->unconfirmed_differs)
        printf("note: the servers differ about unconfirmed data; only what all report is shown\n");
      return 0;
    case GZ_CHAIN_NOT_FOUND: printf(" (the servers all say it does not exist)\n"); return 1;
    case GZ_CHAIN_DISAGREE: printf(" (the servers contradict each other: NOT confirmed)\n"); return 1;
    case GZ_CHAIN_LAG:
      printf(" (a server is behind by up to %u blocks: no answer yet, ask again)\n",
             GZ_MULTI_LAG_MAX_BLOCKS);
      return 1;
    case GZ_CHAIN_NO_QUORUM:
      printf(" (fewer than two operators answered: cannot confirm)\n");
      return 1;
    case GZ_CHAIN_NEEDS_OTHER_SOURCE:
      printf(" (no source asked has this any more, a pruned node's old block: ask another source; NOT \"not "
             "found\")\n");
      return 1;
    case GZ_CHAIN_REJECTED:
    case GZ_CHAIN_UNSUPPORTED:
    case GZ_CHAIN_UNREACHABLE:
    case GZ_CHAIN_MALFORMED:
    case GZ_CHAIN_TOO_LARGE:
    case GZ_CHAIN_BAD_PROOF:
    case GZ_CHAIN_WRONG_NETWORK:
    case GZ_CHAIN_INVALID_ARG:
    case GZ_CHAIN_NO_MEMORY: printf("\n"); return 1;
  }
  printf("\n");
  return 1;
}

static void print_tx_status(const gz_tx_status *s) {
  switch (s->state) {
    case GZ_TX_UNKNOWN:
      printf(s->unconfirmed_differs ? "not confirmed (in some mempools, not all)"
                                    : "unknown to the server");
      break;
    case GZ_TX_MEMPOOL: printf("in the mempool, unconfirmed"); break;
    case GZ_TX_CONFIRMED:
      printf("confirmed at height %lu in block ", (unsigned long)s->height);
      print_hash(s->block_hash);
      printf("; claims %lu confirmations (tip %lu), unchecked",
             (unsigned long)s->claimed_confirmations, (unsigned long)s->tip_height);
      break;
  }
}

static void print_output(const gz_chain_output *o) {
  print_hash(o->txid);
  printf(":%lu  %llu sat  ", (unsigned long)o->vout, (unsigned long long)o->value);
  if (o->confirmed) {
    printf("confirmed at height %lu", (unsigned long)o->height);
  } else {
    printf("in the mempool");
  }
}

static void print_outspend(const gz_outspend *o) {
  if (!o->spent) {
    printf(o->unconfirmed_differs ? "no confirmed spend (the servers differ about an unconfirmed one)"
                                  : "not spent");
    return;
  }
  printf("spent by ");
  print_hash(o->spender_txid);
  printf(" input %lu, ", (unsigned long)o->spender_vin);
  if (o->confirmed) {
    printf("confirmed at height %lu in block ", (unsigned long)o->height);
    print_hash(o->block_hash);
  } else {
    printf("in the mempool");
  }
}

static void print_fees(const gz_fee_estimates *f) {
  for (size_t i = 0; i < f->count; i++) {
    printf("%s%u:%llu.%03llu", i ? " " : "", (unsigned)f->entries[i].target,
           (unsigned long long)(f->entries[i].sat_per_kvb / 1000),
           (unsigned long long)(f->entries[i].sat_per_kvb % 1000));
  }
}

/* One transaction of a package, as one server saw it. */
static void print_package_side(const char *which, const gz_broadcast_result *b) {
  printf("%s ", which);
  if (b->result == GZ_CHAIN_OK) {
    printf(b->already_known ? "already there " : "accepted ");
    print_hash(b->txid);
  } else {
    printf("%s%s%s", gz_chain_result_name(b->result), b->reason[0] ? ": " : "", b->reason);
  }
}

/* One server's whole package result. */
static void print_package(const gz_package_result *p) {
  switch (p->result) {
    case GZ_CHAIN_UNSUPPORTED:
      printf("unsupported: no package endpoint (HTTP %ld)", p->server_status);
      return;
    case GZ_CHAIN_OK:
    case GZ_CHAIN_REJECTED:
      printf("%s (HTTP %ld)%s%s; ", p->result == GZ_CHAIN_OK ? "accepted" : "rejected",
             p->server_status, p->reason[0] ? ": " : "", p->reason);
      print_package_side("parent", &p->parent);
      printf("; ");
      print_package_side("child", &p->child);
      return;
    case GZ_CHAIN_NOT_FOUND:
    case GZ_CHAIN_NEEDS_OTHER_SOURCE: /* not taken: its name says why (D-chainwire-1) */
    case GZ_CHAIN_DISAGREE:
    case GZ_CHAIN_NO_QUORUM:
    case GZ_CHAIN_LAG:
    case GZ_CHAIN_UNREACHABLE:
    case GZ_CHAIN_MALFORMED:
    case GZ_CHAIN_TOO_LARGE:
    case GZ_CHAIN_BAD_PROOF:
    case GZ_CHAIN_WRONG_NETWORK:
    case GZ_CHAIN_INVALID_ARG:
    case GZ_CHAIN_NO_MEMORY:
      printf("%s (HTTP %ld)%s%s", gz_chain_result_name(p->result), p->server_status,
             p->reason[0] ? ": " : "", p->reason);
      return;
  }
}

/* Prints every server's line for the last call on the comparing backend. */
static void print_report(const app *a) {
  const gz_multi_report *rep = gz_multi_last_report(&a->multi);
  if (rep == NULL) return;
  for (size_t i = 0; i < rep->server_count; i++) {
    const gz_multi_answer *ans = &rep->answers[i];
    printf("  %s  [operator: %s]\n    ", a->urls[i], rep->operators[i]);
    if (rep->call == GZ_CALL_BROADCAST && rep->package) {
      print_package(&ans->package);
      printf("\n");
      continue;
    }
    if (rep->call == GZ_CALL_BROADCAST) {
      const gz_broadcast_result *b = &ans->u.broadcast;
      if (ans->result == GZ_CHAIN_OK) {
        printf(b->already_known ? "already has it: " : "accepted ");
        print_hash(b->txid);
      } else {
        printf("%s (HTTP %ld)%s%s", gz_chain_result_name(ans->result), b->server_status,
               b->reason[0] ? ": " : "", b->reason);
      }
      printf("\n");
      continue;
    }
    if (ans->result != GZ_CHAIN_OK) {
      printf("%s\n", gz_chain_result_name(ans->result));
      continue;
    }
    switch (rep->call) {
      case GZ_CALL_TIP:
        printf("height %lu  ", (unsigned long)ans->u.tip.height);
        print_hash(ans->u.tip.hash);
        break;
      case GZ_CALL_TX_STATUS: print_tx_status(&ans->u.tx_status); break;
      case GZ_CALL_SCRIPT_OUTPUTS:
        printf("%zu unspent output(s)", ans->u.outputs.count);
        for (size_t k = 0; k < ans->u.outputs.count; k++) {
          printf("\n    ");
          print_output(&ans->u.outputs.items[k]);
        }
        break;
      case GZ_CALL_OUTSPEND: print_outspend(&ans->u.outspend); break;
      case GZ_CALL_FEE_ESTIMATES: print_fees(&ans->u.fees); break;
      default: printf("ok"); break;
    }
    printf("\n");
  }
}

static bool parse_txid(const char *s, uint8_t out[GZ_HASH_LEN]) {
  if (!gz_hash_from_hex(s, strlen(s), out)) {
    fprintf(stderr, "gz-chain: a txid is 64 lowercase hex characters\n");
    return false;
  }
  return true;
}

static int cmd_tip(app *a) {
  gz_chain_tip tip;
  gz_chain_result r = gz_chain_tip_get(&a->multi, &tip);
  print_report(a);
  int rc = verdict_line(a, r);
  if (r == GZ_CHAIN_OK) {
    printf("tip: height %lu  ", (unsigned long)tip.height);
    print_hash(tip.hash);
    printf("\n");
  }
  return rc;
}

static int cmd_tx(app *a, const char *arg) {
  uint8_t txid[GZ_HASH_LEN];
  gz_tx_status st;
  if (!parse_txid(arg, txid)) return 2;
  gz_chain_result r = gz_chain_tx_status(&a->multi, txid, &st);
  print_report(a);
  int rc = verdict_line(a, r);
  if (r == GZ_CHAIN_OK) {
    printf("transaction: ");
    print_tx_status(&st);
    printf("\n");
    if (st.state == GZ_TX_CONFIRMED)
      printf("note: this is what the servers claim; `gz-chain proof` checks it\n");
  }
  return rc;
}

static int cmd_script(app *a, const char *arg) {
  static uint8_t script[GZ_SCRIPT_MAX_LEN];
  static gz_chain_output outs[MAX_OUTPUTS];
  size_t script_len = 0, count = 0;
  bool differs = false;
  if (!gz_hex_decode(arg, strlen(arg), script, sizeof script, &script_len) || script_len == 0) {
    fprintf(stderr, "gz-chain: the script must be lowercase hex\n");
    return 2;
  }
  gz_chain_result r =
      gz_chain_script_outputs(&a->multi, script, script_len, outs, MAX_OUTPUTS, &count, &differs);
  print_report(a);
  int rc = verdict_line(a, r);
  if (r == GZ_CHAIN_OK) {
    unsigned long long total = 0;
    for (size_t i = 0; i < count; i++) {
      printf("  ");
      print_output(&outs[i]);
      printf("\n");
      total += outs[i].value;
    }
    printf("outputs: %zu unspent, %llu sat in total%s\n", count, total,
           differs ? " (unconfirmed outputs not reported by every server are left out)" : "");
  }
  return rc;
}

static int cmd_outspend(app *a, const char *arg_txid, const char *arg_vout) {
  uint8_t txid[GZ_HASH_LEN];
  gz_outspend o;
  char *end = NULL;
  if (!parse_txid(arg_txid, txid)) return 2;
  unsigned long vout = strtoul(arg_vout, &end, 10);
  if (*arg_vout == '\0' || *arg_vout == '-' || end == NULL || *end != '\0' || vout > 0xfffffffful) {
    fprintf(stderr, "gz-chain: the output index must be a number\n");
    return 2;
  }
  gz_chain_result r = gz_chain_outspend(&a->multi, txid, (uint32_t)vout, &o);
  print_report(a);
  int rc = verdict_line(a, r);
  if (r == GZ_CHAIN_OK) {
    printf("output: ");
    print_outspend(&o);
    printf("\n");
  }
  return rc;
}

static void print_confirmation(gz_chain_result r, const gz_confirmation *c) {
  if (r != GZ_CHAIN_OK) {
    printf("%s\n", gz_chain_result_name(r));
    return;
  }
  if (c->status.state != GZ_TX_CONFIRMED) {
    print_tx_status(&c->status);
    printf("\n");
    return;
  }
  printf("confirmed at height %lu in block ", (unsigned long)c->status.height);
  print_hash(c->status.block_hash);
  printf("\n    position %lu of %lu transactions, proof of %lu step(s) checks against the header,\n"
         "    coinbase proof has the same depth, %lu confirmation(s) checked by linked headers\n",
         (unsigned long)c->proof.pos, (unsigned long)c->block.tx_count,
         (unsigned long)c->proof.depth, (unsigned long)c->checked_confirmations);
}

static int cmd_proof(app *a, const char *arg) {
  uint8_t txid[GZ_HASH_LEN];
  gz_confirmation conf;
  if (!parse_txid(arg, txid)) return 2;
  /* each server on its own first, so a server whose proof fails is named */
  for (size_t i = 0; i < a->n; i++) {
    gz_chain_result r =
        gz_chain_confirm_tx(&a->servers[i], a->network, txid, a->want_confirmations, &conf);
    printf("  %s\n    ", a->urls[i]);
    print_confirmation(r, &conf);
  }
  gz_chain_result r = gz_chain_confirm_tx(&a->multi, a->network, txid, a->want_confirmations, &conf);
  int rc = verdict_line(a, r);
  if (r != GZ_CHAIN_OK) return rc;
  printf("transaction: ");
  print_confirmation(r, &conf);
  if (conf.status.state != GZ_TX_CONFIRMED) return 1; /* nothing was proved */
  if (conf.checked_confirmations < a->want_confirmations)
    printf("note: %lu confirmations were asked for; the chain is only %lu deep above it\n",
           (unsigned long)a->want_confirmations, (unsigned long)conf.checked_confirmations);
  if (a->network == GZ_NET_SIGNET) {
    printf("note: on signet a block is authorised by a signature this tool does not check;\n"
           "      the headers prove no work. Servers of different operators giving the same\n"
           "      answers is all that backs this result.\n");
  } else {
    printf("note: each header's proof of work was checked against its own stated target;\n"
           "      whether that target is the one the network required was not checked\n");
  }
  return 0;
}

static int cmd_fee(app *a) {
  gz_fee_estimates f;
  gz_fee_choice choice;
  gz_chain_result r = gz_chain_fee_estimates(&a->multi, &f);
  print_report(a);
  printf("verdict: %s", gz_chain_result_name(r));
  if (r == GZ_CHAIN_OK) {
    printf(" (estimates are opinions, not agreed facts)\n");
    printf("lowest estimate per target, sat/vB, cut at the ceiling: ");
    print_fees(&f);
    printf("\n");
  } else if (r == GZ_CHAIN_DISAGREE) {
    printf(" (the servers' estimates are too far apart to combine)\n");
  } else {
    printf("\n");
  }
  /* the rate the software would actually use for a 6-block target */
  gz_chain_result rr = gz_chain_choose_fee_rate(&a->multi, a->network, 6, 200000, &choice);
  if (rr == GZ_CHAIN_OK) {
    printf("rate that would be used (target 6 blocks, ceiling 200 sat/vB): %llu.%03llu sat/vB, %s\n",
           (unsigned long long)(choice.sat_per_kvb / 1000),
           (unsigned long long)(choice.sat_per_kvb % 1000),
           choice.source == GZ_FEE_FROM_TEST_DEFAULT
               ? "the fixed test-network rate; the estimates above are not used"
               : "from the estimates above");
  } else {
    printf("rate that would be used: none (%s)\n", gz_chain_result_name(rr));
  }
  return r == GZ_CHAIN_OK ? 0 : 1;
}

/* The refusal does not rest on the --network flag alone: no server that
 * turns out to be on mainnet is sent anything, whatever the flag says. */
static bool no_mainnet_server(app *a) {
  for (size_t i = 0; i < a->n; i++) {
    gz_network found = GZ_NET_INVALID;
    if (gz_chain_identify_network(&a->servers[i], &found) == GZ_CHAIN_OK &&
        found == GZ_NET_MAINNET) {
      fprintf(stderr, "gz-chain: refusing to broadcast: %s is a mainnet server\n", a->urls[i]);
      return false;
    }
  }
  return true;
}

/* A serialized transaction in lowercase hex, into a new buffer of
 * GZ_TX_MAX_BYTES. NULL (and a message) if it is not one. */
static uint8_t *decode_tx(const char *arg, size_t *len) {
  uint8_t txid[GZ_HASH_LEN];
  uint8_t *raw = malloc(GZ_TX_MAX_BYTES);
  if (raw == NULL) return NULL;
  if (!gz_hex_decode(arg, strlen(arg), raw, GZ_TX_MAX_BYTES, len) ||
      !gz_txid_from_raw(raw, *len, txid)) {
    fprintf(stderr, "gz-chain: that is not a serialized transaction in lowercase hex\n");
    free(raw);
    return NULL;
  }
  return raw;
}

static int cmd_package(app *a, const char *arg_parent, const char *arg_child) {
  size_t plen = 0, clen = 0;
  gz_package_result pr;
  uint8_t *parent = decode_tx(arg_parent, &plen);
  uint8_t *child = parent != NULL ? decode_tx(arg_child, &clen) : NULL;
  if (parent == NULL || child == NULL || !no_mainnet_server(a)) {
    free(parent);
    free(child);
    return 2;
  }
  gz_chain_result r = gz_chain_broadcast_package(&a->multi, parent, plen, child, clen, &pr);
  free(parent);
  free(child);
  if (r == GZ_CHAIN_INVALID_ARG) {
    fprintf(stderr, "gz-chain: a package is two different transactions, the parent first\n");
    return 2;
  }
  print_report(a);
  printf("verdict: %s\n", gz_chain_result_name(r));
  switch (r) {
    case GZ_CHAIN_OK:
      printf("package: taken by at least one server; parent ");
      print_hash(pr.parent.txid);
      printf(", child ");
      print_hash(pr.child.txid);
      printf("\nnote: taken is not relayed; check with `gz-chain tx` that both appear\n");
      return 0;
    case GZ_CHAIN_REJECTED:
      printf("package: refused%s%s; ", pr.reason[0] ? ": " : "", pr.reason);
      print_package_side("parent", &pr.parent);
      printf("; ");
      print_package_side("child", &pr.child);
      printf("\n");
      return 1;
    case GZ_CHAIN_UNSUPPORTED:
      printf("package: no server here has a package endpoint; nothing was sent as a package\n");
      return 1;
    case GZ_CHAIN_NOT_FOUND:
    case GZ_CHAIN_NEEDS_OTHER_SOURCE: /* not taken by anyone (D-chainwire-1) */
    case GZ_CHAIN_DISAGREE:
    case GZ_CHAIN_NO_QUORUM:
    case GZ_CHAIN_LAG:
    case GZ_CHAIN_UNREACHABLE:
    case GZ_CHAIN_MALFORMED:
    case GZ_CHAIN_TOO_LARGE:
    case GZ_CHAIN_BAD_PROOF:
    case GZ_CHAIN_WRONG_NETWORK:
    case GZ_CHAIN_INVALID_ARG:
    case GZ_CHAIN_NO_MEMORY: return 1;
  }
  return 1;
}

/* Plan S12 step 1: per server, is there a package endpoint? Each server on
 * its own; the body is not a package, so nothing is broadcast. */
static int cmd_probe(app *a) {
  size_t present = 0, told = 0;
  for (size_t i = 0; i < a->n; i++) {
    gz_package_probe pp;
    gz_chain_result r = gz_esplora_probe_package(&a->servers[i], &pp);
    printf("  %s\n    ", a->urls[i]);
    if (r == GZ_CHAIN_OK) {
      printf("present: HTTP %ld at %s", pp.server_status, pp.path);
      present++;
      told++;
    } else if (r == GZ_CHAIN_UNSUPPORTED) {
      printf("absent: HTTP %ld at every package path", pp.server_status);
      told++;
    } else {
      printf("cannot tell: %s (HTTP %ld at %s)", gz_chain_result_name(r), pp.server_status,
             pp.path);
    }
    if (pp.reason[0] != '\0') printf(": %s", pp.reason);
    printf("\n");
  }
  printf("package endpoint: %zu of %zu server(s); nothing was broadcast\n", present, a->n);
  return told == a->n ? 0 : 1;
}

static int cmd_broadcast(app *a, const char *arg) {
  uint8_t txid[GZ_HASH_LEN];
  size_t len = 0;
  gz_broadcast_result br;
  uint8_t *raw = malloc(GZ_TX_MAX_BYTES);
  if (raw == NULL) return 1;
  if (!gz_hex_decode(arg, strlen(arg), raw, GZ_TX_MAX_BYTES, &len) ||
      !gz_txid_from_raw(raw, len, txid)) {
    fprintf(stderr, "gz-chain: that is not a serialized transaction in lowercase hex\n");
    free(raw);
    return 2;
  }
  if (!no_mainnet_server(a)) {
    free(raw);
    return 2;
  }
  gz_chain_result r = gz_chain_broadcast(&a->multi, raw, len, &br);
  free(raw);
  print_report(a);
  printf("verdict: %s\n", gz_chain_result_name(r));
  if (r == GZ_CHAIN_OK) {
    printf("broadcast: %s, txid ", br.already_known ? "a server already had it"
                                                   : "taken by at least one server");
    print_hash(br.txid);
    printf("\nnote: taken is not relayed; check with `gz-chain tx` that it appears\n");
    return 0;
  }
  if (r == GZ_CHAIN_REJECTED) printf("broadcast: refused: %s\n", br.reason);
  return 1;
}

static bool electrum_key_ok(app *a, size_t i);

/* Opens the --electrum or --node source `i` and, for Electrum over TLS,
 * applies the key rule (D-chainwire-7) before any command: the key is asked
 * for every time, so a server whose key is not pinned is refused with the key
 * it showed, and one showing another key than the pin is refused. */
static int open_source(app *a, size_t i) {
  gz_source_spec *s = &a->specs[i];
  gz_source_options so;
  char why[300], home_btc[512];
  const char *roots[2];
  const char *home = getenv("HOME");
  size_t nr = 0;
  memset(&so, 0, sizeof so);
  so.proxy = a->proxy;
  /* where the node's cookie or password file may be (gz_source_check_credentials) */
  if (a->datadir) roots[nr++] = a->datadir;
  if (home && home[0] == '/' && (size_t)snprintf(home_btc, sizeof home_btc, "%s/.bitcoin", home) < sizeof home_btc)
    roots[nr++] = home_btc;
  so.cred_roots = roots;
  so.n_cred_roots = nr;
  if (a->operators[i] != NULL && s->operator_id[0] == '\0')
    snprintf(s->operator_id, sizeof s->operator_id, "%s", a->operators[i]);
  memset(&a->links[i], 0, sizeof a->links[i]);
  if (gz_source_open(s, a->network, &so, &a->links[i], &a->servers[i], why, sizeof why) != GZ_CHAIN_OK) {
    fprintf(stderr, "gz-chain: %s: %s\n", a->urls[i], why);
    return -1;
  }
  if (s->kind != GZ_SOURCE_ELECTRUM || !s->tls) return 0;
  if (!electrum_key_ok(a, i)) {
    gz_chain_destroy(&a->servers[i]);
    gz_source_close(&a->links[i]);
    return -1;
  }
  return 0;
}

/* The key rule for the opened Electrum source `i`: false (and why, printed) to refuse it. */
static bool electrum_key_ok(app *a, size_t i) {
  const gz_source_spec *s = &a->specs[i];
  gz_network seen = GZ_NET_INVALID;
  gz_chain_result r = gz_chain_identify_network(&a->servers[i], &seen);
  gz_electrum_state st;
  char hex[2 * GZ_HASH_LEN + 1];
  if (!gz_electrum_get_state(&a->servers[i], &st)) return true;
  /* in byte order, as pin= takes it (not reversed as a txid is shown) */
  for (size_t k = 0; k < GZ_HASH_LEN; k++) snprintf(hex + 2 * k, 3, "%02x", st.cert_seen[k]);
  if (st.cert_refused && st.cert_seen_known && s->pinned) {
    fprintf(stderr, "gz-chain: the Electrum server %s showed another key, %s: refused until you\n"
                    "          check it with its operator and give it as pin=\n", a->urls[i], hex);
    return false;
  }
  if (!s->pinned && st.cert_seen_known) {
    fprintf(stderr, "gz-chain: the Electrum server %s showed the key %s\n"
                    "          check it with its operator, then give it as pin=%s\n", a->urls[i], hex, hex);
    return false;
  }
  if (!s->pinned && r == GZ_CHAIN_OK) {
    fprintf(stderr, "gz-chain: the Electrum server %s showed no key to confirm: refused\n", a->urls[i]);
    return false;
  }
  return true;
}

int main(int argc, char **argv) {
  app a;
  const char *args[4];
  int n_args = 0;
  memset(&a, 0, sizeof a);
  a.network = GZ_NET_SIGNET;
  a.want_confirmations = 6;

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      usage(stdout);
      return 0;
    } else if (strcmp(argv[i], "--network") == 0) {
      if (++i >= argc || !gz_network_from_name(argv[i], &a.network)) {
        fprintf(stderr, "gz-chain: --network takes signet, testnet4, testnet or mainnet\n");
        return 2;
      }
    } else if (strcmp(argv[i], "--confirmations") == 0) {
      char *end = NULL;
      unsigned long v = ++i < argc ? strtoul(argv[i], &end, 10) : 0;
      if (i >= argc || end == NULL || *end != '\0' || v < 1 || v > GZ_CONFIRM_MAX_DEPTH) {
        fprintf(stderr, "gz-chain: --confirmations takes a number from 1 to %d\n",
                GZ_CONFIRM_MAX_DEPTH);
        return 2;
      }
      a.want_confirmations = (uint32_t)v;
    } else if (strcmp(argv[i], "--server") == 0) {
      if (++i >= argc) {
        fprintf(stderr, "gz-chain: --server takes an address\n");
        return 2;
      }
      if (a.n >= GZ_MULTI_MAX_SERVERS) {
        fprintf(stderr, "gz-chain: at most %d servers\n", GZ_MULTI_MAX_SERVERS);
        return 2;
      }
      a.urls[a.n++] = argv[i];
    } else if (strcmp(argv[i], "--electrum") == 0 || strcmp(argv[i], "--node") == 0) {
      gz_source_kind k = argv[i][2] == 'e' ? GZ_SOURCE_ELECTRUM : GZ_SOURCE_OWN_NODE;
      char why[200];
      if (++i >= argc) {
        fprintf(stderr, "gz-chain: %s takes its settings\n", argv[i - 1]);
        return 2;
      }
      if (a.n >= GZ_MULTI_MAX_SERVERS) {
        fprintf(stderr, "gz-chain: at most %d servers\n", GZ_MULTI_MAX_SERVERS);
        return 2;
      }
      if (!gz_source_parse(k, argv[i], &a.specs[a.n], why, sizeof why)) {
        fprintf(stderr, "gz-chain: %s: %s\n", argv[i - 1], why);
        return 2;
      }
      gz_source_address(&a.specs[a.n], a.addrs[a.n], sizeof a.addrs[a.n]);
      if (a.specs[a.n].operator_id[0] != '\0') a.operators[a.n] = a.specs[a.n].operator_id;
      a.urls[a.n] = a.addrs[a.n];
      a.n++;
    } else if (strcmp(argv[i], "--bitcoind-datadir") == 0) {
      if (++i >= argc || argv[i][0] != '/' || a.datadir != NULL) {
        fprintf(stderr, "gz-chain: --bitcoind-datadir takes an absolute folder, once\n");
        return 2;
      }
      a.datadir = argv[i];
    } else if (strcmp(argv[i], "--proxy") == 0) {
      if (++i >= argc || a.proxy != NULL || argv[i][0] == '\0' ||
          !gz_http_proxy_valid(argv[i])) {
        fprintf(stderr, "gz-chain: --proxy takes socks5h://HOST:PORT, once; no other scheme\n");
        return 2;
      }
      a.proxy = argv[i];
    } else if (strcmp(argv[i], "--operator") == 0) {
      if (++i >= argc || a.n == 0 || a.operators[a.n - 1] != NULL ||
          !gz_operator_name_valid(argv[i])) {
        fprintf(stderr, "gz-chain: --operator NAME follows a --server, once, and NAME is\n"
                        "          lowercase letters, digits, '.' and '-'\n");
        return 2;
      }
      a.operators[a.n - 1] = argv[i];
    } else if (strcmp(argv[i], "--probe") == 0) {
      a.probe = true;
#ifdef GZ_CHAIN_TOOL_TEST
    } else if (strcmp(argv[i], "--test-regtest") == 0) {
      gz_network_allow_regtest(true);
      a.network = GZ_NET_REGTEST;
#endif
    } else if (argv[i][0] == '-' && argv[i][1] == '-') {
      fprintf(stderr, "gz-chain: unknown option %s\n", argv[i]);
      return 2;
    } else if (n_args < 4) {
      args[n_args++] = argv[i];
    } else {
      usage(stderr);
      return 2;
    }
  }
  if (n_args == 0) {
    usage(stderr);
    return 2;
  }
  const char *cmd = args[0];
  int want = -1;
  if (strcmp(cmd, "tip") == 0 || strcmp(cmd, "fee") == 0) want = 1;
  if (strcmp(cmd, "tx") == 0 || strcmp(cmd, "script") == 0 || strcmp(cmd, "proof") == 0 ||
      strcmp(cmd, "broadcast") == 0)
    want = 2;
  if (strcmp(cmd, "outspend") == 0) want = 3;
  bool package = strcmp(cmd, "package") == 0;
  if (package) want = a.probe ? 1 : 3;
  if (want < 0 || n_args != want || (a.probe && !package)) {
    usage(stderr);
    return 2;
  }
  /* Decided before anything touches the network. The servers themselves are
   * checked as well, in cmd_broadcast and cmd_package. The probe sends no
   * transaction and is not refused. */
  if ((strcmp(cmd, "broadcast") == 0 || (package && !a.probe)) && a.network == GZ_NET_MAINNET) {
    fprintf(stderr, "gz-chain: refusing to broadcast on mainnet\n");
    return 2;
  }

  /* No public servers for regtest: default_servers would give signet's. */
  if (a.n == 0 && a.network == GZ_NET_REGTEST) {
    fprintf(stderr, "gz-chain: the local test chain needs --server\n");
    return 2;
  }
  if (a.n == 0) {
    const server_entry *d = default_servers(a.network);
    while (d[a.n].url != NULL && a.n < GZ_MULTI_MAX_SERVERS) {
      a.urls[a.n] = d[a.n].url;
      a.operators[a.n] = d[a.n].operator_id;
      a.n++;
    }
  }
  gz_http_curl_config hc = {NULL, a.proxy};
  if (!gz_http_curl_create(&a.http, &hc)) {
    fprintf(stderr, "gz-chain: cannot start the HTTPS client\n");
    return 1;
  }
  int rc = 1;
  size_t made = 0;
  for (; made < a.n; made++) {
    if (a.specs[made].kind != GZ_SOURCE_NONE) {
      if (open_source(&a, made) != 0) {
        rc = 2;
        goto out;
      }
      continue;
    }
    gz_esplora_config cfg;
    gz_esplora_config_default(&cfg);
    cfg.base_url = a.urls[made];
    cfg.operator_id = a.operators[made];
    if (gz_esplora_create(&cfg, &a.http, &a.servers[made]) != GZ_CHAIN_OK) {
      fprintf(stderr,
              "gz-chain: not a usable server address: %s\n"
              "          (https only; http only for localhost, 127.0.0.1 or [::1])\n",
              a.urls[made]);
      rc = 2;
      goto out;
    }
  }
  gz_multi_config mc;
  gz_multi_config_default(&mc, a.network);
  mc.max_outputs = MAX_OUTPUTS;
  mc.now_ms = a.http.now_ms;
  mc.clock_ctx = a.http.ctx;
  if (gz_multi_create(&mc, a.servers, a.n, &a.multi) != GZ_CHAIN_OK) {
    fprintf(stderr, "gz-chain: the same server or the same host was given more than once;\n"
                    "          a server cannot be compared with itself\n");
    rc = 2;
    goto out;
  }
  size_t operators = gz_multi_operator_count(&a.multi);
  printf("network: %s, %zu server(s) of %zu operator(s)\n", gz_network_name(a.network), a.n,
         operators);
  if (operators < 2)
    printf("warning: fewer than two operators; nothing can be compared and no answer will be "
           "confirmed\n");

  if (strcmp(cmd, "tip") == 0) rc = cmd_tip(&a);
  else if (strcmp(cmd, "tx") == 0) rc = cmd_tx(&a, args[1]);
  else if (strcmp(cmd, "script") == 0) rc = cmd_script(&a, args[1]);
  else if (strcmp(cmd, "outspend") == 0) rc = cmd_outspend(&a, args[1], args[2]);
  else if (strcmp(cmd, "proof") == 0) rc = cmd_proof(&a, args[1]);
  else if (strcmp(cmd, "fee") == 0) rc = cmd_fee(&a);
  else if (package && a.probe) rc = cmd_probe(&a);
  else if (package) rc = cmd_package(&a, args[1], args[2]);
  else rc = cmd_broadcast(&a, args[1]);

out:
  gz_chain_destroy(&a.multi);
  for (size_t i = 0; i < made; i++) {
    gz_chain_destroy(&a.servers[i]);
    gz_source_close(&a.links[i]);
  }
  gz_http_curl_destroy(&a.http);
  return rc;
}
