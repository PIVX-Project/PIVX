#!/usr/bin/env python3
# Copyright (c) 2026 The PIVX Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the tier-two RPCs through pivx-cli.

pivx-cli sends an argument as a JSON string unless src/rpc/client.cpp lists it
for conversion, and the server then rejects a string where it expects a number
or a boolean. Run the protx_*, quorum and budget RPCs through pivx-cli with
numeric and boolean arguments, and check that pivx-cli gets the same answer as
a direct RPC call.

Also check that "help" keeps working once SPORK_21 has made the legacy
masternodes obsolete.
"""

from decimal import Decimal
from random import getrandbits

from test_framework.authproxy import JSONRPCException
from test_framework.test_framework import PivxTestFramework
from test_framework.util import (
    assert_equal,
    assert_greater_than,
    create_new_dmn,
    get_collateral_vout,
    p2p_port,
)

LLMQ_TEST = 100


def cli_arg(arg):
    """pivx-cli takes JSON literals: true/false, not Python's True/False."""
    if isinstance(arg, bool):
        return "true" if arg else "false"
    return arg


def without_meta_info(mns):
    """protx_list's metaInfo holds times relative to now, so two calls can differ."""
    return [{k: v for k, v in mn.items() if k != "metaInfo"} if isinstance(mn, dict) else mn
            for mn in mns]


def help_text(text):
    # pivx-cli prints a string result with a newline, and the test framework strips newlines
    return text.rstrip("\n")


