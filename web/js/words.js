// SPDX-License-Identifier: MIT
/* The interface holds the wording; the program returns codes and numbers
   (spec/local-api.md 1). A code without wording here is shown as
   "unknown state", never as success (6). */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util;

  /* 14.3, interface rules 3 to 5: what each signing setting does, in the words the person reads */
  var LOCKED_SEAT = "Not taking part until you mark ready again: your app told the host this seat is locked.";
  var signing = {
    at_join: "Gazpacho asks for your password when you mark ready in a lobby. Only then does it make that lobby's signing key, and only for the terms you readied for; it forgets the key when that check ends. While Gazpacho is unlocked it still holds your wallet's seed, so this stops signing you did not mean, not someone who controls this computer.",
    auto: "Gazpacho signs in every lobby you are ready in, by itself, whenever it is unlocked."
  };
  var signingNames = { at_join: "Ask for my password when I mark ready", auto: "Sign by itself in every lobby I am ready in", when_unlocked: "Sign while signing is unlocked" };
  var SIGNING_SAVED = "Saved. This takes effect the next time Gazpacho starts; until then it keeps signing as it does now.";

  var errors = {
    unreachable: "Gazpacho is not answering. Check that the program is still running on this computer.",
    not_signed_in: "You are signed out. Type your password to go on.",
    wallet_locked: "The wallet is locked. Type your password to unlock it.",
    wrong_passphrase: "That password is not right. Nothing was done.",
    passphrase_not_checked: "Gazpacho could not check the password just now. It was not counted as wrong. Try again.",
    passphrases_differ: "The two passwords are not the same. Type them again.",
    no_wallet: "There is no wallet here yet.",
    wallet_exists: "A wallet already exists here.",
    wallet_restoring: "This wallet is still being restored. Wait until it has current data.",
    bad_code: "That code did not work. It may be mistyped, already used or more than 10 minutes old.",
    code_expired: "That code is more than 10 minutes old. Ask the program for a new one.",
    too_many_attempts: "Too many wrong codes. Every unused code was cancelled. Ask the program for a new one.",
    token_used: "This start link was already used.",
    fresh_sign_in_needed: "Gazpacho needs your password again for this.",
    confirm_mismatch: "What this page showed you no longer matches what Gazpacho would do. Nothing was done. Look again and repeat it.",
    request_id_reused: "The page repeated an old request by mistake. Nothing was done. Try again.",
    changed_elsewhere: "This was changed in another window. Nothing was saved. The page shows the newer values now.",
    paused: "Gazpacho is paused: it joins and signs nothing new. Resume first.",
    signing_now: "Gazpacho is signing right now. Try again in a few seconds.",
    chain_in_doubt: "Gazpacho cannot trust its view of the chain right now, so it will not do this. See Connections.",
    node_busy: "Gazpacho is still saving your last request. Nothing is lost. Try again: the same request is never done twice.",
    view_pending: "It was done; Gazpacho is still catching up on showing it. Try again: the same request is answered, never done twice.",
    coins_unknown: "Gazpacho cannot tell right now whether the wallet's coins cover this. Try again in a moment.",
    request_in_progress: "That request is still being answered. Try again in a moment: it is never done twice.",
    node_stopped: "Gazpacho's node stopped and is starting again from its saved files. Try again in a moment.",
    internal: "Something went wrong inside Gazpacho. Nothing was done.",
    bad_value: "One of the values is outside what Gazpacho accepts.",
    unknown_field: "This page and the program do not match. Reload the page.",
    missing_field: "This page and the program do not match. Reload the page.",
    bad_json: "This page and the program do not match. Reload the page.",
    not_found: "Gazpacho no longer knows this item. It may have ended, or the program was restarted.",
    not_in_this_release: "This is not in this release.",
    too_many_streams: "Too many windows are following this app.",
    other_user: "This computer account may not use Gazpacho's page.",
    not_setup_call: "Finish setting up the wallet first.",
    not_files_behind_call: "Choose what to do with these files first.",
    not_files_behind: "These files are not older than the wallet's last saved state any more.",
    hosting_lobby_open: "You are hosting a lobby that is still open. Cancel it before you lock: a locked wallet cannot answer its members.",
    hosting_duty_pending: "Gazpacho cannot lock now: you are hosting, and a locked host cannot answer its members. It stays unlocked while your hosted factories run.",
    bad_words: "These are not 24 valid words.",
    below_floor: "Gazpacho does not accept fewer confirmations than its own floor.",
    not_open: "This lobby is not open any more.",
    conditions_not_met: "This lobby does not fit your conditions. Nothing was joined.",
    host_rate_too_low: "This host pre-pays too little for getting your money out. Nothing was joined.",
    claim_delay_out_of_bounds: "The time this host gives you to claim a payment on the chain is outside what Gazpacho accepts. Nothing was joined.",
    fits_only_now: "This lobby fits only at the host's current values, and the host may move them. Nothing was joined.",
    terms_changed: "The host changed a value since you looked. Read the terms again, then join.",
    already_in_lobby: "This build of Gazpacho allows one joined lobby at a time, and you are in one.",
    needs_invitation: "This lobby needs an invitation.",
    host_unreachable: "The host is not answering. Nothing was joined.",
    lobby_full: "Every seat in this lobby is taken.",
    closed_seat_followed: "Your wallet still watches an earlier seat of yours in this lobby. That seat closed: you left, the host removed you, the lobby ended, or the seat was lost at a restore. A start of that seat is not settled yet: it was abandoned, or it is still open. You can join again once it is settled for good. Nothing was joined.",
    host_avoided: "This host is on your list of hosts to avoid.",
    not_joined: "You are not in this lobby.",
    too_late: "Too late: signing has begun. Signatures already sent cannot be called back.",
    bad_host_address: "That is not a host address. It is the host's key, then @, then its address and port.",
    wrong_network: "That host is on another network.",
    draft_changed: "The terms changed since the preview. Look at the preview again.",
    funds_short: "This wallet does not hold enough coins to fund the lobby at its target.",
    already_hosting: "This build of Gazpacho allows one hosted lobby at a time, and you are hosting one.",
    below_minimum: "Fewer members are ready than the lobby's minimum, so it cannot start yet.",
    frozen: "The ready check has run. Nothing about the seats can change now.",
    not_host: "This lobby is not one you host.",
    weak_passphrase: "This password is not strong enough.",
    /* Slice 1.5: recovering a hosted factory (15.6), leaving alone (16.3), a stuck funding (15.7) */
    preview_expired: "The plan changed since you looked (a new block or a new address). Nothing was sent. Look at the new plan.",
    not_yet: "Nothing to take back yet: the next output is not due.",
    member_owed: "Every output left has a member below it who is owed. Nothing can be taken back by you.",
    nothing_to_recover: "Nothing is left to take back. This factory is done.",
    payout_tree: "This factory pays its members at the end. There is nothing for you to take back by a timeout.",
    no_recovery_plan: "This factory went live before automatic recovery existed. Recover it by hand.",
    not_live: "This factory is not live (it is waiting for its funding, or it has ended). Nothing to take back.",
    not_host_factory: "You do not host this factory.",
    not_recovering: "No recovery has started for this factory.",
    host_factory: "You host this factory. Use Recover instead.",
    already_exiting: "Leaving this factory has already started.",
    not_tree_half: "This factory holds something of yours that this build cannot take out by leaving alone.",
    no_exit_plan: "Gazpacho has no plan for leaving this factory yet. Nothing was sent.",
    no_such_factory: "Gazpacho does not know this factory.",
    not_waiting: "This funding is not waiting to confirm any more.",
    no_speed_up_handle: "This funding has no output Gazpacho can use to speed it up. Wait, or let the deadline release everyone."
  };

  /* Payments (17): why an invoice cannot be paid or made, in place of `errors` where a code means something else there */
  var payErrors = {
    unreachable: "Gazpacho did not answer. It may have been done. Press the button again: it asks about the same one, and nothing is done twice.",
    empty: "Paste an invoice first.",
    not_an_invoice: "This is not a whole Lightning invoice. Copy all of it and try again.",
    wrong_network: "This invoice is for another network.",
    expired: "This invoice is too old. Ask for a new one.",
    no_channel: "You have no channel to pay or receive with yet.",
    not_live: "Your channel cannot do this now, or the invoice is from someone your host cannot reach.",
    host_offline: "Your host is not connected. Try again when it is back.",
    not_enough_balance: "This is more than you can send.",
    too_close_to_end: "Your factory ends too soon for this payment.",
    above_payment_max: "This is more than your factory lets one payment be.",
    below_payment_min: "This is less than your factory lets one payment be.",
    over_routing_limit: "The fee is more than the most you pay for one.",
    too_many_pending: "4 payments are still on their way. Wait for one to finish.",
    already_paid: "You have paid this invoice, or a payment of it is on its way. It is never paid twice.",
    expires_too_late: "Ask for an invoice that is good for 7 days or less.",
    maybe_paid: "You may have paid this invoice before, and the record of it is gone. Ask for a new invoice that is good for 7 days.",
    records_full: "Gazpacho cannot keep a record of one more payment yet.",
    wallet_locking: "Gazpacho is about to lock, so it starts no payment.",
    channel_refused: "Your channel did not take this payment. Nothing was sent.",
    review_expired: "What you saw of this invoice is no longer good. Look at it again, then pay.",
    bad_amount: "This amount cannot be asked for. Try a smaller one.",
    above_receivable: "This is more than your channel can receive now.",
    payment_failed: "It did not go through."
  };
  function payText(code, p) {
    p = p || {};
    if (code === "not_enough_balance" && typeof p.needed_sat === "number") return "It needs " + u.sats(p.needed_sat) + " with the fee. You can send " + u.sats(p.can_send_sat) + ".";
    if (code === "above_receivable" && typeof p.can_receive_sat === "number") return "Your channel can receive " + u.sats(p.can_receive_sat) + " now. You asked for " + u.sats(p.amount_sat) + ".";
    if (code === "over_routing_limit" && typeof p.fee_sat === "number") return "The fee is " + u.sats(p.fee_sat) + ". The most you pay for one this size is " + u.sats(p.limit_sat) + ".";
    if (code === "records_full" && typeof p.free_at === "number") return payErrors.records_full + " You can pay again after " + u.when(p.free_at) + (p.free_block ? " and block " + u.number(p.free_block) : "") + ".";
    if (code === "records_full" && p.pending) return u.count(p.pending, "payment is", "payments are") + " still on the way. You can pay again when one ends.";
    if (code === "not_live" && p.channel_state && !pays(p.channel_state)) return channelText(p.channel_state).join(" ");
    if (code === "not_live" && p.channel_state) return "Your host cannot reach whoever made this invoice.";
    return payErrors[code] || errorText({ code: code, params: p });
  }
  /* The states of a payment, an invoice and a channel (17.2). The table of them all, with these very words, is
     docs/ux/PAYMENT-STATES.md; ctest program_pay_states and tests/web/payment-states.spec.mjs hold the two and the
     program's own lists together: a state with no words here fails them. */
  var payStates = { pending: "On its way", done: "Done", failed: "Did not go through", stuck: "Taking long", unknown: "Not known yet" };
  var invoiceStates = { open: "Waiting to be paid", expired: "Too old to pay", pending: "Arriving", done: "Paid", stuck: "Taking long", unknown: "Not known yet" };
  var payTitles = {
    sent: { pending: "Sending", stuck: "Sending", done: "Sent", failed: "Not paid:", unknown: "Not known if paid:" },
    received: { pending: "Arriving:", stuck: "Arriving:", done: "Received", failed: "Not received:", unknown: "Not known if received:" }
  };
  var paySentences = {
    sent: {
      pending: "It has not arrived yet. Keep the app open until it is done.",
      stuck: "It is taking longer than it should. Keep the app open.",
      done: "It arrived.",
      failed: "Nothing was paid. The amount is yours again.",
      unknown: "Gazpacho cannot tell yet whether it arrived. It was on its way when Gazpacho last followed it. Do not pay this another way until you know."
    },
    received: {
      pending: "It has not arrived yet. Keep the app open until it is done.",
      stuck: "It is taking longer than it should. Keep the app open.",
      done: "It arrived in your channel.",
      failed: "This payment did not arrive. You have received nothing from it.",
      unknown: "Gazpacho cannot tell yet whether it arrived. It was on its way when Gazpacho last followed it."
    }
  };
  var invoiceSentences = {
    open: "Send this text to whoever pays you. It can be paid once.",
    expired: "It was not paid in time. You have received nothing from it.",
    pending: paySentences.received.pending, stuck: paySentences.received.stuck, done: paySentences.received.done, unknown: paySentences.received.unknown
  };
  /* A channel: what it is, and what follows. live: nothing to say. */
  var channelStates = {
    live: ["Your channel is ready.", "You can pay and receive."],
    host_offline: ["Your host is not connected.", "You can pay and receive again when it is back."],
    opening: ["Your channel is not ready yet.", "You can pay and receive once its factory is live and your host has set the channel up. Keep the app open."],
    checking_chain: ["Gazpacho is checking the chain.", "It has just started. You can pay and receive once the chain servers have answered."],
    not_running: ["Your channel is not running.", "Gazpacho could not set it up when it started, so it cannot pay or receive now. What is yours in it stays yours. Start Gazpacho again."],
    held: ["Payments are stopped.", "Gazpacho could not take up its record of your payments when it started, so it starts none and follows none. What is yours in your channel stays yours. Start Gazpacho again."],
    funding_in_doubt: ["Payments are stopped.", "Gazpacho cannot count on the funding of your factory now. Home says what happened and what follows."],
    closing: ["Your channel is closing.", "You asked your host to close it, so it cannot pay or receive any more. What is yours in it is paid to you on the chain. Keep the app open."],
    stopped: ["Your channel is stopped.", "It cannot pay or receive any more. What is yours in it stays yours. It is paid out at the end date of your factory, or earlier if you leave."],
    restored: ["Your channel came back from a backup.", "Gazpacho may not know its latest state, so it cannot pay or receive. Gazpacho asks your host to close it. Keep the app open."],
    frozen: ["Your channel is stopped.", "Your factory did not pass a safety check, so Gazpacho leaves it by itself and takes what is yours out on the chain. Keep the app open."],
    failed: ["Your channel is stopped.", "Your host broke a rule of the channel, so it cannot pay or receive any more. What is yours in it stays yours. It is paid out at the end date of your factory, or earlier if you leave."],
    on_chain: ["Your channel is on the chain.", "It has ended, so it cannot pay or receive any more. What is yours in it is paid to you on the chain. Keep the app open until that is done."],
    unknown: ["Gazpacho cannot say what your channel is doing now.", "It cannot pay or receive until that is known. What is yours in it stays yours."]
  };
  function channelText(state) { return channelStates[state] || channelStates.unknown; }
  function pays(state) { return state === "live" || state === "host_offline"; }
  function payTitle(p) { return (payTitles[p.direction][p.state] || payTitles[p.direction].unknown) + " " + u.sats(p.amount_sat); }
  function payStateText(p) {
    var s = paySentences[p.direction], text = s[p.state] || s.unknown, going = p.state === "pending" || p.state === "stuck";
    if (going && p.channel_state === "on_chain") {
      return p.direction === "sent" ? "Your channel is on the chain, so this payment ends there. Gazpacho does not know yet whether it arrives or its amount comes back to you. Do not pay this another way until you know."
        : "Your channel is on the chain, so this payment ends there. Gazpacho does not know yet whether it arrives.";
    }
    if (p.state === "stuck" && p.may_need_chain) return text + " If your host does not answer, Gazpacho settles it on the chain.";
    if (p.state === "failed" && p.direction === "sent" && p.reason && p.reason !== "payment_failed") return payText(p.reason) + " " + text;
    return text;
  }
  function invoiceStateText(i) {
    if (i.state === "open" && !pays(i.channel_state)) return "Nobody can pay it now. " + channelText(i.channel_state)[0];
    if (i.state === "pending" || i.state === "stuck") return payStateText({ direction: "received", state: i.state, channel_state: i.channel_state, may_need_chain: false });
    return (i.state === "open" && i.last_try_failed ? "The last try to pay it did not arrive, and you have received nothing from it. It can still be paid. " : "") +
      (invoiceSentences[i.state] || invoiceSentences.unknown);
  }
  /* 1: an error of POST /payments that says nothing was paid. Any other (no answer, a busy node, a session that ended)
     leaves it open, and is never called a failure. */
  function notPaid(code) {
    return code === "wrong_passphrase" || code === "passphrase_not_checked" || code === "rate_limited" || code === "confirm_mismatch" || code === "missing_field" ||
      (Object.prototype.hasOwnProperty.call(payErrors, code) && code !== "unreachable" && code !== "payment_failed");
  }

  function errorText(e) {
    var p = e && e.params ? e.params : {}, code = e && e.code ? e.code : "internal";
    if (code === "rate_limited") {
      return typeof p.retry_after_s === "number"
        ? "Too many tries. Wait " + waitText(p.retry_after_s) + " and try again."
        : "Too many tries. Wait a moment and try again.";
    }
    if (code === "weak_passphrase") {
      if (p.reason === "too_short") return "This password is too short (" + u.number(p.length) + " of " + u.number(p.minimum) + " characters).";
      if (p.reason === "too_long") return "This password is too long.";
      if (p.reason === "too_common") return "This password is too common. Choose another.";
      if (p.reason === "names_the_wallet") return "This password names the wallet. Choose another.";
      if (p.reason === "uses_the_words") return "This password uses your 24 words. Choose another.";
    }
    if (code === "bad_words") {
      if (typeof p.position === "number") return "Word " + p.position + " is not in the word list. Check the spelling on your paper.";
      return "These 24 words do not belong together. One of them is wrong or out of order. Check them against your paper.";
    }
    if (code === "conditions_not_met" && Array.isArray(p.failures) && p.failures.length) {
      return "This lobby does not fit your conditions. " + failuresText(p.failures) + " Nothing was joined.";
    }
    if (code === "host_rate_too_low" && typeof p.offered_sat_per_kvb === "number") {
      return hostRateText(p.offered_sat_per_kvb, p.minimum_sat_per_kvb) + " Nothing was joined.";
    }
    if (code === "claim_delay_out_of_bounds" && typeof p.offered_blocks === "number") {
      return claimDelayText(p.offered_blocks, p.bound_blocks) + " Nothing was joined.";
    }
    if (code === "below_minimum" && typeof p.ready === "number") {
      return u.number(p.ready) + " ready; the lobby needs " + u.number(p.minimum) + " to start.";
    }
    if (code === "node_stopped" && p.reason === "stopping") return "Gazpacho is shutting down.";
    if (code === "not_yet" && typeof p.first_valid_height === "number") return "Nothing to take back yet. The next output is due from block " + u.number(p.first_valid_height) + ".";
    if (code === "member_owed" && Array.isArray(p.members) && p.members.length) return errors.member_owed + " (" + u.count(p.members.length, "member", "members") + " owed.)";
    if (code === "bad_value" && e.field === "/fee_rate_sat_per_kvb") return "That rate is below what is already paid, or above what the signer allows.";
    if (code === "not_in_this_release") return "This is not in this build of Gazpacho yet.";
    if (code === "deadline_pending_unwatched") return deadlineRefusalText(p);
    if (code === "already_in_lobby" || errors[code]) return errors[code];
    return "Gazpacho answered with something this page does not know (" + code + "). Nothing is assumed to have worked.";
  }

  function waitText(s) {
    if (s < 90) return u.plural(Math.max(1, Math.ceil(s)), "second");
    return u.plural(Math.ceil(s / 60), "minute");
  }

  var conditionNames = {
    profiles: "Lobby types I accept",
    min_members: "Fewest members",
    min_channel_sat: "Smallest channel",
    max_joining_fee_sat: "Joining fee, at most",
    max_fee_base_msat: "Payment fee, fixed part, at most",
    max_fee_ppm: "Payment fee, share, at most",
    min_life_blocks: "Factory life, at least",
    max_life_blocks: "Factory life, at most",
    max_exit_blocks: "Leaving alone takes, at most",
    min_confirmations: "Confirmations before live",
    payment_sizes_sat: "Payment sizes",
    compare_with: "Compare with",
    ready_hint: "Fewest members I sign with",
    min_tree_feerate: "Lowest pre-paid fee rate I accept",
    max_tree_feerate: "Highest pre-paid fee rate I accept",
    planning_feerate: "Fee rate to plan for",
    max_exit_cost_sat: "Most I would pay in fees to get out, at the rate I plan for",
    require_host_reserve: "Require a host reserve"
  };
  var conditionUnits = {
    min_members: "members", min_channel_sat: "sats", max_joining_fee_sat: "sats", max_fee_base_msat: "msat",
    max_fee_ppm: "per million", min_life_blocks: "blocks", max_life_blocks: "blocks", max_exit_blocks: "blocks",
    min_confirmations: "blocks", min_tree_feerate: "sat per 1,000 vB", planning_feerate: "sat per 1,000 vB",
    max_exit_cost_sat: "sats"
  };

  /* terms.md 4.2a: why a lobby does not fit a required host reserve; offered 0: its factories carry none */
  function reserveText(yours, offered) {
    if (!offered) return "The host reserve you require cannot be kept in this lobby's factories.";
    return "The host reserve you require would take more than half your receiving room at your planning rate: it would be " +
      gz.ui.value(yours) + " sats, and this lobby allows at most " + gz.ui.value(offered) + ".";
  }

  /* The join rule: the host's pre-paid rate under the network's minimum (local-api.md 13.4). Not a setting. */
  function hostRateText(offered, least) {
    return "This host pre-pays " + String(offered / 1000) + " sat/vB for getting your money out without its help. " +
      "Gazpacho joins only if the host pre-pays at least " + String(least / 1000) + " sat/vB. This is not one of your settings.";
  }

  /* The claim delay the host signed is outside the network's bounds (terms.md 9). Not a setting.
     `bound` is the floor when the host offers less, the ceiling when it offers more, 0 when the network has none.
     `offered` is 0 when the terms have no such term at all: that is said, never "0 blocks". */
  function claimDelayText(offered, bound) {
    var least = offered < bound;
    return (!offered ? "This host's terms do not say how long you have to claim a payment on the chain if it closes your channel. " :
      "This host gives you " + u.plural(offered, "block") + " to claim a payment on the chain if it closes your channel. ") +
      (!bound ? "Gazpacho has no safe number for this network yet, so it does not join." :
        "Gazpacho joins only if it is " + (least ? "at least " : "at most ") + u.plural(bound, "block") + ".") +
      " This is not one of your settings.";
  }

  /* The same rules, told to a host before it opens (15.1 `warnings`). */
  function hostWarningText(w) {
    if (w.code === "claim_delay_out_of_bounds") {
      return "These terms give members " + u.plural(w.offered_blocks, "block") + " to claim a payment on the chain. " +
        (!w.bound_blocks ? "Members' apps have no safe number for this network yet, so they do not join." :
          "Members' apps join only if it is " + (w.offered_blocks < w.bound_blocks ? "at least " : "at most ") + u.plural(w.bound_blocks, "block") + ".");
    }
    if (w.code !== "host_rate_too_low") return "Gazpacho has a warning this page does not know (" + w.code + ").";
    return "These terms pre-pay " + String(w.offered_sat_per_kvb / 1000) + " sat/vB for members to get out without you. " +
      "Members' apps join only at " + String(w.minimum_sat_per_kvb / 1000) + " sat/vB or more.";
  }

  /* A refusal always carries both numbers (8). */
  function failuresText(failures) {
    return failures.map(function (f) {
      if (f.condition === "require_host_reserve") return reserveText(f.yours, f.offered);
      if (f.condition === "min_host_rate_sat_per_kvb") return hostRateText(f.offered, f.yours);   /* the join rule, not a limit of theirs */
      if (f.condition === "claim_delay_blocks") return claimDelayText(f.offered, f.yours);
      /* a condition may be a list (profiles) or a range (payment_sizes_sat): ui.value shows each kind */
      var name = conditionNames[f.condition] || f.condition, v = gz.ui.value;
      return name + ": your limit is " + v(f.yours) + ", the lobby offers " + v(f.offered) + ".";
    }).join(" ");
  }

  var fitTerms = {
    profile: "Lobby type", members: "Members", channel_sat: "Channel size", joining_fee_sat: "Joining fee",
    fee: "Payment fee", life_blocks: "Factory life", exit_blocks: "Leaving alone takes", confirmations: "Confirmations",
    payment_sizes: "Payment sizes", host_record: "Host's record", host_avoided: "Host avoided",
    people_blocked: "People blocked", move_fee: "Move fee", seat_cost: "Seat cost", receiving_room_fee: "Receiving room fee",
    claim_delay_blocks: "Time to claim a payment on the chain (blocks)",
    tree_feerate_sat_per_kvb: "Pre-paid fee rate (sat per 1,000 vB)",
    min_host_rate_sat_per_kvb: "Pre-paid fee rate, least this app joins at (sat per 1,000 vB)", max_exit_cost_sat: "Worst-case exit cost (sats)",
    host_reserve_sat: "Host reserve (sats)"
  };
  var fitResults = { fits: "Fits", fits_now_only: "Fits only now", fails: "Does not fit", not_compared: "Not compared" };
  var fitClass = { fits: "Fits your conditions", fits_only_now: "Fits only now", does_not_fit: "Does not fit your conditions" };

  /* refused_at_check: which check refused (14.1) */
  var refusedWhich = {
    conditions: "", safety_check: "A fixed safety check failed.",
    fingerprint_differs: "The lobby is not the one you joined: its fingerprint differs.",
    values_differ_from_frozen: "The host's final values differ from the ones frozen at the ready check."
  };
  var stages = {
    open: "Open", ready_check: "Ready check", signing: "Signing", funding: "Waiting for funding", active: "Live",
    cancelled: "Cancelled", failed: "Failed", unknown: "Unknown"
  };
  var seats = {
    none: "Not joined", joining: "Joining…", joined_not_ready: "Joined, not ready", ready: "Ready",
    chosen: "Chosen", not_chosen: "Not chosen", left: "Left", removed: "Removed by the host", refused_by_host: "Refused by the host",
    /* the host's side (15.3) */
    locked: "Locked: out of the count until it marks ready again", refused: "Refused at its own check"
  };
  var rounds = {
    checking: "Checking the proposal", nonces_sent: "First round sent", signed: "Signatures sent", complete: "Complete",
    awaiting_funding: "Waiting for funding", live: "Live", aborted: "Stopped before any signature",
    unfinished: "Did not finish", abandoned: "Abandoned", dead: "Can never be funded"
  };
  var hostRounds = {
    collecting_nonces: "Collecting the first round", collecting_signatures: "Collecting signatures",
    tier_result: "Checking a level", complete: "Every signature is in", collecting_acks: "Collecting confirmations",
    funding: "Funding", funded: "Funded", failed: "Failed"
  };
  var checks = {
    fingerprint_same: "The lobby is the one you joined (same fingerprint)",
    frozen_values_inside_limits: "The host's final values are inside your limits",
    tree_inside_conditions: "The tree offered is inside your conditions",
    safety_checks: "The fixed safety checks pass"
  };
  var funding = {
    not_broadcast: "not published yet", broadcast: "published, not in a block yet", seen: "seen by the chain servers",
    confirming: "confirming", buried: "buried", reorganised_away: "removed by a reorganisation",
    input_spent_elsewhere: "can never confirm: an input was spent elsewhere"
  };
  var factoryStates = {
    awaiting_funding: "Waiting for funding. Not live yet", live: "Live", funding_reorganised: "Funding un-confirmed: signing stopped",
    abandoned: "Start abandoned", dead: "Can never be funded", ended: "Ended",
    exiting: "Leaving alone"
  };
  /* The exit engine's values (spec/local-api.md 16.3; ports/api/exit_names.c is
     the list, and tests/web/check_static.py fails if one has no words here).
     Each says only what the chain shows (owner decision Q10). */
  var exitKinds = {
    tree: "Opens the tree", leaf_kickoff: "Opens your leaf", leaf: "Your leaf", channel: "Your channel",
    sweep: "Takes back the coins", distribution: "The payout"
  };
  var exitSteps = {
    pending: "not reached yet", waiting: "waits until the step before is confirmed", due: "due now",
    sent: "sent, not confirmed yet", confirmed: "confirmed", buried: "buried"
  };
  /* a factory's end, on its screen */
  var exitEnded = {
    unknown: null,
    tree_path_done: "you left alone. Your branch is on chain: every step of it is buried.",
    host_timeout: "your host took back the factory's coins at its end date. You were owed nothing, and nothing was lost.",
    unexplained_spend: "a transaction Gazpacho did not make spent part of the factory's tree. Ask for help.",
    host_timeout_recovered: "the factory's coins came back to this wallet.",
    funding_spent_elsewhere: "the factory's funding was spent by something other than its tree.",
    /* design 2 (spec/exit.md 6.8): tentative words, listed for the owner in #198 */
    all_signed_close: "everyone signed one closing transaction, and it is buried.",
    moved: "its coins moved to a new factory, and the move is buried.",
    left_alone: "you left alone. Your branch is on chain: every step of it is buried.",
    forced_by_host: "before the end date, your host closed your channel on its own, with its latest state, and that is buried. Your balance waits in an output only you can spend.",
    paid_at_end_date: "it reached its end date, and its payouts are buried.",
    distribution_paid: "the payout transaction everyone signed is buried.",
    host_commitment_after_end: "after the end date, your host closed your channel with its latest state, and that is buried.",
    penalty_taken: "your host put an old state of your channel on chain, and your wallet took its coins as the penalty; that is buried.",
    void_funding: "a coin that funded it was spent elsewhere and that is buried, so its tree can never be used.",
    mixed: "its coins were paid out in more than one way; each is buried."
  };
  /* a member's leaving, ended: [class, headline, text] */
  var leaveEnded = {
    unknown: ["warn", "Ended.", "Gazpacho cannot say how. See Activity."],
    tree_path_done: ["ok", "Done.", "Your branch is on chain: every step of it is buried. This factory shows as Ended."],
    host_timeout: ["", "Ended before your branch went on chain.", "Your host's take-back of the factory's coins confirmed first, so the rest of your branch never will. Nothing of yours was inside, so nothing was lost."],
    unexplained_spend: ["bad", "Stopped.", "A transaction Gazpacho did not make spent part of your branch, so leaving cannot go on. Ask for help."],
    host_timeout_recovered: ["", "Ended.", "The factory's coins went back to its host."],
    funding_spent_elsewhere: ["bad", "Stopped.", "The factory's funding was spent by something other than its tree, so your branch cannot go on chain."],
    /* design 2 (spec/exit.md 6.8): tentative words, listed for the owner in #198 */
    all_signed_close: ["ok", "Ended before your branch went on chain.", "Everyone signed one closing transaction, and it is buried. Leaving is no longer needed."],
    moved: ["ok", "Ended before your branch went on chain.", "The factory's coins moved to a new factory, and the move is buried."],
    left_alone: ["ok", "Done.", "Your branch is on chain: every step of it is buried. This factory shows as Ended."],
    forced_by_host: ["", "Ended.", "Before the end date, your host closed your channel on its own, with its latest state, and that is buried. Your balance waits in an output only you can spend."],
    paid_at_end_date: ["", "Ended.", "The factory reached its end date, and its payouts are buried."],
    distribution_paid: ["", "Ended.", "The payout transaction everyone signed is buried."],
    host_commitment_after_end: ["", "Ended.", "After the end date, your host closed your channel with its latest state, and that is buried."],
    penalty_taken: ["warn", "Ended.", "Your host put an old state of your channel on chain, and your wallet took its coins as the penalty; that is buried."],
    void_funding: ["bad", "Stopped.", "A coin that funded the factory was spent elsewhere and that is buried, so the tree can never be used."],
    mixed: ["", "Ended.", "The factory's coins were paid out in more than one way; each is buried."]
  };
  var chain = {
    agree: "servers agree", lagging: "servers agree; one is behind", catching_up: "still loading",
    one_source: "only one server answers", disagree: "servers disagree", unreachable: "no server answers",
    offline_by_choice: "offline, by your choice"
  };
  var watching = {
    this_app: "this app, while it runs",
    watcher_locked: "this app, locked: it watches, but cannot finish leaving a factory without your password",
    nobody_locked: "nobody is watching while Gazpacho is locked",
    nobody_restoring: "nobody is watching the factories this wallet may have been in",
    nobody_offline: "nobody is watching",
    nobody_chain_in_doubt: "nobody can watch while the chain view is in doubt",
    nothing_to_watch: "nothing to watch: you are in no factory"
  };
  var dateKinds = {
    lobby_starts_by: "Lobby starts by", ready_check_answer_by: "Answer the ready check by", signing_ends_by: "Signing ends by",
    funding_deadline: "Funding needed by", unfinished_deadline: "Settled by", factory_ends: "Factory ends",
    host_fund_by: "You must fund by", host_online_for_try: "Be online by", open_app_by: "Open the app by",
    /* Slice 1.5 */
    recover_from: "Coins come back from", recover_step_due: "Next take-back step", leave_step_due: "Next step goes out",
    leave_done_by: "Done by", invoice_expires: "Good until", payment_back_by: "Done or back by", unlock_by: "Unlock by", start_leaving_by: "Start leaving by", move_by: "Move by"
  };
  /* UX-S9: which end of an estimate a date shows. A date to act by shows the
     earlier end; a date something happens from shows the later end. */
  var actByKinds = ["lobby_starts_by", "ready_check_answer_by", "signing_ends_by", "funding_deadline", "unfinished_deadline",
    "host_fund_by", "host_online_for_try", "open_app_by", "unlock_by", "start_leaving_by", "move_by", "move_try",
    "host_force_by", "leave_step_due", "leave_done_by"];
  var fromKinds = ["factory_ends", "recover_from", "recover_step_due"];
  var atZero = {
    lobby_applies_start_rule: "At zero it starts if enough are ready, or is cancelled",
    lobby_cancelled: "At zero the lobby is cancelled",
    round_abandoned: "At zero the start is abandoned: you owe nothing and are owed nothing",
    factory_end_rule_applies: "At zero the factory's end rule applies",
    lobby_cancelled_by_host_absence: "At zero the lobby is cancelled if the host is absent",
    next_date_takes_over: "At zero the next date takes over"
  };
  var provenance = {
    term_start_plus_life: "The start plus the life written in the host's signed terms",
    ack_height_plus_deadline: "The block at which the round was confirmed, plus the funding deadline",
    signing_budget_from_sent: "The time your signatures were sent, plus the signing budget in the terms"
  };
  var attention = {
    chain_disagree: "The chain servers disagree. Gazpacho signs nothing and treats nothing as newly confirmed until they agree.",
    chain_one_source: "Only one chain server answers. With one source Gazpacho cannot compare, so it signs nothing.",
    chain_unreachable: "No chain server answers. Gazpacho signs nothing and cannot see new blocks.",
    chain_catching_up: "The chain servers are still loading. Gazpacho signs nothing until two of them agree.",
    signing_unfinished: "Signing did not finish. Your app sent its signatures and no result came back. Keep the app running until it is settled.",
    node_stopped: "Gazpacho's node stopped and is starting again from its saved files.",
    host_not_answering: "A host is not answering. Nothing is signed without it.",
    words_not_checked: "Your 24 words have not been checked yet.",
    restored_factories_unknown: "This wallet was restored from its words. Factories it was in are not known and not watched.",
    storage_nearly_full: "Gazpacho's storage is nearly full.",
    terms_changed: "A host moved a value in a lobby you are in.",
    refused_to_sign: "The app refused to sign for a lobby. Nothing was signed. Nothing moved.",
    unlock_to_take_part: "A seat of yours is locked: it does not take part until you mark ready again with your password.",
    host_can_start: "Enough members are ready in a lobby you host: you can start it now.",
    host_funds_short: "A lobby you host needs more coins than this wallet has free.",
    coins_unknown: "Gazpacho cannot yet tell which coins this wallet holds, so it cannot fund a lobby. It keeps asking the chain server.",
    coins_incomplete: "Gazpacho could not read all of this wallet's coins. Some may be missing from what it can spend on a lobby.",
    member_refused: "A member of a lobby you host refused its values. Open the lobby to see which.",
    lobby_left_out: "A lobby you are in is waiting: this start could not get its keys. Nothing is signed or sent for it until it can.",
    /* the audit's missing words (UX plan UX-S6), and Slice 1.5's codes */
    lobby_starts_soon: "A lobby you are in starts soon. If your seat is locked, mark ready again with your password before it starts.",
    watch_dropped: "Gazpacho stopped watching a lobby that never funded, to make room for newer ones. Nothing of yours was in it.",
    watch_budget_full: "Gazpacho is watching as many lobbies as it can, so it did not take part in a new one. Nothing was signed.",
    /* local-api.md 11.4; safety-rule.md section 2, C11 */
    funded_not_live: "A lobby you were in was funded, but it is not live for you. Nothing in it is ever counted as yours; anything it pays you reaches this wallet's receive addresses.",
    /* local-api.md 11.4; safety-rule.md 12, channel.md CN-18 */
    gate_failed: "A factory where you hold a balance no longer passes Gazpacho's safety check. Payments in it are stopped, nothing you are owed is given up, and Gazpacho is leaving it on its own by the path it holds.",
    /* local-api.md 11.4; exit.md 6.7, channel.md 12.3 */
    restored_channel_at_risk: "This wallet came back from a backup, so what it knows of a channel may be old. The channel is stopped and Gazpacho asks the host to close it. Until that is on the chain, your balance in it is at risk. Keep Gazpacho running.",
    channel_not_usable: "A channel is stopped and no payment runs over it: one side came back from a backup, or this wallet could not set it up. What you hold in it stays yours and is paid out at the factory's end date, or earlier if you leave.",
    /* local-api.md 11.4; docs/notes/d2-open.md 6.5 */
    exit_not_started: "A factory is past its end date and Gazpacho has not started leaving it yet: it cannot tell which of the lobby's attempts was funded, or it holds no exit plan for the one that was. Nothing is lost by waiting. If this stays, check that this wallet can reach its chain sources.",
    funding_unwatched: "A factory you signed is not being watched for its funding. Gazpacho signs nothing more for it until it is.",
    /* spec/exit.md C-9 (register row 232): the live-funding guard */
    funding_reorganised: "A factory's funding left the chain after it was confirmed. Payments in it are stopped until it is confirmed again.",
    funding_double_spent: "A factory's funding was replaced by another transaction. The factory is void: what you held in it is lost.",
    funding_unguarded: "This wallet has no room left to follow a factory's funding. Payments in it are stopped. Leave a factory to make room.",
    host_sweep_below_floor: "Every chain server refused to relay the take-back of some outputs at their fee. They are held. Release them at a higher rate.",
    host_recovery_held: "Some outputs of a factory you host are not taken back, because a member below them is owed.",
    host_recovery_unplanned: "A factory you host went live without a recovery plan. Gazpacho cannot take back its coins by itself. Ask for help before the end date.",
    host_recovery_unheld: "Gazpacho's signer refused to sign a factory's take-back. Nothing was sent. Ask for help.",
    host_recovery_unswept: "A factory you host came to its end and Gazpacho brought your coins out of it. They are in outputs only this wallet's seed can spend, with no date to meet, but this version cannot move them to your balance yet. Keep your words.",
    unexplained_spend: "A transaction Gazpacho did not make spent part of a factory you are leaving. Keep the app running and ask for help.",
    exit_step_late: "Leaving a factory is behind: a step is not confirmed by its date. Keep the app running; Gazpacho sends it again each block.",
    exit_step_held_back: "Someone else attached a higher fee to a step of your leaving. Gazpacho cannot outbid it; the step confirms when they pay.",
    branch_partly_on_chain: "Part of your branch is on chain because another member left alone. Nothing of yours is at risk."
  };
  var tiers = { at_risk: "At risk", act_now: "Act now", important: "Important", recommended: "Recommended", heads_up: "Heads-up", record: "Record" };
  var activityKinds = {
    wallet_created: "Wallet made", words_checked: "Words checked", lobby_found: "Lobby found", joined: "Joined a lobby",
    readied: "Ready", unreadied: "Not ready", left: "Left a lobby", removed_by_host: "Removed by the host",
    refused: "Did not sign", aborted_before_signatures: "Stopped before any signature", not_chosen: "Not chosen",
    lobby_cancelled: "Lobby cancelled", signed: "Signed", signing_unfinished: "Signing did not finish",
    creation_abandoned: "Start abandoned", creation_dead: "Start can never be funded", factory_live: "Factory live",
    funding_reorganised: "Funding un-confirmed", host_fault_evidence: "Evidence of a host fault", paused: "Paused",
    resumed: "Resumed", lobby_opened: "Lobby opened", values_moved: "Values moved", ready_check_run: "Ready check run",
    funded: "Funding published", funding_spent_back: "Funding coins spent back", funding_speed_up: "Funding fee raised",
    lobby_dropped_for_room: "Lobby left to free watch room", host_recovered: "Coins recovered", received_coins: "Coins received", sent_coins: "Coins sent",
    /* Slice 1.5 (15.6, 16.3; UX-S1) */
    host_recovery_started: "Taking back a factory's coins: started", host_recovery_swept: "Coins taken back",
    host_recovery_done: "Taking back a factory's coins: done", host_recovery_released: "Held outputs released",
    host_recovery_unheld: "Take-back refused by the signer", leave_alone_started: "Leaving alone: started",
    leave_alone_step: "Leaving alone: a step sent", leave_alone_done: "Leaving alone: done",
    old_state_answered: "An old state answered"
  };
  var who = { you: "you", the_app: "the app, by itself", the_host: "the host", the_sender: "the sender", the_chain: "the chain", all_members: "all members",
    the_watcher: "the watcher, while locked", a_tower: "a tower" };
  /* who_decided values that mean "without a click" (UX-S3: the filter "Done by the app alone") */
  var byItself = ["the_app", "the_watcher", "a_tower"];
  var rules = {
    my_conditions: "your conditions", joining_was_consent: "joining was your consent", fixed_safety_check: "a fixed safety check",
    confirmations_required: "the confirmations required", factory_terms: "the factory's terms", start_rule: "the lobby's start rule", pause: "Pause",
    host_funding_auto: "your choice to fund started lobbies automatically", funding_deadline: "the funding deadline",
    watch_budget: "the watch budget",
    interim_timeout: "the factory's timeout, after which its coins come back to the host", exit_trigger: "a rule for leaving",
    old_state: "an old state was published"
  };
  var problems = {
    name_missing: "Give the lobby a name.", deadline_missing: "Set when the lobby closes.", deadline_past: "The closing time is in the past.",
    minimum_too_small: "The minimum is too small.", target_below_minimum: "The target is below the minimum.",
    target_too_large: "The target is too large.", channel_too_small: "The channel size is too small.",
    life_too_short: "The factory life is too short.", budget_below_step: "The signing budget is shorter than one step.",
    range_inverted: "A range has its lowest value above its highest.", now_outside_range: "A current value is outside its range.",
    shape_invalid: "The tree shape does not work for some member count.", profile_not_in_slice: "This build accepts the Standard type only.",
    on_shortfall_not_in_slice: "This build accepts only \"cancel\" when too few are ready.", reserved_term_set: "A term reserved for a later release is set."
  };
  var cannotOpen = {
    problems: "The terms have problems (listed above).", funds_short: "This wallet does not hold enough free coins to fund the lobby at its target.",
    no_wallet: "There is no wallet yet.", chain_in_doubt: "Gazpacho cannot trust its view of the chain right now.",
    coins_unknown: "Gazpacho cannot yet tell which coins this wallet holds.",
    already_hosting: "This build allows one hosted lobby at a time, and you are hosting one.", host_node_missing: "Hosting needs a Lightning node, which is not set up."
  };
  var headlines = {
    files_behind: "These files are older than this wallet's last saved state. Unlock to choose: start them as a restore, with new keys, or stay locked so you can put the newer files back.",
    nothing_needs_you: {
      watcher_locked: "Locked. Gazpacho is still watching. Nothing needs you now.",
      nobody_locked: "Locked. Nothing needs you now. Nothing is watched while Gazpacho is locked.",
      nothing_to_watch: "Locked. Nothing needs watching."
    },
    nobody_watching_locked: "Gazpacho is locked, and nobody watches your factories while it is locked. Unlock to watch them.",
    nobody_watching_at_risk: "Locked. Nothing is watched. Unlock, or a factory balance is at risk.",
    unlock_before: "Locked. Gazpacho is still watching. Unlock soon: leaving a factory alone needs your password for its last step.",
    past_unlock_by: "Unlock at once. It may already be too late to leave a factory in time.",
    deadline_passed_while_locked: "Unlock. A factory's deadline passed while Gazpacho was locked; it will check what happened.",
    waiting_for_unlock: "Unlock now. Only the last step of leaving a factory is left, and it needs your password.",
    publishing_tree_steps: "Locked and leaving a factory alone. The last step needs your password. Unlock soon.",
    tree_step_late: "Unlock now. Leaving a factory is behind and needs a higher fee, which Gazpacho can only pay once unlocked.",
    penalty_file_short: "Unlock now. Some of Gazpacho's answers to your host's old states are missing from this computer.",
    penalties_only: "Go back to the version of Gazpacho you used before, now. This version only answers your host's old states: it leaves no factory and does not know your deadline.",
    old_state_answered: "Locked. The host published an old state and Gazpacho answered it. Unlock to see.",
    host_closed: "The host closed this channel. Your balance waits for you; unlock to collect it.",
    second_stage_after_breach: "Unlock now. The host published an old state; answering it fully needs your password.",
    /* 4.7 with IL-D17's second sentence (revlockb M2-2): every start is locked */
    payment_secret_released: function (status) {
      /* the locked status's date (4.7): { height, at_estimate } */
      var ub = status && status.watching ? status.watching.unlock_by : null, hgt = ub && typeof ub.height === "number" ? ub.height : null;
      return "Unlock with your password before block " + (hgt === null ? "?" : u.number(hgt)) +
        ", or a payment you received may be lost. Gazpacho stays locked after a restart, and claims nothing until you unlock it.";
    }
  };

  /* ---- the idle lock (local-api.md 4.10 IL-6, IL-7; 11.4) ---- */
  function blockOf(it) {
    return it && it.deadline && typeof it.deadline.due_height === "number" ? u.number(it.deadline.due_height) : "?";
  }
  function satOf(it) {
    return it && typeof it.amount_sat === "number" ? u.number(it.amount_sat) : "?";
  }
  /* IL-6: the sentence of the first item's kind, after "because" */
  /* revlbb L-a: an item with no known block (deadline null) names none, and no "?" */
  function byBlock(it) {
    var b = blockOf(it);
    return b === "?" ? "" : ", by block " + b;
  }
  function dependText(it) {
    return it && typeof it.amount_sat === "number" && it.amount_sat > 0 ? " " + satOf(it) + " sat depend on it." : "";
  }
  function idleItemText(it) {
    var k = it ? it.kind : null;
    if (k === "payment_claim") {
      var at = it.deadline ? dueAt(it.deadline) : null, b = blockOf(it);
      return "a payment of " + satOf(it) + " sat you received must be claimed on chain" + (b === "?" ? "" : " by block " + b) +
        (at === null ? "" : " (about " + u.day(at) + ")") + " if your host does not settle it.";
    }
    if (k === "exit_step") return "leaving a factory needs a step only an unlocked Gazpacho can send" + byBlock(it) + "." + dependText(it);
    if (k === "fee_short") return "your host published an old state, and answering it needs a higher fee than Gazpacho holds ready" + byBlock(it) + "." + dependText(it);
    if (k === "chain_in_doubt") return "Gazpacho cannot yet trust what the chain servers say, and something of yours may need it.";
    if (k === "signing_round") return "a signing round is still running.";
    if (k === "hosting") return "you are hosting, and a locked host cannot answer its members.";
    return "something this page does not know (" + String(k) + ") needs it.";
  }
  function minutesOf(s) {
    return typeof s === "number" && s > 0 ? u.plural(Math.round(s / 60), "minute") : "15 minutes";
  }
  /* IL-6: the attention item idle_lock_waiting */
  function idleWaitingText(il) {
    var first = il && Array.isArray(il.waiting_for) ? il.waiting_for[0] : null;
    return "Gazpacho has not locked itself after " + minutesOf(il ? il.after_s : null) + " without use, because " +
      idleItemText(first) + " It locks itself as soon as that is done.";
  }
  function upFirst(t) { return t ? t.charAt(0).toUpperCase() + t.slice(1) : t; }
  /* IL-7 before Q11 (IL-D14, IL-D17): no reminder is named, and a restart is locked */
  function deadlineRefusalText(p) {
    var items = p && Array.isArray(p.items) ? p.items : [],
      dl = p && typeof p.deadline_height === "number" && p.deadline_height > 0 ? u.number(p.deadline_height) : null;
    /* revlbb L-a: no block known (every item undated): no block named, as soon as you can */
    return "Gazpacho cannot lock now. " + upFirst(idleItemText(items[0])) +
      " A locked Gazpacho cannot do this, and cannot remind you to unlock. Stay unlocked until it is done. If you stop Gazpacho, start it and unlock it with your password " +
      (dl === null ? "as soon as you can" : "before block " + dl) +
      ": a restarted Gazpacho is locked, and does nothing about this until you unlock it.";
  }
  /* 11.4 lock_not_done (IL-5): the item that stopped the manual lock */
  function lockNotDoneText(p) {
    var items = p && Array.isArray(p.items) ? p.items : [];
    return "Gazpacho did not lock, because " + idleItemText(items[0]) + " The wallet stays unlocked.";
  }
  /* The sign-in page (IL-6): waiting without a session, and the idle lock's end */
  var IDLE_WAITING_SIGNIN = "Gazpacho has not locked itself yet, because something of yours needs it unlocked. Sign in to see what.";
  function idleLockedText(afterS) { return "Locked after " + minutesOf(afterS) + " without use"; }
  /* An attention item's sentence: from its params where the code needs them */
  function attentionText(a) {
    if (a && a.code === "idle_lock_waiting") return idleWaitingText(a.params);
    if (a && a.code === "lock_not_done") return lockNotDoneText(a.params);
    return known(attention, a ? a.code : null);
  }

  function lookup(table, code) {
    return Object.prototype.hasOwnProperty.call(table, code) ? table[code] : null;
  }
  function known(table, code) {
    var t = lookup(table, code);
    return t === null ? "unknown state (" + String(code) + ")" : t;
  }

  function headline(status) {
    var w = status && status.watching ? status.watching : {}, code = w.headline ? w.headline.code : null, t;
    if (status && status.wallet === "files_behind") return headlines.files_behind;
    t = lookup(headlines, code);
    if (t === null) return "Locked. Gazpacho reports a state this page does not know (" + String(code) + "). Unlock to see.";
    if (typeof t === "string") return t;
    if (typeof t === "function") return t(status);
    return lookup(t, w.state) || t.nobody_locked;
  }

  /* The time a date (7.2) shows: the earlier end of the estimate for a date
     to act by, the later end for a date something happens from (UX-S9), else
     the estimate; null when the program gave none. */
  function dueAt(d) {
    if (!d) return null;
    if (actByKinds.indexOf(d.kind) >= 0 && typeof d.due_at_earliest === "number") return d.due_at_earliest;
    if (fromKinds.indexOf(d.kind) >= 0 && typeof d.due_at_latest === "number") return d.due_at_latest;
    return typeof d.due_at_estimate === "number" ? d.due_at_estimate : null;
  }

  /* Dates first, the block after (UX plan section 3, UX-D4): "Sat 12 Dec,
     about 14:00 (block 334,175)". A passed date says so. */
  function when(d) {
    var at = dueAt(d), h = typeof d.due_height === "number" ? "block " + u.number(d.due_height) : null;
    if (typeof d.blocks_left === "number" && d.blocks_left < 0) return "passed" + (h ? " (" + h + ")" : "");
    if (at === null) return h ? h + (typeof d.blocks_left === "number" ? ", " + u.blocksAsTime(d.blocks_left) + " from now" : "") : "?";
    return u.day(at) + ", about " + u.clock(at) + (h ? " (" + h + ")" : "");
  }

  function dateText(d) {
    if (!d) return "none";
    return known(dateKinds, d.kind) + ": " + when(d);
  }

  /* The strip's sentence for doing.code (11.2). Returns { strong, rest }. */
  function doing(status) {
    var d = status.doing || {}, p = d.params || {}, c = d.code;
    switch (c) {
    case "no_wallet": return { strong: "", rest: "No wallet yet. Make one or bring one back to begin." };
    case "restoring": return { strong: "Restoring.", rest: "Waiting for current data. Balances are not confirmed yet, and nothing can be joined or hosted." };
    case "node_stopped": return { strong: "Gazpacho's node stopped.", rest: "It is starting again from its saved files. Nothing can be done until it is back." };
    case "signing": return { strong: "Signing. Keep the app open.", rest: "A few seconds. Pause now would take effect when signing ends." };
    case "signing_unfinished": return { strong: "Signing did not finish.", rest: "The app sent its signatures and no result came back. Not live. It keeps watching until this is settled." };
    case "chain_in_doubt": return { strong: "At risk: the chain view is in doubt.", rest: "Signing stopped. Gazpacho treats nothing as newly confirmed." };
    case "awaiting_funding":
      return { strong: "Signed. Waiting for the host's funding:", rest: (typeof p.confirmations === "number" ? u.number(p.confirmations) + " of " + u.number(p.needed) + " confirmations. " : "") + "Not live yet." };
    case "paused": return { strong: "Paused.", rest: "The app signs nothing new and joins nothing until you resume. Dates still apply and watching goes on." };
    case "ready_check": return { strong: "Ready check.", rest: "The lobby's start rule was met. Keep the app open: signing follows by itself." };
    case "in_lobby_not_ready":
      if ((p.reasons || []).indexOf("not_unlocked") >= 0) return { strong: "In a lobby, locked.", rest: LOCKED_SEAT };
      return { strong: "In a lobby, not ready.", rest: "You are not counted until you say you are ready." };
    case "in_lobby_not_counted": return { strong: "In a lobby, not counted yet.", rest: "Fewer members are ready than you asked for. If that stays so, the lobby starts without you or is cancelled." };
    case "in_lobby_waiting":
      return { strong: "In a lobby:", rest: (typeof p.ready === "number" ? u.number(p.ready) + " of " + u.number(p.target) + " ready. Starts at " + u.number(p.target) + ", or at its deadline with " + u.number(p.minimum) + " or more; otherwise cancelled. " : "") + "Then the app signs by itself." };
    case "creation_dead": return { strong: "The start can never be funded.", rest: "The tree you signed can never be used. Nothing was owed." };
    case "creation_abandoned":
      return { strong: "Start abandoned.", rest: "Signatures went out, but this start will not go ahead. The factory was not funded in time, signing did not finish in time, or your seat closed. A seat closes when you leave, when the host removes you, when the lobby ends, or when it is lost at a restore. You owe nothing and are owed nothing." + (p.still_watched ? " Gazpacho still watches in case the funding appears." : "") };
    case "refused":
      return { strong: "Did not sign.", rest: (Array.isArray(p.failures) ? failuresText(p.failures) + " " : "") + "Nothing was signed. Nothing moved." };
    case "refused_by_host": return { strong: "The host refused your seat.", rest: "Nothing was signed. Nothing moved." };
    case "lobby_cancelled":
      if (p.reason === "host_could_not_fund") return { strong: "Lobby cancelled: the host could not fund it by its deadline.", rest: "Not your doing. Nothing was signed. Nothing moved." };
      return { strong: "Lobby cancelled.", rest: "Not your doing. Nothing was signed. Nothing moved." };
    case "not_chosen": return { strong: "Not chosen.", rest: "The lobby started without you. Not your doing. Nothing was signed. Nothing moved." };
    case "idle_in_factory": return { strong: "In a live factory.", rest: "Nothing to do." };
    case "idle_no_factory": return { strong: "", rest: "Not in a factory. You cannot pay or receive until you are in a live one." };
    default: return { strong: "Unknown state (" + String(c) + ").", rest: "This page does not know what the app is doing. See Activity." };
    }
  }

  gz.words = {
    payText: payText, payStates: payStates, invoiceStates: invoiceStates, payErrors: payErrors, payStateText: payStateText, payTitle: payTitle, payTitles: payTitles,
    paySentences: paySentences, invoiceSentences: invoiceSentences, invoiceStateText: invoiceStateText, channelStates: channelStates, channelText: channelText,
    channelPays: pays, notPaid: notPaid,
    errorText: errorText, waitText: waitText, failuresText: failuresText, hostRateText: hostRateText, claimDelayText: claimDelayText, hostWarningText: hostWarningText, known: known, lookup: lookup,
    conditionNames: conditionNames, conditionUnits: conditionUnits, fitTerms: fitTerms, reserveText: reserveText, fitResults: fitResults,
    fitClass: fitClass, refusedWhich: refusedWhich, stages: stages, seats: seats, rounds: rounds, hostRounds: hostRounds, checks: checks,
    funding: funding, factoryStates: factoryStates, exitKinds: exitKinds, exitSteps: exitSteps, exitEnded: exitEnded,
    leaveEnded: leaveEnded, chain: chain, watching: watching, dateKinds: dateKinds,
    atZero: atZero, provenance: provenance, attention: attention, tiers: tiers, activityKinds: activityKinds,
    who: who, byItself: byItself, rules: rules, problems: problems, cannotOpen: cannotOpen, headline: headline, dateText: dateText,
    when: when, dueAt: dueAt, idleItemText: idleItemText, idleWaitingText: idleWaitingText, deadlineRefusalText: deadlineRefusalText,
    lockNotDoneText: lockNotDoneText, IDLE_WAITING_SIGNIN: IDLE_WAITING_SIGNIN, idleLockedText: idleLockedText, attentionText: attentionText,
    doing: doing, signing: signing, signingNames: signingNames, SIGNING_SAVED: SIGNING_SAVED, LOCKED_SEAT: LOCKED_SEAT
  };
})();
