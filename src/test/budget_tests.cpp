// Copyright (c) 2018-2022 The PIVX Core developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test_pivx.h"

#include "bls/bls_wrapper.h"
#include "budget/budgetmanager.h"
#include "masternode-payments.h"
#include "spork.h"
#include "test/util/blocksutil.h"
#include "tiertwo/tiertwo_sync_state.h"
#include "tinyformat.h"
#include "utilmoneystr.h"
#include "validation.h"

#include <boost/test/unit_test.hpp>

BOOST_AUTO_TEST_SUITE(budget_tests)

void CheckBudgetValue(int nHeight, std::string strNetwork, CAmount nExpectedValue)
{
    CBudgetManager budget;
    CAmount nBudget = g_budgetman.GetTotalBudget(nHeight);
    std::string strError = strprintf("Budget is not as expected for %s. Result: %s, Expected: %s", strNetwork, FormatMoney(nBudget), FormatMoney(nExpectedValue));
    BOOST_CHECK_MESSAGE(nBudget == nExpectedValue, strError);
}

void enableMnSyncAndSuperblocksPayment()
{
    // force mnsync complete
    g_tiertwo_sync_state.SetCurrentSyncPhase(MASTERNODE_SYNC_FINISHED);

    // enable SPORK_13
    int64_t nTime = GetTime() - 10;
    CSporkMessage spork(SPORK_13_ENABLE_SUPERBLOCKS, nTime + 1, nTime);
    sporkManager.AddOrUpdateSporkMessage(spork);
    BOOST_CHECK(sporkManager.IsSporkActive(SPORK_13_ENABLE_SUPERBLOCKS));

    spork = CSporkMessage(SPORK_9_MASTERNODE_BUDGET_ENFORCEMENT, nTime + 1, nTime);
    sporkManager.AddOrUpdateSporkMessage(spork);
    BOOST_CHECK(sporkManager.IsSporkActive(SPORK_9_MASTERNODE_BUDGET_ENFORCEMENT));
}

BOOST_AUTO_TEST_CASE(masternode_value)
{
    SelectParams(CBaseChainParams::REGTEST);
    int nHeightTest = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_V5_5].nActivationHeight + 1;
    BOOST_CHECK_EQUAL(GetMasternodePayment(nHeightTest - 1), 3 * COIN);
    BOOST_CHECK_EQUAL(GetMasternodePayment(nHeightTest), 6 * COIN);
}

BOOST_AUTO_TEST_CASE(budget_value)
{
    SelectParams(CBaseChainParams::TESTNET);
    int nHeightTest = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_ZC_V2].nActivationHeight + 1;
    CheckBudgetValue(nHeightTest-1, "testnet", 7200*COIN);
    CheckBudgetValue(nHeightTest, "testnet", 144*COIN);

    SelectParams(CBaseChainParams::MAIN);
    nHeightTest = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_ZC_V2].nActivationHeight + 1;
    CheckBudgetValue(nHeightTest, "mainnet", 43200*COIN);

    SelectParams(CBaseChainParams::TESTNET);
    nHeightTest = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_V5_5].nActivationHeight + 1;
    CheckBudgetValue(nHeightTest-1, "testnet", 144*COIN);
    CheckBudgetValue(nHeightTest, "testnet", 1440*COIN);

    SelectParams(CBaseChainParams::MAIN);
    nHeightTest = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_V5_5].nActivationHeight + 1;
    CheckBudgetValue(nHeightTest-1, "mainnet", 43200*COIN);
    CheckBudgetValue(nHeightTest, "mainnet", 432000*COIN);

}

