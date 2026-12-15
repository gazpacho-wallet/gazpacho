# bench.c: the MuSig2 timing program of SIGNING-64.md section 6

Kept here as text, not as a tracked `.c` file: it calls secret-key functions (test keys only), and `tools/check-signer-boundary.sh` refuses those in any tracked C file outside `signer/`. It is never built by CMake. To run it, save the block below as `bench.c` outside the tree and follow `README.md`.

```c
#define _POSIX_C_SOURCE 199309L
/* Times the MuSig2 operations a 64-member round repeats: key aggregation,
 * nonce generation, nonce aggregation, partial sign, partial verify, final
 * aggregation and BIP 340 verify, at n signers. Test keys only. */
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <secp256k1_musig.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#define N 65
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(int argc,char**argv){
  int n = argc>1? atoi(argv[1]) : N; int reps = argc>2? atoi(argv[2]) : 20;
  secp256k1_context*ctx=secp256k1_context_create(SECP256K1_CONTEXT_NONE);
  static secp256k1_keypair kp[256]; static secp256k1_pubkey pk[256]; const secp256k1_pubkey*pkp[256];
  for(int i=0;i<n;i++){unsigned char sk[32]={0};sk[0]=1;sk[31]=(unsigned char)(i+1);sk[30]=(unsigned char)(i>>8);
    if(!secp256k1_keypair_create(ctx,&kp[i],sk))return 1; (void)!secp256k1_keypair_pub(ctx,&pk[i],&kp[i]); pkp[i]=&pk[i];}
  unsigned char msg[32]; memset(msg,7,32);
  secp256k1_musig_keyagg_cache cache; secp256k1_xonly_pubkey agg;
  double t0=now(); for(int r=0;r<reps;r++) (void)secp256k1_musig_pubkey_agg(ctx,NULL,&agg,&cache,pkp,n); double t_agg=(now()-t0)/reps;
  static secp256k1_musig_secnonce sn[256]; static secp256k1_musig_pubnonce pn[256]; const secp256k1_musig_pubnonce*pnp[256];
  t0=now(); for(int i=0;i<n;i++){unsigned char sid[32]; memset(sid,0,32); sid[0]=(unsigned char)i; sid[1]=(unsigned char)(i>>8); sid[2]=9;
    unsigned char sk[32]; (void)!secp256k1_keypair_sec(ctx,sk,&kp[i]);
    if(!secp256k1_musig_nonce_gen(ctx,&sn[i],&pn[i],sid,sk,&pk[i],msg,&cache,NULL))return 2; pnp[i]=&pn[i];}
  double t_ng=(now()-t0)/n;
  secp256k1_musig_aggnonce an; t0=now(); for(int r=0;r<reps;r++) secp256k1_musig_nonce_agg(ctx,&an,pnp,n); double t_na=(now()-t0)/reps;
  secp256k1_musig_session s; t0=now(); for(int r=0;r<reps;r++) (void)!secp256k1_musig_nonce_process(ctx,&s,&an,msg,&cache,NULL); double t_np=(now()-t0)/reps;
  static secp256k1_musig_partial_sig ps[256]; const secp256k1_musig_partial_sig*psp[256];
  t0=now(); for(int i=0;i<n;i++){ if(!secp256k1_musig_partial_sign(ctx,&ps[i],&sn[i],&kp[i],&cache,&s))return 3; psp[i]=&ps[i];} double t_ps=(now()-t0)/n;
  for(int i=0;i<n;i++){ if(!secp256k1_musig_partial_sig_verify(ctx,&ps[i],&pn[i],&pk[i],&cache,&s))return 4;} /* warm-up pass, not timed */
  t0=now(); for(int r=0;r<reps;r++) for(int i=0;i<n;i++){ if(!secp256k1_musig_partial_sig_verify(ctx,&ps[i],&pn[i],&pk[i],&cache,&s))return 4;} double t_pv=(now()-t0)/((double)n*reps);
  unsigned char sig[64]; t0=now(); for(int r=0;r<reps;r++) secp256k1_musig_partial_sig_agg(ctx,sig,&s,psp,n); double t_pa=(now()-t0)/reps;
  t0=now(); for(int r=0;r<reps;r++) if(!secp256k1_schnorrsig_verify(ctx,sig,msg,32,&agg))return 5; double t_sv=(now()-t0)/reps;
  printf("n=%d keyagg_us=%.1f noncegen_us=%.1f nonceagg_us=%.1f nonceproc_us=%.1f psign_us=%.1f pverify_us=%.1f psigagg_us=%.1f schnorr_verify_us=%.1f\n",
    n,t_agg*1e6,t_ng*1e6,t_na*1e6,t_np*1e6,t_ps*1e6,t_pv*1e6,t_pa*1e6,t_sv*1e6);
  secp256k1_context_destroy(ctx); return 0;}
```
