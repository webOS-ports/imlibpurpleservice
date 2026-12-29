/*
 * IMServiceHandler.h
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
 * IMServiceHandler class is the top level signal handler for the application
 */


#ifndef IMSERVICEHANDLER_H_
#define IMSERVICEHANDLER_H_

#include <map>
#include <vector>
#include <string>
#include "core/MojService.h"
#include "core/MojServiceMessage.h"
#include "db/MojDbServiceClient.h"
#include "db/MojDb.h"
#include "IMLoginState.h"
#include "ConnectionStateHandler.h"
#include "IMServiceApp.h"
#include "DisplayController.h"
#include "AuthChannel.h"
#include "TypingChannel.h"

class IMServiceHandler : public MojService::CategoryHandler, public IMServiceCallbackInterface, public IMServiceApp::Listener
{
public:

	static const int SERVICE_CRASHED_ERROR_CODE = -1;

	IMServiceHandler(MojService* service);
	virtual ~IMServiceHandler();
	MojErr init();

	// libpurple callback
	// webOS Servers/Rooms: channelName/serverId/serverName are set for multi-user-chat (MUC)
	// messages (Discord channels etc.), NULL for 1:1 IMs.
	virtual bool incomingIM(const char* serviceName, const char* username, const char* usernameFrom, const char* message, time_t timestamp = 0,
			const char* channelName = NULL, const char* channelDisplayName = NULL, const char* serverId = NULL, const char* serverName = NULL, bool muted = false,
			const char* usernameFromDisplay = NULL, const char* serviceMessageId = NULL,
			const char* quotedMessageId = NULL, const char* quotedText = NULL, const char* quotedFrom = NULL, bool outgoing = false,
			bool history = false);
	virtual bool handleReaction(const char* serviceName, const char* username, const char* targetServiceMessageId,
			const char* emoji, const char* sender);
	virtual bool handleReactionSet(const char* serviceName, const char* username, const char* targetServiceMessageId,
			const char* serialized);
	virtual bool handleOutboxId(const char* serviceName, const char* username, const char* serviceMessageId,
			const char* text);
	// webOS: the sender edited a message they'd previously sent; update the stored bubble's text in place
	// (found by serviceMessageId) instead of showing a separate "[EDIT]" message. See EditHandler.
	virtual bool handleMessageEdit(const char* serviceName, const char* username, const char* serviceMessageId,
			const char* newText, bool bySender);
	// webOS: the sender deleted a message they'd previously sent "for everyone"; replace the stored
	// bubble's text with a placeholder in place (found by serviceMessageId). See DeleteHandler.
	virtual bool handleMessageDelete(const char* serviceName, const char* username, const char* serviceMessageId);
	// webOS: downgrade an optimistically-"successful" attachment Outbox row to "failed" when its file
	// transfer actually failed (see LibpurpleAdapter file-send-cancel handler).
	virtual bool markAttachmentSendFailed(const char* dbId);
	// webOS delivery/read receipts (recipient delivered/read our outgoing message).
	virtual bool handleReceiptById(const char* serviceName, const char* username,
			const char* serviceMessageId, const char* status);
	virtual bool handleReceiptWatermark(const char* serviceName, const char* username,
			const char* scope, const char* watermark, const char* status);
	virtual bool updateBuddyStatus(const char* accountId, const char* serviceName, const char* username, int availability,
			const char* customMessage, const char* groupName, const char* buddyAvatarLoc);
	// Perf (#2): batched presence for one account (see IMServiceCallbackInterface / BuddyStatusHandler).
	virtual bool updateBuddyStatusBatch(const char* accountId, const char* serviceName, MojObject& updates);
	virtual bool receivedBuddyInvite(const char* serviceName, const char* username, const char* usernameFrom, const char* message);
	virtual bool buddyInviteDeclined(const char* serviceName, const char* username, const char* usernameFrom);
	// webOS Servers/Rooms M3: upsert the enumerated guild->channel roster into db8 (see .cpp).
	virtual bool syncServersChannels(const char* serviceName, const char* username, MojObject& serversObj);
	virtual bool removeChannel(const char* serviceName, const char* remoteId);

