# Get unstuck: when your money is waiting on fees and you have no coins

**DRAFT: not available in the program yet.** This guide describes a screen that is designed but not built (`docs/notes/get-unstuck.md`). Amounts and wording may change.

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

## The short version

- **Usually your money is only late, not lost.** If Gazpacho shows "waiting on fees", the transactions that pay you are already signed and stored on your device. Nobody can change who they pay.
- **Waiting usually works.** Busy times on the Bitcoin network pass. When fees fall, these transactions confirm by themselves while Gazpacho is running.
- **Three things can still cost you money, and the screen tells you when one applies:**
  - **A payment with a deadline.** A payment that was on its way to you when things went wrong must be claimed by a date. After that date it can go back to the sender. Waiting does not help there.
  - **Nothing watching.** Gazpacho, or a backup service it uses, must run at least once in every **watch period** (the screen shows the date). If nothing runs for longer, a dishonest host could take what it held in an older state of your channel.
  - **The host's late bonus.** If the host was late, you may be owed a little more than your balance. While you are stuck, the host can still close your channel at your balance and keep that extra. Your balance itself is safe.
- **You can speed things up in two ways:** receive a small amount of bitcoin into this wallet, or ask someone you trust to pay the fee for one transaction.
- **Nobody ever needs your 24 words, your password, or access to your computer.** Anyone who asks is trying to rob you (see "Scams" below).

## A few words used here

- **Fee rate (sat/vB):** what the network charges, in satoshis ("sats", the smallest unit of bitcoin) per unit of transaction size. Higher when the network is busy.
- **Watch period:** the longest time Gazpacho can be completely off when no tower watches for you. The screen shows it as a date. Opening Gazpacho before that date resets it.
- **Watcher:** the part of Gazpacho that keeps working while the app is locked, as long as the computer is on.
- **Tower:** an optional backup service that watches for a cheating host while your computer is off. It never holds your money or your keys.

## Why this happens

Your money in a factory sits behind a chain of transactions that were signed in advance. Each one carries a small fee, paid by the host. When the network is busy, that small fee is not enough, and someone has to add more.

Usually the host does that. Before the factory's end date, the host moves you to a new factory or closes your channel and pays the fees. If the host disappears, the end date protects you: from that date, transactions that pay you become valid, and Gazpacho sends them.

You are "stuck" when a transaction that pays you needs a higher fee than it carries, and you have no bitcoin outside the factory to add one.

## What the screen tells you

| What you see | What it means | What you can do |
|---|---|---|
| **Nothing to do** | Your money is moving. | Keep Gazpacho running. |
| **Waiting for the end date** | The host has gone quiet. From the end date your money can be paid out without the host. | Keep Gazpacho running, or open it before the watch date shown. |
| **Waiting on fees** | A transaction that pays you is waiting for the network to get cheaper. The amount shown as **late** is safe but slow. Any amount shown as **at risk** is explained on the screen. | Wait, or use one of the two ways below. |
| **Waiting on fees, with a deadline** | A payment on its way to you must be claimed by the date shown, or it can go back to the sender. | Use Way 1 (a small coin) well before the date, and keep Gazpacho open and unlocked. A helper can push only part of the way: the last steps need your own app. |

The screen always splits your money into **late** (it will come, just slowly) and **at risk** (it can be lost), with the amount and any date.

## Way 1: receive a small coin

1. Press **Show an address**. Gazpacho shows an address of this wallet and the amount it needs.
2. Ask someone to send at least that amount, or move it from another wallet of yours. **Ask the sender to pay a normal fee for the current network.** In a busy period a cheap transfer gets stuck too.
3. Wait for **one confirmation**. On a quiet day that takes about ten minutes; in a busy period it can take longer, depending on the fee the sender paid. The coin cannot be used before that.
4. Gazpacho uses the coin to add the fee and shows you the cost before it spends anything. What is not spent stays in your wallet.

**Use the amount on the screen.** As a rough idea only, one stuck transaction needs at least: nothing, or a few hundred sats, at 1 sat/vB; about 3,000 to 9,000 sats at 10 sat/vB; about 16,000 to 46,000 at 50 sat/vB; about 64,000 to 184,000 at 200 sat/vB. If someone is deliberately blocking the transaction, it can be several times more. The way out can take several transactions, one after another, and each needs its own fee.

## Way 2: ask a helper to pay the fee

A helper is someone with bitcoin and their own software (for example Bitcoin Core) who is willing to pay a fee for you.

1. Press **Share this transaction**. Gazpacho shows one transaction, as a long code and a QR code, and a short note for the helper.
2. Send it to the helper.
3. The helper attaches a small transaction of their own that pays the fee (the note tells them how).

What the helper **can** do with it: send it to the network, with or without a fee, or not at all.

What the helper **cannot** do: change who gets paid, take your money, or sign anything for you.

What the helper **learns**: the amounts, where your money goes, and that it is yours. Some of these transactions also show **other members'** amounts and addresses; the screen tells you when. Treat it like showing someone a bank statement.

What you **trust** the helper for: to actually do it, and to keep quiet about it. There is no safe way to pay a helper in advance, so pay afterwards, or ask a friend. A helper saying "done" proves nothing: check the Get unstuck screen.

In this version of Gazpacho, the screen only lets you share transactions that can never go out of date, and never anything that could cost you money if it were sent at the wrong time.

[MILESTONE-ONLY] MT-75, Only never-replaced transactions are shareable (the guide's promise). Here: "can never go out of date" in Way 2. Real 1.0: with sales and replaceable leaves a shared transaction is treated as published, and the guide says what sharing then holds back. Designed: `docs/notes/get-unstuck.md` 5.7.

## When neither way helps

- **A payment with a deadline**, while Gazpacho is locked, closed or off. Only your unlocked app can claim it. Open Gazpacho.
- **Your own channel transaction**, if you left the factory yourself. Only your app can add its fee. Use Way 1.
- **Nothing running.** If Gazpacho, its watcher and any tower are all off past the watch date, a dishonest host can take money from your channel. Neither way helps with that; only running does.

## Scams

- Nobody needs your **24 words** or your **password** to help you. Ever.
- **Type your password only into Gazpacho, on your own computer.** Sharing a transaction asks for it so that nobody can rush you; if someone is telling you what to type, stop.
- **Gazpacho's developers never contact you by email, chat or phone, and Gazpacho never asks for your 24 words, your password or a file anywhere outside itself.** Anyone who reaches you elsewhere saying they are "support" is not. A message elsewhere that claims to be from your host may come from anyone: Gazpacho cannot check it, so treat it as a stranger's.
- Nobody needs to **control your computer**, or have you **install** anything.
- Never **send a file**: not your wallet, not a backup, not anything from Gazpacho's folder.
- Never **paste or run** a transaction, a command or a program someone gives you.
- Nobody needs you to **send bitcoin first** to "unlock" your money.
- Get Gazpacho only from its real site.
- The only thing a helper ever needs is the one transaction the Get unstuck screen shows.

## If you can only wait

Most of the time your money still comes to you; it may take days in a very busy period. For that to hold:

- Keep Gazpacho running, or open it before each watch date the screen shows. **Never opening it at all can lose money** if the host cheats and no tower is watching.
- A payment with a deadline can be lost by waiting. The screen shows its date.
- If the host was late, waiting can cost you the host's late bonus, never your balance.
