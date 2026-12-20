# Updates: what a new version may and may not change

**DRAFT: Gazpacho is not released yet.** This page states the promise the project makes about updates (owner decision, 2026-12-18). One part is still an open question for the owner, and it is marked below. The design behind it is in `docs/design-2026-12/COMPATIBILITY.md` (section 5, Q3 and Q4).

## The promise: an update never pulls the rug

- **Your settings stay yours.** A new version never changes a setting you chose.
- **New defaults are only for new things.** A new default applies only to new factories, or to settings you never touched. A factory's terms are fixed when it is created and never change for its whole life.
- **No surprise requirements.** When a feature becomes required, this is announced a fixed time ahead. The length of that notice period is set at the first public release.

## Open question: security fixes

The promise above has no exception yet. The owner has not yet answered this question:

**May a security fix override a setting you chose, or skip the notice period?**

- (a) Never. A security fix only warns you and refuses to use the unsafe setting, and you decide what to do.
- (b) Yes, but only for a published security fix. The fix is stated in the release notes and shown in the wallet.
- (c) Yes for defaults you never touched, but never for settings you chose.

Until the owner answers, this page reads it as (b). That reading is tentative.

## Going back to an older version

Updates go forward only, as in other Lightning wallets (LND and Core Lightning). Going back to an older version is not supported. An older version that cannot read your newer data refuses to start, and it changes nothing. It tells you which version wrote your data and by when you must act, so that you can install that version or a later one. Sometimes an older version can still read newer data. Do not count on it: that is a safety margin, not a promise.
