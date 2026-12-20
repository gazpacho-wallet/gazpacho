# Runbook: setting up a host for the signet runs

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 2, 2026-12-19. Companion to `docs/runbooks/slice-1.5-signet.md` (the run itself). This page says what a machine needs before a signet run can start on it, where each thing lives, and what happens when the machine goes away mid-run. Nothing here moves a coin. The run's own rules (0.1 sat/vB, `--standing-approval`, the coin paid once, resume from `state.json`) are unchanged.

The examples use placeholders: `NODE_DATADIR` (the signet node's data folder), `RUN_AREA` (the folder the runs go in), `SECRETS` (the private folder that holds the paying wallet's phrase file), `CONFIG` (the host config file). Pick real folders on the host; never commit them.

## 1. What the old build server assumed

The old server is gone, and with it its node, its run folders and its copy of the phrase file. The tools did not hard-code its folders (the address check, `tools/check-no-addresses.py`, keeps server paths out of the repository), but the runs depended on these facts about it, each given by hand at every run:

| What | On the old server | Now |
|---|---|---|
| The run area (every `--out`, and `.chain-tip.json` beside them) | a folder the coordinator named for each set | `run_area` in the host config; `--out NAME` goes in it (section 3) |
| The signet node | a service with its own data folder on that server; its RPC port and cookie path passed by hand (`--node-rpc`, `--node-cookie`) | `node_datadir` in the host config: the port and cookie are read from its `bitcoin.conf` (section 2) |
| Our own mempool-electrs (`--own-esplora http://localhost:3003`, `docs/CHAIN-SERVERS.md`) | built and run beside the node | **not on this host**; `own_esplora` stays empty until one is set up again |
| The paying wallet's phrase file (`--in WALLET_1_PHRASE_FILE` in `--fund-cmd`) | a private folder on the server | `phrase_file` in the host config, used as `{phrase_file}` in `--fund-cmd`; placed by the owner (section 4) |
| The funds record (`FUNDS.md`: balances, the next unused change and receive indexes) | on the server, with a copy on the owner's PC | restored from the owner's copy before any coin moves (section 4.3) |
| Read and push servers | mempool.space and blockstream.info (driver, programs, `gz-chain`, `gz-wallet-tx`, `signet_check.py`, `slice1_signet.py`) | unchanged by default; `servers` in the host config replaces the list for the driver, the programs and `gz-chain` it starts, the funding command (through `{servers}`) and the two signet tests; who reads and broadcasts where: section 3.1 |
| Packages (`--kickoff package`, S12) | mempool.space's `/v1/txs/package` and our own electrs | mempool.space only until our electrs returns; our node takes single transactions (`sendrawtransaction`) only |
| The fee check before coins move | mempool.space's signet fee page, by hand | the same, plus the node's own view: `signet_host.py check` shows its relay floor, and `bitcoin-cli estimatesmartfee` is read-only |
| The machine's interruptions | a daily restart at about 03:30 UTC, planned around (runbook 3) | an Amazon spot machine: it can be stopped at any time, with two minutes' notice (section 5) |
| The ports the hosts listen on | 20000 to 29999, minus the kernel's outgoing range, read at each lobby | unchanged (read live; `signet_host.py check` shows the range) |
| The test passphrase file of the run's wallets | made per run in the system's temporary folder (`gzp_harness.passphrase_file`) | unchanged: made again at each start, so a restart needs nothing kept |

## 2. The node

