/*
 * NetworkInterface.h
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * Reading one network interface out of a com.palm.connectionmanager status. Kept apart from
 * ConnectionStateHandler so test/connstate can check it without the rest of the service.
 */

#ifndef NETWORKINTERFACE_H_
#define NETWORKINTERFACE_H_

#include "core/MojObject.h"
#include "core/MojString.h"

bool readNetworkInterface(const MojObject& internet, const MojChar* name, MojString& ipAddress);

/*
 * What an answer on the com.palm.connectionmanager/getStatus subscription is.
 *  - ConnectionFeedStatus: a status, to be read with readNetworkInterface().
 *  - ConnectionFeedLost: the subscription is over. The bus answers every open call with an error
 *    when the service it was made to goes away (webos-connman-adapter restarted or crashed), and
 *    a call made while it is not running fails the same way. Nothing more comes on this call:
 *    subscribe again.
 *  - ConnectionFeedOther: neither, such as the plain {"subscribed":true} some versions send first.
 */
enum ConnectionFeedReply {
	ConnectionFeedStatus,
	ConnectionFeedLost,
	ConnectionFeedOther
};

ConnectionFeedReply classifyConnectionFeedReply(const MojObject& reply, MojErr err);

#endif /* NETWORKINTERFACE_H_ */
