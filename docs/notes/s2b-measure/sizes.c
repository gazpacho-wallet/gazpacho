#include "gazpacho/signing.h"
#include "gazpacho/lobby.h"
#include "gazpacho/node.h"
#include <stdio.h>
int main(void){
 printf("gz_sign_t %zu\n", sizeof(gz_sign_t));
 printf("gz_sign_round_t %zu\n", sizeof(gz_sign_round_t));
 printf("gz_sign_def_t %zu\n", sizeof(gz_sign_def_t));
 printf("gz_sign_item_t %zu\n", sizeof(gz_sign_item_t));
 printf("gz_sign_kept_t %zu\n", sizeof(gz_sign_kept_t));
 printf("gz_sign_msg_t %zu\n", sizeof(gz_sign_msg_t));
 printf("keyagg_cache %zu session %zu secnonce %zu psig %zu\n", sizeof(secp256k1_musig_keyagg_cache), sizeof(secp256k1_musig_session), sizeof(secp256k1_musig_secnonce), sizeof(secp256k1_musig_partial_sig));
 printf("gz_tree_participant_t %zu\n", sizeof(gz_tree_participant_t));
 printf("PROPOSAL %d NONCES %d LIST68 %d MSG %d SMALL %d\n", GZ_SIGN_MAX_PROPOSAL, GZ_SIGN_MAX_NONCES_MSG, GZ_SIGN_MAX_LIST68_MSG, GZ_SIGN_MAX_MSG, GZ_SIGN_MAX_SMALL_MSG);
 printf("REC_STARTED %u PROPOSAL %u EXPOSURE %u SIGNED %u\n", GZ_SIGN_REC_STARTED_MAX, GZ_SIGN_REC_PROPOSAL_MAX, GZ_SIGN_REC_EXPOSURE_MAX, GZ_SIGN_REC_SIGNED_MAX);
 return 0;}
