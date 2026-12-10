/*
 * connection.h
 * vim: expandtab:ts=4:sts=4:sw=4
 *
 * Copyright (C) 2012 - 2019 James Booth <boothj5@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later WITH OpenSSL-exception
 */

#ifndef XMPP_CONNECTION_H
#define XMPP_CONNECTION_H

#include "xmpp/xmpp.h"

#define CON_RAND_ID_LEN 15

void connection_init(void);
void connection_shutdown(void);
void connection_check_events(void);
void connection_notify_stanza_received(void);

jabber_conn_status_t connection_connect(const gchar* const fulljid, const gchar* const passwd, const gchar* const altdomain, int port,
                                        const gchar* const tls_policy, const gchar* const auth_policy);
jabber_conn_status_t connection_register(const gchar* const altdomain, int port, const gchar* const tls_policy,
                                         const gchar* const username, const gchar* const password);
void connection_set_disconnected(void);

void connection_set_priority(const int priority);
void connection_set_priority(int priority);
void connection_set_disco_items(GSList* items);

xmpp_conn_t* connection_get_conn(void);
xmpp_ctx_t* connection_get_ctx(void);
const gchar* connection_get_domain(void);
void connection_request_features(void);
void connection_features_received(const gchar* const jid);
GHashTable* connection_get_features(const gchar* const jid);

void connection_clear_data(void);

void connection_add_available_resource(Resource* resource);
void connection_remove_available_resource(const gchar* const resource);

gchar* connection_create_stanza_id(void);

gboolean connection_is_discovering_components(void);
void connection_start_component_discovery(void);

#endif
