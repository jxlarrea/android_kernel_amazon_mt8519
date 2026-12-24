/* eero extensions to Linux Ethernet bridge.
 * Copyright (c) 2019 eero Inc.
 * Copyright (c) 2022 Amazon.com, Inc. or its affiliates.
 *
 * Authors: Jas Strong (jas@eero.com)
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version
 * 2 of the License, or (at your option) any later version.
 */
#ifndef _EERO_LINUX_IF_BRIDGE_H
#define _EERO_LINUX_IF_BRIDGE_H

#include <linux/if_bridge.h>

#define BR_ISOLATE_MODE BIT(11)

typedef int br_should_route_hook_t(struct sk_buff *skb);
extern br_should_route_hook_t __rcu *br_should_route_hook;

typedef int (br_multicast_handle_hook_t)(const struct net_bridge_port *src,
		struct sk_buff *skb);
extern br_multicast_handle_hook_t __rcu *br_multicast_handle_hook;

#define BR_FDB_EVENT_ADD     0x01
#define BR_FDB_EVENT_DEL     0x02
struct br_fdb_event {
	struct net_device *dev;
	unsigned char      addr[6];
	unsigned char      is_local;
};

typedef struct net_bridge_port *br_get_dst_hook_t(
		const struct net_bridge_port *src,
		struct sk_buff **skb);
extern br_get_dst_hook_t __rcu *br_get_dst_hook;

typedef struct net_bridge_port *br_port_dev_get_hook_t(struct net_device *dev,
						       struct sk_buff *skb);
extern br_port_dev_get_hook_t __rcu *br_port_dev_get_hook;

typedef struct net_bridge_port *br_port_dev_get_hook_t(struct net_device *dev,
						       struct sk_buff *skb);
extern br_port_dev_get_hook_t __rcu *br_port_dev_get_hook;

typedef void(br_notify_hook_t)(int group, int event, const void *ptr);
extern br_notify_hook_t __rcu *br_notify_hook;

extern void br_update_fdb_static(struct net_device *dev, const char *addr,
				      int is_static);

#endif /* _EERO_LINUX_IF_BRIDGE_H */
