(note: this is a temporary file, to be added-to by anybody, and moved to release-notes at release time)

PIVX Core version *version* is now available from:  <https://github.com/pivx-project/pivx/releases>

This is a new major version release, including various bug fixes and performance improvements, as well as updated translations.

Please report bugs using the issue tracker at github: <https://github.com/pivx-project/pivx/issues>


How to Upgrade
==============

If you are running an older version, shut it down. Wait until it has completely shut down (which might take a few minutes for older versions), then run the installer (on Windows) or just copy over /Applications/PIVX-Qt (on Mac) or pivxd/pivx-qt (on Linux).

Notable Changes
==============

(Developers: add your notes here as part of your pull requests whenever possible)

### Emission cut network upgrade (EMISSION-1-1.5-0.5)

A new network upgrade, `Emission_cut`, lowers the PIV created per block from its activation height:

| Per block | Before | From the activation height |
|---|--:|--:|
| Staker | 4 PIV | 1 PIV |
| Masternode | 6 PIV | 1.5 PIV |
| Budget (treasury), at most | 10 PIV (432,000 PIV per cycle) | 0.5 PIV (21,600 PIV per cycle) |
| Total, at most | 20 PIV | 3 PIV |

- No network has an activation height yet. The release that turns the upgrade on sets it in `chainparams.cpp`. Every node, staker and masternode must run that release before the activation height; nodes that do not upgrade will follow a different chain.
- Pick an activation height at least 100 blocks after a superblock and at least 2,880 blocks before the next one, for example 1,440 blocks (about a day) after a superblock. The last cycle under the old limit is then paid in full before the cut, and the first cycle under the new limit is finalized after it. Do not pick a height in the first 100 blocks after a superblock: a node that is not yet synced checks those blocks against the budget limit at their own height, so payments approved under the old limit would fail that check.
- A new proposal that starts at or after the activation height and asks for more than the new limit per cycle is rejected. A running proposal whose monthly payment is above the limit stops being paid; the others are paid in order of votes for as long as they fit under the limit.
- `IsCoinbaseValueValid` now checks the masternode payment in a v6.0 coinbase against the height of the block, not the current tip. Before this change, the first block at a new masternode reward would have been rejected while SPORK_8 is on.
- On regtest, `-nuparams=Emission_cut:<height>` sets the activation height for testing.


### Deprecated autocombinerewards RPC Command

The `autocombinerewards` RPC command was soft-deprecated in v5.3.0 and replaced with explicit setter/getter commands `setautocombinethreshold`/`getautocombinethreshold`. PIVX Core, by default, will no longer accept the `autocombinerewards` command, returning a deprecation error, unless the `pivxd`/`pivx-qt` is started with the `-deprecatedrpc=autocombinerewards` option.

This command will be fully removed in v6.0.0.

### Shield address support for RPC label commands

The `setlabel` RPC command now supports a shield address input argument to allow users to set labels for shield addresses. Additionally, the `getaddressesbylabel` RPC command will also now return shield addresses with a matching label.

### Specify optional label for getnewshieldaddress

The `getnewshieldaddress` RPC command now takes an optional argument `label (string)` to denote the desired label for the generated address.

P2P connection management
--------------------------

- Peers manually added through the addnode option or addnode RPC now have their own
  limit of sixteen connections which does not compete with other inbound or outbound
  connection usage and is not subject to the maxconnections limitation.

- New connections to manually added peers are much faster.

*version* Change log
==============

Detailed release notes follow. This overview includes changes that affect behavior, not code moves, refactors and string updates. For convenience in locating the code changes and accompanying discussion, both the pull request and git merge commit are mentioned.

### Core Features

### Build System

### P2P Protocol and Network Code

### GUI

### RPC/REST

### Wallet

### Miscellaneous

## Credits

Thanks to everyone who directly contributed to this release:


As well as everyone that helped translating on [Transifex](https://www.transifex.com/projects/p/pivx-project-translations/), the QA team during Testing and the Node hosts supporting our Testnet.
