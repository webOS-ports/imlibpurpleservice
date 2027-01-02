/*
 * ConnectionStateHandler.h
 *
 * Copyright 2010 Palm, Inc. All rights reserved.
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free
 * Software Foundation;
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License,
 * Version 2 along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-
 * 1301, USA
 *
 * IMLibpurpleservice uses libpurple.so to implement a fully functional IM
 * Transport service for use on a mobile device.
 *
 * ConnectionStateHandler class handles changes between WAN and WiFi device connection
 */

#ifndef CONNECTIONSTATEHANDLER_H_
#define CONNECTIONSTATEHANDLER_H_

#include <glib.h>

#include "core/MojService.h"
#include "core/MojServiceMessage.h"
#include "db/MojDbServiceClient.h"
#include "db/MojDb.h"
#include "IMLoginState.h"
#include "NetworkInterface.h"

class ConnectionState {
public:
	class ConnectionStateHandler : public MojSignalHandler {
	public:
		ConnectionStateHandler(MojService* service, ConnectionState* connState);
		virtual ~ConnectionStateHandler();
		MojErr connectionManagerResult(MojObject& result, MojErr err);
		// webOS: a DIRECT com.palm.connectionmanager/getStatus subscription (reliable live feed).
		// It wraps the top-level status into the $activity shape and feeds connectionManagerResult.
		// The activitymanager internet-requirement watch ALONE goes stale after a connectivity blip
		// and never reports recovery, leaving the transport stuck at "no internet" so nothing logs
		// back in (the recurring "nothing comes online" bug). The direct subscription always delivers
		// the current state on subscribe + every change.
		MojErr directConnectionStatusResult(MojObject& result, MojErr err);
		bool hasConnData() { return m_receivedResponse; }

	private:
		// Seconds between two tries to subscribe to the connection manager while it is away.
		static const unsigned int DIRECT_RESUBSCRIBE_SECONDS = 5;

		// (Re)makes the direct getStatus subscription; it answers with the current status.
		void subscribeDirect();
		// The subscription is gone: make it again, a little later and off this call stack.
		void scheduleDirectResubscribe();
		static gboolean directResubscribeTimeout(gpointer data);

		MojDbClient::Signal::Slot<ConnectionStateHandler> m_connMgrSubscriptionSlot;
		MojDbClient::Signal::Slot<ConnectionStateHandler> m_connMgrDirectSlot;

		MojService*	m_service;
		ConnectionState* m_connState;
		bool m_receivedResponse;
		// The pending try to subscribe again, 0 when there is none.
		guint m_directResubscribeTimer;
	};

	class ConnectionChangedScheduler : public MojSignalHandler {
	public:
		ConnectionChangedScheduler(MojService* service);
		MojErr scheduleActivity();

	private:
		MojDbClient::Signal::Slot<ConnectionChangedScheduler> m_scheduleActivitySlot;
		MojErr scheduleActivityResult(MojObject& result, MojErr err);
		MojDbClient::Signal::Slot<ConnectionChangedScheduler> m_activityCompleteSlot;
		MojErr activityCompleteResult(MojObject& result, MojErr err);

		MojService*	m_service;
	};

	/*
	 * Once per process, when the first connection report shows internet: make every imloginstate
	 * record change so the loginstate watch fires and accounts that want to be online sign in.
	 * See StartupLoginRedrive::start() for why.
	 */
	class StartupLoginRedrive : public MojSignalHandler {
	public:
		StartupLoginRedrive(MojService* service, const MojString& ipAddress);
		MojErr start();
	private:
		MojErr offlineResult(MojObject& result, MojErr err);
		MojErr ipResult(MojObject& result, MojErr err);
		MojDbClient::Signal::Slot<StartupLoginRedrive> m_offlineSlot;
		MojDbClient::Signal::Slot<StartupLoginRedrive> m_ipSlot;
		MojDbServiceClient m_dbClient;
		MojString m_ipAddress;
	};

	ConnectionState(MojService* service);
	// Owns m_handler via a raw `new`; never meant to be copied (single instance held
	// through the static m_connState). Delete the copy ops so an accidental copy can't
	// alias/leak the handler pointer (rule of three).
	ConnectionState(const ConnectionState&) = delete;
	ConnectionState& operator=(const ConnectionState&) = delete;

	void initConnectionStatesFromActivity(const MojObject& activity);

	static void setLoginStateCallback(IMLoginState* loginState) { m_loginState = loginState; }

	static void getBestConnection(MojString& connectionType, MojString& ipAddress);

	// The address an account signs in from: wired, then WiFi, then WAN, whichever is up first.
	static MojString bestIpAddress();

	static bool hasInternetConnection();
	static bool wiredConnected() { return ConnectionState::m_connState->m_wiredConnected == true; }
	static bool wanConnected() { return ConnectionState::m_connState->m_wanConnected == true; }
	static bool wifiConnected() { return ConnectionState::m_connState->m_wifiConnected == true; }
	static MojString& wiredIpAddress() { return ConnectionState::m_connState->m_wiredIpAddress; }
	static MojString& wanIpAddress() { return ConnectionState::m_connState->m_wanIpAddress; }
	static MojString& wifiIpAddress() { return ConnectionState::m_connState->m_wifiIpAddress; }

private:
	void connectHandlerDied();
	bool m_inetConnected;
	bool m_wiredConnected;
	MojString m_wiredIpAddress;
	bool m_wanConnected;
	MojString m_wanIpAddress;
	bool m_wifiConnected;
	MojString m_wifiIpAddress;

	MojService*	m_service;
	ConnectionStateHandler* m_handler;

	static ConnectionState* m_connState;
	static IMLoginState* m_loginState;
};


#endif /* CONNECTIONSTATEHANDLER_H_ */