	static MojErr logMojObjectJsonString(const MojChar* format, const MojObject mojObject);
	// strip message body to protect private data
	static MojErr privatelogIMMessage(const MojChar* format, MojObject mojObject, const MojChar* messageTextKey);

	// called by each signal handler when they start and stop processing so we know when to shut down
	void ProcessStarting();
	void ProcessDone();

private:
	static const MojInt64 SHUTDOWN_DELAY_SECONDS = 30; // number of seconds to wait before shutting down
	static const char* const RESIDENT_FLAG; // present while imdaemon.sh keeps the transport resident
	static const Method s_methods[];
	static const char* const COM_PALM_MESSAGING_KIND;

	// Pointer to the service used for creating/sending requests.
	MojService*	m_service;

	// Database client used to make any requests (put, watch, find, etc.) to Mojo DB
	MojDbServiceClient m_dbClient;
	// Temp DB client (com.palm.tempdb) - imbuddystatus lives there
	MojDbServiceClient m_tempdbClient;

    /* Live db8 subscription on the login-state kind, independent of the activity. */
    MojErr subscribeLoginStateDirect();
    MojDbClient::Signal::Slot<IMServiceHandler> m_loginStateWatchSlot;
    // db8 watches are one-shot, so each change arms a new one; the two slots take turns.
    MojDbClient::Signal::Slot<IMServiceHandler> m_loginStateWatchSlot2;
    bool m_loginStateWatchOnSecond;
    MojErr loginStateWatchResult(MojObject& payload, MojErr err);

    static bool triggerReportedFailure(const MojObject& activityObj, MojObject& trigger);

    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteConfigSlot;
    MojErr deleteConfigResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_putConfigSlot;
    MojErr putConfigResult(MojObject& payload, MojErr err);

    /* On a keepData delete, record the kept account (com.palm.imretaineddata:1) so a later
     * "Delete Account Data" UI can list it and purge it on demand. Stores accountId + the purge keys
     * (username/serviceName) + a friendly label (alias/templateId, forwarded by the account service). */
    MojDbClient::Signal::Slot<IMServiceHandler> m_putRetainedDataSlot;
    MojErr putRetainedDataResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteRetainedDataSlot;
    MojErr deleteRetainedDataResult(MojObject& payload, MojErr err);

    /* On account delete, purge the account's db8 chat data so the Messaging app
     * doesn't keep showing old conversations after the account is gone. Mirrors
     * OnEnabledHandler::accountDisabled() but driven from onDelete (the disable path
     * does not reliably run on delete - the account is already gone from the account
     * manager, so its username/serviceName can't be resolved there). */
    MojErr purgeAccountData(const char* accountId, const char* username, const char* serviceName, bool keepData);

    /* Batch-delete every leftover db8 record for a whole service (contacts, messages, commands,
     * buddystatus), keyed on serviceName/ims.type rather than accountId -- for orphans left behind
     * when an account was removed without a clean purge (its accountId is no longer known). Reuses
     * the purgeAccountData del slots. */
    MojErr purgeServiceData(const char* serviceName);
    /* At startup, consume a plain-text sentinel (PURGE_SENTINEL_PATH: one serviceName per line) and
     * purgeServiceData() each -- a luna-send-free way to reset a service's data from the shell. */
    void checkPurgeSentinel();
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteImLoginStateSlot;
    MojErr deleteImLoginStateResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteImMessagesSlot;
    MojErr deleteImMessagesResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteImCommandsSlot;
    MojErr deleteImCommandsResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteContactsSlot;
    MojErr deleteContactsResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteImBuddyStatusSlot;
    MojErr deleteImBuddyStatusResult(MojObject& payload, MojErr err);
    /* onDelete-only purge of the messaging-app-owned server/channel roster kinds
     * (com.palm.imserver:1 / com.palm.imchannel:1). syncServersChannels writes these rows with
     * serviceName (+remoteId/serverId) but NO accountId - the imserver byAccountId index is never
     * populated - so the purge keys on serviceName, matching how syncServersChannels itself queries. */
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteImServersSlot;
    MojErr deleteImServersResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_deleteImChannelsSlot;
    MojErr deleteImChannelsResult(MojObject& payload, MojErr err);

