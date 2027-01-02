# What the page says of every channel and payment state

What a person is shown for each state the program knows, sender and receiver. The states come from the code's own lists; the API's names for them are `spec/local-api.md` 17.2; the words are `web/js/words.js`. `ctest program_pay_states` holds the three together and fails when a state has no words here or there. `tests/web/payment-states.spec.mjs` walks these same tables in a browser and looks for the words on the page.

Three rules stand over all of them:

1. A channel that is there is shown, whatever its state, with what follows. An amount that is not known is "Not shown", never 0. "You have no channel yet" is said only when there is none.
2. "You can send up to" and "You can receive" stand only beside a channel that pays, or will when its host is back.
3. What is not known is called that. Only a payment that is over, with its amount back, is a failure.

## Channels

<!-- table channels -->
| In the node | In the API | What it is | What follows |
|---|---|---|---|
| `(none)` | `unknown` | Gazpacho cannot say what your channel is doing now. | It cannot pay or receive until that is known. What is yours in it stays yours. |
| `GZ_CST_LIVE` | `live` | Your channel is ready. | You can pay and receive. |
| `GZ_CST_HOST_AWAY` | `host_offline` | Your host is not connected. | You can pay and receive again when it is back. |
| `GZ_CST_OPENING` | `opening` | Your channel is not ready yet. | You can pay and receive once its factory is live and your host has set the channel up. Keep the app open. |
| `GZ_CST_CHECKING` | `checking_chain` | Gazpacho is checking the chain. | It has just started. You can pay and receive once the chain servers have answered. |
| `GZ_CST_NOT_BOUND` | `not_running` | Your channel is not running. | Gazpacho could not set it up when it started, so it cannot pay or receive now. What is yours in it stays yours. Start Gazpacho again. |
| `GZ_CST_HELD` | `held` | Payments are stopped. | Gazpacho could not take up its record of your payments when it started, so it starts none and follows none. What is yours in your channel stays yours. Start Gazpacho again. |
| `GZ_CST_FUNDING` | `funding_in_doubt` | Payments are stopped. | Gazpacho cannot count on the funding of your factory now. Home says what happened and what follows. |
| `GZ_CST_CLOSING` | `closing` | Your channel is closing. | You asked your host to close it, so it cannot pay or receive any more. What is yours in it is paid to you on the chain. Keep the app open. |
| `GZ_CST_STOPPED` | `stopped` | Your channel is stopped. | It cannot pay or receive any more. What is yours in it stays yours. It is paid out at the end date of your factory, or earlier if you leave. |
| `GZ_CST_RESTORED` | `restored` | Your channel came back from a backup. | Gazpacho may not know its latest state, so it cannot pay or receive. Gazpacho asks your host to close it. Keep the app open. |
| `GZ_CST_FROZEN` | `frozen` | Your channel is stopped. | Your factory did not pass a safety check, so Gazpacho leaves it by itself and takes what is yours out on the chain. Keep the app open. |
| `GZ_CST_FAILED` | `failed` | Your channel is stopped. | Your host broke a rule of the channel, so it cannot pay or receive any more. What is yours in it stays yours. It is paid out at the end date of your factory, or earlier if you leave. |
| `GZ_CST_ON_CHAIN` | `on_chain` | Your channel is on the chain. | It has ended, so it cannot pay or receive any more. What is yours in it is paid to you on the chain. Keep the app open until that is done. |
| `GZ_CST_OVER` | not shown | Its factory never came to be, and nothing was ever in it. | |

`live` needs no notice, so its words are not on the page. `(none)` is a channel whose state the node does not give.

## Payments sent

<!-- table sent -->
| State | Title | Label | What is said |
|---|---|---|---|
| `pending` | Sending N sats | On its way | It has not arrived yet. Keep the app open until it is done. |
| `stuck` | Sending N sats | Taking long | It is taking longer than it should. Keep the app open. |
| `done` | Sent N sats | Done | It arrived. |
| `failed` | Not paid: N sats | Did not go through | Nothing was paid. The amount is yours again. |
| `unknown` | Not known if paid: N sats | Not known yet | Gazpacho cannot tell yet whether it arrived. It was on its way when Gazpacho last followed it. Do not pay this another way until you know. |

## Payments received

<!-- table received -->
| State | Title | Label | What is said |
|---|---|---|---|
| `pending` | Arriving: N sats | On its way | It has not arrived yet. Keep the app open until it is done. |
| `stuck` | Arriving: N sats | Taking long | It is taking longer than it should. Keep the app open. |
| `done` | Received N sats | Done | It arrived in your channel. |
| `failed` | Not received: N sats | Did not go through | This payment did not arrive. You have received nothing from it. |
| `unknown` | Not known if received: N sats | Not known yet | Gazpacho cannot tell yet whether it arrived. It was on its way when Gazpacho last followed it. |

`pending`, `done`, `failed` and `stuck` are `GZ_PAY_ST_*`. `unknown` is a payment that was on its way when it was last saved and that nothing follows in this run (the payment engine, or its channel, did not start), and any state the program does not know. In two cases more is said:

- On its way or taking long, its channel on the chain. Sent: "Your channel is on the chain, so this payment ends there. Gazpacho does not know yet whether it arrives or its amount comes back to you. Do not pay this another way until you know." Received: "Your channel is on the chain, so this payment ends there. Gazpacho does not know yet whether it arrives."
- Taking long, and the channel may be needed on the chain: "If your host does not answer, Gazpacho settles it on the chain."

