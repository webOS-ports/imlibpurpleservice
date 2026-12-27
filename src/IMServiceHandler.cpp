/*
 * IMServiceHandler.cpp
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


#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "IMServiceHandler.h"
#include "LibpurpleAdapter.h"
#include "IncomingIMHandler.h"
#include "ReactionHandler.h"
#include "OutboxIdHandler.h"
#include "EditHandler.h"
#include "DeleteHandler.h"
#include "ReceiptHandler.h"
#include "IMMessage.h"
#include "OutgoingIMCommandHandler.h"
#include "OnEnabledHandler.h"
#include "IMServiceApp.h"
#include "BuddyStatusHandler.h"
#include "IMDefines.h"

#define IMVersionString  "IMLibpurpleService 7-13 12:30pm starting...."

const char* const IMServiceHandler::RESIDENT_FLAG = "/var/run/imlibpurple.resident";

const IMServiceHandler::Method IMServiceHandler::s_methods[] = {
	{_T("loginForTesting"), (Callback) &IMServiceHandler::loginForTesting},
	{_T("onEnabled"), (Callback) &IMServiceHandler::onEnabled},
    {_T("onCreate"), (Callback) &IMServiceHandler::onCreate},
    {_T("onDelete"), (Callback) &IMServiceHandler::onDelete},
    {_T("purgeRetainedData"), (Callback) &IMServiceHandler::purgeRetainedData},
    {_T("sync"), (Callback) &IMServiceHandler::sync},
	{_T("loginStateChanged"), (Callback) &IMServiceHandler::handleLoginStateChange},
	{_T("sendIM"), (Callback) &IMServiceHandler::IMSend}, // callback for activity manager
	{_T("sendCommand"), (Callback) &IMServiceHandler::IMSendCmd}, // callback for activity manager
	{_T("startQRLogin"), (Callback) &IMServiceHandler::startQRLogin},
	{_T("getAuthChallenge"), (Callback) &IMServiceHandler::getAuthChallenge},
	{_T("submitAuthInput"), (Callback) &IMServiceHandler::submitAuthInput},
	{_T("openChannel"), (Callback) &IMServiceHandler::openChannel},
	{_T("leaveChannel"), (Callback) &IMServiceHandler::leaveChannel},
	{_T("sendTyping"), (Callback) &IMServiceHandler::sendTyping},
	{_T("watchTyping"), (Callback) &IMServiceHandler::watchTyping},
	{_T("markRead"), (Callback) &IMServiceHandler::markRead},
	{_T("setChannelOptions"), (Callback) &IMServiceHandler::setChannelOptions},
	{_T("getChatMembers"), (Callback) &IMServiceHandler::getChatMembers},
	{NULL, NULL} };

IMServiceHandler::IMServiceHandler(MojService* service)
: m_service(service),
  m_dbClient(service),
  m_tempdbClient(service, MojDbServiceDefs::TempServiceName),
  m_loginStateWatchSlot(this, &IMServiceHandler::loginStateWatchResult),
  m_loginStateWatchSlot2(this, &IMServiceHandler::loginStateWatchResult),
  m_loginStateWatchOnSecond(false),
  m_deleteConfigSlot(this, &IMServiceHandler::deleteConfigResult),
  m_putConfigSlot(this, &IMServiceHandler::putConfigResult),
  m_putRetainedDataSlot(this, &IMServiceHandler::putRetainedDataResult),
  m_deleteRetainedDataSlot(this, &IMServiceHandler::deleteRetainedDataResult),
  m_deleteImLoginStateSlot(this, &IMServiceHandler::deleteImLoginStateResult),
  m_deleteImMessagesSlot(this, &IMServiceHandler::deleteImMessagesResult),
  m_deleteImCommandsSlot(this, &IMServiceHandler::deleteImCommandsResult),
  m_deleteContactsSlot(this, &IMServiceHandler::deleteContactsResult),
  m_deleteImBuddyStatusSlot(this, &IMServiceHandler::deleteImBuddyStatusResult),
  m_deleteImServersSlot(this, &IMServiceHandler::deleteImServersResult),
  m_deleteImChannelsSlot(this, &IMServiceHandler::deleteImChannelsResult),
  m_syncFindServersSlot(this, &IMServiceHandler::syncFindServersResult),
  m_syncPutServersSlot(this, &IMServiceHandler::syncPutServersResult),
  m_syncFindChannelsSlot(this, &IMServiceHandler::syncFindChannelsResult),
  m_syncPutChannelsSlot(this, &IMServiceHandler::syncPutChannelsResult),
  m_attachFailMergeSlot(this, &IMServiceHandler::attachFailMergeResult),
  m_syncMergeServersSlot(this, &IMServiceHandler::syncMergeServersResult),
  m_syncMergeChannelsSlot(this, &IMServiceHandler::syncMergeChannelsResult),
  m_syncDelGoneServersSlot(this, &IMServiceHandler::syncDelGoneServersResult),
  m_syncDelGoneChannelsSlot(this, &IMServiceHandler::syncDelGoneChannelsResult),
  m_removeChannelSlot(this, &IMServiceHandler::removeChannelResult),
  m_connectionState(service)
{
	MojLogTrace(IMServiceApp::s_log);
	m_loginState = NULL;
	m_activeProcesses = 0;
	m_shutdownCallbackId = 0;
	m_displayController = NULL;
	m_authChannel = NULL;
	m_typingChannel = NULL;
	m_syncInFlight = false;
}

IMServiceHandler::~IMServiceHandler()
{
	MojLogTrace(IMServiceApp::s_log);
	delete m_loginState;
	delete m_displayController;
	delete m_authChannel;
	LibpurpleAdapter::assignTypingChannel(NULL);
	delete m_typingChannel;
}


/*
 * Initialize the Service
 *
 */
MojErr IMServiceHandler::init()
{
	MojLogTrace(IMServiceApp::s_log);
	MojLogInfo(IMServiceApp::s_log, IMVersionString);

	MojErr err = addMethods(s_methods);
	MojErrCheck(err);

	// set up the incoming message callback pointer
	LibpurpleAdapter::assignIMServiceHandler(this);

	// create the display controller to keep track of screen changes
	m_displayController = new DisplayController(m_service);
	m_displayController->createSubscription();

	// create the interactive-login (QR) challenge channel and hand it to the adapter
	m_authChannel = new AuthChannel(m_service);
	LibpurpleAdapter::assignAuthChannel(m_authChannel);

	// who is typing to us, for the Messaging app's watchTyping
	m_typingChannel = new TypingChannel(m_service);
	LibpurpleAdapter::assignTypingChannel(m_typingChannel);

	// consume a one-shot purge sentinel, if present (shell-driven service reset without luna-send)
	checkPurgeSentinel();

	// Watch the login states directly, not only through the activity. Logged rather than fatal:
	// the activity path, where it works, still drives logins.
	MojErr subErr = subscribeLoginStateDirect();
	if (subErr != MojErrNone)
	{
		MojString error;
		MojErrToString(subErr, error);
		MojLogError(IMServiceApp::s_log, _T("init: login-state subscription failed: %d - %s - no account will log in"),
				subErr, error.data());
	}

	return MojErrNone;
}

/*
 * Watch the login-state kind directly instead of relying on the activitymanager "Libpurple
 * loginstate" activity. ConnectionStateHandler already made this move for connection state. A db8
 * watch answers with the current state and then fires once at the next change, so it is armed
 * again each time (loginStateWatchResult) - still with none of the activity's moving parts
 * (exists -> fires -> delivered -> adopted -> completed with restart).
 *
 * Two ways the activity misses routinely, both measured: its shipped trigger is `_rev > 0`, true
 * as soon as any login state exists, so it fires at birth and expires unadopted; and
 * activitymanager cannot deliver a callback to a transport it did not launch, which is the case
 * under systemd.
 *
 * Additive: the activity still exists, and handleLoginStateChange() tolerates no $activity. It no
 * longer declares power: nothing completes it, so activitymanager held the phone awake for its full
 * 900 s each time it was created.
 */
MojErr IMServiceHandler::subscribeLoginStateDirect()
{
	MojDbQuery query;
	MojErr err = query.from(_T("com.palm.imloginstate:1"));
	MojErrCheck(err);
	err = query.where(_T("_rev"), MojDbQuery::OpGreaterThan, 0);
	MojErrCheck(err);

	MojLogInfo(IMServiceApp::s_log, _T("subscribeLoginStateDirect - subscribing to the login states"));

	// watch=true: db8 answers now with the current records, then once more with "fired" at the
	// next change, and that ends the request ("subscribe":false). loginStateWatchResult arms a new
	// watch each time it fires. The new request goes on the other slot, never on the one whose
	// callback is running.
	MojDbClient::Signal::Slot<IMServiceHandler>& slot = m_loginStateWatchOnSecond ? m_loginStateWatchSlot2 : m_loginStateWatchSlot;
	m_loginStateWatchOnSecond = !m_loginStateWatchOnSecond;
	slot.cancel();
	err = m_dbClient.find(slot, query, true);
	MojErrCheck(err);

	return MojErrNone;
}

/*
 * A login-state record changed (or this is the first answer). Drive the same machine the activity
 * callback drives. The payload carries no "$activity", which handleLoginStateChange copes with.
 */
MojErr IMServiceHandler::loginStateWatchResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("loginStateWatchResult: subscription failed: %d - %s"), err, error.data());
		return MojErrNone;
	}

	// webOS: the watch has fired and is over. This used to be taken for a standing subscription:
	// only the first change after start was ever seen, so an account set to available later never
	// signed in. Arm a new watch instead of processing this one; its first answer is the current
	// records, sent once it is watching, so a change made in between is not lost and none is
	// handled twice.
	bool fired = false;
	if (payload.get(_T("fired"), fired) && fired)
	{
		MojLogInfo(IMServiceApp::s_log, _T("loginStateWatchResult - login state changed, re-arming the watch"));
		MojErr subErr = subscribeLoginStateDirect();
		if (subErr == MojErrNone)
			return MojErrNone;
		MojString error;
		MojErrToString(subErr, error);
		MojLogError(IMServiceApp::s_log, _T("loginStateWatchResult: re-arming failed: %d - %s - processing this change only"), subErr, error.data());
	}

	MojLogInfo(IMServiceApp::s_log, _T("loginStateWatchResult - login state changed, processing"));
	return handleLoginStateChange(NULL, payload);
}

/*
 * True only when the activity's trigger explicitly reports failure. Absence of returnValue is not
 * failure: a db8 watch callback carries just the key the activity declared ("fired"), so the old
 * "returnValue must be present and true" test discarded every outbound drain and messages sat in
 * the outbox for ever.
 */
bool IMServiceHandler::triggerReportedFailure(const MojObject& activityObj, MojObject& trigger)
{
	if (!activityObj.get(_T("trigger"), trigger))
		return false;

	bool retVal = true;
	return trigger.get(_T("returnValue"), retVal) && !retVal;
}

MojErr IMServiceHandler::onCreate(MojServiceMessage* serviceMsg, const MojObject payload)
{
    MojString accountId;
    MojErr err = payload.getRequired("accountId", accountId);
    if (err != MojErrNone || accountId.empty()) {
		MojLogError(IMServiceApp::s_log, _T("IMServiceHandler::onCreate accountId empty or error %d"), err);
        serviceMsg->replyError(err);
		return err;
	}

#ifndef IMLIBPURPLE_LEGACY_DB8
    MojObject config;
    payload.get("config", config);

    MojObject res;
    res.putString("accountId", accountId);
    res.put("config", config);
    res.putString("_kind", "com.palm.config.libpurple:1");

    // Write config to db:
    m_dbClient.put(m_putConfigSlot, res);
#endif // !IMLIBPURPLE_LEGACY_DB8

    serviceMsg->replySuccess();
    return MojErrNone;
}

