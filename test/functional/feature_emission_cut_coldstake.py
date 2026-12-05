#!/usr/bin/env python3
# Copyright (c) 2026 The PIVX Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test cold-stake masternode payments around the Emission_cut height.

Before v6, the last output of a cold-stake coinstake may pay the masternode.
CheckBlock compares that output with GetMasternodePayment at the block's own
height, which comes from the block's parent. Blocks that do not build on the
tip used to be checked at the tip's height + 1 instead: a competing block, the
blocks of a longer chain, and every block that verifychain or the startup
check reads back. Where the masternode payment changes, as at the Emission_cut
height, valid blocks were then rejected.

On regtest the masternode payment is 3 PIV before the cut and 1.5 PIV from it.
node0 owns the coins and stakes with its own. node1 cold-stakes node0's delegations.
1. node1 cold-stakes block 278 and pays the masternode 3 PIV.
2. The nodes split. node0 stakes its own block 279. node1 cold-stakes block 279,
   paying 3 PIV, and block 280, paying 1.5 PIV. node0 accepts both blocks and
   moves to node1's longer chain.
3. verifychain and a restart of both nodes read the blocks back from block 282.
"""

from io import BytesIO

from test_framework.messages import COIN, COutPoint, CTransaction, CTxIn, CTxOut
from test_framework.script import CScript, OP_CHECKSIG
from test_framework.test_framework import PivxTestFramework
from test_framework.util import (
    assert_equal,
    set_node_times,
)

EMISSION_CUT_HEIGHT = 280
BLOCK_VALUE_BEFORE = 250 * COIN     # regtest block value before v5.5 (block 576)
MN_PAYMENT_BEFORE = 3 * COIN        # regtest masternode payment before v5.5
BLOCK_VALUE_AFTER = 5 * COIN // 2   # 1 PIV to the staker and 1.5 PIV to the masternode
MN_PAYMENT_AFTER = 3 * COIN // 2
DELEGATIONS = 4
# Whole PIV, because get_prevouts drops fractions. Small, because getstakingstatus
# subtracts delegated coins from node0's staking balance, which generate_pos checks.
DELEGATION_AMOUNT = 249


def is_delegation(utxo):
    return utxo["scriptPubKey"][:10] in ("76a97b63d1", "76a97b63d2")


class EmissionCutColdStakeTest(PivxTestFramework):

    def set_test_params(self):
        self.num_nodes = 2
        self.extra_args = [["-nuparams=Emission_cut:%d" % EMISSION_CUT_HEIGHT, "-whitelist=127.0.0.1"]
                           for _ in range(self.num_nodes)]
        self.enable_mocktime()

    def run_test(self):
        self.init_dummy_key()
        self.delegate()
        self.log.info("node1 cold-stakes block %d and pays the masternode 3 PIV" % (EMISSION_CUT_HEIGHT - 2))
        self.cold_stake(BLOCK_VALUE_BEFORE, MN_PAYMENT_BEFORE)
        self.sync_blocks()
        self.compete_at_the_cut()
        self.check_stored_blocks()

    def delegate(self):
        """Reach proof of stake, delegate node0's coins to node1 and let the delegations mature."""
        owner, staker = self.nodes
        self.log.info("Mine blocks 201-250 with proof of work")
        for _ in range(50):
            self.mocktime = self.generate_pow(0, self.mocktime)
        self.log.info("node0 delegates %d x %d PIV to node1" % (DELEGATIONS, DELEGATION_AMOUNT))
        staker_address = staker.getnewstakingaddress()
        self.staker_key = staker.dumpprivkey(staker_address)
        owner_address = owner.getnewaddress()
        for _ in range(DELEGATIONS):
            owner.delegatestake(staker_address, DELEGATION_AMOUNT, owner_address)
        self.log.info("node0 stakes its own coins up to block %d" % (EMISSION_CUT_HEIGHT - 3))
        while owner.getblockcount() < EMISSION_CUT_HEIGHT - 3:
            self.mocktime = self.generate_pos(0, self.mocktime)
        self.sync_blocks()
        delegations = [u for u in owner.listunspent() if is_delegation(u)]
        assert_equal(len(delegations), DELEGATIONS)
        self.stake_inputs = self.get_prevouts(1, delegations)

    def cold_stake(self, block_value, mn_payment):
        """node1 cold-stakes a block on its tip. The last coinstake output pays mn_payment to a masternode."""
        self.mocktime += 60
        set_node_times(self.nodes, self.mocktime)
        block = self.stake_next_block(1, self.stake_inputs, self.mocktime, self.staker_key)
        amount = self.stake_inputs.pop(block.prevoutStake)[0]
        coinstake = block.vtx[1]
        coinstake.vout[1].nValue = amount + block_value - mn_payment
        coinstake.vout.append(CTxOut(mn_payment, CScript([self.DUMMY_KEY.get_pubkey().get_bytes(), OP_CHECKSIG])))
        prevout = COutPoint()
        prevout.deserialize_uniqueness(BytesIO(block.prevoutStake))
        coinstake.vin[0] = CTxIn(prevout, b"", 0xffffffff)
        signed = self.nodes[1].signrawtransaction(coinstake.serialize().hex())
        assert signed["complete"]
        block.vtx[1] = CTransaction()
        block.vtx[1].from_hex(signed["hex"])
        block.hashMerkleRoot = block.calc_merkle_root()
        block.rehash()
        block.re_sign_block()
        assert_equal(self.nodes[1].submitblock(block.serialize().hex()), None)
        assert_equal(self.nodes[1].getbestblockhash(), block.hash)
        return block

    def compete_at_the_cut(self):
        """node0 stakes its own block 279 first, then receives node1's blocks 279 and 280."""
        owner = self.nodes[0]
        self.log.info("The nodes split. node0 stakes its own block %d" % (EMISSION_CUT_HEIGHT - 1))
        self.disconnect_nodes(0, 1)
        self.disconnect_nodes(1, 0)
        self.mocktime = self.generate_pos(0, self.mocktime)
        own_block = owner.getbestblockhash()
        assert_equal(owner.getblockcount(), EMISSION_CUT_HEIGHT - 1)

        self.log.info("node1 cold-stakes block %d, paying the masternode 3 PIV, and block %d, paying 1.5 PIV" %
                      (EMISSION_CUT_HEIGHT - 1, EMISSION_CUT_HEIGHT))
        competitor = self.cold_stake(BLOCK_VALUE_BEFORE, MN_PAYMENT_BEFORE)
        cut_block = self.cold_stake(BLOCK_VALUE_AFTER, MN_PAYMENT_AFTER)

        self.log.info("node0 accepts both and moves to node1's longer chain")
        # Block 279 does not build on node0's tip. It is valid at its own height.
        # It has the same work as node0's tip, so node0 stores it and keeps its tip.
        assert_equal(owner.submitblock(competitor.serialize().hex()), "inconclusive")
        assert_equal(owner.getbestblockhash(), own_block)
        # Block 280 makes node1's chain longer, so node0 reorganizes to it.
        assert_equal(owner.submitblock(cut_block.serialize().hex()), None)
        assert_equal(owner.getbestblockhash(), cut_block.hash)
        assert_equal(owner.getblockhash(EMISSION_CUT_HEIGHT - 1), competitor.hash)
        assert_equal(owner.getblockchaininfo()['upgrades']['Emission cut']['status'], "active")
        self.connect_nodes(1, 0)
        self.sync_blocks()

    def check_stored_blocks(self):
        """verifychain and the startup check read the blocks back while the tip is higher."""
        owner = self.nodes[0]
        self.log.info("node0 stakes blocks %d and %d" % (EMISSION_CUT_HEIGHT + 1, EMISSION_CUT_HEIGHT + 2))
        for _ in range(2):
            self.mocktime = self.generate_pos(0, self.mocktime)
        self.sync_blocks()
        tip = owner.getbestblockhash()

        # 6 is the default -checkblocks, which the startup check uses too
        self.log.info("verifychain checks blocks %d-%d" % (EMISSION_CUT_HEIGHT - 4, EMISSION_CUT_HEIGHT + 2))
        for node in self.nodes:
            assert_equal(node.verifychain(6), True)

        self.log.info("Both nodes restart. The startup check reads the same blocks")
        for i in range(self.num_nodes):
            self.restart_node(i)
            assert_equal(self.nodes[i].getbestblockhash(), tip)


if __name__ == '__main__':
    EmissionCutColdStakeTest().main()
