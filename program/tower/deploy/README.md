# Running a Gazpacho tower

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

The tower (`spec/watchtower.md`) holds members' encrypted, pre-signed penalties and broadcasts them when a revoked state appears. It holds no key of anyone's coins. This folder packages it as a systemd template unit, one instance per network (`docs/design-2026-12/TOWER-BUILD.md` TB-P5, decisions register row 176).

**The listener** (TB-P3): `listen` in the configuration, BOLT 8 with the tower's key (`tower.pub` in the state folder; members pin it as `<key>@<address>:<port>`), the message type 47999 of `spec/watchtower.md` 3.4, and the limits per address and per connection. Open its port in the firewall; the node's RPC port stays closed. The test build (`gazpacho-tower-test`) also takes requests from a spool folder. **Deploying the public tower (TB-P6) waits for the coordinator's go.**

## Files

| File | Where it goes |
|---|---|
| `gazpacho-tower@.service` | `/etc/systemd/system/` |
| `signet.conf.example`, `testnet4.conf.example`, `regtest.conf.example` | `/etc/gazpacho-tower/<network>.conf`, edited |
| the `gazpacho-tower` binary (the release build, not `gazpacho-tower-test`) | `/usr/local/bin/` |

## Setting up an instance

1. Create the user: `useradd --system --no-create-home --shell /usr/sbin/nologin gazpacho-tower`.
2. Run a Bitcoin Core node for the network (signet, testnet4 or regtest), on a machine whose uptime is not tied to any host's (`watchtower.md` 4.1). The tower reads every block, so the node needs no `-txindex`.
3. Let the `gazpacho-tower` user read the node's cookie file, for example through the node's group, and name it in `rpc_cookie`. The tower refuses `rpc_user` and `rpc_password`: no secret goes in its configuration, on its command line or in its environment.
4. Copy the example for the network to `/etc/gazpacho-tower/<network>.conf` and check it: `gazpacho-tower --config /etc/gazpacho-tower/signet.conf --check` (as the `gazpacho-tower` user; the program refuses to run as root).
5. `systemctl enable --now gazpacho-tower@signet`. Instances for other networks run beside it, each with its own configuration and its own state folder (`StateDirectory=gazpacho-tower/%i`).

## What it refuses

- **Mainnet**, in the configuration and at the node: a configuration naming `main`, or a node whose chain is not the configured network, stops the program with exit status 2, and the unit does not restart it.
- **Root.**
- **A store without its key, or a key without its store** (WTB-26). The tower's static key is created once, in its state folder (`tower.key`, mode 0600), together with an empty store, and the store records the key's hash. Every member's backup locators include that key, so a new key would orphan every backup blob the tower holds: the program never writes a new key beside an existing store.

## The key file

- **Back it up offline once**, after the first start: copy `tower.key` from the instance's state folder to offline media. Never print it, paste it or send it anywhere.
- Restoring a tower means restoring the key file and the store (`tower.log`) together.
- The public key, which members pin as `pubkey@host:port`, is in `tower.pub` beside it and in the log's `tower key` line.

## A damaged store

If the program's log shows `WARNING: the store had N damaged entries`, part of `tower.log` failed its checks, for example after a disk error or a partial restore. The program skipped only the damaged entries and read every checked entry after them, and it keeps watching. It does not compact the log while the damage is there, so the file stays as found. Copy it aside for inspection; the tower keeps working with the log as it is.

## Terms

The examples carry the public tower's signet terms of `watchtower.md` 11 (the build plan's E6): `max_blob` 131,072 bytes, 20,000 blobs per session, a year's retention (52,560 blocks), an 8 GiB storage budget with 512 MiB kept for existing sessions, and caps on live sessions per address and per /24 or /48. A `max_retention` below 52,560 blocks is accepted on regtest only.
