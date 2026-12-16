# Internal GRAM in Desktop

Build the client from this branch using the [Windows instructions](../README.md#%EF%B8%8F-build-windows)
or the Linux build instructions in the same file. For a local Windows build,
leave the release number blank. The stock executable does not include this change.

Open **Money** from the main menu. The active account's server must return
a walletState with the exact address `gram:<current user ID>` and an empty
public key. Other responses use the existing wallet panel. The separate
ledger window is only for the main menu. TON links, chat attachments,
collectibles and TonConnect continue to use their existing paths.

## Protocol

- wallet.getTransactions returns the balance and a page of up to 30 rows.
  Refresh reloads the first page. Show more uses the returned next_offset.
- Copy your address to receive funds. Recipients can be entered as decimal
  user IDs or as gram:ID. Verify the numeric ID before confirming.
- wallet.sendTransfer takes an inputUser, a nonzero random_id and the UTF-8
  data_normal payload `GRAM/1 <nanograms>\n<comment>` with one literal LF.
  The comment is plaintext and at most 1024 UTF-8 bytes. No gasless field.
  The server must validate the user, check the balance, deduplicate by
  sender and random_id, and only acknowledge after committing the ledger.
- An empty Updates success is sufficient. After an ambiguous transport
  error, Retry reuses the frozen request in this window. Closing the window
  discards that ID. Check history before manually submitting again.
- The server controls this balance. This is not a TON transfer.

## Verification

Run the standalone amount and wire-format test from the repository root
with Qt 6 development headers and a C++20 compiler on Linux.

```sh
c++ -std=c++20 -fPIC Telegram/Tests/internal_gram.cpp $(pkg-config --cflags --libs Qt6Core) -o /tmp/gram-test
/tmp/gram-test
```

With two test accounts, verify that cancelling the review does not change
either balance. Send 0.000000001 GRAM, refresh both histories, and check
the opposite signs and the same comment. Try a self-transfer, insufficient
funds and pagination. Check that a regular TON account opens its usual panel.
