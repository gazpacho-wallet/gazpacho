"""The one way the regtest tests mine more than a few blocks: at most BLOCKS_A_CALL in one call.

bitcoind answers generatetoaddress only when every block is made, and each test's client waits a fixed
time for a reply (60 or 120 s). On a slow disk 1,200 blocks took 89 to more than 120 s, so one call
for all of them failed a right program. A hundred took 10 s at most there. tests/tools/test_mine_blocks.py
holds every script to it. Standard library only, and nothing of regtest_kit: scripts with a node of
their own use it too."""

BLOCKS_A_CALL = 100


def mine_blocks(ask, n, to, method="generatetoaddress"):
    """n blocks to the address (or, with generatetodescriptor, the descriptor) `to`; the hashes, in order.
    ask(method, count, to) is the node's own call, with its own wait for each reply."""
    hashes = []
    for left in range(n, 0, -BLOCKS_A_CALL):
        hashes += ask(method, min(BLOCKS_A_CALL, left), to)
    return hashes