MojErr IMServiceHandler::onDelete(MojServiceMessage* serviceMsg, const MojObject payload)
{
    MojString accountId;
    bool found = false;
    payload.get("accountId", accountId, found);
    if (!found || accountId.empty()) {
        MojErr err = MojErrInvalidArg;
		MojLogError(IMServiceApp::s_log, _T("IMServiceHandler::onDelete accountId empty or error %d"), err);
        serviceMsg->replyError(err);
		return err;
	}

    /* keepData: forwarded by the (patched) account service from deleteAccount when the user ticked
     * "Keep this account's data on this device" in the Remove Account dialog. Absent/false => wipe the
     * account's db8 data (the historical default). The live PurpleAccount teardown and login/config
     * purge below always run, so the account is genuinely removed from Accounts either way; keepData
     * only preserves the user-visible history (contacts / messages / server-room roster). */
    bool keepData = false;
    MojObject keepDataVal;
    if (payload.get(_T("keepData"), keepDataVal))
        keepData = keepDataVal.boolValue();
    MojLogInfo(IMServiceApp::s_log, _T("IMServiceHandler::onDelete accountId=%s keepData=%d"), accountId.data(), keepData);

    /* webOS Teams port: remove the persisted PurpleAccount (accounts.xml + buddy list
     * + stored OAuth refresh_token) tagged with this webOS accountId, so re-adding the
     * account starts from a genuinely clean state. Grab the username + serviceName first
     * so we can purge this account's db8 chat data below. Always runs (unlinking the live
     * account is independent of keeping its history). */
    std::string delUsername, delServiceName;
    LibpurpleAdapter::deleteAccountByWebosId(accountId.data(), &delUsername, &delServiceName);

    /* Purge the account's db8 chat records so the Messaging app doesn't keep showing old
     * conversations/contacts after the account is deleted. The disable path
     * (OnEnabledHandler::accountDisabled) does this on toggle-off, but on a real delete
     * the account is already gone from the account manager, so its username/serviceName
     * can't be resolved there and the purge never runs. Do it explicitly here - gated on
     * keepData (imloginstate is still cleared inside; only the user data is preserved). */
    purgeAccountData(accountId.data(),
                     delUsername.empty() ? NULL : delUsername.c_str(),
                     delServiceName.empty() ? NULL : delServiceName.c_str(),
                     keepData);

    /* keepData: the user kept this account's data. Record a com.palm.imretaineddata:1 marker so a later
     * "Delete Account Data" UI can list it and purge it on demand. The account itself is gone from
     * Accounts now, so stash the keys the later purge needs (username + serviceName) plus a friendly
     * label (alias + templateId, forwarded by the patched account service) and a deletedAt timestamp. */
    if (keepData)
    {
        /* Dedupe: drop any earlier marker for this SAME account before writing the new one, so a
         * remove -> re-add -> remove-with-keep cycle doesn't leave duplicates. The re-added account has
         * a new accountId, so match on serviceName + username (byServiceAndUsername index). db8 processes
         * this del before the put below (FIFO per client), so the fresh marker survives. */
        if (!delServiceName.empty() && !delUsername.empty())
        {
            MojString dSvc, dUsr;
            dSvc.assign(delServiceName.c_str());
            dUsr.assign(delUsername.c_str());
            MojDbQuery dedupQuery;
            dedupQuery.from(_T("com.palm.imretaineddata:1"));
            dedupQuery.where(_T("serviceName"), MojDbQuery::OpEq, dSvc);
            dedupQuery.where(_T("username"), MojDbQuery::OpEq, dUsr);
            MojErr derr = m_dbClient.del(m_deleteRetainedDataSlot, dedupQuery);
            if (derr != MojErrNone)
                MojLogError(IMServiceApp::s_log, _T("onDelete: dedupe del(imretaineddata) failed: %d"), derr);
        }

        MojObject rec;
        rec.putString(_T("_kind"), _T("com.palm.imretaineddata:1"));
        rec.putString(_T("accountId"), accountId);
        if (!delUsername.empty())
        {
            MojString u; u.assign(delUsername.c_str());
            rec.putString(_T("username"), u);
        }
        if (!delServiceName.empty())
        {
            MojString s; s.assign(delServiceName.c_str());
            rec.putString(_T("serviceName"), s);
        }
        MojString aliasStr; bool aliasFound = false;
        payload.get(_T("alias"), aliasStr, aliasFound);
        if (aliasFound && !aliasStr.empty())
            rec.putString(_T("alias"), aliasStr);
        MojString templateIdStr; bool tidFound = false;
        payload.get(_T("templateId"), templateIdStr, tidFound);
        if (tidFound && !templateIdStr.empty())
            rec.putString(_T("templateId"), templateIdStr);
        rec.putInt(_T("deletedAt"), (MojInt64) time(NULL));
        m_dbClient.put(m_putRetainedDataSlot, rec);
        MojLogInfo(IMServiceApp::s_log, _T("onDelete: recorded retained-data marker for kept account %s (service %s)"),
                   accountId.data(), delServiceName.empty() ? "?" : delServiceName.c_str());
    }

#ifndef IMLIBPURPLE_LEGACY_DB8
    MojDbQuery query;
    query.from("com.palm.config.libpurple:1");
    query.where("accountId", MojDbQuery::OpEq, accountId);

    m_dbClient.del(m_deleteConfigSlot, query);
#endif // !IMLIBPURPLE_LEGACY_DB8

    serviceMsg->replySuccess();
    return MojErrNone;
}

MojErr IMServiceHandler::purgeRetainedData(MojServiceMessage* serviceMsg, const MojObject payload)
{
    /* Wipe the data that keepData preserved for a since-removed account. The Accounts app "Delete
     * Account Data" list passes the marker's stored keys (captured at delete time; the account no
     * longer exists so they can't be re-resolved). purgeAccountData(...,false) does the wipe; then we
     * delete the com.palm.imretaineddata marker (indexed by accountId) so it drops out of the list. */
    MojString accountId, username, serviceName;
    bool found = false;
    payload.get(_T("accountId"), accountId, found);
    payload.get(_T("username"), username, found);
    payload.get(_T("serviceName"), serviceName, found);

    if (accountId.empty()) {
        MojErr err = MojErrInvalidArg;
        MojLogError(IMServiceApp::s_log, _T("purgeRetainedData: accountId required"));
        serviceMsg->replyError(err);
        return err;
    }

    MojLogInfo(IMServiceApp::s_log, _T("purgeRetainedData: accountId=%s username=%s serviceName=%s"),
               accountId.data(), username.empty() ? "" : username.data(), serviceName.empty() ? "" : serviceName.data());

    purgeAccountData(accountId.data(),
                     username.empty() ? NULL : username.data(),
                     serviceName.empty() ? NULL : serviceName.data(),
                     false);

    MojDbQuery q;
    q.from(_T("com.palm.imretaineddata:1"));
    q.where(_T("accountId"), MojDbQuery::OpEq, accountId);
    MojErr err = m_dbClient.del(m_deleteRetainedDataSlot, q);
    if (err != MojErrNone)
        MojLogError(IMServiceApp::s_log, _T("purgeRetainedData: del(marker) failed: %d"), err);

    serviceMsg->replySuccess();
    return MojErrNone;
}

/*
 * CONTACTS capability "sync" - see declaration comment in IMServiceHandler.h. Contacts here are
 * normally kept current live (BuddyListConsolidator runs on login and again whenever libpurple's
 * buddy_added_cb fires), so this is a manual nudge for whatever account the caller names, not a
 * distinct fetch path of its own.
 */
MojErr IMServiceHandler::sync(MojServiceMessage* serviceMsg, const MojObject payload)
{
    MojString accountId;
    MojErr err = payload.getRequired("accountId", accountId);
    if (err != MojErrNone || accountId.empty()) {
        MojLogError(IMServiceApp::s_log, _T("IMServiceHandler::sync accountId empty or error %d"), err);
        serviceMsg->replyError(MojErrInvalidArg);
        return MojErrInvalidArg;
    }

    std::string username, serviceName;
    if (!LibpurpleAdapter::findAccountByWebosId(accountId.data(), &username, &serviceName)) {
        MojLogError(IMServiceApp::s_log, _T("IMServiceHandler::sync: no live account for accountId=%s"), accountId.data());
        serviceMsg->replyError(MojErrNotFound);
        return MojErrNotFound;
    }

    MojLogInfo(IMServiceApp::s_log, _T("IMServiceHandler::sync: requesting contact re-sync for %s/%s"),
               serviceName.c_str(), username.c_str());
    m_loginState->buddyListChanged(serviceName.c_str(), username.c_str());

    serviceMsg->replySuccess();
    return MojErrNone;
}

/*
 * Purge all db8 records belonging to a deleted account. Mirrors
 * OnEnabledHandler::accountDisabled():
 *   - imloginstate / contact / imbuddystatus  keyed by accountId
 *   - immessage / imcommand                    keyed by username (+serviceName)
 *   - imserver / imchannel                     keyed by serviceName (the Servers/Rooms roster)
 * The immessage/imcommand records carry username + serviceName (not accountId), so those
 * are only purged when we managed to resolve the username from the PurpleAccount. The
 * imserver/imchannel roster rows (written by syncServersChannels) carry only serviceName
 * (no username, no accountId), so those are purged when serviceName is resolved - otherwise
 * a deleted Discord/Telegram account leaves orphaned server/channel rows that keep the app's
 * chatthreads alive. The ChatThreader service removes the now-empty chats.
 */
