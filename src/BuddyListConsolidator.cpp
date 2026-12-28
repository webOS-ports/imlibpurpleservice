/*
 * BuddyListConsolidator.cpp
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
 * BuddyListConsolidator class synchronizes buddy lists between server and device.
 */

#include "IMDefines.h"
#include "BuddyListConsolidator.h"
#include "IMServiceApp.h"
#include "PalmImCommon.h"
#include "IMServiceHandler.h"
#include "SignalNames.h"

#include <map>
#include <string>

#include <glib.h>

const unsigned int BuddyListConsolidator::CONTACTS_SET = 0x01;
const unsigned int BuddyListConsolidator::BUDDYSTATUS_SET = 0x02;
const unsigned int BuddyListConsolidator::NEW_BUDDYLIST_SET = 0x04;

BuddyListConsolidator::BuddyListConsolidator(MojService* service, const MojString& accountId)
: m_contactsAddSlot(this, &BuddyListConsolidator::contactsAddResult),
  m_contactsDeleteSlot(this, &BuddyListConsolidator::contactsDeleteResult),
  m_contactsMergeSlot(this, &BuddyListConsolidator::contactsMergeResult),
  m_buddyStatusAddSlot(this, &BuddyListConsolidator::buddyStatusAddResult),
  m_buddyStatusDeleteSlot(this, &BuddyListConsolidator::buddyStatusDeleteResult),
  m_buddyStatusMergeSlot(this, &BuddyListConsolidator::buddyStatusMergeResult),
  m_setFlags(0),
  m_accountId(accountId),
  m_dbClient(service, MojDbServiceDefs::ServiceName),
  m_tempdbClient(service, MojDbServiceDefs::TempServiceName)
{
}

BuddyListConsolidator::~BuddyListConsolidator()
{
	MojLogDebug(IMServiceApp::s_log, _T("BuddyListConsolidator destructing"));
}


void BuddyListConsolidator::setContacts(MojObject& contacts)
{
	m_setFlags |= BuddyListConsolidator::CONTACTS_SET;
	m_contacts = contacts;
}

void BuddyListConsolidator::setBuddyStatus(MojObject& buddies)
{
	m_setFlags |= BuddyListConsolidator::BUDDYSTATUS_SET;
	m_buddyStatus = buddies;
}

void BuddyListConsolidator::setNewBuddyList(MojObject& buddies)
{
	m_setFlags |= BuddyListConsolidator::NEW_BUDDYLIST_SET;
	m_newBuddyList = buddies;
}

// Copy the new buddies list into a map for quick lookup
void BuddyListConsolidator::getNewBuddyMap(BuddyMap& buddiesMap)
{
	MojObject::ConstArrayIterator buddyItr = m_newBuddyList.arrayBegin();
	MojObject buddyEntry;
	MojString username;
	MojErr err;
	while (buddyItr != m_newBuddyList.arrayEnd())
	{
		buddyEntry = *buddyItr;
		err = buddyEntry.getRequired("username", username);
		if (err == MojErrNone)
		{
			buddiesMap[username] = buddyEntry;
		}
		else
		{
			MojLogError(IMServiceApp::s_log, _T("setNewBuddyList received buddy with no username"));
		}
		buddyItr++;
	}
}