class TierTwoRpcCliTest(PivxTestFramework):

    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        self.extra_args = [["-nuparams=v5_shield:1", "-nuparams=v6_evo:130",
                            "-sporkkey=932HEevBSujW2ud7RfB1YF91AFygbBRQj3de3LyaCRqNzKKgWXi"]]

    @staticmethod
    def call(fn, *args, **kwargs):
        """Return ("result", value), or ("error", (code, first line of the message))."""
        try:
            return "result", fn(*args, **kwargs)
        except JSONRPCException as e:
            # pivx-cli reports only the first line of an error message
            return "error", (e.error["code"], e.error["message"].split("\n")[0])

    def check_cli(self, method, *args, normalize=None, **kwargs):
        """Call a read-only RPC through pivx-cli and directly: both must give the same answer."""
        node = self.nodes[0]
        rpc = self.call(getattr(node, method), *args, **kwargs)
        cli = self.call(getattr(node.cli, method), *[cli_arg(a) for a in args],
                        **{k: cli_arg(v) for k, v in kwargs.items()})
        if normalize is not None:
            rpc = (rpc[0], normalize(rpc[1])) if rpc[0] == "result" else rpc
            cli = (cli[0], normalize(cli[1])) if cli[0] == "result" else cli
        assert_equal(cli, rpc)
        return rpc

    def check_help(self):
        res = self.check_cli("help", normalize=help_text)
        assert res[0] == "result", "help failed: %s" % str(res[1])
        assert "startmasternode" in res[1] and "protx_list" in res[1]
        res = self.check_cli("help", "startmasternode", normalize=help_text)
        assert res[0] == "result", "help startmasternode failed: %s" % str(res[1])
        assert res[1].startswith('startmasternode "all|missing|disabled|alias" lock_wallet')

    def fund_collateral(self, addr):
        """Send the collateral to addr, and lock it so that fee selection does not spend it."""
        node = self.nodes[0]
        txid = node.sendtoaddress(addr, Decimal('100'))
        node.generate(1)
        n = get_collateral_vout(node.getrawtransaction(txid, True))
        node.lockunspent(False, True, [{"txid": txid, "vout": n}])
        return txid, n

    def run_test(self):
        node = self.nodes[0]

        self.log.info("help works with the legacy masternodes active...")
        self.check_help()

        # The legacy masternodes become obsolete after block 130, where v6 starts.
        assert_equal("success", self.set_spork(0, "SPORK_21_LEGACY_MNS_MAX_HEIGHT", 130))
        assert_equal(130, self.get_spork(0, "SPORK_21_LEGACY_MNS_MAX_HEIGHT"))
        node.generate(131)
        height_before_mns = node.getblockcount()

        self.log.info("help works with the legacy masternodes obsolete...")
        self.check_help()
        # ...while startmasternode itself is still rejected
        assert_equal(self.check_cli("startmasternode", "all", False),
                     ("error", (-1, "startmasternode is not supported when deterministic masternode list is active (DIP3)")))

        self.log.info("Registering masternodes through pivx-cli...")
        mns = []
        # protx_register_fund: operatorReward is read as a string by the server
        dmn = create_new_dmn(2, node, node.getnewaddress("payee-2"), None)
        collateral_addr = node.getnewaddress("collateral-2")
        node.sendtoaddress(collateral_addr, Decimal('101'))
        node.generate(1)
        dmn.proTx = node.cli.protx_register_fund(collateral_addr, dmn.ipport, dmn.owner, dmn.operator_pk,
                                                 dmn.voting, dmn.payee, "5.5", node.getnewaddress("op-payout-2"))
        mns.append(dmn)

        # protx_register: collateralIndex is numeric
        outpoints = {}
        dmn = create_new_dmn(3, node, node.getnewaddress("payee-3"), None)
        txid, n = self.fund_collateral(node.getnewaddress("collateral-3"))
        dmn.proTx = node.cli.protx_register(txid, n, dmn.ipport, dmn.owner, dmn.operator_pk,
                                            dmn.voting, dmn.payee)
        outpoints[dmn.proTx] = (txid, n)
        mns.append(dmn)

        # protx_register_prepare (collateralIndex is numeric), then protx_register_submit
        dmn = create_new_dmn(4, node, node.getnewaddress("payee-4"), None)
        txid, n = self.fund_collateral(node.getnewaddress("collateral-4"))
        reg = node.cli.protx_register_prepare(txid, n, dmn.ipport, dmn.owner, dmn.operator_pk,
                                              dmn.voting, dmn.payee)
        sig = node.signmessage(reg["collateralAddress"], reg["signMessage"])
        dmn.proTx = node.cli.protx_register_submit(reg["tx"], sig)
        outpoints[dmn.proTx] = (txid, n)
        mns.append(dmn)

        node.generate(1)
        pro_txs = sorted(mn.proTx for mn in mns)
        assert_equal(sorted(node.protx_list(False)), pro_txs)
        for pro_tx, outpoint in outpoints.items():
            payload = node.getrawtransaction(pro_tx, True)["payload"]
            assert_equal((payload["collateralHash"], payload["collateralIndex"]), outpoint)

        self.log.info("protx_list through pivx-cli...")
        # detailed
        res = self.check_cli("protx_list", False)
        assert_equal(sorted(res[1]), pro_txs)
        res = self.check_cli("protx_list", True, normalize=without_meta_info)
        assert_equal(sorted(mn["proTxHash"] for mn in res[1]), pro_txs)
        # wallet_only: this wallet owns all three
        res = self.check_cli("protx_list", False, True)
        assert_equal(sorted(res[1]), pro_txs)
        # height: no masternode was registered yet at height_before_mns
        assert_equal(self.check_cli("protx_list", False, False, False, height_before_mns), ("result", []))
        assert_equal(self.check_cli("protx_list", True, False, False, height_before_mns), ("result", []))
        # out of range height: the server's own check answers, not a type error
        assert_equal(self.check_cli("protx_list", False, False, False, 0),
                     ("error", (-8, "height must be between 1 and %d" % node.getblockcount())))
        # named arguments
        res = self.check_cli("protx_list", detailed=False, wallet_only=True, valid_only=False,
                             height=node.getblockcount())
        assert_equal(sorted(res[1]), pro_txs)

        self.log.info("protx_update_service and protx_update_registrar through pivx-cli...")
        dmn = mns[0]
        dmn.ipport = "127.0.0.1:%d" % p2p_port(5)
        node.cli.protx_update_service(dmn.proTx, dmn.ipport, "", dmn.operator_sk)
        node.generate(1)
        dmn.payee = node.getnewaddress("payee-2b")
        node.cli.protx_update_registrar(dmn.proTx, "", "", dmn.payee)
        node.generate(1)
        state = next(x["dmnstate"] for x in node.protx_list(True) if x["proTxHash"] == dmn.proTx)
        assert_equal(state["service"], dmn.ipport)
        assert_equal(state["payoutAddress"], dmn.payee)

        self.log.info("protx_revoke through pivx-cli (reason is numeric)...")
        dmn = mns[2]
        node.cli.protx_revoke(dmn.proTx, dmn.operator_sk, 2)
        node.generate(1)
        state = next(x["dmnstate"] for x in node.protx_list(True) if x["proTxHash"] == dmn.proTx)
        assert_equal(state["revocationReason"], 2)
        assert_greater_than(state["PoSeBanHeight"], 0)
        # valid_only leaves out the revoked (PoSe-banned) masternode
        res = self.check_cli("protx_list", False, False, True)
        assert_equal(sorted(res[1]), sorted(mn.proTx for mn in mns[:2]))
        res = self.check_cli("protx_list", False, False, False)
        assert_equal(sorted(res[1]), pro_txs)

        self.log.info("quorumselectquorum through pivx-cli (llmq_type is numeric)...")
        request_id = "%064x" % getrandbits(256)
        assert_equal(self.check_cli("quorumselectquorum", LLMQ_TEST, request_id),
                     ("error", (-1, "no quorums active")))
        assert_equal(self.check_cli("quorumselectquorum", 1, request_id),
                     ("error", (-8, "invalid LLMQ type")))
        assert_equal(self.check_cli("quorumselectquorum", llmq_type=LLMQ_TEST, id=request_id),
                     ("error", (-1, "no quorums active")))

        self.log.info("mnfinalbudget vote through pivx-cli (the legacy flag is boolean)...")
        budget_hash = "%064x" % getrandbits(256)
        assert_equal(self.check_cli("mnfinalbudget", "vote", budget_hash, True),
                     ("error", (-1, "This is not a masternode. 'local' option disabled.")))
        assert_equal(self.check_cli("mnfinalbudget", "vote", budget_hash, False),
                     ("error", (-1, "This is not a deterministic masternode. 'local' option disabled.")))

        self.log.info("help still works...")
        self.check_help()


if __name__ == '__main__':
    TierTwoRpcCliTest().main()