BOOST_AUTO_TEST_CASE(emission_cut_values)
{
    // Mainnet and testnet: no activation height yet, so today's values stay
    SelectParams(CBaseChainParams::MAIN);
    BOOST_CHECK(Params().GetConsensus().vUpgrades[Consensus::UPGRADE_EMISSION].nActivationHeight ==
                Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
    BOOST_CHECK_EQUAL(GetBlockValue(10000000), 10 * COIN);
    BOOST_CHECK_EQUAL(GetMasternodePayment(10000000), 6 * COIN);
    CheckBudgetValue(10000000, "mainnet", 432000 * COIN);

    SelectParams(CBaseChainParams::TESTNET);
    BOOST_CHECK(Params().GetConsensus().vUpgrades[Consensus::UPGRADE_EMISSION].nActivationHeight ==
                Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);

    // Regtest: activate at a superblock height after v5.5 (576)
    SelectParams(CBaseChainParams::REGTEST);
    const int nCycle = Params().GetConsensus().nBudgetCycleBlocks; // 144 on regtest
    const int nActivation = 14 * nCycle;                           // 2016
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_EMISSION, nActivation);

    // Before the activation height: v5.5 values
    BOOST_CHECK_EQUAL(GetBlockValue(nActivation - 1), 10 * COIN);
    BOOST_CHECK_EQUAL(GetMasternodePayment(nActivation - 1), 6 * COIN);
    CheckBudgetValue(nActivation - 1, "regtest", 1440 * COIN);
    CheckBudgetValue(nActivation - nCycle, "regtest", 1440 * COIN);

    // From the activation height: 1 PIV to the staker, 1.5 PIV to the masternode,
    // and at most 0.5 PIV per block (72 PIV per cycle on regtest) to the budget
    for (const int nHeight : {nActivation, nActivation + 1, nActivation + nCycle, 10000000}) {
        BOOST_CHECK_EQUAL(GetBlockValue(nHeight), 5 * COIN / 2);
        BOOST_CHECK_EQUAL(GetMasternodePayment(nHeight), 3 * COIN / 2);
        BOOST_CHECK_EQUAL(GetBlockValue(nHeight) - GetMasternodePayment(nHeight), 1 * COIN);
        CheckBudgetValue(nHeight, "regtest", 72 * COIN);
    }
    // A negative height (a malformed budget from a peer) is never under the new rules
    BOOST_CHECK(!IsEmissionCutActive(-1));

    // Without an activation height the values are today's again
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_EMISSION, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
    BOOST_CHECK_EQUAL(GetBlockValue(nActivation), 10 * COIN);
    BOOST_CHECK_EQUAL(GetMasternodePayment(nActivation), 6 * COIN);
    CheckBudgetValue(nActivation, "regtest", 1440 * COIN);
    SelectParams(CBaseChainParams::MAIN);
}

BOOST_FIXTURE_TEST_CASE(block_value, TestnetSetup)
{
    enableMnSyncAndSuperblocksPayment();
    int nHeight = 100; std::string strError;
    const CAmount nBlockReward = GetBlockValue(nHeight);
    CAmount nExpectedRet = nBlockReward;
    CAmount nBudgetAmtRet = 0;

    // regular block
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, 0, nBudgetAmtRet));
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, nBlockReward-1, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, nBlockReward, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);
    BOOST_CHECK(!IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+1, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);

    // superblock - create the finalized budget with a proposal, and vote on it
    nHeight = 144;
    const CTxIn mnVin(GetRandHash(), 0);
    const CScript payee = GetScriptForDestination(CKeyID(uint160(ParseHex("816115944e077fe7c803cfa57f29b36bf87c1d35"))));
    const CAmount propAmt = 100 * COIN;
    const uint256& propHash = GetRandHash(), finTxId = GetRandHash();
    const CTxBudgetPayment txBudgetPayment(propHash, payee, propAmt);
    CFinalizedBudget fin("main (test)", 144, {txBudgetPayment}, finTxId);
    const CFinalizedBudgetVote fvote(mnVin, fin.GetHash());
    BOOST_CHECK(fin.AddOrUpdateVote(fvote, strError));
    g_budgetman.ForceAddFinalizedBudget(fin.GetHash(), fin.GetFeeTXHash(), fin);

    // check superblock's block-value
    nExpectedRet = nBlockReward;
    nBudgetAmtRet = 0;
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, nBlockReward, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward + propAmt);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, propAmt);
    nExpectedRet = nBlockReward;
    nBudgetAmtRet = 0;
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+propAmt-1, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward + propAmt);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, propAmt);
    nExpectedRet = nBlockReward;
    nBudgetAmtRet = 0;
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+propAmt, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward + propAmt);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, propAmt);
    nExpectedRet = nBlockReward;
    nBudgetAmtRet = 0;
    BOOST_CHECK(!IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+propAmt+1, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward + propAmt);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, propAmt);

    // disable SPORK_13
    const CSporkMessage& spork2 = CSporkMessage(SPORK_13_ENABLE_SUPERBLOCKS, 4070908800ULL, GetTime());
    sporkManager.AddOrUpdateSporkMessage(spork2);
    BOOST_CHECK(!sporkManager.IsSporkActive(SPORK_13_ENABLE_SUPERBLOCKS));

    // check with spork disabled
    nExpectedRet = nBlockReward;
    nBudgetAmtRet = 0;
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, nBlockReward, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);
    BOOST_CHECK(!IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+propAmt-1, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);
    BOOST_CHECK(!IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+propAmt, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);
    BOOST_CHECK(!IsBlockValueValid(nHeight, nExpectedRet, nBlockReward+propAmt+1, nBudgetAmtRet));
    BOOST_CHECK_EQUAL(nExpectedRet, nBlockReward);
    BOOST_CHECK_EQUAL(nBudgetAmtRet, 0);
}