MojErr IMServiceHandler::purgeAccountData(const char* accountId, const char* username, const char* serviceName, bool keepData)
{
	MojLogInfo(IMServiceApp::s_log, _T("purgeAccountData: accountId=%s username=%s serviceName=%s keepData=%d"),
	           accountId ? accountId : "", username ? username : "", serviceName ? serviceName : "", keepData);

	MojErr err;

	// MojDbQuery::where takes a MojObject; MojObject's const char* ctor is private, so
	// wrap raw strings in MojString (which converts to MojObject implicitly, as elsewhere).
	MojString accountIdStr;
	err = accountIdStr.assign(accountId ? accountId : "");
	MojErrCheck(err);

	// imloginstate - keyed by accountId
	MojDbQuery queryLoginState;
	queryLoginState.from(IM_LOGINSTATE_KIND);
	queryLoginState.where(_T("accountId"), MojDbQuery::OpEq, accountIdStr);
	err = m_dbClient.del(m_deleteImLoginStateSlot, queryLoginState);
	MojErrCheck(err);

	// keepData: the user asked to unlink the account but KEEP its data on this device. imloginstate
	// above is live session/login state (always cleared - the account is gone), but everything below is
	// user-visible history - contacts, buddy presence, the Servers/Rooms roster, and messages/commands.
	// Preserve it and return early. Default (keepData=false) falls through and wipes as before.
	if (keepData)
	{
		MojLogInfo(IMServiceApp::s_log, _T("purgeAccountData: keepData set - preserving contacts/messages/roster for accountId %s"), accountId ? accountId : "");
		return MojErrNone;
	}

	// contact - keyed by accountId
	MojDbQuery queryContact;
	queryContact.from(IM_CONTACT_KIND);
	queryContact.where(_T("accountId"), MojDbQuery::OpEq, accountIdStr);
	err = m_dbClient.del(m_deleteContactsSlot, queryContact);
	MojErrCheck(err);

	// imbuddystatus - keyed by accountId, lives in tempdb
	MojDbQuery queryBuddyStatus;
	queryBuddyStatus.from(IM_BUDDYSTATUS_KIND);
	queryBuddyStatus.where(_T("accountId"), MojDbQuery::OpEq, accountIdStr);
	err = m_tempdbClient.del(m_deleteImBuddyStatusSlot, queryBuddyStatus);
	MojErrCheck(err);

	// imserver + imchannel (the Servers/Rooms roster, com.palm.imserver:1 / com.palm.imchannel:1)
	// are keyed by serviceName. syncServersChannels writes these rows with serviceName (+remoteId,
	// +serverId for channels) but NEVER an accountId - the imserver "byAccountId" index in the kind
	// def is defined but unpopulated - so serviceName is the only usable key, exactly as
	// syncServersChannelsStart()/syncFindChannels() query them. Both properties are index leads
	// (imserver "byservice"; imchannel "byRemoteId" = serviceName+remoteId), so the del is indexable.
	// Without this a deleted account's guilds/channels linger and keep their chatthreads visible.
	// Purge only when serviceName resolved (there is no per-row fallback key).
	// NOTE: serviceName is a service TYPE (e.g. type_discord), not per-account, and these rows carry
	// no per-account discriminator, so a hypothetical second still-present account of the SAME service
	// would have its (shared) roster rows removed too; that account's next syncServersChannels
	// enumeration re-creates them, so it self-heals. immessage/imcommand below stay username-scoped.
	// imchannel holds chatThreadId; we do NOT delete chatthreads here - the ChatThreader service GCs
	// the now-empty threads once their backing channel/messages are gone.
	if (serviceName != NULL && *serviceName != '\0')
	{
		MojString svcNameStr;
		err = svcNameStr.assign(serviceName);
		MojErrCheck(err);

		MojDbQuery queryServers;
		queryServers.from(_T("com.palm.imserver:1"));
		queryServers.where(_T("serviceName"), MojDbQuery::OpEq, svcNameStr);
		err = m_dbClient.del(m_deleteImServersSlot, queryServers);
		MojErrCheck(err);

		MojDbQuery queryChannels;
		queryChannels.from(_T("com.palm.imchannel:1"));
		queryChannels.where(_T("serviceName"), MojDbQuery::OpEq, svcNameStr);
		err = m_dbClient.del(m_deleteImChannelsSlot, queryChannels);
		MojErrCheck(err);
	}
	else
	{
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: no serviceName resolved - imserver/imchannel not purged for accountId %s"), accountId ? accountId : "");
	}

	// TODO: the shared per-service on-disk caches (/var/luna/data/im-avatars and
	// /media/internal/.im-attachments/<serviceName>) are cross-account and are intentionally NOT
	// touched here - purging them needs last-account-of-service logic (only safe once the FINAL
	// account of a service is removed), which is out of scope for this per-account delete.

	// immessage + imcommand are keyed by username (the account owner), not accountId.
	if (username != NULL && *username != '\0')
	{
		MojString usernameStr;
		err = usernameStr.assign(username);
		MojErrCheck(err);
		bool haveService = (serviceName != NULL && *serviceName != '\0');
		MojString serviceNameStr;
		if (haveService)
		{
			err = serviceNameStr.assign(serviceName);
			MojErrCheck(err);
		}

		MojDbQuery queryMessage;
		queryMessage.from(IM_IMMESSAGE_KIND);
		if (haveService)
			queryMessage.where(_T("serviceName"), MojDbQuery::OpEq, serviceNameStr);
		queryMessage.where(_T("username"), MojDbQuery::OpEq, usernameStr);
		err = m_dbClient.del(m_deleteImMessagesSlot, queryMessage);
		MojErrCheck(err);

		MojDbQuery queryCommand;
		queryCommand.from(IM_IMCOMMAND_KIND);
		if (haveService)
			queryCommand.where(_T("serviceName"), MojDbQuery::OpEq, serviceNameStr);
		queryCommand.where(_T("fromUsername"), MojDbQuery::OpEq, usernameStr);
		err = m_dbClient.del(m_deleteImCommandsSlot, queryCommand);
		MojErrCheck(err);
	}
	else
	{
		// No accountId-based fallback is possible: com.palm.immessage.libpurple:1 /
		// com.palm.imcommand.libpurple:1 (extending com.palm.immessage:1 / com.palm.imcommand:1)
		// carry only serviceName + username (see the kind defs / IMMessage.cpp - no accountId prop),
		// so with the username unresolved there is no per-account key to delete on. Deleting by
		// serviceName alone would over-delete a co-existing same-service account's messages, so we
		// intentionally skip rather than risk that. These rows are instead swept by purgeServiceData()
		// (whole-service reset) if the service is later fully removed.
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: no username resolved - immessage/imcommand not purged for accountId %s"), accountId ? accountId : "");
	}

	return MojErrNone;
}

// Sentinel a shell (novacom) can drop to purge a whole service's leftover data at next start --
// one serviceName per line ("type_whatsapp"), '#' comments and blanks ignored. Consumed (deleted)
// after processing so it fires exactly once. Lives on /media/internal so it survives a reboot but
// is trivially writable without luna-send.
#define PURGE_SENTINEL_PATH "/media/internal/.im-purge-services"

MojErr IMServiceHandler::purgeServiceData(const char* serviceName)
{
	if (serviceName == NULL || *serviceName == '\0')
		return MojErrNone;
	MojLogInfo(IMServiceApp::s_log, _T("purgeServiceData: purging all db8 records for serviceName=%s"), serviceName);

	MojErr err;
	MojString svc;
	err = svc.assign(serviceName);
	MojErrCheck(err);

	// contacts - com.palm.contact.libpurple. No accountId available for an orphan, but the kind is
	// queryable by ims.type (leading prop of the byUsernameAndServiceName index) and a buddy's IM
	// entry type IS the serviceName.
	MojDbQuery queryContact;
	queryContact.from(IM_CONTACT_KIND);
	err = queryContact.where(_T("ims.type"), MojDbQuery::OpEq, svc);
	MojErrCheck(err);
	err = m_dbClient.del(m_deleteContactsSlot, queryContact);
	MojErrCheck(err);

	// immessage - serviceAndUsername index, leading prop serviceName.
	MojDbQuery queryMessage;
	queryMessage.from(IM_IMMESSAGE_KIND);
	err = queryMessage.where(_T("serviceName"), MojDbQuery::OpEq, svc);
	MojErrCheck(err);
	err = m_dbClient.del(m_deleteImMessagesSlot, queryMessage);
	MojErrCheck(err);

	// imcommand - pendingBuddyInvite index, leading prop serviceName.
	MojDbQuery queryCommand;
	queryCommand.from(IM_IMCOMMAND_KIND);
	err = queryCommand.where(_T("serviceName"), MojDbQuery::OpEq, svc);
	MojErrCheck(err);
	err = m_dbClient.del(m_deleteImCommandsSlot, queryCommand);
	MojErrCheck(err);

	// imbuddystatus - tempdb (byUserName index, leading prop serviceName). tempdb clears on reboot
	// anyway, but purge here too so an in-session reset takes effect immediately.
	MojDbQuery queryBuddyStatus;
	queryBuddyStatus.from(IM_BUDDYSTATUS_KIND);
	err = queryBuddyStatus.where(_T("serviceName"), MojDbQuery::OpEq, svc);
	MojErrCheck(err);
	err = m_tempdbClient.del(m_deleteImBuddyStatusSlot, queryBuddyStatus);
	MojErrCheck(err);

	return MojErrNone;
}

void IMServiceHandler::checkPurgeSentinel()
{
	FILE* f = fopen(PURGE_SENTINEL_PATH, "r");
	if (f == NULL)
		return;
	MojLogInfo(IMServiceApp::s_log, _T("checkPurgeSentinel: %s present -- purging listed services"), PURGE_SENTINEL_PATH);
	char line[256];
	while (fgets(line, sizeof(line), f) != NULL)
	{
		char* s = line;
		while (*s == ' ' || *s == '\t')
			++s;
		size_t n = strlen(s);
		while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' ' || s[n-1] == '\t'))
			s[--n] = '\0';
		if (*s == '\0' || *s == '#')
			continue;
		purgeServiceData(s);
	}
	fclose(f);
	// One-shot: remove the sentinel so it does not purge again on the next start.
	if (unlink(PURGE_SENTINEL_PATH) != 0)
		MojLogError(IMServiceApp::s_log, _T("checkPurgeSentinel: failed to remove %s"), PURGE_SENTINEL_PATH);
}

MojErr IMServiceHandler::deleteImLoginStateResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(imloginstate) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteImMessagesResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(immessage) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteImCommandsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(imcommand) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteContactsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(contact) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteImBuddyStatusResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(imbuddystatus) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteImServersResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(imserver) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteImChannelsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeAccountData: del(imchannel) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::putRetainedDataResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("onDelete: put(imretaineddata) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::deleteRetainedDataResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("purgeRetainedData: del(imretaineddata marker) failed: %d"), err);
	return MojErrNone;
}

/*
 * webOS Servers/Rooms M3: upsert the enumerated guild->channel roster (from
 * LibpurpleAdapter::enumerateServersChannels) into db8. db8 has no native upsert, so we clear this
 * account's imserver/imchannel and recreate them. imchannel.serverId must reference the imserver's
 * db8-assigned _id, so the writes chain: del imchannel -> del imserver -> put imserver (capture the
 * assigned ids) -> put imchannel. m_syncServers holds the pending roster across the async hops (one
 * account at a time; a fresh sync overwrites any in flight - the more recent roster wins).
 */
bool IMServiceHandler::syncServersChannels(const char* serviceName, const char* username, MojObject& serversObj)
{
	MojLogInfo(IMServiceApp::s_log, _T("syncServersChannels: serviceName=%s servers=%d"),
		serviceName ? serviceName : "", (int)serversObj.size());

	if (serviceName == NULL || *serviceName == '\0')
		return false;

	// SAFETY: never wipe on an empty roster. An empty enumeration (out-of-sync guild trees) must NOT
	// delete the account's existing (message-driven) server/channel records. Only a non-empty roster
	// drives the delete+recreate. (enumerateServersChannels already guards this; belt and suspenders.)
	if (serversObj.size() == 0)
	{
		MojLogInfo(IMServiceApp::s_log, _T("syncServersChannels: empty roster; leaving existing records untouched"));
		return true;
	}

	// SERIALIZE: the delete->recreate chain below runs across async db8 callbacks on shared member
	// state (m_syncServiceName / m_syncServers). Concurrent enumerations (Discord + Telegram both
	// firing on their post-sync debounce) would clobber that state mid-chain and delete the wrong
	// account's records in a never-converging churn. If a sync is already in flight, skip this one -
	// the blist-changed trigger / next login re-enumerates, and the roster-signature guard means an
	// unchanged roster won't re-sync anyway.
	// Returns false, so the caller knows this roster did not land and can offer it again: two
	// accounts signing in together (two IRC networks) would otherwise leave the second one's
	// roster out until something in it changed.
	if (m_syncInFlight)
	{
		MojLogInfo(IMServiceApp::s_log, _T("syncServersChannels: a sync is already in flight; skipping %s"), serviceName);
		return false;
	}
	m_syncInFlight = true;

	MojErr err = m_syncServiceName.assign(serviceName);
	if (err != MojErrNone)
	{
		m_syncInFlight = false;
		return false;
	}
	m_syncServers = serversObj;

	err = syncServersChannelsStart();
	if (err != MojErrNone)
	{
		m_syncInFlight = false;
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: start failed: %d"), err);
		return false;
	}
	return true;
}

