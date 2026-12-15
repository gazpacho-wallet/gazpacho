# Vendored reference: Electrum's BOLT 4 onion

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

These files (`lnmsg.py` reads both CSV files when it loads) are copied unchanged from Electrum (MIT licence, `LICENCE` here), release tag `4.5.8`
(tag object `8170099e3c66d68a56ef390026b42bc4c7fccd88`, commit `657199155526b825735dcd3e11aeb8179d5a91de`),
https://github.com/spesmilo/electrum:

| file here | upstream path | sha256 |
|---|---|---|
| `lnonion.py` | `electrum/lnonion.py` | `49200dd52cad0b5a2c358c1c84c1967d955f0a40031cac83e9a552779e072ade` |
| `lnmsg.py` | `electrum/lnmsg.py` | `cefd78fb5d3b9d94aa44bc9eb47594d88aec5a846cf63ee3f883896bd77fdbfd` |
| `lnwire/onion_wire.csv` | `electrum/lnwire/onion_wire.csv` | `2ddbc1ff1b9ec2e7d2e86e50147a3e61ee569d53e8e097633a61a7e18a9cdfa4` |
| `lnwire/peer_wire.csv` | `electrum/lnwire/peer_wire.csv` | `8bf80cab57f38296474611af11c116b34a93aecf8575f0164a9e886b335d2422` |
| `LICENCE` | `LICENCE` | `fae9c8f29c1493f99de4cd7d4407ff6006e919833e9a8c191b355750ec08a349` |

They are the reference of the onion differential (`tests/onion/onion_diff.py`, gate B0-9). They are test
code only: nothing in the wallet imports them. `tests/onion/onion_ref.py` checks every hash above before it
imports anything, and refuses to run on a mismatch; it never fetches anything.

Electrum's other modules (`ecc`, `crypto`, `util`, `lnutil`) are not vendored. `onion_ref.py` stands in for
the few names the onion uses, with the standard library only: secp256k1 point arithmetic, ChaCha20 (checked
against RFC 8439 2.4.2 at import), `get_ecdh` exactly as Electrum's `lnutil.get_ecdh`, and the constants.
The whole reference, shims included, must reproduce BOLT 4's vector (`tests/onion/bolt04_vector.h`) before a
differential run starts.

To update: fetch the four files at a new tag, review the diff against these, and change the hashes here and
in `onion_ref.py` in the same commit.