A failed payment that was sent says its reason first, when it is one of the named ones below. It shows no fee and no total: nothing was paid.

## Invoices

<!-- table invoices -->
| State | Label | What is said |
|---|---|---|
| `open` | Waiting to be paid | Send this text to whoever pays you. It can be paid once. |
| `expired` | Too old to pay | It was not paid in time. You have received nothing from it. |
| `pending` | Arriving | It has not arrived yet. Keep the app open until it is done. |
| `stuck` | Taking long | It is taking longer than it should. Keep the app open. |
| `done` | Paid | It arrived in your channel. |
| `unknown` | Not known yet | Gazpacho cannot tell yet whether it arrived. It was on its way when Gazpacho last followed it. |

An invoice whose last try failed is `open` again while it is in time, stays in the list, and says so: "The last try to pay it did not arrive, and you have received nothing from it. It can still be paid." An open invoice on a channel that does not pay says "Nobody can pay it now." with the channel's words.

## Why a payment is refused, or failed

"Refused" is the `reason` of a review and the error of a payment that is not made. "Failed" is the `reason` of a payment that was made and came back. `-`: it never refuses one. With numbers, the page says them in place of these words.

<!-- table why -->
| In the engine | Refused | Failed | What is said |
|---|---|---|---|
| `GZ_PAY_WHY_NONE` | - | `payment_failed` | It did not go through. |
| `GZ_PAY_WHY_NOT_AN_INVOICE` | `not_an_invoice` | `payment_failed` | This is not a whole Lightning invoice. Copy all of it and try again. |
| `GZ_PAY_WHY_EXPIRED` | `expired` | `expired` | This invoice is too old. Ask for a new one. |
| `GZ_PAY_WHY_NO_CHANNEL` | `no_channel` | `payment_failed` | You have no channel to pay or receive with yet. |
| `GZ_PAY_WHY_NOT_ENOUGH_BALANCE` | `not_enough_balance` | `not_enough_balance` | This is more than you can send. |
| `GZ_PAY_WHY_BELOW_PAYMENT_MIN` | `below_payment_min` | `below_payment_min` | This is less than your factory lets one payment be. |
| `GZ_PAY_WHY_ABOVE_PAYMENT_MAX` | `above_payment_max` | `above_payment_max` | This is more than your factory lets one payment be. |
| `GZ_PAY_WHY_OVER_ROUTING_LIMIT` | `over_routing_limit` | `over_routing_limit` | The fee is more than the most you pay for one. |
| `GZ_PAY_WHY_TOO_CLOSE_TO_END` | `too_close_to_end` | `too_close_to_end` | Your factory ends too soon for this payment. |
| `GZ_PAY_WHY_HOST_OFFLINE` | `host_offline` | `host_offline` | Your host is not connected. Try again when it is back. |
| `GZ_PAY_WHY_FAILED` | - | `payment_failed` | It did not go through. |
| `GZ_PAY_WHY_ABOVE_RECEIVABLE` | `above_receivable` | `payment_failed` | This is more than your channel can receive now. |
| `GZ_PAY_WHY_PATH_DELAY` | - | `payment_failed` | It did not go through. |
| `GZ_PAY_WHY_ALREADY_PAID` | `already_paid` | `payment_failed` | You have paid this invoice, or a payment of it is on its way. It is never paid twice. |
| `GZ_PAY_WHY_LOCKING` | `wallet_locking` | `payment_failed` | Gazpacho is about to lock, so it starts no payment. |
| `GZ_PAY_WHY_TOO_MANY_PENDING` | `too_many_pending` | `payment_failed` | 4 payments are still on their way. Wait for one to finish. |
| `GZ_PAY_WHY_CHANNEL_REFUSED` | `channel_refused` | `payment_failed` | Your channel did not take this payment. Nothing was sent. |
| `GZ_PAY_WHY_RECORDS_FULL` | `records_full` | `payment_failed` | Gazpacho cannot keep a record of one more payment yet. |
| `GZ_PAY_WHY_EXPIRES_TOO_LATE` | `expires_too_late` | `payment_failed` | Ask for an invoice that is good for 7 days or less. |
| `GZ_PAY_WHY_MAYBE_PAID` | `maybe_paid` | `payment_failed` | You may have paid this invoice before, and the record of it is gone. Ask for a new invoice that is good for 7 days. |

## The saved records

What the engine saves for a payment or an invoice, and what a person sees of it. With the engine running, its own view decides; with none, the record is all there is.

<!-- table records -->
| In the record | With the engine running | Without it |
|---|---|---|
| `GZ_PAY_OUT_PENDING` | `pending`, or `stuck` once it is late | `unknown` |
| `GZ_PAY_OUT_DONE` | `done` | `done` |
| `GZ_PAY_OUT_FAILED` | `failed` | `failed` |
| `GZ_PAY_INV_OPEN` | an open or expired invoice; `failed` beside it once a try came back | the same |
| `GZ_PAY_INV_HELD` | `pending` or `stuck` | `unknown` |
| `GZ_PAY_INV_PAID` | `done` | `done` |
| `GZ_PAY_IN_NEW` | `pending` | `unknown` |
| `GZ_PAY_IN_FORWARDED` | the host's own, not shown to a member | the same |
| `GZ_PAY_IN_RELEASED` | `pending` until it is credited, then `done`; `stuck` once it is late | `unknown` |
| `GZ_PAY_IN_FAILING` | an open or expired invoice, `failed` once it is back | the same |
| `GZ_PAY_IN_EXT` | the host's own, not shown to a member | the same |