// Stage 1: find this account's existing imserver rows so we can diff (not wipe) against the roster.
MojErr IMServiceHandler::syncServersChannelsStart()
{
	m_syncServerIdByRemote.clear();
	m_syncNewServerRemotes.clear();

	MojDbQuery query;
	MojErr err = query.from(_T("com.palm.imserver:1"));
	MojErrCheck(err);
	err = query.where(_T("serviceName"), MojDbQuery::OpEq, m_syncServiceName);
	MojErrCheck(err);
	err = m_dbClient.find(m_syncFindServersSlot, query);
	MojErrCheck(err);
	return MojErrNone;
}

// Stage 2: diff servers by remoteId. MERGE existing (keep _id), PUT new (need their assigned _ids to
// stamp onto channels), DEL those that vanished from the roster.
MojErr IMServiceHandler::syncFindServersResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: find(imserver) failed: %d"), err);
		m_syncInFlight = false;
		return MojErrNone;
	}

	// existing remoteId -> _id
	std::map<std::string, MojString> existing;
	MojObject results;
	payload.get(_T("results"), results);
	for (MojObject::ConstArrayIterator it = results.arrayBegin(); it != results.arrayEnd(); ++it)
	{
		MojString rid, id;
		bool f = false;
		it->get(_T("remoteId"), rid, f);
		it->get(_T("_id"), id, f);
		if (!rid.empty())
			existing[std::string(rid.data())] = id;
	}

	MojObject::ObjectVec mergeServers, putServers;
	MojObject delGoneServers;   // array of _id values
	std::set<std::string> incoming;

	for (MojObject::ConstArrayIterator sIt = m_syncServers.arrayBegin(); sIt != m_syncServers.arrayEnd(); ++sIt)
	{
		MojString remoteId, name;
		bool f = false;
		sIt->get(_T("remoteId"), remoteId, f);
		sIt->get(_T("name"), name, f);
		// Servers tab options (ChannelOptions.h), on protocols that have them
		bool muted = false, background = false;
		const bool hasMuted = sIt->get(_T("muted"), muted);
		const bool hasBackground = sIt->get(_T("background"), background);
		if (remoteId.empty())
			continue;
		incoming.insert(std::string(remoteId.data()));

		std::map<std::string, MojString>::iterator e = existing.find(std::string(remoteId.data()));
		if (e != existing.end())
		{
			// existing -> merge in place (keep _id); update the display fields only
			MojObject m;
			MojErrCheck(m.putString(_T("_kind"), _T("com.palm.imserver:1")));
			MojErrCheck(m.put(_T("_id"), e->second));
			MojErrCheck(m.putString(_T("displayName"), name));
			MojErrCheck(m.putString(_T("name"), name));
			if (hasMuted)
				MojErrCheck(m.putBool(_T("muted"), muted));
			if (hasBackground)
				MojErrCheck(m.putBool(_T("background"), background));
			MojErrCheck(mergeServers.push(m));
			m_syncServerIdByRemote[std::string(remoteId.data())] = e->second; // _id known now
		}
		else
		{
			// new -> put (assigned _id comes back in syncPutServersResult, matched by this order)
			MojObject s;
			MojErrCheck(s.putString(_T("_kind"), _T("com.palm.imserver:1")));
			MojErrCheck(s.putString(_T("serviceName"), m_syncServiceName));
			MojErrCheck(s.putString(_T("remoteId"), remoteId));
			MojErrCheck(s.putString(_T("displayName"), name));
			MojErrCheck(s.putString(_T("name"), name));
			if (hasMuted)
				MojErrCheck(s.putBool(_T("muted"), muted));
			if (hasBackground)
				MojErrCheck(s.putBool(_T("background"), background));
			MojErrCheck(putServers.push(s));
			m_syncNewServerRemotes.push_back(std::string(remoteId.data()));
		}
	}

	// ADDITIVE/MERGE-ONLY: do NOT delete servers that are absent from this roster snapshot. The async
	// prpls (tdlib/whatsmeow) populate the blist in waves after login, so any single enumeration is a
	// PARTIAL view - a server missing right now is almost always still-loading, not "left". Deleting it
	// cascaded into deleting its channels, which orphaned their chatthreads and spawned duplicate threads
	// when the server reloaded. Left-behind servers are handled by an explicit cleanup instead.
	(void)incoming; (void)delGoneServers;

	// fire cleanup (does not gate m_syncInFlight - the put-chain does)
	if (!mergeServers.empty())
		m_dbClient.merge(m_syncMergeServersSlot, mergeServers.begin(), mergeServers.end());

	// put new servers if any (need their _ids for channels); otherwise the server map is complete now.
	if (!putServers.empty())
	{
		MojErr merr = m_dbClient.put(m_syncPutServersSlot, putServers.begin(), putServers.end());
		MojErrCheck(merr);
	}
	else
	{
		return syncFindChannels();
	}
	return MojErrNone;
}

// Stage 3: new servers created -> record their _ids (in the order they were put), then find channels.
MojErr IMServiceHandler::syncPutServersResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: put(imserver) failed: %d"), err);
		m_syncInFlight = false;
		return MojErrNone;
	}

	MojObject results;
	payload.get(_T("results"), results);
	size_t i = 0;
	for (MojObject::ConstArrayIterator rIt = results.arrayBegin();
	     rIt != results.arrayEnd() && i < m_syncNewServerRemotes.size(); ++rIt, ++i)
	{
		MojString id;
		bool f = false;
		rIt->get(_T("id"), id, f);
		if (f)
			m_syncServerIdByRemote[m_syncNewServerRemotes[i]] = id;
	}
	return syncFindChannels();
}

// Stage 4: find existing imchannel rows so we can diff (not wipe) the channels too.
//
// db8 caps a find at MojDbQuery::MaxQueryLimit (500) rows per response and, when more match, returns
// a "next" page cursor. A single unpaginated find therefore only ever saw the first 500 channels, so
// every channel past 500 was absent from the "existing" map, looked new, and was PUT again on every
// sync - the recurring duplicate-imchannel bug (thousands of rows for a ~1200-chat Teams account).
// Walk ALL pages, accumulating into m_syncExistingChannels, and only diff once a page has no "next".
MojErr IMServiceHandler::syncFindChannels()
{
	m_syncExistingChannels.clear();
	m_syncExistingChannelLmt.clear();
	MojObject emptyPage; // null/empty -> first page
	return syncFindChannelsPage(emptyPage);
}

// Issue one page of the imchannel find. An empty pageObj fetches the first page; otherwise it is the
// "next" cursor returned by the previous page's result. The same slot handles every page.
MojErr IMServiceHandler::syncFindChannelsPage(const MojObject& pageObj)
{
	MojDbQuery query;
	MojErr err = query.from(_T("com.palm.imchannel:1"));
	MojErrCheck(err);
	err = query.where(_T("serviceName"), MojDbQuery::OpEq, m_syncServiceName);
	MojErrCheck(err);
	query.limit(MojDbQuery::MaxQueryLimit); // full 500-row pages
	if (!pageObj.undefined() && !pageObj.null())
	{
		MojDbQuery::Page page;
		err = page.fromObject(pageObj);
		MojErrCheck(err);
		query.page(page);
	}
	err = m_dbClient.find(m_syncFindChannelsSlot, query);
	MojErrCheck(err);
	return MojErrNone;
}

// Stage 5: diff channels by remoteId. MERGE existing (keep _id AND chatThreadId - chatThreadId is
// deliberately NOT included so db8 leaves it untouched, which is what stops the duplicate-thread
// orphaning), PUT new (serverId from the server _id map), DEL those that vanished.
MojErr IMServiceHandler::syncFindChannelsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: find(imchannel) failed: %d"), err);
		m_syncInFlight = false;
		return MojErrNone;
	}

	// Accumulate this page's rows into the cross-page map (remoteId -> _id).
	MojObject results;
	payload.get(_T("results"), results);
	for (MojObject::ConstArrayIterator it = results.arrayBegin(); it != results.arrayEnd(); ++it)
	{
		MojString rid, id;
		bool f = false;
		it->get(_T("remoteId"), rid, f);
		it->get(_T("_id"), id, f);
		MojInt64 lmt = 0;
		it->get(_T("lastMessageTimestamp"), lmt);
		if (!rid.empty())
		{
			m_syncExistingChannels[std::string(rid.data())] = id;
			m_syncExistingChannelLmt[std::string(rid.data())] = lmt;
		}
	}

	// More pages? db8 returns a "next" cursor when the result was truncated at the 500-row cap.
	// Fetch the next page before diffing so the existing-channel map is complete.
	//
	// Do NOT re-issue the find synchronously from here. This handler runs inside the reply dispatch
	// (MojSignal2::call), where m_syncFindChannelsSlot is still connected to the request that just
	// replied - call() pushes the slot back onto that request's signal before invoking us. Calling
	// syncFindChannelsPage() now would m_dbClient.find() with the same slot, and MojSignalBase::connect()
	// would relink the slot's intrusive list node into the new request while it is still linked in the
	// completed request's list. That corrupts the completed request's slot list, so when the request is
	// torn down its ~MojSignal walks a dangling node and crashes (use-after-free / near-null SEGV). Only
	// Teams has enough channels (>500, ~1200 chats) to reach this paged branch, which is why only Teams
	// crash-looped. Park the cursor and resume on the next main-loop turn: by then the reply has fully
	// unwound and the slot is disconnected, so syncFindChannelsPage() reconnects it cleanly.
	MojObject nextPage;
	if (payload.get(_T("next"), nextPage))
	{
		m_syncNextChannelsPage = nextPage;
		g_idle_add(&IMServiceHandler::SyncFindChannelsNextPage, this);
		return MojErrNone;
	}

	// Last page reached: diff against the full set gathered across every page.
	std::map<std::string, MojString>& existing = m_syncExistingChannels;

	MojObject::ObjectVec mergeChannels, putChannels;
	MojObject delGoneChannels;
	std::set<std::string> incoming;

	for (MojObject::ConstArrayIterator sIt = m_syncServers.arrayBegin(); sIt != m_syncServers.arrayEnd(); ++sIt)
	{
		MojString serverRemote;
		bool f = false;
		sIt->get(_T("remoteId"), serverRemote, f);
		std::map<std::string, MojString>::iterator sm = m_syncServerIdByRemote.find(std::string(serverRemote.data()));
		if (sm == m_syncServerIdByRemote.end())
			continue; // server _id unresolved (shouldn't happen); skip its channels
		MojString serverId = sm->second;

		MojObject channelArr;
		if (!sIt->get(_T("channels"), channelArr))
			continue;

		for (MojObject::ConstArrayIterator cIt = channelArr.arrayBegin(); cIt != channelArr.arrayEnd(); ++cIt)
		{
			MojString remoteId, name, parentId;
			bool cf = false;
			cIt->get(_T("remoteId"), remoteId, cf);
			cIt->get(_T("name"), name, cf);
			bool hasParent = false;
			cIt->get(_T("parentId"), parentId, hasParent);
			MojInt64 position = 0;
			cIt->get(_T("position"), position);
			bool muted = false, background = false;
			const bool hasMuted = cIt->get(_T("muted"), muted);
			const bool hasBackground = cIt->get(_T("background"), background);
			MojInt64 lastMessageTimestamp = 0;
			const bool hasLmt = cIt->get(_T("lastMessageTimestamp"), lastMessageTimestamp);
			if (remoteId.empty())
				continue;
			incoming.insert(std::string(remoteId.data()));

			std::map<std::string, MojString>::iterator e = existing.find(std::string(remoteId.data()));
			if (e != existing.end())
			{
				// existing -> merge in place. NOTE: chatThreadId intentionally omitted so the existing
				// channel->chatthread link survives (this is what prevents the duplicate threads).
				MojObject m;
				MojErrCheck(m.putString(_T("_kind"), _T("com.palm.imchannel:1")));
				MojErrCheck(m.put(_T("_id"), e->second));
				MojErrCheck(m.putString(_T("serverId"), serverId));
				MojErrCheck(m.putString(_T("displayName"), name));
				MojErrCheck(m.putString(_T("name"), name));
				if (hasParent)
					MojErrCheck(m.putString(_T("parentId"), parentId));
				MojErrCheck(m.putInt(_T("position"), position));
				if (hasMuted)
					MojErrCheck(m.putBool(_T("muted"), muted));
				if (hasBackground)
					MojErrCheck(m.putBool(_T("background"), background));
				// Rooms ordering: keep the MAX of the stored time and the server-enumerated one, so
				// this sync never lowers a value the forward path (threader.js) wrote, and vice versa.
				{
					std::map<std::string, MojInt64>::iterator le = m_syncExistingChannelLmt.find(std::string(remoteId.data()));
					MojInt64 storedLmt = (le != m_syncExistingChannelLmt.end()) ? le->second : 0;
					MojInt64 bestLmt = (hasLmt && lastMessageTimestamp > storedLmt) ? lastMessageTimestamp : storedLmt;
					if (bestLmt > 0)
						MojErrCheck(m.putInt(_T("lastMessageTimestamp"), bestLmt));
				}
				MojErrCheck(mergeChannels.push(m));
			}
			else
			{
				// new -> put
				MojObject channel;
				MojErrCheck(channel.putString(_T("_kind"), _T("com.palm.imchannel:1")));
				MojErrCheck(channel.putString(_T("serviceName"), m_syncServiceName));
				MojErrCheck(channel.putString(_T("remoteId"), remoteId));
				MojErrCheck(channel.putString(_T("serverId"), serverId));
				MojErrCheck(channel.putString(_T("displayName"), name));
				MojErrCheck(channel.putString(_T("name"), name));
				if (hasParent)
					MojErrCheck(channel.putString(_T("parentId"), parentId));
				MojErrCheck(channel.putInt(_T("position"), position));
				if (hasMuted)
					MojErrCheck(channel.putBool(_T("muted"), muted));
				if (hasBackground)
					MojErrCheck(channel.putBool(_T("background"), background));
				if (hasLmt && lastMessageTimestamp > 0)
					MojErrCheck(channel.putInt(_T("lastMessageTimestamp"), lastMessageTimestamp));
				MojErrCheck(putChannels.push(channel));
			}
		}
	}

	// ADDITIVE/MERGE-ONLY: do NOT delete channels absent from this (possibly partial) roster snapshot.
	// A channel missing from one enumeration is almost always still loading (tdlib loads chats in waves),
	// not removed. Deleting it orphaned the channel's chatthread and produced a duplicate thread when the
	// channel reloaded - the exact recurring-duplicate bug. See the servers block above.
	(void)incoming; (void)delGoneChannels;

	if (!mergeChannels.empty())
		m_dbClient.merge(m_syncMergeChannelsSlot, mergeChannels.begin(), mergeChannels.end());

	if (!putChannels.empty())
	{
		MojErr merr = m_dbClient.put(m_syncPutChannelsSlot, putChannels.begin(), putChannels.end());
		MojErrCheck(merr);
	}
	else
	{
		MojLogInfo(IMServiceApp::s_log, _T("syncServersChannels: incremental roster reconcile complete (no new channels)"));
		m_syncInFlight = false;
	}
	return MojErrNone;
}