    /* webOS Servers/Rooms M3: enumerated server->channel roster upsert. A login-time (and debounced
     * post-buddy-change) sync that reconciles this account's imserver/imchannel rows against the live
     * roster INCREMENTALLY - NOT a wipe+recreate. The old delete+recreate gave every recreated
     * imchannel a new _id and dropped its chatThreadId, which orphaned the channel's chatthread and
     * spawned a duplicate on the next message. Instead we diff by the byRemoteId index, like
     * BuddyListConsolidator does for contacts: MERGE existing rows in place (keeping _id AND
     * chatThreadId - we simply don't include chatThreadId in the merge), PUT only genuinely new rows,
     * and DEL only rows that disappeared from the roster. Chain: find imserver -> (merge existing /
     * put new / del gone) -> find imchannel -> (merge existing / put new / del gone). serverId on a
     * channel is resolved from the server _id map (existing _ids + the put results for new servers).
     * m_syncServers holds the pending {remoteId,name,channels:[...]} roster across the async hops. */
    MojObject m_syncServers;
    MojString m_syncServiceName;
    bool m_syncInFlight;   // a roster reconcile is running; serialize to protect the shared state below
    std::map<std::string, MojString> m_syncServerIdByRemote; // server remoteId -> _id (existing + new)
    std::vector<std::string> m_syncNewServerRemotes;         // remoteIds of NEW servers, in put order
    MojErr syncServersChannelsStart();
    MojErr syncFindChannels();  // helper: kick off the imchannel find once server _ids are all resolved
    // webOS: db8 caps a find at 500 rows (MojDbQuery::MaxQueryLimit) and returns a "next" page cursor
    // when there are more. syncFindChannels() must walk ALL pages before diffing, or channels past the
    // first 500 look "new" every sync and get re-PUT (the duplicate-imchannel bug). Accumulate the
    // existing remoteId -> _id map across pages here, then diff once the last page has no "next".
    MojErr syncFindChannelsPage(const MojObject& pageObj); // issue one page (empty object = first page)
    // The next page's cursor, parked between the reply that asked for it and the main-loop turn that
    // issues it. The paged find must NOT re-fire from inside its own reply handler (see the comment in
    // syncFindChannelsResult): m_syncFindChannelsSlot is still connected there, so a synchronous re-find
    // double-connects the slot and corrupts the completed request's slot list. Defer one turn instead.
    MojObject m_syncNextChannelsPage;
    static gboolean SyncFindChannelsNextPage(void* data); // main-loop trampoline -> syncFindChannelsPage
    std::map<std::string, MojString> m_syncExistingChannels; // channel remoteId -> _id, across all pages
    // channel remoteId -> its stored lastMessageTimestamp, so a merge keeps the MAX of the stored and
    // the server-enumerated time (the forward path and this sync path must not clobber each other).
    std::map<std::string, MojInt64> m_syncExistingChannelLmt;
    // put-chain (drives m_syncInFlight): find servers -> put new servers -> find channels -> put new channels
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncFindServersSlot;
    MojErr syncFindServersResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncPutServersSlot;
    MojErr syncPutServersResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncFindChannelsSlot;
    MojErr syncFindChannelsResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncPutChannelsSlot;
    MojErr syncPutChannelsResult(MojObject& payload, MojErr err);
    // webOS: fire-and-forget merge that flips a failed attachment's status to "failed" (result logged only)
    MojDbClient::Signal::Slot<IMServiceHandler> m_attachFailMergeSlot;
    MojErr attachFailMergeResult(MojObject& payload, MojErr err);
    // fire-and-forget cleanup (merge changed rows / delete removed rows); results only logged
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncMergeServersSlot;
    MojErr syncMergeServersResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncMergeChannelsSlot;
    MojErr syncMergeChannelsResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncDelGoneServersSlot;
    MojErr syncDelGoneServersResult(MojObject& payload, MojErr err);
    MojDbClient::Signal::Slot<IMServiceHandler> m_syncDelGoneChannelsSlot;
    MojErr syncDelGoneChannelsResult(MojObject& payload, MojErr err);
    // webOS IRC: removeChannel's delete of a left channel's imchannel row.
    MojDbClient::Signal::Slot<IMServiceHandler> m_removeChannelSlot;
    MojErr removeChannelResult(MojObject& payload, MojErr err);

