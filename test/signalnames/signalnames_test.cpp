/*
 * signalnames_test.cpp
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * SignalNames.cpp, and what BuddyListConsolidator.cpp makes of it for a contact: a Signal buddy's
 * account id (a UUID) is never its name, and a stand-in for a name never goes over a name.
 */

#include "BuddyListConsolidator.h"
#include "IMServiceApp.h"
#include "IMServiceHandler.h"
#include "SignalNames.h"

#include <gtest/gtest.h>

#include <set>
#include <string>

// What BuddyListConsolidator.cpp needs from the rest of the service, which these tests leave out
MojLogger IMServiceApp::s_log(_T("signalnames-test"));
MojErr IMServiceHandler::logMojObjectJsonString(const MojChar*, const MojObject)
{
	return MojErrNone;
}

namespace {

const char* const UUID = "1594a976-5256-4fc6-b855-d23232cc5579";
const char* const PNI = "PNI:1594a976-5256-4fc6-b855-d23232cc5579";

std::string get(const MojObject& obj, const char* key)
{
	MojString value;
	bool found = false;
	EXPECT_EQ(MojErrNone, obj.get(key, value, found));
	return found ? std::string(value.data()) : std::string("(none)");
}

MojObject buddy(const char* service, const char* username, const char* displayName)
{
	MojObject b;
	b.putString("serviceName", service);
	b.putString("username", username);
	if (displayName != nullptr)
		b.putString("displayName", displayName);
	return b;
}

MojObject contact(const char* nickname)
{
	MojObject c;
	c.putString("_id", "++contact");
	if (nickname != nullptr)
		c.putString("nickname", nickname);
	return c;
}

// The name a Signal contact has after a buddy list that brings `incoming` for it: "(same)" when
// the contact is left as it is.
std::string nicknameAfter(const char* stored, const char* incoming, const char* service = "type_signal")
{
	ContactConsolidationHelper helper;
	MojObject oldContact = contact(stored);
	MojObject newBuddy = buddy(service, UUID, incoming);
	MojObject diffs;
	if (!helper.hasChanges(oldContact, newBuddy, diffs))
		return "(same)";
	EXPECT_EQ("++contact", get(diffs, "_id"));
	return get(diffs, "nickname");
}

} // namespace

TEST(SignalNames, KnowsAnAccountId)
{
	EXPECT_TRUE(SignalNames::isUuid(UUID));
	EXPECT_TRUE(SignalNames::isUuid("1594A976-5256-4FC6-B855-D23232CC5579"));
	EXPECT_FALSE(SignalNames::isUuid(nullptr));
	EXPECT_FALSE(SignalNames::isUuid(""));
	EXPECT_FALSE(SignalNames::isUuid("1594a976-5256-4fc6-b855-d23232cc557"));   // one short
	EXPECT_FALSE(SignalNames::isUuid("1594a976-5256-4fc6-b855-d23232cc55790")); // one long
	EXPECT_FALSE(SignalNames::isUuid("1594a976x5256-4fc6-b855-d23232cc5579"));  // no dash
	EXPECT_FALSE(SignalNames::isUuid("1594a976-5256-4fc6-b855-d23232cc557g"));  // no hex digit
	EXPECT_FALSE(SignalNames::isUuid(PNI));

	EXPECT_TRUE(SignalNames::isRawId(UUID));
	EXPECT_TRUE(SignalNames::isRawId(PNI));
	EXPECT_TRUE(SignalNames::isRawId("ACI:1594a976-5256-4fc6-b855-d23232cc5579"));
	EXPECT_FALSE(SignalNames::isRawId(nullptr));
	EXPECT_FALSE(SignalNames::isRawId("PNI:"));
	EXPECT_FALSE(SignalNames::isRawId("PNI:Anna"));
	EXPECT_FALSE(SignalNames::isRawId("Anna"));
}

TEST(SignalNames, KnowsAPhoneNumber)
{
	EXPECT_TRUE(SignalNames::isPhoneNumber("+31611111111"));
	EXPECT_TRUE(SignalNames::isPhoneNumber("+31 6 1111-1111"));
	EXPECT_FALSE(SignalNames::isPhoneNumber(nullptr));
	EXPECT_FALSE(SignalNames::isPhoneNumber(""));
	EXPECT_FALSE(SignalNames::isPhoneNumber("+"));
	EXPECT_FALSE(SignalNames::isPhoneNumber("31611111111"));
	EXPECT_FALSE(SignalNames::isPhoneNumber("+31 Anna"));
}