MojErr IMServiceHandler::syncPutChannelsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: put(imchannel) failed: %d"), err);
	else
		MojLogInfo(IMServiceApp::s_log, _T("syncServersChannels: incremental roster reconcile complete"));
	m_syncInFlight = false;   // put-chain complete: allow the next enumeration to sync
	return MojErrNone;
}

// fire-and-forget cleanup result slots: log only (they don't gate the put-chain / m_syncInFlight).
MojErr IMServiceHandler::syncMergeServersResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: merge(imserver) failed: %d"), err);
	return MojErrNone;
}
MojErr IMServiceHandler::syncMergeChannelsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: merge(imchannel) failed: %d"), err);
	return MojErrNone;
}
MojErr IMServiceHandler::syncDelGoneServersResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: del(gone imserver) failed: %d"), err);
	return MojErrNone;
}
MojErr IMServiceHandler::syncDelGoneChannelsResult(MojObject& payload, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("syncServersChannels: del(gone imchannel) failed: %d"), err);
	return MojErrNone;
}

/*
 * webOS Servers/Rooms M3: openChannel - the Messaging app calls this when the user opens a channel in
 * the Servers tab, so the transport joins the channel (prpl fetches its history + accepts sends).
 *   { "serviceName": "type_discord", "channel": "<channel key/snowflake>", "username": "<optional>" }
 */
MojErr IMServiceHandler::openChannel(MojServiceMessage* serviceMsg, const MojObject payload)
{
	MojLogTrace(IMServiceApp::s_log);

	MojString serviceName, channel, username;
	bool found = false;
	payload.get(_T("serviceName"), serviceName, found);
	bool haveChannel = false;
	payload.get(_T("channel"), channel, haveChannel);
	payload.get(_T("username"), username, found);   // optional

	if (serviceName.empty() || !haveChannel || channel.empty())
	{
		MojLogError(IMServiceApp::s_log, _T("openChannel: serviceName and channel are required"));
		serviceMsg->replyError(MojErrInvalidArg);
		return MojErrNone;
	}

	MojLogInfo(IMServiceApp::s_log, _T("openChannel: serviceName=%s channel=%s"), serviceName.data(), channel.data());
	LibpurpleAdapter::openChannel(serviceName.data(), username.empty() ? NULL : username.data(), channel.data());

	serviceMsg->replySuccess();
	return MojErrNone;
}

/*
 * webOS IRC: leaveChannel - the Messaging app's Leave Channel. The transport leaves the channel
 * (PART), forgets it so it is not joined at the next sign-in, and removes its Servers-tab row.
 *   { "serviceName": "type_irc", "channel": "#chan@network", "username": "<optional>" }
 */
MojErr IMServiceHandler::leaveChannel(MojServiceMessage* serviceMsg, const MojObject& payload)
{
	MojLogTrace(IMServiceApp::s_log);

	MojString serviceName, channel, username;
	bool found = false;
	payload.get(_T("serviceName"), serviceName, found);
	bool haveChannel = false;
	payload.get(_T("channel"), channel, haveChannel);
	payload.get(_T("username"), username, found);   // optional

	if (serviceName.empty() || !haveChannel || channel.empty())
	{
		MojLogError(IMServiceApp::s_log, _T("leaveChannel: serviceName and channel are required"));
		serviceMsg->replyError(MojErrInvalidArg);
		return MojErrNone;
	}

	MojLogInfo(IMServiceApp::s_log, _T("leaveChannel: serviceName=%s channel=%s"), serviceName.data(), channel.data());
	if (!LibpurpleAdapter::leaveChannel(serviceName.data(), username.empty() ? NULL : username.data(), channel.data()))
	{
		serviceMsg->replyError(MojErrNotFound, _T("no such channel on any signed-in account"));
		return MojErrNone;
	}

	serviceMsg->replySuccess();
	return MojErrNone;
}

// The (serviceName, username, usernameTo) every chat call takes; false, with an error sent, when
// one is missing.
static bool chatTarget(MojServiceMessage* serviceMsg, const MojObject& payload, const char* method,
		MojString& serviceName, MojString& username, MojString& usernameTo)
{
	bool found = false;
	payload.get(_T("serviceName"), serviceName, found);
	payload.get(_T("username"), username, found);
	payload.get(_T("usernameTo"), usernameTo, found);
	if (serviceName.empty() || username.empty() || usernameTo.empty())
	{
		MojLogError(IMServiceApp::s_log, _T("%s: serviceName, username and usernameTo are required"), method);
		serviceMsg->replyError(MojErrInvalidArg);
		return false;
	}
	return true;
}

// A SendResult as the reply: success, or why not.
static MojErr replySendResult(MojServiceMessage* serviceMsg, LibpurpleAdapter::SendResult result)
{
	switch (result)
	{
	case LibpurpleAdapter::SENT:
		return serviceMsg->replySuccess();
	case LibpurpleAdapter::USER_NOT_LOGGED_IN:
		return serviceMsg->replyError(MojErrNotFound, _T("the account is not signed in"));
	case LibpurpleAdapter::INVALID_PARAMS:
		return serviceMsg->replyError(MojErrInvalidArg);
	default:
		return serviceMsg->replyError(MojErrNotFound, _T("no conversation to act on"));
	}
}

/*
 * Typing (B1): the Messaging app's composer, while the user types to a buddy.
 *   { "serviceName": "type_telegram", "username": "<ours>", "usernameTo": "<buddy>",
 *     "state": "typing" | "paused" | "none" }
 */
MojErr IMServiceHandler::sendTyping(MojServiceMessage* serviceMsg, const MojObject& payload)
{
	MojString serviceName, username, usernameTo, state;
	if (!chatTarget(serviceMsg, payload, "sendTyping", serviceName, username, usernameTo))
		return MojErrNone;
	bool found = false;
	payload.get(_T("state"), state, found);
	return replySendResult(serviceMsg, LibpurpleAdapter::sendTyping(serviceName.data(), username.data(),
			usernameTo.data(), state.empty() ? "none" : state.data()));
}

/*
 * Typing (B1): who is typing to us. A subscription: the typers there are now first,
 * { "typing": [ {serviceName, username, from, state}, ... ] }, then one event per change,
 * { serviceName, username, from, state }.
 */
MojErr IMServiceHandler::watchTyping(MojServiceMessage* serviceMsg, const MojObject& payload)
{
	(void)payload;
	if (m_typingChannel == NULL)
		return serviceMsg->replyError(MojErrNotInitialized);
	return m_typingChannel->subscribe(serviceMsg);
}

/*
 * Read receipts (B2): the user has read the chat; the prpl sends its read receipts.
 *   { "serviceName": "type_whatsapp", "username": "<ours>", "usernameTo": "<buddy or chat>" }
 */
MojErr IMServiceHandler::markRead(MojServiceMessage* serviceMsg, const MojObject& payload)
{
	MojString serviceName, username, usernameTo;
	if (!chatTarget(serviceMsg, payload, "markRead", serviceName, username, usernameTo))
		return MojErrNone;
	return replySendResult(serviceMsg, LibpurpleAdapter::markRead(serviceName.data(), username.data(),
			usernameTo.data()));
}

/*
 * webOS Servers tab: setChannelOptions - mute or unmute a server or a channel, and choose whether its
 * messages arrive while it is not open. Discord only for now (ChannelOptions.h).
 *   { "serviceName": "type_discord", "username": "<optional>",
 *     "channel": "<channel id>" | "server": "<server name>",
 *     "muted": true|false (optional), "background": true|false (optional) }
 * The answer comes before the prpl has done it; the imserver/imchannel rows change once it has.
 */