MojErr BuddyListConsolidator::consolidateContacts()
{
	MojObject contactsToAdd, contactIdsToDelete, contactsToMerge;
	ContactConsolidationHelper contactsHelper;
	MojErr err = consolidate(m_contacts, contactsHelper, contactsToAdd, contactIdsToDelete, contactsToMerge);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("BuddyListConsolidator consolidate returned error=%d"), err);
		//TODO what to do here???
	}
	else
	{
		if (!contactsToAdd.empty())
		{
			m_dbClient.put(m_contactsAddSlot, contactsToAdd.arrayBegin(), contactsToAdd.arrayEnd());
		}

		if (!contactIdsToDelete.empty())
		{
			// webOS: DON'T wipe contacts when the buddy roster arrived INCOMPLETE. consolidate() marks
			// every contact whose buddy is missing from THIS snapshot for deletion, so a partial sync
			// (roster still loading on reconnect, or buddies dropped by the nameless filter) deletes many
			// still-valid contacts -- which come back later as FRESH records with no avatar and no person
			// link (the recurring "avatar vanished / 744870190 not linked to Alan Morford" bug).
			// Completeness test (count-based, not a magic delete-%): every existing IM contact was created
			// FROM a buddy, so a COMPLETE roster reports ~as many buddies as we have contacts. Removing a
			// few buddies remotely legitimately shrinks the roster, so allow a small shortfall (up to 10%);
			// but if the roster reports FEWER THAN 90% of our contacts, buddies are missing wholesale -> the
			// snapshot is incomplete (still loading on reconnect / filtered), so skip the delete pass.
			// Adds/merges still run; a truly-removed buddy beyond the 10% is cleaned up on the next complete
			// sync (a lingering stale contact is harmless, a wiped avatar/link is not).
			MojSize reported = m_newBuddyList.size(), have = m_contacts.size();
			if (reported * 10 < have * 9)
			{
				MojLogWarning(IMServiceApp::s_log, _T("consolidateContacts: roster INCOMPLETE (%d buddies < 90%% of %d contacts) -- SKIPPING delete of %d contacts to avoid wiping avatars/person links"), (int) reported, (int) have, (int) contactIdsToDelete.size());
			}
			else
			{
				// webOS: a buddy can also be missing from a complete list for a while: whatsmeow
				// adds the followed WhatsApp Channels ("<id>@newsletter") up to a minute after
				// login, and the lists taken before that (at login, and at a re-sync for other
				// buddies) leave them out. Each login deleted such a contact and added it again,
				// and with it its person. A contact is now deleted only when its buddy has been
				// missing for MISSING_GRACE_SECONDS: one really removed goes at the first list
				// after that, usually at the next login.
				MojObject confirmedIds(MojObject::TypeArray);
				confirmMissing(m_accountId, contactIdsToDelete, (long) (g_get_monotonic_time() / G_USEC_PER_SEC), confirmedIds);
				if (confirmedIds.size() < contactIdsToDelete.size())
				{
					MojLogWarning(IMServiceApp::s_log, _T("consolidateContacts: keeping %d contacts whose buddy has been missing for less than %ld s"), (int) (contactIdsToDelete.size() - confirmedIds.size()), MISSING_GRACE_SECONDS);
				}
				if (!confirmedIds.empty())
				{
					m_dbClient.del(m_contactsDeleteSlot, confirmedIds.arrayBegin(), confirmedIds.arrayEnd());
				}
			}
		}
		else
		{
			// Nothing is missing: nothing is waiting to be deleted either.
			MojObject none(MojObject::TypeArray), unused(MojObject::TypeArray);
			confirmMissing(m_accountId, none, (long) (g_get_monotonic_time() / G_USEC_PER_SEC), unused);
		}

		if (!contactsToMerge.empty())
		{
			m_dbClient.merge(m_contactsMergeSlot, contactsToMerge.arrayBegin(), contactsToMerge.arrayEnd());
		}
	}

	return err;
}

const long BuddyListConsolidator::MISSING_GRACE_SECONDS = 600;

// Per account, the contacts complete buddy lists leave out, with when that was first seen. Only in
// memory: after a restart the wait starts again.
static std::map<std::string, std::map<std::string, long> > s_missingContacts;

void BuddyListConsolidator::confirmMissing(const MojString& accountId, const MojObject& missingIds, long nowSeconds, MojObject& confirmedIds)
{
	std::map<std::string, long>& before = s_missingContacts[std::string(accountId.data())];
	std::map<std::string, long> now;
	MojObject::ConstArrayIterator itr = missingIds.arrayBegin();
	for (; itr != missingIds.arrayEnd(); ++itr)
	{
		MojString id;
		if (itr->stringValue(id) != MojErrNone)
			continue;
		std::string key(id.data());
		std::map<std::string, long>::const_iterator seen = before.find(key);
		long since = (seen != before.end()) ? seen->second : nowSeconds;
		if (nowSeconds - since >= MISSING_GRACE_SECONDS)
			confirmedIds.push(*itr);
		now[key] = since;
	}
	before.swap(now);
}