BOOST_FIXTURE_TEST_CASE(block_value_undermint, RegTestingSetup)
{
    int nHeight = 100;
    CAmount nExpectedRet = GetBlockValue(nHeight);
    CAmount nBudgetAmtRet = 0;
    // under-minting blocks are invalid after v5.3
    BOOST_CHECK(IsBlockValueValid(nHeight, nExpectedRet, -1, nBudgetAmtRet));
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_V5_3, Consensus::NetworkUpgrade::ALWAYS_ACTIVE);
    BOOST_CHECK(!IsBlockValueValid(nHeight, nExpectedRet, -1, nBudgetAmtRet));
}

/**
 * 1) Create two proposals and two budget finalizations with a different proposal payment order:
         BudA pays propA and propB, BudB pays propB and propA.
   2) Vote both finalization budgets, adding more votes to budA (so it becomes the most voted one).
 */
void forceAddFakeProposals(const CTxOut& payee1, const CTxOut& payee2)
{
    const CTxIn mnVin(GetRandHash(), 0);
    const uint256& propHash = GetRandHash(), finTxId = GetRandHash();
    const CTxBudgetPayment txBudgetPayment(propHash, payee1.scriptPubKey, payee1.nValue);

    const CTxIn mnVin2(GetRandHash(), 0);
    const uint256& propHash2 = GetRandHash(), finTxId2 = GetRandHash();
    const CTxBudgetPayment txBudgetPayment2(propHash2, payee2.scriptPubKey, payee2.nValue);

    // Create first finalization
    CFinalizedBudget fin("main (test)", 144, {txBudgetPayment, txBudgetPayment2}, finTxId);
    const CFinalizedBudgetVote fvote(mnVin, fin.GetHash());
    const CFinalizedBudgetVote fvote1_a({GetRandHash(), 0}, fin.GetHash());
    const CFinalizedBudgetVote fvote1_b({GetRandHash(), 0}, fin.GetHash());
    std::string strError;
    BOOST_CHECK(fin.AddOrUpdateVote(fvote, strError));
    BOOST_CHECK(fin.AddOrUpdateVote(fvote1_a, strError));
    BOOST_CHECK(fin.AddOrUpdateVote(fvote1_b, strError));
    g_budgetman.ForceAddFinalizedBudget(fin.GetHash(), fin.GetFeeTXHash(), fin);

    // Create second finalization
    CFinalizedBudget fin2("main2 (test)", 144, {txBudgetPayment2, txBudgetPayment}, finTxId2);
    const CFinalizedBudgetVote fvote2(mnVin2, fin2.GetHash());
    const CFinalizedBudgetVote fvote2_a({GetRandHash(), 0}, fin2.GetHash());
    BOOST_CHECK(fin2.AddOrUpdateVote(fvote2, strError));
    BOOST_CHECK(fin2.AddOrUpdateVote(fvote2_a, strError));
    g_budgetman.ForceAddFinalizedBudget(fin2.GetHash(), fin2.GetFeeTXHash(), fin2);
}