MojErr IMServiceHandler::setChannelOptions(MojServiceMessage* serviceMsg, const MojObject& payload)
{
	MojLogTrace(IMServiceApp::s_log);

	MojString serviceName, username, server, channel;
	bool found = false;
	payload.get(_T("serviceName"), serviceName, found);
	payload.get(_T("username"), username, found);   // optional
	payload.get(_T("server"), server, found);
	payload.get(_T("channel"), channel, found);
	bool muted = false, background = false;
	const bool haveMuted = payload.get(_T("muted"), muted);
	const bool haveBackground = payload.get(_T("background"), background);

	if (serviceName.empty() || (server.empty() && channel.empty()) || (!haveMuted && !haveBackground))
	{
		MojLogError(IMServiceApp::s_log, _T("setChannelOptions: serviceName, server or channel, and muted or background are required"));
		serviceMsg->replyError(MojErrInvalidArg);
		return MojErrNone;
	}

	switch (LibpurpleAdapter::setChannelOptions(serviceName.data(), username.empty() ? NULL : username.data(),
		server.empty() ? NULL : server.data(), channel.empty() ? NULL : channel.data(),
		haveMuted ? &muted : NULL, haveBackground ? &background : NULL))
	{
	case LibpurpleAdapter::CHANNEL_OPTIONS_OK:
		serviceMsg->replySuccess();
		break;
	case LibpurpleAdapter::CHANNEL_OPTIONS_OFFLINE:
		serviceMsg->replyError(MojErrNotOpen, _T("no signed-in account of this service"));
		break;
	case LibpurpleAdapter::CHANNEL_OPTIONS_UNSUPPORTED:
		serviceMsg->replyError(MojErrNotImpl, _T("this service has no such settings"));
		break;
	case LibpurpleAdapter::CHANNEL_OPTIONS_NOT_FOUND:
		serviceMsg->replyError(MojErrNotFound, _T("no such server or channel on the account"));
		break;
	case LibpurpleAdapter::CHANNEL_OPTIONS_INVALID:
	default:
		serviceMsg->replyError(MojErrInvalidArg);
		break;
	}
	return MojErrNone;
}

/*
 * Group Info: who is in a group chat, as far as the prpl has told libpurple.
 *   { "serviceName": "type_whatsapp", "username": "<ours>", "usernameTo": "<the chat>" }
 * Reply (ChatMembers.h): { "returnValue": true, "inChat": bool, ["joining": true,]
 * "members": [ {address, name} ] }. An empty list means the prpl has put no one on the chat (or it
 * is not open): the app then names who has written in it. "joining": the chat was not open and the
 * prpl was asked to open it in this request; its members may come, so ask again shortly.
 */
MojErr IMServiceHandler::getChatMembers(MojServiceMessage* serviceMsg, const MojObject& payload)
{
	MojString serviceName, username, usernameTo;
	if (!chatTarget(serviceMsg, payload, "getChatMembers", serviceName, username, usernameTo))
		return MojErrNone;
	std::vector<ChatMembers::Member> members;
	bool inChat = false;
	bool joining = false;
	LibpurpleAdapter::SendResult const result = LibpurpleAdapter::chatMembers(serviceName.data(),
			username.data(), usernameTo.data(), members, inChat, joining);
	if (result != LibpurpleAdapter::SENT)
		return replySendResult(serviceMsg, result);
	MojObject reply;
	MojErr err = ChatMembers::toPayload(members, inChat, joining, reply);
	MojErrCheck(err);
	return serviceMsg->reply(reply);
}

/*
 * webOS IRC: drop a left channel's imchannel row. Roster syncs are additive, so nothing else would.
 * Its chatthread is left alone.
 */
bool IMServiceHandler::removeChannel(const char* serviceName, const char* remoteId)
{
	if (serviceName == NULL || *serviceName == '\0' || remoteId == NULL || *remoteId == '\0')
		return false;
	MojString svc, rid;
	svc.assign(serviceName);
	rid.assign(remoteId);
	MojDbQuery query;
	MojErr err = query.from(_T("com.palm.imchannel:1"));
	if (err == MojErrNone)
		err = query.where(_T("serviceName"), MojDbQuery::OpEq, svc);
	if (err == MojErrNone)
		err = query.where(_T("remoteId"), MojDbQuery::OpEq, rid);
	if (err == MojErrNone)
		err = m_dbClient.del(m_removeChannelSlot, query);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("removeChannel: del(imchannel %s) failed: %d"), remoteId, err);
		return false;
	}
	return true;
}

MojErr IMServiceHandler::removeChannelResult(MojObject& /*payload*/, MojErr err)
{
	if (err != MojErrNone)
		MojLogError(IMServiceApp::s_log, _T("removeChannel: del(imchannel) failed: %d"), err);
	return MojErrNone;
}

MojErr IMServiceHandler::onEnabled(MojServiceMessage* serviceMsg, const MojObject payload)
{
	MojRefCountedPtr<OnEnabledHandler> handler(new OnEnabledHandler(m_service, this));
	MojErr err = handler->start(payload);
	if (err == MojErrNone) {
		serviceMsg->replySuccess();
	} else {
		MojString error;
		MojString msg;
		MojErrToString(err, error);
		msg.format(_T("OnEnabledHandler.start() failed: error %d - %s"), err, error.data());
		MojLogError(IMServiceApp::s_log, _T("%s"), msg.data());

		serviceMsg->replyError(err);
	}
	return MojErrNone;
}

MojErr IMServiceHandler::deleteConfigResult(MojObject& payload, MojErr err)
{
    return err;
}

MojErr IMServiceHandler::putConfigResult(MojObject& payload, MojErr err)
{
    return err;
}

/**
 * Send IM handler.
 * callback Used by Activity Manager - gets fired from a DB watch
 *
 * parms from activity manager:
 *     {"$activity":{"activityId":1,"trigger":{"fired":true,"returnValue":true}}}
 */
MojErr IMServiceHandler::IMSend(MojServiceMessage* serviceMsg, const MojObject parms)
{
	MojLogInfo(IMServiceApp::s_log, _T("send IM request received."));

	// log the parameters
	logMojObjectJsonString(_T("IMSend parameters: %s"), parms);

	// if we were called by the activity manager we will get an activity id here to adopt
	// get the $activity object
	MojObject activityObj;
	MojInt64 activityId = 0;
	bool found = parms.get(_T("$activity"), activityObj);
	if (found)
		found = activityObj.get(_T("activityId"), activityId);
	if (!found) {
		MojString msg;
		msg.format(_T("IMSend failed: parameter has no activityId"));
		MojLogError(IMServiceApp::s_log, "%s", msg.data());
		// send error back to caller
		serviceMsg->replyError(MojErrInvalidArg, msg);
		return MojErrInvalidArg;
	}

	// See triggerReportedFailure(): absence of returnValue is not failure.
	MojObject trigger;
	if (triggerReportedFailure(activityObj, trigger)) {
		MojString msg;
		msg.format(_T("IMSend failed: trigger reported returnValue: false"));
		MojLogError(IMServiceApp::s_log, "%s", msg.data());
		IMServiceHandler::logMojObjectJsonString(_T("IMSend trigger was: %s"), trigger);
		// send error back to caller
		serviceMsg->replyError(MojErrInvalidArg, msg);
		return MojErrInvalidArg;
	}
	// create the outgoing message handler
	// This object is ref counted and will be deleted after the slot is invoked
	// Therefore we don't need to hold on to it or worry about deleting it
	MojRefCountedPtr<OutgoingIMHandler> handler(new OutgoingIMHandler(m_service, activityId, this));

	// query the DB for outgoing messages and send them
	MojErr err = handler->start();

	// Reply to caller
	if (err) {
		MojString error;
		MojString msg;
		MojErrToString(err, error);
		msg.format(_T("OutgoingIMHandler.start() failed: error %d - %s"), err, error.data());
		MojLogError(IMServiceApp::s_log, _T("%s"), msg.data());

		// send error back to caller
		serviceMsg->replyError(err, msg);
		return MojErrInternal;
	}


	// Reply to caller
	MojObject reply;
	reply.putString(_T("response"), _T("IMService processing outbox."));
	serviceMsg->replySuccess(reply);

	return MojErrNone;
}

/**
 * Send IM Command handler.
 * callback Used by Activity Manager - gets fired from a DB watch
 *
 * parms from activity manager:
 *     {"$activity":{"activityId":1,"trigger":{"fired":true,"returnValue":true}}}
 */
MojErr IMServiceHandler::IMSendCmd(MojServiceMessage* serviceMsg, const MojObject parms)
{
	MojLogInfo(IMServiceApp::s_log, _T("IMSendCmd request received."));

	// log the parameters
	logMojObjectJsonString(_T("IMSendCmd parameters: %s"), parms);

	// if we were called by the activity manager we will get an activity id here to adopt
	// get the $activity object
	MojObject activityObj;
	MojInt64 activityId = 0;
	bool found = parms.get(_T("$activity"), activityObj);
	if (found)
		found = activityObj.get(_T("activityId"), activityId);
	if (!found) {
		MojString msg;
		msg.format(_T("IMSendCmd failed: parameter has no activityId"));
		MojLogError(IMServiceApp::s_log, "%s", msg.data());
		// send error back to caller
		serviceMsg->replyError(MojErrInvalidArg, msg);
		return MojErrInvalidArg;
	}

	// See triggerReportedFailure(): absence of returnValue is not failure.
	MojObject trigger;
	if (triggerReportedFailure(activityObj, trigger)) {
		MojString msg;
		msg.format(_T("IMSendCmd failed: trigger reported returnValue: false"));
		MojLogError(IMServiceApp::s_log, "%s", msg.data());
		IMServiceHandler::logMojObjectJsonString(_T("IMSendCmd trigger was: %s"), trigger);
		// send error back to caller
		serviceMsg->replyError(MojErrInvalidArg, msg);
		return MojErrInvalidArg;
	}

	// create the outgoing command handler
	// This object is ref counted and will be deleted after the slot is invoked
	// Therefore we don't need to hold on to it or worry about deleting it
	MojRefCountedPtr<OutgoingIMCommandHandler> handler(new OutgoingIMCommandHandler(m_service, activityId, this));

	// query the DB for outgoing commands and send them
	MojErr err = handler->start();

	if (err) {
		MojString error;
		MojString msg;
		MojErrToString(err, error);
		msg.format(_T("OutgoingIMCommandHandler.start() failed: error %d - %s"), err, error.data());
		MojLogError(IMServiceApp::s_log, _T("%s"), msg.data());
		// send error back to caller
		serviceMsg->replyError(err, msg);
		return MojErrInternal;
	}


	// Reply to caller
	MojObject reply;
	reply.putString(_T("response"), _T("IMService processing command list"));
	serviceMsg->replySuccess(reply);

	return MojErrNone;
}


/*
 * New incoming IM message
 */