TEST(SignalNames, KnowsAStandIn)
{
	EXPECT_TRUE(SignalNames::isStandIn(nullptr));
	EXPECT_TRUE(SignalNames::isStandIn(""));
	EXPECT_TRUE(SignalNames::isStandIn(" \t"));
	EXPECT_TRUE(SignalNames::isStandIn(UUID));
	EXPECT_TRUE(SignalNames::isStandIn(PNI));
	EXPECT_TRUE(SignalNames::isStandIn("+31611111111"));
	EXPECT_TRUE(SignalNames::isStandIn(SignalNames::UNNAMED));
	EXPECT_FALSE(SignalNames::isStandIn("Anna"));
	EXPECT_FALSE(SignalNames::isStandIn("Anna de Vries"));
	EXPECT_FALSE(SignalNames::isStandIn("1594")); // a name may be digits
}

TEST(SignalNames, DisplayNameIsNeverTheAccountId)
{
	const char* const nameless[] = { nullptr, "", "  ", UUID, PNI };
	for (const char* alias : nameless)
	{
		SignalNames::Display none = SignalNames::displayName(alias, nullptr);
		EXPECT_EQ(SignalNames::UNNAMED, none.name);
		EXPECT_TRUE(none.standIn);

		SignalNames::Display number = SignalNames::displayName(alias, "+31611111111");
		EXPECT_EQ("+31611111111", number.name);
		EXPECT_TRUE(number.standIn);
	}
	EXPECT_EQ("+31611111111", SignalNames::displayName(nullptr, "31611111111").name);
	EXPECT_EQ(SignalNames::UNNAMED, SignalNames::displayName(nullptr, " ").name);
	// a number that is none would pass for a name later
	EXPECT_EQ(SignalNames::UNNAMED, SignalNames::displayName(nullptr, "Anna").name);
	EXPECT_EQ(SignalNames::UNNAMED, SignalNames::displayName(nullptr, "+").name);
}

TEST(SignalNames, DisplayNameIsTheAliasWhenThatIsAName)
{
	SignalNames::Display named = SignalNames::displayName("Anna", "+31611111111");
	EXPECT_EQ("Anna", named.name);
	EXPECT_FALSE(named.standIn);

	// purple-presage aliases a buddy to its number when it has no name for it
	SignalNames::Display number = SignalNames::displayName("+31611111111", nullptr);
	EXPECT_EQ("+31611111111", number.name);
	EXPECT_TRUE(number.standIn);
}

TEST(SignalNames, SenderNameIsANameOrNone)
{
	EXPECT_EQ("Anna", SignalNames::senderName("Anna"));
	EXPECT_EQ("", SignalNames::senderName(nullptr));
	EXPECT_EQ("", SignalNames::senderName(""));
	EXPECT_EQ("", SignalNames::senderName(UUID));
	EXPECT_EQ("", SignalNames::senderName(PNI));
	EXPECT_EQ("", SignalNames::senderName("+31611111111"));
	EXPECT_EQ("", SignalNames::senderName(SignalNames::UNNAMED));
}

TEST(SignalNames, AStandInNeverReplacesAName)
{
	const SignalNames::Display unnamed = SignalNames::displayName(nullptr, nullptr);
	const SignalNames::Display number = SignalNames::displayName(nullptr, "+31611111111");
	const SignalNames::Display named = SignalNames::displayName("Anna", nullptr);

	EXPECT_FALSE(SignalNames::replacesStored("Anna", unnamed));
	EXPECT_FALSE(SignalNames::replacesStored("Anna", number));
	EXPECT_FALSE(SignalNames::replacesStored("Anna", named)); // the same
	EXPECT_TRUE(SignalNames::replacesStored("Anne", named));

	// a name, or a better stand-in, takes the place of a stand-in
	EXPECT_TRUE(SignalNames::replacesStored("", unnamed));
	EXPECT_TRUE(SignalNames::replacesStored(UUID, unnamed));
	EXPECT_TRUE(SignalNames::replacesStored(UUID, number));
	EXPECT_TRUE(SignalNames::replacesStored(UUID, named));
	EXPECT_TRUE(SignalNames::replacesStored(SignalNames::UNNAMED, number));
	EXPECT_TRUE(SignalNames::replacesStored("+31611111111", named));
	EXPECT_FALSE(SignalNames::replacesStored("+31611111111", unnamed));
	EXPECT_FALSE(SignalNames::replacesStored(SignalNames::UNNAMED, unnamed));

	SignalNames::Display empty;
	EXPECT_FALSE(SignalNames::replacesStored("Anna", empty));
}