MojErr BuddyListConsolidator::consolidateBuddyStatus()
{
	MojObject buddiesToAdd, buddyIdsToDelete, buddiesToMerge;
	BuddyStatusConsolidationHelper buddyStatusHelper;
	MojErr err = consolidate(m_buddyStatus, buddyStatusHelper, buddiesToAdd, buddyIdsToDelete, buddiesToMerge);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("BuddyListConsolidator consolidate returned error=%d"), err);
		//TODO what to do here???
	}
	else
	{
		if (!buddiesToAdd.empty())
		{
			m_tempdbClient.put(m_buddyStatusAddSlot, buddiesToAdd.arrayBegin(), buddiesToAdd.arrayEnd());
		}

		if (!buddyIdsToDelete.empty())
		{
			// webOS: same count-based incomplete-roster guard as consolidateContacts -- a partial snapshot
			// would otherwise wipe most imbuddystatus rows (they were down to ~2 on-device), losing presence.
			MojSize reported = m_newBuddyList.size(), have = m_buddyStatus.size();
			if (reported * 10 < have * 9)
			{
				MojLogWarning(IMServiceApp::s_log, _T("consolidateBuddyStatus: roster INCOMPLETE (%d buddies < 90%% of %d rows) -- SKIPPING delete of %d buddy-status rows"), (int) reported, (int) have, (int) buddyIdsToDelete.size());
			}
			else
			{
				m_tempdbClient.del(m_buddyStatusDeleteSlot, buddyIdsToDelete.arrayBegin(), buddyIdsToDelete.arrayEnd());
			}
		}

		if (!buddiesToMerge.empty())
		{
			m_tempdbClient.merge(m_buddyStatusMergeSlot, buddiesToMerge.arrayBegin(), buddiesToMerge.arrayEnd());
		}
	}

	return err;
}

/*
 * This consolidates the list of buddies received from the remote service with the list of buddies in the
 * contacts db. The algo is basically
 *	for each buddy in old_buddy_list
 *	  if buddy !exists in new_table
 *		add record ID to the delete list
 *	  if buddy exists in new_table
 *		remove from new_table
 *		if buddy has changes
 *		  add diffs to the merge list
 *	end for
 *	items remaining in the new_table need to be added to the contacts db.
 */
MojErr BuddyListConsolidator::consolidate(const MojObject& contacts, BuddyConsolidationHelperInterface& helper, MojObject& contactsToAdd, MojObject& contactsToDelete, MojObject& contactsToMerge)
{
	MojObject oldContact, newBuddy, contactDiff;
	MojString username, recordId;
	MojErr err;
	BuddyMap newBuddyList;
	getNewBuddyMap(newBuddyList);
	MojObject::ConstArrayIterator oldContactItr = contacts.arrayBegin();
	while (oldContactItr != contacts.arrayEnd())
	{
		oldContact = *oldContactItr;
		//IMServiceHandler::logMojObjectJsonString(_T("BuddyListConsolidator::consolidate oldContact: %s"), oldContact);
		if (!helper.getUsername(oldContact, username))
		{
			MojLogError(IMServiceApp::s_log, _T("consolidate found a buddy with no username. it will be skipped."));
		}
		else
		{
			newBuddy = newBuddyList[username];
			// If newBuddy is empty, then the buddy no longer exist so add its record ID to the delete list
			if (newBuddy.empty())
			{
				err = oldContact.getRequired("_id", recordId);
				if (err != MojErrNone)
				{
					MojLogError(IMServiceApp::s_log, _T("can't add to delete list because _id is missing. err=%d"), err);
				}
				else
				{
					MojLogInfo(IMServiceApp::s_log, _T("adding buddy=%s to delete list"), username.data());
					contactsToDelete.push(recordId);
				}
			}
			else
			{
				// Remove from the new buddy's table so the newBuddyList will eventually only contain
				// buddies to be added to contacts
				newBuddyList.erase(username);
				// If there are changes, add the changes to the merge list.
				contactDiff.clear();
				if (helper.hasChanges(oldContact, newBuddy, contactDiff))
				{
					// Note: this assumes the buddyDiff includes the _id
					MojLogInfo(IMServiceApp::s_log, _T("adding buddy=%s to merge list"), username.data());
					IMServiceHandler::logMojObjectJsonString(_T("BuddyListConsolidator::consolidate contactDiffs: %s"), contactDiff);
					contactsToMerge.push(contactDiff);
				}
			}
		}
		oldContactItr++;
	}

	// At this point, contactsToDelete and contactsToMerge are ready. Now copy any buddies that
	// are still in m_newBuddyList to contactsToAdd.
	BuddyMap::iterator newBuddyItr = newBuddyList.begin();
	while (newBuddyItr != newBuddyList.end())
	{
		newBuddy.assign(newBuddyItr->second);
		MojObject newContact;
		if (helper.formatForDB(m_accountId, newBuddy, newContact))
		{
			contactsToAdd.push(newContact);
		}
		newBuddyItr++;
	}

	return MojErrNone;
}


