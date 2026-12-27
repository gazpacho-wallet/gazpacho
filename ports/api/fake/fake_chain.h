/* SPDX-License-Identifier: MIT */
/* TEST ONLY: the chain sources in the test backend (fake_chain.c). */
#ifndef GZ_FAKE_CHAIN_H
#define GZ_FAKE_CHAIN_H

#include "gazpacho/api_backend.h"
#include "gazpacho/api_json.h"

void gz_fake_connections_get(gz_jw *w, const char *hosts_json);
/* `check`: kind A's check phase (every check, nothing changed; 0 when it would go on). */
int gz_fake_connections_patch(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check);
int gz_fake_chain_key(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check);
int gz_fake_chain_accept(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check);
int gz_fake_chain_swap_now(const gz_json *body, gz_jw *w, gz_api_error *err, const char *hosts_json, int check);

#endif
