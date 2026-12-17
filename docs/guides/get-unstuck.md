# Get unstuck: when your money is waiting on fees and you have no coins

**DRAFT: not available in the program yet.** This guide describes a screen that is designed but not built (`docs/notes/get-unstuck.md`). Amounts and wording may change.

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

## The short version

- **Your money is not lost.** If Gazpacho shows "waiting on fees", the transactions that pay you are already signed and stored on your device. Nobody can change who they pay.
- **Waiting always works in the end.** Busy times on the Bitcoin network pass. When fees fall, the transactions confirm by themselves while the app is running.
- **You can speed things up in two ways:** receive a small amount of bitcoin into this wallet, or ask someone you trust to pay the fee for one transaction.
- **Nobody ever needs your 24 words, your password, or remote access to your computer.** Anyone who asks for them is trying to rob you.

## Why this happens

Your money in a factory sits behind a chain of transactions that were signed in advance. Each one carries a small fee, paid by the host. When the network is busy, that small fee is not enough, and someone has to add more.

Usually that someone is the host. Before the factory's end date, the host moves you to a new factory or closes your channel and pays the fees. If the host disappears, the factory's end date protects you: from that date, transactions that pay you become valid, and the app sends them.

You are only "stuck" when a transaction that pays you needs a higher fee than it carries, and you have no bitcoin outside the factory to add one.

## What the app tells you

The **Get unstuck** screen shows one of these:

| What you see | What it means | What you can do |
|---|---|---|
| **Nothing to do** | Your money is moving. | Keep the app running. |
| **Waiting for the end date** | The host has gone quiet. From the end date your money can be paid out without the host. | Keep the app running, or open it at least once in each watch period (shown on the screen). |
| **Waiting on fees** | A transaction that pays you is waiting for the network to get cheaper. Your money is safe, but late. | Wait, or use one of the two ways below. |
| **Waiting on fees, with a deadline** | The same, but a payment that was on its way to you has a deadline. If the deadline passes, that payment can go back to the sender. | Use the first way below (a small coin) before the date shown. A helper can push only part of the way: the last steps need your own app. |

The screen always says which of your money is only **late** and which is **at risk**, with the amount and any date.

## Way 1: receive a small coin

1. Press **Show an address**. The app shows an address of this wallet and the amount it needs.
2. Ask someone to send at least that amount to the address, or move it from another wallet of yours.
3. Wait for **one confirmation** (about ten minutes on a normal day). The coin cannot be used before that.
4. The app uses the coin to add the fee and shows you the cost before it spends anything.

The amount depends on how busy the network is. As a rough guide for one transaction: nothing, or a few hundred sats, at about 1 sat/vB; about 3,000 sats at 10 sat/vB; about 16,000 sats at 50 sat/vB; about 64,000 sats at 200 sat/vB. The screen shows the real figure for now.

What is not spent on the fee stays in your wallet.

## Way 2: ask a helper to pay the fee

A helper is someone with bitcoin and their own software (for example Bitcoin Core) who is willing to pay a fee for you.

1. Press **Share this transaction**. The app shows one transaction, as a long code and as a QR code, and a short note for the helper.
2. Send it to the helper.
3. The helper attaches a small transaction of their own that pays the fee (the note tells them how).

What the helper **can** do with it: send it to the network, with or without a fee.

What the helper **cannot** do: change who gets paid, take your money, or sign anything for you. The transaction pays you whatever they do.

What the helper **learns**: the amounts, where your money goes, and that it is yours. Treat it like showing someone a bank statement.

What you **trust** the helper for: to actually do it, and to keep quiet about it. If you pay a helper in advance, you trust them to do the work. There is no way to make that safe, so pay afterwards, or ask a friend.

The app only lets you share transactions that are safe to share: the ones that can never become out of date. It never shows you anything that could cost you money if sent at the wrong time.

## When neither way helps

- **A payment with a deadline**, while the app is locked or you are away. Only your unlocked app can claim it. Open the app.
- **Your own channel transaction** (if you left the factory yourself). Only your app can add its fee. Use Way 1.
- **If the app is never opened.** Your money waits, but someone holding your penalty data (this app, its watcher, or a tower) must still run at least once in each watch period. The screen shows that period.

## Scams to watch for

- Nobody needs your **24 words** or your **password** to help you. Ever.
- Nobody needs to **control your computer** or install anything on it.
- Nobody needs you to **send bitcoin first** to "unlock" your money.
- The only thing a helper needs is the one transaction the app shows on the **Get unstuck** screen. If someone asks for anything else, stop.

## If you do nothing

Your money still comes to you. It may take longer, sometimes days in a very busy period. Keep the app running, or open it at least once in each watch period, and it will send the transactions when fees fall.