MojErr BuddyListConsolidator::contactsAddResult(MojObject& payload, MojErr resultErr)
{
	//TODO probably just log errors since there's no easy way to retry adding the contacts
	return MojErrNone;
}


MojErr BuddyListConsolidator::contactsDeleteResult(MojObject& payload, MojErr resultErr)
{
	//TODO probably just log errors since there's no easy way to retry deleting the contacts
	return MojErrNone;
}


MojErr BuddyListConsolidator::contactsMergeResult(MojObject& payload, MojErr resultErr)
{
	//TODO probably just log errors since there's no easy way to retry merging the contacts
	return MojErrNone;
}


MojErr BuddyListConsolidator::buddyStatusAddResult(MojObject& payload, MojErr resultErr)
{
	//TODO probably just log errors since there's no easy way to retry adding the buddystatus
	return MojErrNone;
}


MojErr BuddyListConsolidator::buddyStatusDeleteResult(MojObject& payload, MojErr resultErr)
{
	//TODO probably just log errors since there's no easy way to retry deleting the buddystatus
	return MojErrNone;
}


MojErr BuddyListConsolidator::buddyStatusMergeResult(MojObject& payload, MojErr resultErr)
{
	//TODO probably just log errors since there's no easy way to retry merging the buddystatus
	return MojErrNone;
}


///////////////////////////////////////////////////////////////////////////////////
bool ContactConsolidationHelper::getUsername(const MojObject& contact, MojString& username)
{
	bool found = false;
	MojObject imsArray, imObj;
	MojErr err = contact.getRequired("ims", imsArray);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("getUsernameFromContact found a contact with no ims property."));
	}
	else
	{
		if (imsArray.at(0, imObj))
		{
			err = imObj.getRequired("value", username);
			found = (err == MojErrNone);
		}
	}
	return found;
}


// A contact's "name" object for a buddy: the first and last name when the prpl gave them (Telegram,
// for saved contacts), else the display name split on its last space: "Alan Morford" is given
// "Alan", family "Morford"; a single word is the given name. Without a "name" the Contacts and
// Messaging apps show the raw IM id (the nickname alone is not used for display). Returns false
// when the buddy has no name at all. bothParts writes an empty part too, for a merge into a
// contact that may still have one from an earlier name.
static bool nameFromBuddy(const MojObject& buddy, const MojString& displayName, bool bothParts, MojObject& nameObj)
{
	bool found = false;
	MojString given, family;
	buddy.get("firstName", given, found);
	const bool hasFirst = found && !given.empty();
	buddy.get("lastName", family, found);
	const bool hasLast = found && !family.empty();
	if (!hasFirst)
		given.clear();
	if (!hasLast)
		family.clear();
	if (!hasFirst && !hasLast)
	{
		if (displayName.empty())
			return false;
		const char* full = displayName.data();
		const char* sp = strrchr(full, ' ');
		if (sp != NULL && sp != full && *(sp + 1) != '\0')
		{
			given.assign(full, (MojSize)(sp - full));
			family.assign(sp + 1);
		}
		else
		{
			given = displayName;
		}
	}
	if (bothParts || !given.empty())
		nameObj.put("givenName", given);
	if (bothParts || !family.empty())
		nameObj.put("familyName", family);
	return true;
}