bool IMServiceHandler::incomingIM(const char* serviceName, const char* username, const char* usernameFrom, const char* message, time_t timestamp,
		const char* channelName, const char* channelDisplayName, const char* serverId, const char* serverName, bool muted,
		const char* usernameFromDisplay, const char* serviceMessageId,
		const char* quotedMessageId, const char* quotedText, const char* quotedFrom, bool outgoing, bool history)
{

	MojLogTrace(IMServiceApp::s_log);

	// log the parameters
	// don't log the message text
	// webOS Servers/Rooms: also log channel/server for multi-user-chat messages
	MojLogInfo (IMServiceApp::s_log, _T("incomingIM - IM received. serviceName: %s username: %s usernameFrom: %s channel: %s server: %s muted: %d history: %d"),
			serviceName, username, usernameFrom, channelName ? channelName : "", serverName ? serverName : "", muted, history);

	// no error - process the IM
	MojRefCountedPtr<IMMessage> imMessage(new IMMessage);

	// set the message fields based on the incoming parameters. muted (chat muted on the server
	// side, e.g. a muted Telegram chat) becomes flags.noNotification so the Messaging app stores
	// the message but suppresses the notification banner.
	MojErr err = imMessage->initFromCallback(serviceName, username, usernameFrom, message, timestamp, channelName, channelDisplayName, serverId, serverName, muted, usernameFromDisplay, outgoing);

	// An old message from the history the prpl was given: stored read and without a banner.
	if (!err) {
		imMessage->setHistory(history);
	}

	// webOS reactions: remember the prpl's own id for this message so a later reaction can target it.
	if (!err && serviceMessageId != NULL && *serviceMessageId != '\0') {
		err = imMessage->setServiceMessageId(serviceMessageId);
	}

	// webOS replies: persist the quoted-original this message replies to. quotedText is the trigger
	// (the UI renders a quote card when it's present); id/from are optional refinements.
	if (!err && quotedText != NULL && *quotedText != '\0') {
		err = imMessage->setQuotedText(quotedText);
		if (!err && quotedFrom != NULL) { err = imMessage->setQuotedFrom(quotedFrom); }
		if (!err && quotedMessageId != NULL) { err = imMessage->setQuotedMessageId(quotedMessageId); }
	}

	if (!err) {
		// handle the message
		MojRefCountedPtr<IncomingIMHandler> incomingIMHandler(new IncomingIMHandler(m_service, this));
		err = incomingIMHandler->saveNewIMMessage(imMessage);
	}
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("incomingIM failed: %d - %s"), err, error.data());
		return false;
	}

	return true;
}

/*
 * webOS reactions: a reaction arrived for the message identified by targetServiceMessageId. Spin up
 * a ReactionHandler to find that message row (by serviceMessageId) and merge the sender's reaction
 * onto it. Mirrors incomingIM's async-handler pattern; self-retained via the handler's DB slots.
 */
bool IMServiceHandler::handleReaction(const char* serviceName, const char* username, const char* targetServiceMessageId,
		const char* emoji, const char* sender)
{
	MojLogInfo(IMServiceApp::s_log, _T("handleReaction: service %s target %s emoji '%s' sender %s"),
			serviceName ? serviceName : "", targetServiceMessageId ? targetServiceMessageId : "",
			emoji ? emoji : "", sender ? sender : "");

	MojRefCountedPtr<ReactionHandler> reactionHandler(new ReactionHandler(m_service, this));
	MojErr err = reactionHandler->handleReaction(serviceName, username, targetServiceMessageId, emoji, sender);
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("handleReaction failed: %d - %s"), err, error.data());
		return false;
	}
	return true;
}

/*
 * webOS reactions (aggregated/REPLACE): a prpl reported the whole reaction summary for one message
 * (Telegram's updateMessageInteractionInfo). Spin up a ReactionHandler to REPLACE the target row's
 * reactions with the parsed {emoji,count} set.
 */
bool IMServiceHandler::handleReactionSet(const char* serviceName, const char* username, const char* targetServiceMessageId,
		const char* serialized)
{
	MojLogInfo(IMServiceApp::s_log, _T("handleReactionSet: service %s target %s"),
			serviceName ? serviceName : "", targetServiceMessageId ? targetServiceMessageId : "");

	MojRefCountedPtr<ReactionHandler> reactionHandler(new ReactionHandler(m_service, this));
	MojErr err = reactionHandler->handleReactionSet(serviceName, username, targetServiceMessageId, serialized);
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("handleReactionSet failed: %d - %s"), err, error.data());
		return false;
	}
	return true;
}

/*
 * webOS: the prpl learned the network id of a message the user sent from the app (e.g. Telegram's
 * updateMessageSendSucceeded). Spin up an OutboxIdHandler to find the matching Outbox row and merge
 * the serviceMessageId onto it, so a reaction can later target the user's own sent message.
 */
bool IMServiceHandler::handleOutboxId(const char* serviceName, const char* username,
		const char* serviceMessageId, const char* text)
{
	MojLogInfo(IMServiceApp::s_log, _T("handleOutboxId: service %s id %s"),
			serviceName ? serviceName : "", serviceMessageId ? serviceMessageId : "");

	MojRefCountedPtr<OutboxIdHandler> outboxHandler(new OutboxIdHandler(m_service, this));
	MojErr err = outboxHandler->handleOutboxId(serviceName, username, serviceMessageId, text);
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("handleOutboxId failed: %d - %s"), err, error.data());
		return false;
	}
	return true;
}

/*
 * webOS: the sender edited a message they'd previously sent (e.g. WhatsApp ProtocolMessage/EditedMessage).
 * Spin up an EditHandler to find the stored immessage by serviceMessageId and merge the new text onto it,
 * so the conversation updates the ORIGINAL bubble in place instead of showing a separate "[EDIT]" message.
 */
bool IMServiceHandler::handleMessageEdit(const char* serviceName, const char* username,
		const char* serviceMessageId, const char* newText, bool bySender)
{
	MojLogInfo(IMServiceApp::s_log, _T("handleMessageEdit: service %s id %s"),
			serviceName ? serviceName : "", serviceMessageId ? serviceMessageId : "");

	MojRefCountedPtr<EditHandler> editHandler(new EditHandler(m_service, this));
	MojErr err = editHandler->handleEdit(serviceName, username, serviceMessageId, newText, bySender);
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("handleMessageEdit failed: %d - %s"), err, error.data());
		return false;
	}
	return true;
}

/*
 * webOS: the sender deleted a message they'd previously sent "for everyone" (e.g. WhatsApp
 * ProtocolMessage/REVOKE). Spin up a DeleteHandler to find the stored immessage by serviceMessageId
 * and replace its text with a placeholder, so the conversation shows "This message was deleted." in
 * place instead of leaving the original content visible forever.
 */
bool IMServiceHandler::handleMessageDelete(const char* serviceName, const char* username,
		const char* serviceMessageId)
{
	MojLogInfo(IMServiceApp::s_log, _T("handleMessageDelete: service %s id %s"),
			serviceName ? serviceName : "", serviceMessageId ? serviceMessageId : "");

	MojRefCountedPtr<DeleteHandler> deleteHandler(new DeleteHandler(m_service, this));
	MojErr err = deleteHandler->handleDelete(serviceName, username, serviceMessageId);
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("handleMessageDelete failed: %d - %s"), err, error.data());
		return false;
	}
	return true;
}

// webOS: an outgoing attachment's file transfer failed AFTER we optimistically stored its Outbox row as
// "successful" (sendFile only INITIATES the xfer). Flip that row to "failed" + a generic error category
// so the ! icon / failed-message dashboard shows it and the user can resend. Fire-and-forget merge by _id.
bool IMServiceHandler::markAttachmentSendFailed(const char* dbId)
{
	if (dbId == NULL || *dbId == '\0') {
		return false;
	}
	MojLogInfo(IMServiceApp::s_log, _T("markAttachmentSendFailed: id %s"), dbId);
	MojErr err;
	MojObject merge;
	err = merge.putString(MOJDB_ID, dbId);                                              MojErrCheck(err);
	err = merge.putString(MOJDB_STATUS, IMMessage::statusStrings[Failed]);              MojErrCheck(err);
	err = merge.putString(MOJDB_ERROR_CATEGORY, _T("SendIMErr_generic_error"));         MojErrCheck(err);
	err = m_dbClient.merge(m_attachFailMergeSlot, merge);                               MojErrCheck(err);
	return true;
}

MojErr IMServiceHandler::attachFailMergeResult(MojObject& payload, MojErr err)
{
	if (err) {
		MojString e; MojErrToString(err, e);
		MojLogError(IMServiceApp::s_log, _T("attachFailMergeResult: merge failed: %d - %s"), err, e.data());
	} else {
		MojLogInfo(IMServiceApp::s_log, _T("attachFailMergeResult: attachment marked failed"));
	}
	return MojErrNone;
}

// webOS delivery/read receipts: a prpl reported that the recipient delivered/read an outgoing message.
// BY-ID (WhatsApp/Signal) targets the exact serviceMessageId; WATERMARK (Telegram/Facebook/Teams) marks
// everything up to a boundary. Each spins up a self-retained ReceiptHandler for the async DB work.
bool IMServiceHandler::handleReceiptById(const char* serviceName, const char* username,
		const char* serviceMessageId, const char* status)
{
	MojRefCountedPtr<ReceiptHandler> h(new ReceiptHandler(m_service, this));
	MojErr err = h->handleReceiptById(serviceName, username, serviceMessageId, status);
	if (err) {
		MojString e; MojErrToString(err, e);
		MojLogError(IMServiceApp::s_log, _T("handleReceiptById failed: %d - %s"), err, e.data());
		return false;
	}
	return true;
}

bool IMServiceHandler::handleReceiptWatermark(const char* serviceName, const char* username,
		const char* scope, const char* watermark, const char* status)
{
	MojRefCountedPtr<ReceiptHandler> h(new ReceiptHandler(m_service, this));
	MojErr err = h->handleReceiptWatermark(serviceName, username, scope, watermark, status);
	if (err) {
		MojString e; MojErrToString(err, e);
		MojLogError(IMServiceApp::s_log, _T("handleReceiptWatermark failed: %d - %s"), err, e.data());
		return false;
	}
	return true;
}

/*
 * Change in buddy status
 */
bool IMServiceHandler::updateBuddyStatus(const char* accountId, const char* serviceName, const char* username, int availability,
		const char* customMessage, const char* groupName, const char* buddyAvatarLoc)
{

	MojLogTrace(IMServiceApp::s_log);

	// log the parameters
	MojLogInfo (IMServiceApp::s_log, _T("updateBuddyStatus - accountId: %s, serviceName: %s, username: %s, availability: %i, customMessage: %s, groupName: %s, buddyAvatarLoc: %s"),
			accountId, serviceName, username, availability, customMessage, groupName, buddyAvatarLoc);

	// handle the message
	MojRefCountedPtr<BuddyStatusHandler> buddyStatusHandler(new BuddyStatusHandler(m_service, this));
	MojErr err = buddyStatusHandler->updateBuddyStatus(accountId, serviceName, username, availability, customMessage, groupName, buddyAvatarLoc);

	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("updateBuddyStatus failed: %d - %s"), err, error.data());
		return false;
	}

	return true;
}

// Perf (#2): batched presence for one account - the adapter flushes a coalesced window of per-buddy
// presence ticks here as one array, and BuddyStatusHandler turns it into a single find + batched
// merge/put (vs a find+merge per buddy). Short-lived handler like updateBuddyStatus above.
bool IMServiceHandler::updateBuddyStatusBatch(const char* accountId, const char* serviceName, MojObject& updates)
{
	MojLogInfo(IMServiceApp::s_log, _T("updateBuddyStatusBatch - accountId: %s, serviceName: %s, count: %d"),
			accountId, serviceName, (int)updates.size());

	MojRefCountedPtr<BuddyStatusHandler> buddyStatusHandler(new BuddyStatusHandler(m_service, this));
	MojErr err = buddyStatusHandler->updateBuddyStatusBatch(accountId, serviceName, updates);
	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("updateBuddyStatusBatch failed: %d - %s"), err, error.data());
		return false;
	}
	return true;
}