	IMLoginState* m_loginState;
	ConnectionState m_connectionState;
	DisplayController* m_displayController;
	// Interactive-login (Discord QR) challenge channel surfaced to the accounts UI.
	AuthChannel* m_authChannel;
	// Who is typing to us, for the app (watchTyping).
	TypingChannel* m_typingChannel;

	// count of active processes (signal handlers)
	MojInt64 m_activeProcesses;

	// shutdown timer active
	MojInt64 m_shutdownCallbackId;

	MojErr onEnabled(MojServiceMessage* serviceMsg, const MojObject payload);
	MojErr onCreate(MojServiceMessage* serviceMsg, const MojObject payload);
	MojErr onDelete(MojServiceMessage* serviceMsg, const MojObject payload);
	/* palm://com.palm.imlibpurple/purgeRetainedData {accountId, username, serviceName} - wipe the
	 * on-device data that was kept when the account was removed with keepData, then delete the
	 * com.palm.imretaineddata marker. Driven by the Accounts app "Delete Account Data" UI. */
	MojErr purgeRetainedData(MojServiceMessage* serviceMsg, const MojObject payload);
	/* palm://com.palm.imlibpurple/sync {accountId} - CONTACTS capability's on-demand contact re-sync
	 * (declared per-account in each account template's CONTACTS capabilityProvider). Resolves
	 * accountId to the live account's serviceName/username and re-drives the same buddy-list
	 * re-sync path LibpurpleAdapter's buddy_added_cb already uses (IMLoginState::buddyListChanged),
	 * rather than a new fetch-and-consolidate implementation. */
	MojErr sync(MojServiceMessage* serviceMsg, const MojObject payload);

	MojErr handleLoginStateChange(MojServiceMessage* msg, const MojObject payload);
	MojErr loginForTesting(MojServiceMessage* msg, const MojObject payload);

	// Discord QR / interactive-login channel (see AuthChannel):
	//  startQRLogin     {serviceName, username}         - spin up the pending remote-auth login
	//  getAuthChallenge {serviceName, username}         - (subscribe) push the QR/state snapshot
	//  submitAuthInput  {serviceName, username, action} - action: refresh | cancel
	MojErr startQRLogin(MojServiceMessage* msg, const MojObject payload);
	MojErr getAuthChallenge(MojServiceMessage* msg, const MojObject payload);
	MojErr submitAuthInput(MojServiceMessage* msg, const MojObject payload);
	// webOS Servers/Rooms M3: join a channel on open so its history is fetched (see .cpp).
	MojErr openChannel(MojServiceMessage* msg, const MojObject payload);
	// Takes the payload by reference: the method table calls every handler as
	// (MojServiceMessage*, const MojObject&).
	MojErr leaveChannel(MojServiceMessage* serviceMsg, const MojObject& payload);
	// Typing and read state, from the Messaging app (see TypingChannel, LibpurpleAdapter):
	//  sendTyping  {serviceName, username, usernameTo, state} - state: typing | paused | none
	//  watchTyping {subscribe: true}                          - who is typing to us
	//  markRead    {serviceName, username, usernameTo}        - the user read that chat
	MojErr sendTyping(MojServiceMessage* serviceMsg, const MojObject& payload);
	MojErr watchTyping(MojServiceMessage* serviceMsg, const MojObject& payload);
	MojErr markRead(MojServiceMessage* serviceMsg, const MojObject& payload);
	MojErr setChannelOptions(MojServiceMessage* serviceMsg, const MojObject& payload);
	//  getChatMembers {serviceName, username, usernameTo}    - who is in that group chat
	MojErr getChatMembers(MojServiceMessage* serviceMsg, const MojObject& payload);

	// Kicks off the send process. Queries DB for outgoing messages and sends them.
	MojErr IMSend(MojServiceMessage* msg, const MojObject payload);

	// Kicks off the send command process. Queries DB for outgoing commands and sends them.
	MojErr IMSendCmd(MojServiceMessage* msg, const MojObject payload);

	// can we shut down?
	bool OkToShutdown();

	// GLib Main Event Loop callback to shutdown the process.
	static gboolean ShutdownCallback(void* data);

};

#endif /* IMSERVICEHANDLER_H_ */