BOOST_FIXTURE_TEST_CASE(budget_blocks_payee_test, TestChain100Setup)
{
    // Regtest superblock is every 144 blocks.
    for (int i=0; i<43; i++) CreateAndProcessBlock({}, coinbaseKey);
    enableMnSyncAndSuperblocksPayment();
    g_budgetman.Clear();
    BOOST_CHECK_EQUAL(WITH_LOCK(cs_main, return chainActive.Height();), 143);
    BOOST_ASSERT(g_budgetman.GetFinalizedBudgets().size() == 0);

    // Now we are at the superblock height, let's add a proposal to pay.
    const CScript payee1 = GetScriptForDestination(CKeyID(uint160(ParseHex("816115944e077fe7c803cfa57f29b36bf87c1d35"))));
    const CAmount propAmt1 = 100 * COIN;
    const CScript payee2 = GetScriptForDestination(CKeyID(uint160(ParseHex("8d5b4f83212214d6ef693e02e6d71969fddad976"))));
    const CAmount propAmt2 = propAmt1;
    forceAddFakeProposals({propAmt1, payee1}, {propAmt2, payee2});

    CBlock block = CreateBlock({}, coinbaseKey);
    // Check payee validity:
    CTxOut payeeOut = block.vtx[0]->vout[1];
    BOOST_CHECK_EQUAL(payeeOut.nValue, propAmt1);
    BOOST_CHECK(payeeOut.scriptPubKey == payee1);

    // Good tx
    CMutableTransaction goodMtx(*block.vtx[0]);

    // Modify payee
    CMutableTransaction mtx(*block.vtx[0]);
    mtx.vout[1].scriptPubKey = GetScriptForDestination(CKeyID(uint160(ParseHex("8c988f1a4a4de2161e0f50aac7f17e7f9555caa4"))));
    block.vtx[0] = MakeTransactionRef(mtx);
    std::shared_ptr<CBlock> pblock = FinalizeBlock(std::make_shared<CBlock>(block));
    BOOST_CHECK(block.vtx[0]->vout[1].scriptPubKey != payee1);

    // Verify block rejection reason.
    ProcessBlockAndCheckRejectionReason(pblock, "bad-cb-payee", 143);

    // Try to overmint, valid payee --> bad amount.
    mtx = goodMtx; // reset
    mtx.vout[1].nValue *= 2; // invalid amount
    block.vtx[0] = MakeTransactionRef(mtx);
    pblock = FinalizeBlock(std::make_shared<CBlock>(block));
    BOOST_CHECK(block.vtx[0]->vout[1].scriptPubKey == payee1);
    BOOST_CHECK(block.vtx[0]->vout[1].nValue == payeeOut.nValue * 2);
    ProcessBlockAndCheckRejectionReason(pblock, "bad-blk-amount", 143);

    // Try to send less to a valid payee --> bad amount.
    mtx = goodMtx; // reset
    mtx.vout[1].nValue /= 2;
    block.vtx[0] = MakeTransactionRef(mtx);
    pblock = FinalizeBlock(std::make_shared<CBlock>(block));
    BOOST_CHECK(block.vtx[0]->vout[1].scriptPubKey == payee1);
    BOOST_CHECK(block.vtx[0]->vout[1].nValue == payeeOut.nValue / 2);
    ProcessBlockAndCheckRejectionReason(pblock, "bad-cb-payee", 143);

    // Context, this has:
    // 1) Two proposals and two budget finalizations with a different proposal payment order (read `forceAddFakeProposals()` description):
    //      BudA pays propA and propB, BudB pays propB and propA.
    // 2) Voted both budgets, adding more votes to budA (so it becomes the most voted one).
    // 3) Now: in the superblock, pay to budB order (the less voted finalization) --> which will fail.

    // Try to pay proposals in different order
    mtx = goodMtx; // reset
    std::vector<CFinalizedBudget*> vecFin = g_budgetman.GetFinalizedBudgets();
    CFinalizedBudget* secondFin{nullptr};
    for (auto fin : vecFin) {
        if (!secondFin || fin->GetVoteCount() < secondFin->GetVoteCount()) {
            secondFin = fin;
        }
    }
    secondFin->GetPayeeAndAmount(144, mtx.vout[1].scriptPubKey, mtx.vout[1].nValue);
    BOOST_CHECK(mtx.vout[1].scriptPubKey != goodMtx.vout[1].scriptPubKey);
    BOOST_CHECK(mtx.vout[1].nValue == goodMtx.vout[1].nValue);
    block.vtx[0] = MakeTransactionRef(mtx);
    pblock = FinalizeBlock(std::make_shared<CBlock>(block));
    ProcessBlockAndCheckRejectionReason(pblock, "bad-cb-payee", 143);

    // Now create the good block
    block.vtx[0] = MakeTransactionRef(goodMtx);
    pblock = FinalizeBlock(std::make_shared<CBlock>(block));
    ProcessNewBlock(pblock, nullptr);
    BOOST_CHECK_EQUAL(WITH_LOCK(cs_main, return chainActive.Tip()->GetBlockHash();), pblock->GetHash());
}

