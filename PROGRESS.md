# Channel: a refused payment never closes an honest channel (progress, removed before merge)

Stacked on #433 (75234c49). Lane SAFE. Fixes the four faults of `core/channel/chan_engine.c` on `main` where a
payment refused by `spec/channel.md` 7.4 still fails an honest channel.

## 1. What each side holds, step by step

H the host, M the member. `n`: the member's commitment being signed. `cs(n) v1{..}`: a `commitment_signed` for n and
the host's payments new in it. `held`: H's record that it signed a version of n and took it back; live until M
revokes n. `next` H's next payment id; `want` the id M expects. Before each path: M completed n-1, H holds the
revocation of n-2, `next = want = k`, nothing held.

### (a) A second refused version before the first is revoked (`recv_refused`)

| Step | H holds | M holds |
|---|---|---|
| H: add(k), cs(n) v1{k} | log k (signed in n), last signed n, waits for the revocation of n-1, next k+1 | n-1 complete, n-2 revoked |
| M: refuses k; v1 does not verify and is ignored | same | log k (refused), want k+1, one crossing signature used up |
| H takes ref(k) | rollback: last signed n-1; held n {k}; k refused, kept | same |
| H: add(k+1), cs(n) v2{k+1} | log k (held), k+1 (signed in n) | |
| M: refuses k+1, ignores v2 | | log k, k+1 (both refused), want k+2 |
| H takes ref(k+1) | **main: held n is live, a second version of n: the host fails** | n-1 complete, waits |

Two refused payments in one batch are the same with v2 = {k+1} signed between the two refusals; there the member
fails too, since it ignores one signature only.

### (b) A refusal lost with the connection (`recv_add`)

| Step | H holds | M holds |
|---|---|---|
| H: add(k), and perhaps cs(n) v1{k} | log k, next k+1 | log k (refused), want k+1, nothing saved |
| ref(k) lost, reconnection | k unsigned: forgotten, next k. k signed: kept, and sent again with cs(n) | k forgotten, **want stays k+1** |
| H: add(k) again (the same or another payment) | log k, next k+1 | **main: k is not k+1: the member fails** |

### (c) The host takes a signature back, then the connection drops (`recv_add`)

| Step | H holds | M holds |
|---|---|---|
| H: add(k), add(k+1), cs(n) v1{k, k+1} | log k, k+1, next k+2 | log k, k+1 (refused), want k+2; v1 ignored |
| H takes ref(k+1) | last signed n-1; held n {k, k+1}; next k+2 | same |
| reconnection before cs(n) v2 | k and k+1 kept, in no new commitment; next k+2 | k and k+1 forgotten, want k |
| H: add(k+2) | log k+2 | **main: k+2 is not k: the member fails** |

Also a gap within one resend: add(k), add(k+1) refused unsigned, add(k+2), cs(n) v1{k, k+2} lost: the resend is
k, k+2 and the member fails at k+2.

### (d) A re-sent commitment that no longer verifies (`crossed_or_fail`)

| Step | H holds | M holds |
|---|---|---|
| H: add(k), add(k+1), cs(n) v1{k, k+1}; the refusals are lost | both signed in n | reconnection: its count of crossing signatures is cleared |
| resend: add(k), add(k+1), cs(n) v1 | | refuses k and k+1: **one** signature may be ignored: v1 |
| H takes ref(k), signs v2{k+1}, then takes ref(k+1) | held n | v2 does not verify, nothing left to ignore: **main: the member fails** |

## 2. What BOLT 2 does

- Ids: the sender "MUST increase the value of `id` by 1 for each successive offer"; the receiver "MUST ignore a
  repeated `id` value after a reconnection" if it had not acknowledged that commitment; on other id violations it
  "MAY" fail the channel. So accepting a gap is allowed to a receiver.
- On disconnection a node "MUST reverse any uncommitted updates sent by the other side": the expected id goes back to
  the last committed one. A refused payment is such an update; `main` left it out.
- BOLT 2 has no refusal: a bad update ends the connection or the channel. Taking back a signed version is our own
  departure (D18), so BOLT 2 says nothing about several versions of one number.
- "MUST NOT send a `commitment_signed` message that does not include any updates": the closing round below departs
  from it.

## 3. The rule

Member:
- **R1.** A host's id is good when it is at or above the one expected (at most 2^48 - 1). At a reconnection the member
  expects again the lowest id it holds in no completed commitment, **refused ones included**.
- **R2.** It counts its refusals since its last completed commitment. A signature that does not verify is ignored while
  the count is above zero, and uses one; at zero it fails the channel, as before.

Host:
- **R3.** While a version it took back is live it **offers no new payment** (it waits, it does not fail the payment),
  and it signs the member's next commitment even with nothing new in it, until the member has revoked that number.
- **R4.** Another refusal of the **same number** is taken like the first; every refused payment stays in the log until
  the number is revoked. A refusal of another number while one is live fails the channel.

Why this is the smallest: with R3 every payment that can be refused was offered before the first refusal arrived, so
all versions taken back are of **one** number, at most 4 of them (`GZ_CHE_MAX_EACH_WAY`). No list, no limit to tune, no
new message, signing call or record, and no change to the saved layout. (`docs/notes/refusal-reconnect.md` proposed a
list of four versions in the saved state, which would change it.)

A cheating peer:
- Member: may pick which version of n to complete; each was signed by the host and each refused payment stays pending
  upstream until n is revoked. A refusal of a payment not in the latest unanswered version still fails the channel.
- Host: an ignored signature uses no nonce and signs nothing (CN-8), and the count grows only by the member's own
  refusals. An id at or below a completed one still fails the channel.

## 4. Steps

- [x] engine, payment layer
- [x] fixed tests per path, failing with the rule off
- [ ] random histories: honest, hacked host, hacked member (written; the full runs next)
- [ ] mutants
- [x] spec, note
- [ ] gates
