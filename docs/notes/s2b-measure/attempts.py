"""Attempts a creation round needs (fix round of SIGNING-64.md section 5).

Four steps per attempt, each member failing each independently with
probability q: the nonce step (nothing released; the next attempt reuses the
outpoint), then three steps after partial signatures have left (partials,
commitment 0, ack): a failure there moves to a new outpoint and adds one
unresolved creation for every member of the attempt (C7; row 180's cap of 16).
Failed members are left out of every later attempt of the lobby.
k colluding seats: each signs its partials, then withholds commitment 0 or its
ack, one seat per attempt (the costliest order for the honest members).
ovr: probability that an attempt's commitment-0 phase overruns its deadline
for reasons common to the attempt (slow host signer path, a slow network); it
then fails after release and blames the members not yet stored, modelled as a
fraction f of the remaining members."""
import random, sys
def run(n, q, k=0, ovr=0.0, f=0.1, trials=20000, seed=7):
    rnd = random.Random(seed)
    att_t = exp_t = 0; capped = 0; sizes = []; worst = 0
    for _ in range(trials):
        m, kk, att, exp = n, k, 0, 0
        while True:
            att += 1
            if exp >= 16: capped += 1; break   # reason 129: the lobby refuses the attempt
            honest = m - kk
            f1 = sum(rnd.random() < q for _ in range(m))
            if f1: m -= f1; kk = min(kk, m); continue
            rel = sum(1 for _ in range(m) if rnd.random() < 1 - (1 - q) ** 3)
            if kk:  # one colluding seat withholds after release
                m -= 1 + rel; kk -= 1; exp += 1; continue
            if rnd.random() < ovr:
                drop = max(1, int(f * m)); m -= drop + rel; exp += 1; continue
            if rel: m -= rel; exp += 1; continue
            break
        att_t += att; exp_t += exp; sizes.append(m); worst = max(worst, exp)
    sizes.sort()
    return dict(n=n, q=q, k=k, ovr=ovr, mean_attempts=round(att_t / trials, 2),
                mean_after_release=round(exp_t / trials, 2), worst_after_release=worst,
                p_cap=round(capped / trials, 5), median_final=sizes[len(sizes) // 2],
                p05_final=sizes[len(sizes) // 20])
if __name__ == '__main__':
    for q in (0.005, 0.01, 0.02):
        print(run(64, q))
    print(run(23, 0.01))
    for k in (1, 4, 8, 15, 16):
        print(run(64, 0.0, k=k))
    for ovr in (0.1, 0.5, 1.0):
        print(run(64, 0.0, ovr=ovr))