// Compares the avatar path and displayName for contacts. If there are diffs, the changed properties
// are added to the diffs object along with the _id property so it can be used with db.merge
//TODO: compare avatar, displayName, status, availability, and group for buddy status.
bool ContactConsolidationHelper::hasChanges(MojObject& oldContact, MojObject& newBuddy, MojObject& diffs)
{
	bool hasChanges = false;
	bool oldFound = false, newFound = false;
	MojString oldDisplayName, newAvatar, newDisplayName;
	oldContact.get("nickname", oldDisplayName, oldFound);
	newBuddy.get("displayName", newDisplayName, newFound);
	// webOS: only UPDATE the name when this update carries a NON-empty one. An empty newDisplayName means
	// "this buddy-list update didn't include a name" (e.g. a Facebook buddy whose server alias hasn't
	// synced yet on reconnect), NOT "the name was cleared". The old code overwrote the good name with ""
	// here, blanking contacts and helping un-link 744870190 from Alan Morford (same class as the avatar
	// bug below). Genuine name changes still carry a non-empty value.
	//
	// webOS Signal: a buddy without a name comes with a stand-in for one (SignalNames.h), which
	// must not go over a name the contact has: the buddy list is rebuilt at every start, and read
	// before the names are in.
	bool nameChanged = !newDisplayName.empty() && oldDisplayName != newDisplayName;
	MojString serviceName;
	bool serviceFound = false;
	newBuddy.get("serviceName", serviceName, serviceFound);
	bool isSignal = serviceFound && serviceName == "type_signal";
	if (nameChanged && isSignal)
	{
		SignalNames::Display incoming;
		incoming.name = newDisplayName.data();
		incoming.standIn = SignalNames::isStandIn(newDisplayName.data());
		nameChanged = SignalNames::replacesStored(oldDisplayName.data(), incoming);
	}
	// webOS: the name a contact is shown by is its nickname and name, as formatForDB writes them
	// for a new contact, and that is what the name above is compared with. Only for Signal, where
	// a stand-in is kept from going over a name (above), is a new name followed: the other
	// services' names are not yet known to be safe to follow (a WhatsApp buddy is "+<number>"
	// until its push name is in), so for them a different name is no change at all. It used to be
	// written to "displayName" alone, which nothing shows the contact by and which left the
	// nickname as it was: the same difference came back at every login, and the contact (and,
	// through the contacts linker, its person) was written again each time for nothing.
	//
	// webOS Facebook: a contact without a name takes the one that comes later. One it has is kept.
	bool namesFacebook = serviceFound && serviceName == "type_gometa" && oldDisplayName.empty();
	if (nameChanged && (isSignal || namesFacebook))
	{
		hasChanges = true;
		diffs.put("displayName", newDisplayName);
		diffs.put("nickname", newDisplayName);
		MojObject nameObj;
		if (nameFromBuddy(newBuddy, newDisplayName, true, nameObj))
			diffs.put("name", nameObj);
	}

	// Buddy avatar is stored in the Contact.photo object
	newBuddy.get("avatar", newAvatar, newFound);
	MojObject oldPhotos, firstPhoto;
	oldContact.get("photos", oldPhotos);
	// If the old contact has no photo and the new contact does, then make an array and add it
	if (oldPhotos.empty())
	{
		if (newAvatar.length() > 1)
		{
			hasChanges = true;
			firstPhoto.put("localPath", newAvatar);
			firstPhoto.put("value", newAvatar);
			firstPhoto.putString("type", "type_square"); // AIM and GTalk generally send small, square-ish images
			MojObject newPhotos;
			newPhotos.push(firstPhoto);
			diffs.put("photos", newPhotos);
		}
	}
	else
	{
		MojObject::ArrayIterator photosItr;
		oldPhotos.arrayBegin(photosItr);
		firstPhoto = *photosItr;
		MojString oldAvatar;
		firstPhoto.get("localPath", oldAvatar, oldFound);
		// Only UPDATE the photo when this buddy-list update carries a NEW, non-empty avatar.
		// whatsmeow (and other prpls) deliver avatars via the buddy-icon API
		// (presence.c -> purple_buddy_icons_set_for_user -> BuddyStatusHandler), NOT in the
		// list-consolidation buddy data -- so an empty newAvatar here means "not included in
		// this update", NOT "removed". The old code treated empty as removal and cleared the
		// photo, which wiped every icon-set avatar (all WhatsApp contact photos vanished).
		// Genuine removals arrive through the icon path. (Clearing with [{}] also failed
		// com.palm.contact:1 schema validation and crashed the contacts.linker node.)
		if (!newAvatar.empty() && oldAvatar != newAvatar)
		{
			hasChanges = true;
			MojObject newPhotos(MojObject::TypeArray);
			firstPhoto.put("localPath", newAvatar);
			firstPhoto.put("value", newAvatar);
			firstPhoto.putString("type", "type_square"); // AIM and GTalk generally send small, square-ish images
			newPhotos.push(firstPhoto);
			diffs.put("photos", newPhotos);
			MojLogInfo(IMServiceApp::s_log, _T("Adding localPath %s for new contact %s."), newAvatar.data(), newDisplayName.data());
		}
	}

	if (hasChanges == true)
	{
		MojString recordId;
		MojErr err = oldContact.getRequired("_id", recordId);
		if (err != MojErrNone)
		{
			MojLogError(IMServiceApp::s_log, _T("oldContact has no id. Should never happen."));
		}
		diffs.put("_id", recordId);
	}

	return hasChanges;
}