TEST(SignalContact, KeepsItsNameWhenTheBuddyHasNone)
{
	EXPECT_EQ("(same)", nicknameAfter("Anna", SignalNames::UNNAMED));
	EXPECT_EQ("(same)", nicknameAfter("Anna", "+31611111111"));
	EXPECT_EQ("(same)", nicknameAfter("Anna", UUID)); // what an older service gave
	EXPECT_EQ("(same)", nicknameAfter("Anna", ""));
	EXPECT_EQ("(same)", nicknameAfter("Anna", nullptr));
	EXPECT_EQ("(same)", nicknameAfter("Anna", "Anna"));
}

TEST(SignalContact, LosesTheAccountIdItWasNamedBy)
{
	EXPECT_EQ("Anna", nicknameAfter(UUID, "Anna"));
	EXPECT_EQ("+31611111111", nicknameAfter(UUID, "+31611111111"));
	EXPECT_EQ(SignalNames::UNNAMED, nicknameAfter(UUID, SignalNames::UNNAMED));
	EXPECT_EQ("Anna", nicknameAfter(nullptr, "Anna"));
}

TEST(SignalContact, FollowsANewName)
{
	ContactConsolidationHelper helper;
	MojObject oldContact = contact("Anna Jansen");
	MojObject newBuddy = buddy("type_signal", UUID, "Anna de Vries");
	MojObject diffs;
	ASSERT_TRUE(helper.hasChanges(oldContact, newBuddy, diffs));
	EXPECT_EQ("Anna de Vries", get(diffs, "nickname"));
	MojObject name;
	ASSERT_TRUE(diffs.get("name", name));
	EXPECT_EQ("Anna de", get(name, "givenName"));
	EXPECT_EQ("Vries", get(name, "familyName"));
}

// A merge keeps what it does not name: a one-word name must clear the family name of the last.
TEST(SignalContact, AOneWordNameClearsTheFamilyName)
{
	ContactConsolidationHelper helper;
	MojObject oldContact = contact("Anna Jansen");
	MojObject newBuddy = buddy("type_signal", UUID, "Anna");
	MojObject diffs;
	ASSERT_TRUE(helper.hasChanges(oldContact, newBuddy, diffs));
	MojObject name;
	ASSERT_TRUE(diffs.get("name", name));
	EXPECT_EQ("Anna", get(name, "givenName"));
	EXPECT_EQ("", get(name, "familyName"));
}

// The other services do not follow a name (it is not yet known to be safe to), so a different
// name is no change: it used to be written to "displayName" alone, which left the nickname as it
// was, and the contact was written again at every login.
TEST(SignalContact, OtherServicesAreNotWrittenForAName)
{
	ContactConsolidationHelper helper;
	MojObject oldContact = contact("Anna");
	MojObject diffs;
	MojObject whatsapp = buddy("type_whatsapp", "+31611111111", "+31611111111");
	EXPECT_FALSE(helper.hasChanges(oldContact, whatsapp, diffs));
	MojObject telegram = buddy("type_telegram", "id1", "Anna \xF0\x9F\x8C\xB8");
	EXPECT_FALSE(helper.hasChanges(oldContact, telegram, diffs));
	EXPECT_EQ("(none)", get(diffs, "_id"));
	EXPECT_EQ("(none)", get(diffs, "displayName"));
}

// A new avatar is still written for them, without the name.
TEST(SignalContact, OtherServicesStillTakeANewAvatar)
{
	ContactConsolidationHelper helper;
	MojObject oldContact = contact("Anna");
	MojObject newBuddy = buddy("type_whatsapp", "+31611111111", "+31611111111");
	newBuddy.putString("avatar", "/var/luna/data/im-avatars/new.png");
	MojObject diffs;
	ASSERT_TRUE(helper.hasChanges(oldContact, newBuddy, diffs));
	EXPECT_EQ("++contact", get(diffs, "_id"));
	EXPECT_EQ("(none)", get(diffs, "displayName"));
	EXPECT_EQ("(none)", get(diffs, "nickname"));
	MojObject photos;
	ASSERT_TRUE(diffs.get("photos", photos));
	EXPECT_EQ(1u, photos.size());
}

// A Signal contact written with a new name is the same at the next login: no write again.
TEST(SignalContact, ANewNameIsWrittenOnce)
{
	ContactConsolidationHelper helper;
	MojObject oldContact = contact("Anna Jansen");
	MojObject newBuddy = buddy("type_signal", UUID, "Anna de Vries");
	MojObject diffs;
	ASSERT_TRUE(helper.hasChanges(oldContact, newBuddy, diffs));
	MojObject written = contact(get(diffs, "nickname").c_str());
	MojObject again;
	EXPECT_FALSE(helper.hasChanges(written, newBuddy, again));
}