BOOST_FIXTURE_TEST_CASE(budget_blocks_reorg_test, TestChain100Setup)
{
    // Regtest superblock is every 144 blocks.
    for (int i=0; i<43; i++) CreateAndProcessBlock({}, coinbaseKey);
    enableMnSyncAndSuperblocksPayment();
    BOOST_CHECK_EQUAL(WITH_LOCK(cs_main, return chainActive.Height();), 143);

    // Now we are at the superblock height, let's add a proposal to pay.
    const CScript payee = GetScriptForDestination(CKeyID(uint160(ParseHex("816115944e077fe7c803cfa57f29b36bf87c1d35"))));
    const CAmount propAmt = 100 * COIN;
    const CScript payee2 = GetScriptForDestination(CKeyID(uint160(ParseHex("816115944e077fe7c803cfa57f29b36bf87c1d35"))));
    const CAmount propAmt2 = propAmt * 2;
    forceAddFakeProposals({propAmt, payee}, {propAmt2, payee2});

    // This will:
    // 1) Create a proposal to be paid at block 144 (first superblock).
    // 1) create blocksA and blockB at block 144 (paying for the proposal).
    // 2) Process and connect blockA.
    // 3) Create blockC on top of BlockA and blockD on top of blockB. At height 145.
    // 4) Process and connect blockC.
    // 5) Now force the reorg:
    //    a) Process blockB and blockD.
    //    b) Create and process blockE on top of blockD.
    // 6) Verify that tip is at blockE.

    CScript forkCoinbaseScript = GetScriptForDestination(CKeyID(uint160(ParseHex("8c988f1a4a4de2161e0f50aac7f17e7f9555caa4"))));
    CBlock blockA = CreateBlock({}, coinbaseKey, false);
    CBlock blockB = CreateBlock({}, forkCoinbaseScript, false);
    BOOST_CHECK(blockA.GetHash() != blockB.GetHash());
    // Check blocks payee validity:
    CTxOut payeeOut = blockA.vtx[0]->vout[1];
    BOOST_CHECK_EQUAL(payeeOut.nValue, propAmt);
    BOOST_CHECK(payeeOut.scriptPubKey == payee);
    payeeOut = blockB.vtx[0]->vout[1];
    BOOST_CHECK_EQUAL(payeeOut.nValue, propAmt);
    BOOST_CHECK(payeeOut.scriptPubKey == payee);

    // Now let's process BlockA:
    auto pblockA = std::make_shared<const CBlock>(blockA);
    ProcessNewBlock(pblockA, nullptr);
    BOOST_CHECK(WITH_LOCK(cs_main, return chainActive.Tip()->GetBlockHash()) == blockA.GetHash());

    // Now let's create blockC on top of BlockA, blockD on top of blockB
    // and process blockC to expand the chain.
    CBlock blockC = CreateBlock({}, coinbaseKey, false);
    BOOST_CHECK(blockC.hashPrevBlock == blockA.GetHash());
    CBlock blockD = CreateBlock({}, forkCoinbaseScript, false);

    // Process and connect blockC
    ProcessNewBlock(std::make_shared<const CBlock>(blockC), nullptr);
    BOOST_CHECK(WITH_LOCK(cs_main, return chainActive.Tip()->GetBlockHash()) == blockC.GetHash());

    // Now let's process the secondary chain
    blockD.hashPrevBlock = blockB.GetHash();
    std::shared_ptr<CBlock> pblockD = FinalizeBlock(std::make_shared<CBlock>(blockD));

    ProcessNewBlock(std::make_shared<const CBlock>(blockB), nullptr);
    ProcessNewBlock(pblockD, nullptr);
    CBlock blockE = CreateBlock({}, forkCoinbaseScript, false);
    blockE.hashPrevBlock = pblockD->GetHash();
    std::shared_ptr<CBlock> pblockE = FinalizeBlock(std::make_shared<CBlock>(blockE));
    ProcessNewBlock(pblockE, nullptr);
    BOOST_CHECK(WITH_LOCK(cs_main, return chainActive.Tip()->GetBlockHash()) == pblockE->GetHash());
}