// Coerce the IM buddy into com.palm.contact format
// {
//    accountId:<>,
//    displayName:<>,
//    photos:[{localPath:<>, value:<>}],
//    ims:[{value:<>, type:<>}]
// }
bool ContactConsolidationHelper::formatForDB(const MojString& accountId, const MojObject& buddy, MojObject& contact)
{
	bool valid = false;
	bool found;
	MojString username, serviceName, nickname;
	// Validate that this buddy has a username, if not it is invalid and won't be added to contacts
	MojErr err = buddy.getRequired("username", username);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("This new contact has no buddy name. it will be skipped."));
	}
	else
	{
		err = buddy.getRequired("serviceName", serviceName);
		if (err != MojErrNone)
		{
			MojLogError(IMServiceApp::s_log, _T("This new contact has no serviceName. it will be skipped."));
		}
		else
		{
			MojObject newImsArray, newImObj;
			contact.putString("_kind", IM_CONTACT_KIND);
			contact.putBool("imBuddy", true);
			contact.put("accountId", accountId);
			contact.put("remoteId", username); // using username as remote ID since we don't have anything else and this should be unique

			// If the buddy has a displayName, put it in the contact's nickname property
			bool hasDisplayName = (MojErrNone == buddy.getRequired("displayName", nickname));
			if (hasDisplayName)
	        {
				contact.put("nickname", nickname);
	        }

			// "ims" array
			newImObj.put("value", username);
			newImObj.put("type", serviceName);
			//newImObj.put("serviceName", serviceName);
			newImsArray.push(newImObj);
			// webOS Telegram port: add the @username as a second IM entry (informational + searchable)
			// when the prpl supplied one; the id-based entry above stays the primary routing address.
			MojString handle;
			buddy.get("handle", handle, found);
			if (found && !handle.empty())
			{
				MojObject handleImObj;
				handleImObj.put("value", handle);
				handleImObj.put("type", serviceName);
				newImsArray.push(handleImObj);
			}
			contact.put("ims", newImsArray);

			// need to add email address too for contacts linker
			//    email:[{value:<>}]
            // TODO: This has to be done properly. We need to get the email
            //       address and other contact data stored on the server
            //       from libpurple.
			MojString emailAddr;
			bool validEmail = false;

			if (validEmail) {
				MojObject newEmailArray, newEmailObj;
				newEmailObj.put("value", emailAddr);
				newEmailArray.push(newEmailObj);
				contact.put("emails", newEmailArray);
			}


			// "photos" array
			MojString avatar;
			buddy.get("avatar", avatar, found);
			if (found && !avatar.empty())
			{
				MojObject newPhotosArray, newPhotoObj;
				newPhotoObj.put("localPath", avatar);
				newPhotoObj.put("value", avatar);
                // TODO: Check if the image is really a square (it might not be
                // for facebook, MSN etc.
				newPhotoObj.putString("type", "type_square"); // AIM and GTalk generally send small, square-ish images
				newPhotosArray.push(newPhotoObj);
				contact.put("photos", newPhotosArray);
			}

			// webOS Telegram port: phone number + structured name, when the prpl provided them (stashed
			// on the buddy node). Telegram only exposes phone for mutual contacts, so it fills in for
			// saved contacts but not most group members.
			MojString phone;
			buddy.get("phoneNumber", phone, found);
			if (found && !phone.empty())
			{
				// webOS: Telegram phone numbers always carry the country code but arrive without the
				// leading "+". Store canonical E.164 (with "+") so the Contacts/Phone apps recognise it.
				MojString e164;
				if (phone.data()[0] == '+')
					e164.assign(phone);
				else
					e164.format(_T("+%s"), phone.data());

				MojObject phonesArray, phoneObj;
				phoneObj.put("value", e164);
				phoneObj.putString("type", "type_mobile");
				phonesArray.push(phoneObj);
				contact.put("phoneNumbers", phonesArray);
			}

			MojObject nameObj;
			if (nameFromBuddy(buddy, hasDisplayName ? nickname : MojString(), false, nameObj))
				contact.put("name", nameObj);

			valid = true;
			MojLogInfo(IMServiceApp::s_log, _T("contact with username=%s is valid"), username.data());
		}
	}

	return valid;
}