- **Bitcoin Core 29.2 or later**, `signet=1`, `txindex=1`, `server=1`, RPC on this machine only (`rpcbind=127.0.0.1`, `rpcallowip=127.0.0.1` in its `[signet]` section), `minrelaytxfee=0.000001` (0.1 sat/vB, the runs' rate), cookie authentication (no `rpcpassword`). No wallet is loaded into it, ever: the runs' wallets are Gazpacho's, and the driver's node source never calls a wallet method.
- Run as a system service that starts at boot, as its own user, its data folder on a disk that survives the machine being stopped (section 5).
- **The run user reads the cookie, and nothing else of the node.** On this build server the jobs' containers see the node's data folder read-only; that is enough: the cookie file is read at each call and never copied or printed. Nothing in these tools stops, restarts or reconfigures the node.
- What the tools ask it (`tools/signet-milestones.py` `NODE_METHODS`): `getblockchaininfo`, `getblockhash`, `getindexinfo`, `getblockcount`, `getrawtransaction`, `getblockheader`, `scantxoutset`, and `sendrawtransaction` for a run's own broadcasts; anything else is refused before it is sent. `signet_host.py check` asks only `getblockchaininfo`, `getblockhash`, `getindexinfo`, `getnetworkinfo` and `getmempoolinfo`.
- **It must be the default signet.** The driver asks its chain and its block 0 (`getblockhash 0`, which must be `00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6`) before anything else, and stops the run otherwise; a `bitcoin.conf` naming a `signetchallenge` (a custom signet) is refused by the host config.
- The node is one more source for the driver, never one of the two independent operators: the programs still read only the public servers (runbook 6).

## 3. The host config

One file of `key = value` lines, named by `--host-config FILE` or the variable `GZ_SIGNET_HOST_CONF`; each key can be overridden by its own variable, and a driver flag overrides both. Paths are absolute. Unknown keys, relative paths, an RPC off this machine and a `bitcoin.conf` for another chain or a custom signet are refused. A top-level `rpcport` in the node's `bitcoin.conf` is ignored, as Bitcoin Core ignores it on signet: only `[signet] rpcport` counts. With nothing set, every tool behaves as before.

```
# CONFIG (keep it with the run area, not in a clone)
node_datadir = NODE_DATADIR          # node_rpc and node_cookie are read from its bitcoin.conf
run_area     = RUN_AREA              # a bare --out NAME goes here
phrase_file  = SECRETS/wallet1.phrase  # placed by the owner; only its path is used
# own_esplora = http://localhost:3003   # once our mempool-electrs runs again
# servers = https://mempool.space/signet/api, https://blockstream.info/signet/api
```

| Key | Variable | Used by |
|---|---|---|
| `node_datadir`, `node_conf` | `GZ_SIGNET_NODE_DATADIR`, `GZ_SIGNET_NODE_CONF` | the node's RPC port (`[signet] rpcport`, else 38332) and cookie (`rpccookiefile`, else `signet/.cookie`) |
| `node_rpc`, `node_cookie` | `GZ_SIGNET_NODE_RPC`, `GZ_SIGNET_NODE_COOKIE` | the driver's `--node-rpc`, `--node-cookie` |
| `run_area` | `GZ_SIGNET_RUN_AREA` | the driver's `--out NAME` |
| `phrase_file` | `GZ_SIGNET_PHRASE_FILE` | `{phrase_file}` in the driver's `--fund-cmd` |
| `own_esplora` | `GZ_SIGNET_OWN_ESPLORA` | the driver's `--own-esplora` |
| `servers` | `GZ_SIGNET_SERVERS` | the driver's `--server` list, and through it the programs, `gz-chain` and `{servers}` in `--fund-cmd`; the first is `signet_check.py`'s server, all of them `slice1_signet.py`'s |

The driver applies the config on signet only; a regtest run (the dry run) refuses `--host-config`, `{phrase_file}` and `{servers}`, so no test can reach this host's node or wallet.

**Every server must prove it is on signet.** Before the driver asks a server anything else or sends it anything, it asks for block 0 (`/block-height/0`) and requires signet's (above); a server that gives another (a mainnet URL in `servers`, for example) stops the run at its start, and one that does not answer then is checked at its first use. The programs, `gz-chain` and `gz-wallet-tx` make the same check themselves (`ports/chain/multi.c`).

### 3.1 Who reads from, and broadcasts to, which servers

"The run's servers" are the driver's list: `--server`, else `servers` from the host config, else mempool.space and blockstream.info; with `own_esplora` (or `--own-esplora`) our own server is put first.

| Who | Reads from | Broadcasts to | `servers` reaches it |
|---|---|---|---|
| The driver (`signet-milestones.py`): tips, coin waits, statuses | the run's servers, our own server, and the node | every one of them: each server's `POST /tx` and the node's `sendrawtransaction` (the run's own transactions only) | yes |
| The programs it starts (`gazpacho-test`) | the run's servers that answered at the last check (`--chain-url`); never the node | the same servers | yes |
| `gz-chain` it starts (S12, `--kickoff package`) | the same as the programs (`--server`) | the same; packages (`/v1/txs/package`) only where a server takes them (today mempool.space, and our own server when it runs) | yes |
| The funding command (`gz-wallet-tx fund`, which spends wallet 1) | the run's public servers when `--fund-cmd` names `{servers}` (our own server left out: the paying tool's quorum is two public operators), else its own two built-in ones | the same servers: its payment is the only broadcast that spends wallet 1 | yes, through `{servers}`; the driver refuses a `--fund-cmd` that does not pass on servers other than the default pair (neither `{servers}` nor its own `--server`) |
| `gz-wallet-tx plan` run by hand (4.3) | its own two built-in servers, unless given `--server` | nothing | no: give it the same `--server URL --operator NAME` pairs by hand |
| `signet_check.py` | the first of `servers` (else mempool.space), and a mainnet server it must refuse | nothing | yes |
| `slice1_signet.py` | all of `servers` | the same (its own funding) | yes |
| `signet_host.py check` | the node, our own server and the run's servers: block 0 and tip only | nothing | yes |
| The node | its own peers | its peers, for what the driver sends it | no (Bitcoin Core's own network) | The run's `WALKTHROUGH.md` names which settings came from the config and from where (file, variable, derived), never a path or a port: a run's folder is its public proof.

**Check the host** (reads only; exits 1 on a failure):

```
python3 -I tools/signet_host.py check --config CONFIG
```

It shows each setting and its source, then: the node is on signet (its block 0 included), synced, its transaction index synced, relaying 0.1 sat/vB; each server (our own and the public ones) gives signet's block 0, and its tip is within two blocks of the node's (with no node, the servers' tips within two blocks of each other); the run area is this user's, closed to others' writes, outside any git work tree, with room; the phrase file (if set) is in place and private (section 4); the kernel's outgoing port range. `--no-net` leaves the servers out (the driver still checks them at its start).

The funding command of runbook 4 becomes:

```
python3 -I tools/signet-milestones.py --chain signet --standing-approval --host-config CONFIG \
  --program build-rel/program/gazpacho-test --chain-tool build-rel/ports/chain/gz-chain \
  --milestone s1 --kickoff package --out s1a \
  --fund-cmd 'build-rel/tools/gz-wallet-tx/gz-wallet-tx fund --network signet {servers} --in {phrase_file} --to-address {address} --amount {sat} --change-index {change} --feerate 100' \
  --change-index N
```

`{servers}` becomes `--server URL --operator NAME` for each of the run's public servers, so the payment reads wallet 1's coins from, and is broadcast to, the same servers as the run (section 3.1). `{phrase_file}` and `{change}` are checked before the funding request is recorded: a failed check records nothing, asks for nothing and pays nothing, and the same command runs again once it is fixed.

## 4. The phrase file, FUNDS.md and the run wallets

### 4.1 Where the phrase file goes

- In its own folder (`SECRETS`), mode 700, owned by the run user, **outside the run area** (whose folders are published as the run's proof) and **outside any clone** (it is never committed). The file itself mode 600 (or 400). The driver refuses a `{phrase_file}` that is missing, a symbolic link, not a regular file, another user's, open to the group or others, inside the run area or inside a git work tree, or in a folder that is another user's or open to the group or others (not 700); it checks this at its start, before it writes anything, and again just before the funding request is recorded (so a failed check never leaves a run waiting for a coin nobody was asked to pay).
- **Only its path is used.** The driver and `signet_host.py` never open it; `gz-wallet-tx` reads it, never prints the phrase or a key, and refuses mainnet.
- **Build jobs never see it.** The phrase file is not mounted into the jobs' containers and no job is given it; a job that needs a coin moved writes the command for the coordinator. It is never sent through GitHub (no issue, pull request, Actions secret or artifact), a chat, or an image or snapshot of the machine shared with anyone.

### 4.2 How it gets there, and its backup

- **The owner's PC holds the master copy** (the wallet was made there). The owner copies the file to the host over an encrypted connection (for example `scp` over SSH, by the owner's own key), straight into `SECRETS`, and sets the modes. The host keeps a working copy only.
- **Backed up to the owner's PC, by the owner, pulling.** The server holds no login to the PC, so nothing on it can push anywhere. What the owner pulls after each run set: `FUNDS.md` (4.3) and, while coins sit in them, each run's `PRIVATE/` (4.4). The phrase file itself needs no backup from the server: the PC's copy is the master. If the host's copy changes (it must not), the owner replaces it from the PC.
- **When the host goes for good:** the owner deletes `SECRETS` (and checks that no snapshot of the disk remains), after the last run's coins are back in wallet 1.

### 4.3 FUNDS.md

Kept beside the run area (not inside a run's `--out`), restored from the owner's copy before the first coin moves on a new host. Before any coin is paid, check its last entries against the chain: the paying wallet's balance and its next unused change and receive indexes (runbook 4, step 4). `gz-wallet-tx plan --network signet --in {the phrase file} ... --scan N` reads the wallet's coins without paying. If the record cannot be restored, stop: the coordinator asks the owner (section 7).

### 4.4 The run wallets (`PRIVATE/`)

Each run's host and member wallets live in its `--out`'s `PRIVATE/` (mode 700), protected only by the test passphrase in the public repository (runbook 1). From the coin's payment until the sweep back to wallet 1, a host wallet holds signet coins, so `PRIVATE/` must outlive the machine: keep the run area on the persistent disk (section 5) and let the owner pull a copy of each `PRIVATE/` to the PC after each run's coin is paid, and again after its sweeps. Delete `PRIVATE/` only as runbook 7 says.

## 5. A spot machine: interruptions and resume

Amazon may stop a spot machine at any time, with a notice two minutes before. Unlike the old daily restart, it cannot be planned around.

**Set up so nothing is lost:**

- The node's data folder, the run area, `FUNDS.md`, `SECRETS` and the build tree on one **persistent disk** (an EBS volume that survives the machine: not the instance store, and not deleted when the instance ends). The machine's interruption behaviour set to **stop** (not terminate) where the spot request allows it; if it is terminated anyway, the volume is attached to the next machine and section 2 to 4 are checked again (`signet_host.py check`).
- The node a boot-time service; the drivers are not (a run is resumed by a person, below).

**What an interruption does to a run:**

- The drivers receive SIGTERM (or nothing, if the machine just goes). A driver that gets SIGTERM stops every program it started and records the stop; one that gets nothing leaves its `state.json` as of its last finished step. Either way, every recorded step is on disk.
- **Chain-only steps resume** (the coin wait, the root kickoff, the wait for L − 1, the non-final check, the sweeps, the burial, the ledger, the host's recovery program): after the machine is back, run `signet_host.py check` (the node may still be catching up: wait until it passes), then run **the same command on the same `--out`** (runbook 5). A coin is never paid twice: a request recorded without its end stops the driver in doubt until the paying wallet is checked (runbook 5).
- **Live steps do not resume** (the lobby, the round, the burial wait, S5's verdicts): runbook 6, "A step with live parties was interrupted". Before the funding was broadcast, no coin is committed: recover the host's coin and start again in a new `--out`. After it, recover the factory by its timeouts (runbook 7) and record the run as failed.
- **Timelocks keep running while the machine is down.** Nothing here is lost by being late: the host's timeout spends pay the host and stay valid after L, and members are owed nothing in Slice 1.5. A non-final check (L − 1) that the tip has already passed is failed, never sent early (runbook 10.7); a missed check is a run to report, not a risk to coins.
- The public servers and our node are read again from the start; the tip file (`.chain-tip.json`) is refreshed by the first driver.

**Planning:** start a set when the live parts are short, and expect to resume chain-only steps by hand. A watcher of the interruption notice (the instance metadata's `spot/instance-action`) that sends SIGTERM to the drivers in the two minutes is a blank to fill (section 7); without it, the drivers stop without cleanup, which costs nothing recorded.

## 6. Before the first run on a new host

1. The node synced, `signet_host.py check` passes (the phrase file shown in place).
2. `FUNDS.md` restored and checked against the chain (4.3).
3. The build of runbook 4, step 1; the dry run passes (runbook 4, step 2: regtest, needs `bitcoind` in `GZ_BITCOIN_BIN`, never this host's node).
4. The rest of runbook 4.

## 7. Decisions (labelled for the register; the coordinator adds the rows)

- `[OPTIONS] D-signetprep-1 How the host's settings are given` — the old runs passed the node's port, the cookie path and each `--out` by hand — options: flags only, as before / environment only / a file with each key overridable by a variable, flags winning — **the file and variables, flags winning**: one place per host, nothing in the repository, today's behaviour when nothing is set — revisit if the coordinator wants one form only.
- `[DEVIATION] D-signetprep-2 The node's RPC is derived from its data folder` — before: the coordinator gave the port and cookie — options: give both by hand / read `bitcoin.conf` — **read it** (`[signet]` over the top lines, `rpcport` from `[signet]` only, as Core does; Core's 38332 and `signet/.cookie` otherwise); a conf for another chain or a custom signet is refused; the driver still checks the node's chain at its start — revisit if the node's RPC moves off this machine (refused today).
- `[CRITICAL] D-signetprep-3 The phrase file's place is checked, the file never opened` — the old runbook only said "the phrase file is read by the tool" — options: trust the operator / check place and permissions before the command runs — **check, and refuse** (missing, a symbolic link, not private, its folder not 700, inside the run area or a clone), at the driver's start and again before the funding request is recorded; no tool here reads it — revisit if the wallet tool gains its own check.
- `[OPTIONS] D-signetprep-4 Backups go to the owner's PC by the owner's pull` — options: the server pushes to the PC / a cloud bucket / the owner pulls — **the owner pulls**: the server holds no credential to anything of the owner's; the PC's phrase file is the master — revisit if the owner wants an automatic copy.
- `[UNCLEAR] D-signetprep-5 Coins the old server's run wallets held` — **settled (coordinator, 2026-12-19):** every run wallet was swept back to wallet 1 before the old server went, and wallet 1 was confirmed on this host's node on 2026-12-19 at 10,767,901 sat in 58 coins. No coins were in the lost run folders; nothing blocks a new run on this account.
- `[UNCLEAR] D-signetprep-6 Our own mempool-electrs` — not on the new host; packages go to mempool.space alone — revisit when the owner wants it rebuilt (`docs/CHAIN-SERVERS.md`).
- `[OPTIONS] D-signetprep-7 Spot interruption` — options: a watcher that stops the drivers on the notice / nothing (a stop costs nothing recorded) — **nothing for now** (a blank to fill) — revisit after the first interrupted run.
- `[DEVIATION] D-signetprep-8 The funding command takes the run's servers` — before: `gz-wallet-tx` always used its two built-in servers, whatever the run used — options: a `{servers}` field / the operator writes `--server` into `--fund-cmd` / refuse configs with other servers — **`{servers}`** (the run's public servers, our own left out), and the driver refuses a `--fund-cmd` that passes on neither `{servers}` nor its own `--server` when the run's servers are not the default pair — revisit if the paying tool reads the host config itself.
- `[DEVIATION] D-signetprep-9 Every source proves signet by block 0` — before: the node's chain name and the servers' tips only — options: chain name / tip near the node's / block 0 — **block 0** of the default signet, from each server before its first use and from the node before anything else (a mainnet server or a custom signet stops the run; `signet_host.py check` fails it) — revisit if a run ever needs another signet.
