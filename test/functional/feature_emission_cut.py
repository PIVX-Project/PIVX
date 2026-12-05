#!/usr/bin/env python3
# Copyright (c) 2026 The PIVX Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the Emission_cut network upgrade.

From its activation height a block mints 2.5 PIV (1 PIV to the staker and
1.5 PIV to the masternode) and a budget cycle can pay at most 0.5 PIV per block.
v5.5 is moved to block 100 so that the values before the cut are today's
mainnet values: a 10 PIV block reward and a budget of up to 10 PIV per block.
"""

from decimal import Decimal

from test_framework.test_framework import PivxTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

V5_5_HEIGHT = 100
EMISSION_CUT_HEIGHT = 150
BUDGET_CYCLE = 144                                 # blocks per budget cycle on regtest
OLD_BUDGET_LIMIT = 10 * BUDGET_CYCLE               # 10 PIV per block: 1,440 PIV a cycle
NEW_BUDGET_LIMIT = Decimal("0.5") * BUDGET_CYCLE   # 0.5 PIV per block: 72 PIV a cycle
PROPOSAL_URL = "https://forum.pivx.org/t/emission-cut"


class EmissionCutTest(PivxTestFramework):

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.extra_args = [["-nuparams=PIVX_v5.5:%d" % V5_5_HEIGHT,
                            "-nuparams=Emission_cut:%d" % EMISSION_CUT_HEIGHT]]

    def mint_one_block(self):
        """Mine one block and return the coins it added to the supply."""
        node = self.nodes[0]
        before = node.getsupplyinfo(True)['transparentsupply']
        node.generate(1)
        return node.getsupplyinfo(True)['transparentsupply'] - before

    def check_budget_limit(self, block_start, limit):
        """A proposal starting at block_start may ask for limit PIV, and not one satoshi more."""
        node = self.nodes[0]
        too_much = Decimal(limit) + Decimal("0.00000001")
        assert_raises_rpc_error(-8, "Invalid amount - Payment of %s more than max of %d.00" % (too_much, limit),
                                node.preparebudget, "emission-cut", PROPOSAL_URL, 1, block_start,
                                node.getnewaddress(), too_much)

    def emission_cut_status(self):
        return self.nodes[0].getblockchaininfo()['upgrades']['Emission cut']

    def run_test(self):
        node = self.nodes[0]

        self.log.info("Mine 120 blocks: v5.5 is active and the emission cut is pending")
        node.generate(120)
        assert_equal(self.emission_cut_status()['activationheight'], EMISSION_CUT_HEIGHT)
        assert_equal(self.emission_cut_status()['status'], "pending")

        self.log.info("Budget limit for the last superblock before the cut: 10 PIV per block")
        assert_equal(node.getnextsuperblock(), BUDGET_CYCLE)
        self.check_budget_limit(BUDGET_CYCLE, OLD_BUDGET_LIMIT)

        self.log.info("Block reward: 10 PIV before block %d, 2.5 PIV from it" % EMISSION_CUT_HEIGHT)
        node.generate(EMISSION_CUT_HEIGHT - 2 - node.getblockcount())
        assert_equal(self.mint_one_block(), Decimal("10"))   # block 149
        assert_equal(self.mint_one_block(), Decimal("2.5"))  # block 150, the activation height
        assert_equal(self.mint_one_block(), Decimal("2.5"))  # block 151
        assert_equal(node.getblockcount(), EMISSION_CUT_HEIGHT + 1)
        assert_equal(self.emission_cut_status()['status'], "active")

        self.log.info("Budget limit for the first superblock after the cut: 0.5 PIV per block")
        next_superblock = node.getnextsuperblock()
        assert_equal(next_superblock, 2 * BUDGET_CYCLE)
        self.check_budget_limit(next_superblock, NEW_BUDGET_LIMIT)

        self.log.info("A proposal for exactly the limit is accepted")
        fee_txid = node.preparebudget("emission-cut", PROPOSAL_URL, 1, next_superblock,
                                      node.getnewaddress(), NEW_BUDGET_LIMIT)
        assert_equal(node.gettransaction(fee_txid)['amount'], Decimal("-50"))


if __name__ == '__main__':
    EmissionCutTest().main()