static CScript GetRandomP2PKH()
{
    CKey key;
    key.MakeNewKey(false);
    return GetScriptForDestination(key.GetPubKey().GetID());
}

static CMutableTransaction NewCoinBase(int nHeight, CAmount cbaseAmt, const CScript& cbaseScript)
{
    CMutableTransaction tx;
    tx.vout.emplace_back(cbaseAmt, cbaseScript);
    tx.vin.emplace_back();
    tx.vin[0].scriptSig = CScript() << nHeight << OP_0;
    return tx;
}

BOOST_FIXTURE_TEST_CASE(IsCoinbaseValueValid_test, TestingSetup)
{
    int nHeight = 100;
    const CAmount mnAmt = GetMasternodePayment(nHeight);
    const CScript& cbaseScript = GetRandomP2PKH();
    CValidationState state;

    // force mnsync complete
    g_tiertwo_sync_state.SetCurrentSyncPhase(MASTERNODE_SYNC_FINISHED);

    // -- Regular blocks

    // Exact
    CMutableTransaction cbase = NewCoinBase(1, mnAmt, cbaseScript);
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    cbase.vout[0].nValue /= 2;
    cbase.vout.emplace_back(cbase.vout[0]);
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));

    // Underpaying with SPORK_8 disabled (good)
    cbase.vout.clear();
    cbase.vout.emplace_back(mnAmt - 1, cbaseScript);
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    cbase.vout[0].nValue = mnAmt/2;
    cbase.vout.emplace_back(cbase.vout[0]);
    cbase.vout[1].nValue = mnAmt/2 - 1;
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));

    // Overpaying with SPORK_8 disabled
    cbase.vout.clear();
    cbase.vout.emplace_back(mnAmt + 1, cbaseScript);
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt-spork8-disabled");
    state = CValidationState();
    cbase.vout[0].nValue = mnAmt/2;
    cbase.vout.emplace_back(cbase.vout[0]);
    cbase.vout[1].nValue = mnAmt/2 + 1;
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt-spork8-disabled");
    state = CValidationState();

    // enable SPORK_8
    int64_t nTime = GetTime() - 10;
    const CSporkMessage& spork = CSporkMessage(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT, nTime + 1, nTime);
    sporkManager.AddOrUpdateSporkMessage(spork);
    BOOST_CHECK(sporkManager.IsSporkActive(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT));

    // Underpaying with SPORK_8 enabled
    cbase.vout.clear();
    cbase.vout.emplace_back(mnAmt - 1, cbaseScript);
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt");
    state = CValidationState();
    cbase.vout[0].nValue = mnAmt/2;
    cbase.vout.emplace_back(cbase.vout[0]);
    cbase.vout[1].nValue = mnAmt/2 - 1;
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt");
    state = CValidationState();

    // Overpaying with SPORK_8 enabled
    cbase.vout.clear();
    cbase.vout.emplace_back(mnAmt + 1, cbaseScript);
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt");
    state = CValidationState();
    cbase.vout[0].nValue = mnAmt/2;
    cbase.vout.emplace_back(cbase.vout[0]);
    cbase.vout[1].nValue = mnAmt/2 + 1;
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt");
    state = CValidationState();

    const CAmount budgAmt = 200 * COIN;

    // -- Superblocks

    // Exact
    cbase.vout.clear();
    cbase.vout.emplace_back(budgAmt, cbaseScript);
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, budgAmt, state));
    cbase.vout[0].nValue /= 2;
    cbase.vout.emplace_back(cbase.vout[0]);
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, budgAmt, state));

    // Underpaying
    cbase.vout.clear();
    cbase.vout.emplace_back(budgAmt - 1, cbaseScript);
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, budgAmt, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-superblock-cb-amt");
    state = CValidationState();
    cbase.vout[0].nValue = budgAmt/2;
    cbase.vout.emplace_back(cbase.vout[0]);
    cbase.vout[1].nValue = budgAmt/2 - 1;
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, budgAmt, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-superblock-cb-amt");
    state = CValidationState();

    // Overpaying
    cbase.vout.clear();
    cbase.vout.emplace_back(budgAmt + 1, cbaseScript);
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, budgAmt, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-superblock-cb-amt");
    state = CValidationState();
    cbase.vout[0].nValue = budgAmt/2;
    cbase.vout.emplace_back(cbase.vout[0]);
    cbase.vout[1].nValue = budgAmt/2 + 1;
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(cbase), nHeight, budgAmt, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-superblock-cb-amt");
}

