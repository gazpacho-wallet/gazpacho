# Public chain servers

Gazpacho reads the chain through public servers unless the user points it at their own. This note records which servers were found to answer, and how they are used. Checked from the project's build server on 2026-11-11.

On 2026-11-11 the project ran no Bitcoin node of its own (owner's decision). Development and the first vertical slice use the public servers below, on signet. Since then the build server runs a signet node (Bitcoin Core) for the project's test runs, and our own signet server sits on it (below, "Our own signet server"). Neither is a default for users.

## Servers that answered

### Electrum protocol, over an encrypted connection

| Network | Server | Software reported | Tip height seen |
|---|---|---|---|
| Signet | `mempool.space:60602` | mempool-electrs, protocol 1.4 | 330437 |
| Testnet4 | `mempool.space:40002` | mempool-electrs, protocol 1.4 | 160702 |
| Testnet3 | `electrum.blockstream.info:60002` | electrs-esplora, protocol 1.4 | 5345037 |
| Mainnet | `electrum.blockstream.info:50002` | electrs-esplora, protocol 1.4 | 975473 |

### HTTP block-explorer interface (Esplora style)

| Network | Base address | Tip height seen |
|---|---|---|
| Signet | `https://mempool.space/signet/api` | 330437 |
| Signet | `https://blockstream.info/signet/api` | 330437 |
| Testnet4 | `https://mempool.space/testnet4/api` | 160702 |
| Testnet4 | `https://blockstream.info/testnet4/api` | 160708 (found later, see below) |
| Testnet3 | `https://blockstream.info/testnet/api` | 5345034 |
| Mutinynet (a separate signet) | `https://mutinynet.com/api` | 3582251 |
| Mainnet | `https://mempool.space/api` | 975473 |
| Mainnet | `https://blockstream.info/api` | 975473 |

### Tried and did not answer

`mempool.space:50002`, `blockstream.info:993`, `signet-electrumx.wakiyamap.dev:50002`. These were guesses at addresses and may simply be wrong; they are listed so they are not tried again without checking. `electrum.emzy.de:50002` is that host's mainnet port; on signet it answers on 53002 (below).

### Found later by the chain port's work

Checked from the build server on 2026-11-11 (`docs/notes/chain-port.md` section 11, on branch `chain-esplora`):

- **Testnet4, HTTP:** `https://blockstream.info/testnet4/api` answered with the same tip as mempool.space. That is a second independent operator.
- **Signet, Electrum protocol:** `electrum.emzy.de:53002` (ElectrumX) answered with the same tip as `mempool.space:60602`. That is a second independent operator.
- **Testnet4, Electrum protocol:** several community Fulcrum and ElectrumX servers answered, among them `blackie.c3-soft.com:57010`, `fulcrum.theuplink.net:60002`, `bitcoin.stagemole.eu:5010`, `testnet4.qtornado.com:51012` and `testnet.aranguren.org:52002`. Certificates were not checked.

### Package relay (one parent, one child)

Exits of trees built at a very low or zero fee rate need the parent and its fee child sent as one package. Checked on 2026-11-14 without sending anything (`notes/chain-port.md` section 19):

| Network | Server | Package endpoint |
|---|---|---|
| Signet | `https://mempool.space/signet/api` | `POST /v1/txs/package` exists |
| Signet | `https://blockstream.info/signet/api` | none |
| Testnet4 | `https://mempool.space/testnet4/api` | `POST /v1/txs/package` exists |
| Testnet4 | `https://blockstream.info/testnet4/api` | none |

So one public operator per network can take a package, and none has been seen to accept one. A node of our own (Bitcoin Core 29.2 or later: CVE-2025-62861: mempool corruption on reorg, and our exits rely on sibling eviction) is needed before exits can be relied on.

## Our own signet server (test infrastructure only)

Since 2026-12-13 the build server can run its own signet Esplora server, so that a project test run can send packages to a server we control. It is **not a default** and never will be for users (they do not have it): `DEFAULT_SIGNET` in gz-chain and the programs' defaults stay public-only. It is opt-in for project test runs.

| | |
|---|---|
| Software | mempool-electrs `v3.3.0` (github.com/mempool/electrs, commit `141215c349d5cfbabf8f2b925f3dcea59fed0510`), built from the tag signed by wiz (RSA key `913C 5FF1 F579 B66C A103 78DB A394 E332 255A 6173`, checked with `git verify-tag`), `cargo build --locked --release` |
| Behind it | the build server's signet node (Bitcoin Core 29.2 or later), over RPC only (`--jsonrpc-import`), as its own RPC user, whitelisted for the calls electrs makes |
| URL | `http://localhost:3003` (plain http is accepted for a loopback name only); listens on this machine only, as does its Electrum port |
| Operator | `this-machine` (the name every loopback server gets, `ports/chain/chain.c`) |
| Package endpoint | `POST /txs/package` (electrs calls the node's `submitpackage`; up to 25 transactions); the chain port tries this path first |
| Not served | `/v1/fees/recommended` (the mempool minimum): 404, which the chain port reads as unsupported, as on Blockstream |

How it is used:

- **It is one operator together with the node.** It reads the same node as the signet driver's `--node-rpc`, so the two never count as two operators. Every answer that matters still needs a public server (mempool.space or Blockstream) to agree: our server adds a third view and a package endpoint we control, and does not replace an independent operator.
- **Signet driver:** `tools/signet-milestones.py --own-esplora http://localhost:3003` puts it first in the driver's server list, as operator `this-machine`, with both public servers after it. That one list feeds the driver's own reads, the programs (`--chain-url`/`--chain-operator`, 3 of the 4 allowed), `tools/chain-ledger.py`, and every gz-chain call (S12's probe and packages, `--kickoff package`). gz-chain sends a package to every server listed and succeeds when one takes it, so ours gets it first. While our server answers, every program start, gz-chain call and ledger gets it with both public servers; if it is silent they go on with the two public servers alone, and if a public server is silent they wait: our server plus one public server is one independent operator, never two (the ledger included). The driver refuses the flag on regtest, and refuses any URL that is not http(s) to a loopback name with a port, or that carries a user or password.
- **By hand:** a `--server` list replaces gz-chain's built-in list, so name all three: `gz-chain --server http://localhost:3003 --operator this-machine --server https://mempool.space/signet/api --operator mempool.space --server https://blockstream.info/signet/api --operator blockstream.info package --probe`. For the program: `--chain-url http://localhost:3003 --chain-operator this-machine` plus the two public servers.
- **Package table:** with it, signet has a package endpoint run by us (`POST /txs/package`) besides mempool.space's (`POST /v1/txs/package`).
- Unconfirmed packages our node took may be missing from Blockstream's mempool until they are mined, so comparisons of unconfirmed state can disagree for a while; confirmed answers are compared as before.

## What this gives us

- **Signet has two independent operators** on the HTTP interface (mempool.space and Blockstream) and two on the Electrum protocol (mempool.space and emzy.de). Both HTTP servers reported the same tip. That is enough to compare answers, which the design requires on signet.
- **Testnet4** has two independent operators on HTTP (mempool.space and Blockstream) and several on the Electrum protocol, so answers can be compared there too.
- **Mainnet** has two operators on HTTP and one found on Electrum. Mainnet stays switched off in releases regardless.

## How Gazpacho uses them

- The chain port has one interface and several backends. The **HTTP backend comes first**, because two independent signet operators answer on it and it needs only an HTTPS client. The **Electrum backend** follows; it can subscribe to a script and be told when it is spent, which suits watching.
- Every answer that matters is asked of at least two servers run by different operators. The default lists name each server's operator explicitly, so the count does not rest on guessing from host names. A disagreement is reported to the user and treated as "not confirmed".
- A server cannot be made to hand over anything secret: Gazpacho sends it only scripts to watch and transactions to broadcast. It does learn which scripts a user watches, and from which network address.
- These are other people's free services. Gazpacho keeps its request rate low (at least 250 ms between requests to one server) and backs off on errors. It does not cache answers yet. What the operators publish about terms and limits is summarised in `notes/chain-port.md`, section 10; neither publishes a number.
- Anyone can replace the list with their own server or their own Bitcoin node. Hosts should.
- **Choosing the sources** (D-chainwire-4 to -9, tentative): each source is an Esplora server (`https://...`), an Electrum server (`HOST:PORT`, over TLS unless `tls=off`, which is allowed to this machine only; `pin=` the key's SHA-256) or your own node (`HOST:PORT` with `cookie=/PATH`, or `user=NAME,password-file=/PATH`). The same text is taken by the program (`--chain-url`, `--chain-electrum`, `--chain-node`, or Settings > Chain sources, stored in the data folder), by the local API (`spec/local-api.md` 20.3.1) and by `gz-chain` (`--server`, `--electrum`, `--node`). A password is never typed there: only a file closed to other users holds it. An Electrum server's key is always asked for: it is shown at first contact and a changed key is refused until it is confirmed again. Two sources of different operators are compared; sources you set in Settings all count as one operator, you, so they are saved only with the limit accepted ("One source: it can hide a transaction from you, or delay one, and the app cannot compare"), and two sources at one host never count as two. Every change there asks for your password and shows every host again. Electrum servers and nodes are refused on mainnet.
- **When one source stops answering** (D-chainwire-3, tentative): the app never drops it by itself. Until it is back, nothing is believed on the other's word alone, except what your own node proves by itself (a block, a confirmation, a spend it has seen; its tip too, which can only be behind, never ahead of the real chain, and the exit's clock floor bounds that), and except the wallet's own coin scan, which reads one Esplora server when you have no node (the single-server scan gap, docs/SLICES.md; the balance it shows is not compared). An Electrum or Esplora server alone is believed for nothing, with one exception that only protects you: when one source alone shows your channel's old state being published (a breach), the wallet checks that transaction's signature itself and, if it is real, sends the penalty at once, whatever the other source says. Nothing else happens on one source's word: your channel is not marked closed, payments go on, a cooperative close is not refused, no exit starts (fix round 3, D-chainwire-17). The app says "one chain source is unreachable: waiting"; you may accept the other alone, with your password. The acceptance names that source and the one that is away: it ends by itself when the absent one is back, when the accepted one stops answering or shows another key, or when any other source would be the one answering alone; then you are asked again. A transaction already signed to protect your funds is still sent through whichever source answers. A source that does not answer at the start no longer stops the program: it starts waiting, and a host opens no lobby until a tip stands. Sources that answer at the start and contradict each other do stop it (`cannot read the chain tip: servers-disagree`): nothing starts until they agree or you give other sources on the command line.
- **Your node's cookie or password file** (D-chainwire-12): it is read only from your Bitcoin Core data folder (`--bitcoind-datadir DIR`, which `gz-chain` takes too), `~/.bitcoin`, or `chain-credentials` in the app's data folder; it must be your own regular file, not a link, closed to others (`chmod 600`), and in the right form (a cookie is `__cookie__:` and 64 hex digits; a password file is one line). Anything else is refused without showing what is in it. A node on another machine is set on the command line only, with `remote=yes` and `tls=on`: the credentials never go to another machine over plain HTTP.

## Limits of running without our own node

- **No private test chain.** Regtest scenarios (controlled blocks, deliberate reorganisations, old-state publication on demand) need a node we control. Until one is installed, those behaviours are tested in the simulator's pretend chain only, and on signet at signet's pace of about one block every ten minutes.
- **Signet coins** for the host's funding have to come from a faucet or from the owner.
- **Availability** is not ours to guarantee. One server of our own is planned around launch.

## To do

1. Done: a second independent testnet4 operator and a second signet Electrum operator were found (above).
2. Read the operators' terms and rate limits. Done as far as they are published: `notes/chain-port.md` section 10.
3. Decide the default list for release, per network.