///////////////////////////////////////////////////////////////////////////////////
bool BuddyStatusConsolidationHelper::getUsername(const MojObject& buddy, MojString& username)
{
	MojErr err = buddy.getRequired("username", username);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("BuddyStatusConsolidationHelper::getUsername found a user with no username."));
	}
	return (err == MojErrNone);
}


// Compares the availability, group, and status. If there are diffs, the changed properties
// are added to the diffs object along with the _id property so it can be used with db.merge
bool BuddyStatusConsolidationHelper::hasChanges(MojObject& oldBuddy, MojObject& newBuddy, MojObject& diffs)
{
	bool hasChanges = false;

	bool oldFound = false, newFound = false;
	MojInt32 oldAvailability, newAvailability;
	oldBuddy.get("availability", oldAvailability, oldFound);
	newBuddy.get("availability", newAvailability, newFound);
	if (oldAvailability != newAvailability && newFound)
	{
		hasChanges = true;
		diffs.put("availability", newAvailability);
	}

	MojString oldGroup, newGroup;
	oldBuddy.get("group", oldGroup, oldFound);
	newBuddy.get("group", newGroup, newFound);
	if (oldGroup != newGroup)
	{
		hasChanges = true;
		if (oldGroup.length() > 1 && newGroup.empty())
		{
			// Just want to erase the property
			diffs.putString("group", "");
		}
		else
		{
			diffs.put("group", newGroup);
		}
	}

	MojString oldStatus, newStatus;
	oldBuddy.get("status", oldStatus, oldFound);
	newBuddy.get("status", newStatus, newFound);
	if (oldStatus != newStatus)
	{
		hasChanges = true;
		if (oldStatus.length() > 1 && newStatus.empty())
		{
			// Just want to erase the property
			diffs.putString("status", "");
		}
		else
		{
			diffs.put("status", newStatus);
		}
	}

	if (hasChanges == true)
	{
		MojString recordId;
		MojErr err = oldBuddy.getRequired("_id", recordId);
		if (err != MojErrNone)
		{
			MojLogError(IMServiceApp::s_log, _T("oldBuddy has no id. Should never happen."));
		}
		diffs.put("_id", recordId);
	}

	return hasChanges;
}


// Coerce the IM buddy into com.palm.imbuddystatus format
// {
//    accountId:<>,
//    username:<>,
//    serviceName:<>,
//    availability:<>,
//    group:<>,
//    status:<>,
// }
bool BuddyStatusConsolidationHelper::formatForDB(const MojString& accountId, const MojObject& buddy, MojObject& buddyStatus)
{
	bool valid = false;
	bool found;
	MojString username, serviceName, group, status;
	MojInt32 availability;
	// Validate that this buddy has a username, if not it is invalid and won't be added to contacts
	MojErr err = buddy.getRequired("username", username);
	if (err != MojErrNone)
	{
		MojLogError(IMServiceApp::s_log, _T("This new buddy has no buddy name. it will be skipped."));
	}
	else
	{
		err = buddy.getRequired("serviceName", serviceName);
		if (err != MojErrNone)
		{
			MojLogError(IMServiceApp::s_log, _T("This new buddy has no serviceName. it will be skipped."));
		}
		else
		{
			valid = true;
			buddyStatus.putString("_kind", IM_BUDDYSTATUS_KIND);
			buddyStatus.put("accountId", accountId);
			buddyStatus.put("username", username);
			buddyStatus.put("serviceName", serviceName);
			buddy.get("availability", availability, found);
			if (!found)
			{
				buddyStatus.put("availability", (MojInt32)PalmAvailability::OFFLINE);
			}
			else
			{
				buddyStatus.put("availability", availability);
			}

			buddy.get("group", group, found);
			if (!found)
			{
				buddyStatus.putString("group", "");
			}
			else
			{
				buddyStatus.put("group", group);
			}

			buddy.get("status", status, found);
			if (!found)
			{
				buddyStatus.putString("status", "");
			}
			else
			{
				buddyStatus.put("status", status);
			}
		}
	}

	return valid;
}