TEST(SignalContact, NewContactIsNamedAsBefore)
{
	ContactConsolidationHelper helper;
	MojString accountId;
	accountId.assign("++account");

	MojObject made;
	ASSERT_TRUE(helper.formatForDB(accountId, buddy("type_signal", UUID, "Anna de Vries"), made));
	EXPECT_EQ("Anna de Vries", get(made, "nickname"));
	MojObject name;
	ASSERT_TRUE(made.get("name", name));
	EXPECT_EQ("Anna de", get(name, "givenName"));
	EXPECT_EQ("Vries", get(name, "familyName"));

	MojObject oneWord;
	ASSERT_TRUE(helper.formatForDB(accountId, buddy("type_signal", UUID, "Anna"), oneWord));
	ASSERT_TRUE(oneWord.get("name", name));
	EXPECT_EQ("Anna", get(name, "givenName"));
	EXPECT_EQ("(none)", get(name, "familyName"));

	MojObject telegram = buddy("type_telegram", "id1", "Anna V");
	telegram.putString("firstName", "Anna");
	telegram.putString("lastName", "de Vries");
	MojObject withParts;
	ASSERT_TRUE(helper.formatForDB(accountId, telegram, withParts));
	ASSERT_TRUE(withParts.get("name", name));
	EXPECT_EQ("Anna", get(name, "givenName"));
	EXPECT_EQ("de Vries", get(name, "familyName"));

	MojObject nameless;
	ASSERT_TRUE(helper.formatForDB(accountId, buddy("type_gometa", "744870190", nullptr), nameless));
	EXPECT_FALSE(nameless.get("name", name));
}

namespace {

MojObject ids(std::initializer_list<const char*> list)
{
	MojObject a(MojObject::TypeArray);
	for (const char* id : list)
		a.pushString(id);
	return a;
}

// The ids BuddyListConsolidator::confirmMissing gives to delete at `now` seconds, sorted and joined
// by spaces.
std::string confirmed(const char* account, long now, std::initializer_list<const char*> missing)
{
	MojString accountId;
	accountId.assign(account);
	MojObject out(MojObject::TypeArray);
	BuddyListConsolidator::confirmMissing(accountId, ids(missing), now, out);
	std::set<std::string> sorted;
	for (MojObject::ConstArrayIterator i = out.arrayBegin(); i != out.arrayEnd(); ++i)
	{
		MojString s;
		i->stringValue(s);
		sorted.insert(s.data());
	}
	std::string joined;
	for (const std::string& s : sorted)
		joined += (joined.empty() ? "" : " ") + s;
	return joined;
}

} // namespace

const long GRACE = BuddyListConsolidator::MISSING_GRACE_SECONDS;

// The followed WhatsApp Channels come up to a minute after login: the lists taken before that
// (at login, and at a re-sync for other buddies) leave them out, and their contacts used to be
// deleted and added again at every login. They are kept, however many lists leave them out.
TEST(MissingBuddy, MissingForAWhileIsKept)
{
	EXPECT_EQ("", confirmed("acc-login", 100, {"++channel"}));
	EXPECT_EQ("", confirmed("acc-login", 109, {"++channel"}));
	EXPECT_EQ("", confirmed("acc-login", 100 + GRACE - 1, {"++channel"}));
	EXPECT_EQ("", confirmed("acc-login", 100 + GRACE + 5, {}));
}

TEST(MissingBuddy, MissingLongEnoughIsDeleted)
{
	EXPECT_EQ("", confirmed("acc-gone", 100, {"++a", "++b"}));
	EXPECT_EQ("++a", confirmed("acc-gone", 100 + GRACE, {"++a", "++c"}));
	EXPECT_EQ("", confirmed("acc-gone", 100 + GRACE + 1, {"++c"}));
	EXPECT_EQ("++c", confirmed("acc-gone", 100 + 2 * GRACE, {"++c"}));
}

// A buddy that came back starts its wait again when it is missing again.
TEST(MissingBuddy, BackAgainStartsOver)
{
	EXPECT_EQ("", confirmed("acc-back", 100, {"++a"}));
	EXPECT_EQ("", confirmed("acc-back", 200, {}));
	EXPECT_EQ("", confirmed("acc-back", 100 + GRACE, {"++a"}));
	EXPECT_EQ("++a", confirmed("acc-back", 100 + 2 * GRACE, {"++a"}));
}

TEST(MissingBuddy, AccountsAreKeptApart)
{
	EXPECT_EQ("", confirmed("acc-one", 100, {"++x"}));
	EXPECT_EQ("", confirmed("acc-two", 100 + GRACE, {"++x"}));
	EXPECT_EQ("++x", confirmed("acc-one", 100 + GRACE, {"++x"}));
	EXPECT_EQ("", confirmed("acc-two", 100 + GRACE + 1, {"++x"}));
}