BOOST_FIXTURE_TEST_CASE(emission_cut_proposals_and_coinbase, RegTestingSetup)
{
    const int nCycle = Params().GetConsensus().nBudgetCycleBlocks; // 144 on regtest
    const int nActivation = 14 * nCycle;                           // 2016
    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_EMISSION, nActivation);

    // Proposals: the new limit applies from the first superblock at or after the activation height
    const CScript payee = GetScriptForDestination(CKeyID(uint160(ParseHex("816115944e077fe7c803cfa57f29b36bf87c1d35"))));
    const std::string url = "https://forum.pivx.org";
    CBudgetProposal propOldCap("old-cap", url, 1, payee, 1440 * COIN, nActivation - nCycle, UINT256_ZERO);
    BOOST_CHECK(propOldCap.IsWellFormed(g_budgetman.GetTotalBudget(propOldCap.GetBlockStart())));
    CBudgetProposal propAtCap("at-cap", url, 1, payee, 72 * COIN, nActivation, UINT256_ZERO);
    BOOST_CHECK(propAtCap.IsWellFormed(g_budgetman.GetTotalBudget(propAtCap.GetBlockStart())));
    CBudgetProposal propOverCap("over-cap", url, 1, payee, 72 * COIN + 1, nActivation, UINT256_ZERO);
    BOOST_CHECK(!propOverCap.IsWellFormed(g_budgetman.GetTotalBudget(propOverCap.GetBlockStart())));
    BOOST_CHECK_EQUAL(propOverCap.IsInvalidReason(), "Invalid nAmount (too high)");
    CBudgetProposal propOldAmount("old-amount", url, 1, payee, 1440 * COIN, nActivation + nCycle, UINT256_ZERO);
    BOOST_CHECK(!propOldAmount.IsWellFormed(g_budgetman.GetTotalBudget(propOldAmount.GetBlockStart())));

    // v6 coinbase: the masternode payment is checked at the height of the block itself,
    // so the last block before the cut must pay 6 PIV and the first block after it 1.5 PIV.
    g_tiertwo_sync_state.SetCurrentSyncPhase(MASTERNODE_SYNC_FINISHED);
    int64_t nTime = GetTime() - 10;
    const CSporkMessage& spork = CSporkMessage(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT, nTime + 1, nTime);
    sporkManager.AddOrUpdateSporkMessage(spork);
    BOOST_CHECK(sporkManager.IsSporkActive(SPORK_8_MASTERNODE_PAYMENT_ENFORCEMENT));

    const CScript& cbaseScript = GetRandomP2PKH();
    const int nLastOld = nActivation - 1;
    CValidationState state;
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(NewCoinBase(nLastOld, 6 * COIN, cbaseScript)), nLastOld, 0, state));
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(NewCoinBase(nLastOld, 3 * COIN / 2, cbaseScript)), nLastOld, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt");
    state = CValidationState();
    BOOST_CHECK(IsCoinbaseValueValid(MakeTransactionRef(NewCoinBase(nActivation, 3 * COIN / 2, cbaseScript)), nActivation, 0, state));
    BOOST_CHECK(!IsCoinbaseValueValid(MakeTransactionRef(NewCoinBase(nActivation, 6 * COIN, cbaseScript)), nActivation, 0, state));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-cb-amt");

    UpdateNetworkUpgradeParameters(Consensus::UPGRADE_EMISSION, Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT);
}