/*
 * Receive a request for authorization (accept/deny) from another user to add us to their buddy list
 */
bool IMServiceHandler::receivedBuddyInvite(const char* serviceName, const char* username, const char* usernameFrom, const char* customMessage)
{
	// log the parameters
	MojLogInfo (IMServiceApp::s_log, _T("receivedBuddyInvite - serviceName: %s username: %s usernameFrom: %s message: %s"), serviceName, username, usernameFrom, customMessage);

	// Create an imcommand for the application to prompt user for acceptance
	MojRefCountedPtr<BuddyStatusHandler> buddyStatusHandler(new BuddyStatusHandler(m_service, this));
	MojErr err = buddyStatusHandler->receivedBuddyInvite(serviceName, username, usernameFrom, customMessage);

	if (err) {
		MojString error;
		MojErrToString(err, error);
		MojLogError(IMServiceApp::s_log, _T("receivedBuddyInvite failed: %d - %s"), err, error.data());
		return false;
	}

	return true;
}

/*
 * Receive a decline messages from a remote user we invited to be our buddy
 *
 * 07/13/2010 - Note: This doesn't get used currently - Libpurple doesn't seem to notify us in this case - at least I can't find it!!
 */
bool IMServiceHandler::buddyInviteDeclined(const char* serviceName, const char* username, const char* usernameFrom)
{
	// log the parameters
	MojLogInfo (IMServiceApp::s_log, _T("buddyInviteDeclined - serviceName: %s username: %s usernameFrom: %s"), serviceName, username, usernameFrom);

	// need to delete buddy and contact from DB
	return true;
}


MojErr IMServiceHandler::loginForTesting(MojServiceMessage* serviceMsg, const MojObject payload)
{
	if (m_loginState == NULL) {
		m_loginState = new IMLoginState(m_service, this);
	}

	m_loginState->loginForTesting(serviceMsg, payload);
	return MojErrNone;
}

/*
 * watch on the loginstate table was triggered
 */
MojErr IMServiceHandler::handleLoginStateChange(MojServiceMessage* serviceMsg, const MojObject payload)
{
	// Since the activity has the requirement "internet:true", the activity includes ConnectionManager
	// details. Use this information if our connectionState isn't yet initialized.
	m_connectionState.initConnectionStatesFromActivity(payload);

	if (m_loginState == NULL) {
		m_loginState = new IMLoginState(m_service, this);
	}

	return m_loginState->handleLoginStateChange(serviceMsg, payload);
}

/*
 * Discord QR / interactive-login channel. See AuthChannel.
 *
 * startQRLogin: kick off a PENDING (disposable) prpl remote-auth login so the prpl
 * generates the QR. The QR + subsequent state are surfaced over getAuthChallenge.
 */
MojErr IMServiceHandler::startQRLogin(MojServiceMessage* serviceMsg, const MojObject payload)
{
	MojString serviceName, username;
	MojErr err = payload.getRequired(_T("serviceName"), serviceName);
	MojErrCheck(err);
	err = payload.getRequired(_T("username"), username);
	MojErrCheck(err);

	MojLogInfo(IMServiceApp::s_log, _T("startQRLogin serviceName=%s username=%s"), serviceName.data(), username.data());
	LibpurpleAdapter::startQRLogin(serviceName.data(), username.data());

	MojObject reply;
	err = reply.putBool(_T("returnValue"), true);
	MojErrCheck(err);
	return serviceMsg->replySuccess(reply);
}

// getAuthChallenge: register a (subscription) snapshot feed for this account key.
MojErr IMServiceHandler::getAuthChallenge(MojServiceMessage* serviceMsg, const MojObject payload)
{
	MojString serviceName, username;
	MojErr err = payload.getRequired(_T("serviceName"), serviceName);
	MojErrCheck(err);
	err = payload.getRequired(_T("username"), username);
	MojErrCheck(err);

	if (m_authChannel == NULL)
		return serviceMsg->replyError(MojErrNotInitialized, _T("auth channel not ready"));

	return m_authChannel->subscribe(serviceMsg, serviceName.data(), username.data());
}

// submitAuthInput: the UI's answer to a challenge. For QR we only support
// refresh (get a fresh code) and cancel (tear the pending login down).
MojErr IMServiceHandler::submitAuthInput(MojServiceMessage* serviceMsg, const MojObject payload)
{
	MojString serviceName, username;
	MojErr err = payload.getRequired(_T("serviceName"), serviceName);
	MojErrCheck(err);
	err = payload.getRequired(_T("username"), username);
	MojErrCheck(err);

	MojString action;
	bool found = false;
	payload.get(_T("action"), action, found);
	const char* act = found ? action.data() : "";

	MojLogInfo(IMServiceApp::s_log, _T("submitAuthInput serviceName=%s username=%s action=%s"),
	           serviceName.data(), username.data(), act);

	if (strcmp(act, "cancel") == 0) {
		LibpurpleAdapter::cancelQRLogin(serviceName.data(), username.data());
	} else if (strcmp(act, "refresh") == 0) {
		LibpurpleAdapter::cancelQRLogin(serviceName.data(), username.data());
		LibpurpleAdapter::startQRLogin(serviceName.data(), username.data());
	} else if (strcmp(act, "captcha") == 0) {
		// The UI solved the hCaptcha; hand the response token back to the prpl, which
		// re-POSTs remote-auth/login with it. value carries the hCaptcha response token.
		MojString captchaKey;
		bool haveKey = false;
		payload.get(_T("value"), captchaKey, haveKey);
		if (!haveKey)
			payload.get(_T("captcha_key"), captchaKey, haveKey);
		bool ok = LibpurpleAdapter::submitCaptcha(serviceName.data(), username.data(),
		                                          haveKey ? captchaKey.data() : "");
		if (!ok)
			MojLogError(IMServiceApp::s_log, _T("submitAuthInput: captcha had no pending request"));
	}

	if (m_authChannel == NULL)
		return serviceMsg->replyError(MojErrNotInitialized, _T("auth channel not ready"));
	return m_authChannel->submitInput(serviceMsg, serviceName.data(), username.data(), act, NULL);
}

/**
 * Log the json for a MojObject - useful for debugging
 */
MojErr IMServiceHandler::logMojObjectJsonString(const MojChar* format, const MojObject mojObject) {

	if (IMServiceApp::s_log.level() <= MojLogger::LevelInfo) {
		MojString mojStringJson;
		mojObject.toJson(mojStringJson);
		MojLogInfo(IMServiceApp::s_log, format, mojStringJson.data());
	}

	return MojErrNone;
}

/**
 * Log the json for an incoming IM payload so we can troubleshoot errors in the field in
 * non debug builds.
 *
 * removes "private" data - ie. message body
 */
MojErr IMServiceHandler::privatelogIMMessage(const MojChar* format, MojObject IMObject, const MojChar* messageTextKey) {

	MojString mojStringJson;
	MojString msgText;

	// replace the message body
	// not much we can do about errors here...

	bool found = false;
	MojErr err = IMObject.del(messageTextKey, found);
	MojErrCheck(err);
	if (found) {
		msgText.assign(_T("***IM Body Removed***"));
		IMObject.put(messageTextKey, msgText);
	}

	// log it (non debug)
	IMObject.toJson(mojStringJson);
	MojLogNotice(IMServiceApp::s_log, format, mojStringJson.data());

	return MojErrNone;
}

/*
 * Called by each signal handler to indicate the are actively starting to process a message
 */
void IMServiceHandler::ProcessStarting()
{
	m_activeProcesses++;
}

/*
 * Called by each signal handler to indicate the are done processing
 */
void IMServiceHandler::ProcessDone()
{
	m_activeProcesses--;

	if (m_activeProcesses < 0) {
		MojLogError(IMServiceApp::s_log, _T("ProcessDone - active process count is negative!!"));
		m_activeProcesses = 0;
	}

	// remove a current shutdown timer if we have one already
	if (m_shutdownCallbackId) {
		MojLogNotice(IMServiceApp::s_log, "ProcessDone - shutdown delayed");
		g_source_remove(m_shutdownCallbackId);
		m_shutdownCallbackId = 0;
	}

	if (OkToShutdown()) {
		MojLogNotice(IMServiceApp::s_log, "ProcessDone - shutting down in %llu seconds", SHUTDOWN_DELAY_SECONDS);
		m_shutdownCallbackId = g_timeout_add_seconds(SHUTDOWN_DELAY_SECONDS, &ShutdownCallback, this);
	} else {
		MojLogInfo(IMServiceApp::s_log, "ProcessDone - %llu processes still active, accounts still online", m_activeProcesses);
	}
}

/*
 * Main-loop trampoline that resumes the paged imchannel find one turn after the previous page's reply.
 * By the time this runs the reply has unwound and m_syncFindChannelsSlot is disconnected, so
 * syncFindChannelsPage() can reconnect it without the double-connect that corrupts the slot list.
 * One-shot: returns G_SOURCE_REMOVE so glib drops the source after it fires.
 */
gboolean IMServiceHandler::SyncFindChannelsNextPage(void* data)
{
	assert(data);
	IMServiceHandler* handler = static_cast<IMServiceHandler*>(data);
	MojObject page = handler->m_syncNextChannelsPage;
	handler->m_syncNextChannelsPage = MojObject();
	MojErr err = handler->syncFindChannelsPage(page);
	if (err != MojErrNone) {
		MojLogError(IMServiceApp::s_log, _T("syncFindChannelsNextPage: find(imchannel) failed: %d"), (int) err);
		handler->m_syncInFlight = false; // abandon this reconcile; a later sync will retry
	}
	return G_SOURCE_REMOVE;
}

/*
 * timer callback
 */
gboolean IMServiceHandler::ShutdownCallback(void* data)
{
	assert(data);
	IMServiceHandler* handler = static_cast<IMServiceHandler*>(data);
	handler->m_shutdownCallbackId = 0;

	if (handler->OkToShutdown()) {
		MojLogNotice(IMServiceApp::s_log, "im service shutting down...");
		IMServiceApp::Shutdown();
	} else {
		MojLogNotice(IMServiceApp::s_log, "im service shutdown aborted; clients still active");
	}

	return false; // return false to make sure we don't get called again
}

/*
 * Are all processes done?
 */
bool IMServiceHandler::OkToShutdown()
{
	// When kept resident by the upstart daemon (imdaemon.sh), never self-terminate on idle: the
	// daemon owns the process lifecycle and starts us again immediately, so
	// an idle self-shutdown just produces a shutdown<->respawn churn every SHUTDOWN_DELAY window that
	// tears down and reloads every prpl each cycle -- including purple-signal's in-process JVM, which
	// looks like "Signal keeps crashing" and never lets slow accounts (Signal's JVM, WhatsApp's
	// contact sync) reach a stable connection. Staying resident lets the login-state machine retry
	// with backoff until accounts reconnect. Without the daemon, the on-demand .service path keeps
	// the original idle-out behaviour. An external SIGTERM (reboot / upstart stop) still shuts us down.
	// imdaemon.sh has ls-hubd launch us (one launcher, no race), and a hub launch can't carry an
	// environment variable, so the daemon says so with RESIDENT_FLAG instead; IM_RESIDENT is still
	// honoured for a direct launch. Checked on every call: the daemon may start after an on-demand copy.
	if (getenv("IM_RESIDENT") != NULL || access(RESIDENT_FLAG, F_OK) == 0)
		return false;

	// ask libpurple if all accounts are logged off
	if (0 == m_activeProcesses) {
		return LibpurpleAdapter::allAccountsOffline();
	}

	return false;
}