BOOST_AUTO_TEST_CASE(fbv_signverify_bls)
{
    CBLSSecretKey sk1, sk2;
    sk1.MakeNewKey();
    sk2.MakeNewKey();
    BOOST_ASSERT(sk1 != sk2);

    CTxIn vin(COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000002"), 0));
    CTxIn vin2(COutPoint(uint256S("000000000000000000000000000000000000000000000000000000000000003"), 0));
    CTxIn vin3(COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000002"), 1));

    uint256 budgetHash1 = uint256S("0000000000000000000000000000000000000000000000000000000000000001");
    uint256 budgetHash2 = uint256S("0000000000000000000000000000000000010000000000000000000000000001");

    // Create serialized finalbudgetvote for budgetHash1, signed with sk1
    CFinalizedBudgetVote vote(vin, budgetHash1);
    BOOST_CHECK(vote.Sign(sk1));
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << vote;

    // Verify received message on pk1
    CFinalizedBudgetVote _vote;
    ss >> _vote;
    BOOST_CHECK(_vote.CheckSignature(sk1.GetPublicKey()));

    // Failing verification on pk2
    BOOST_CHECK(!_vote.CheckSignature(sk2.GetPublicKey()));

    std::vector<unsigned char> sig = _vote.GetVchSig();

    // Failing with different time
    CFinalizedBudgetVote vote1(_vote);
    vote1.SetTime(vote1.GetTime()+1);
    BOOST_CHECK(!vote1.CheckSignature(sk1.GetPublicKey()));

    // Failing with different budget hash
    CFinalizedBudgetVote vote2(vin, budgetHash2);
    vote2.SetTime(_vote.GetTime());
    vote2.SetVchSig(sig);
    BOOST_CHECK(!vote2.CheckSignature(sk1.GetPublicKey()));

    // Failing with different vins: different txid (vin2) or voutn (vin3)
    CFinalizedBudgetVote vote3_1(vin, budgetHash1);
    CFinalizedBudgetVote vote3_2(vin2, budgetHash1);
    CFinalizedBudgetVote vote3_3(vin3, budgetHash1);
    vote3_1.SetTime(_vote.GetTime());
    vote3_2.SetTime(_vote.GetTime());
    vote3_3.SetTime(_vote.GetTime());
    vote3_1.SetVchSig(sig);
    vote3_2.SetVchSig(sig);
    vote3_3.SetVchSig(sig);
    BOOST_CHECK(vote3_1.CheckSignature(sk1.GetPublicKey()));    // vote3_1 == _vote
    BOOST_CHECK(!vote3_2.CheckSignature(sk1.GetPublicKey()));
    BOOST_CHECK(!vote3_3.CheckSignature(sk1.GetPublicKey()));
}

BOOST_AUTO_TEST_SUITE_END()
