/*
 * teamsnames_test.cpp
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * TeamsNames.cpp: the sender of a Teams message is named by its buddy alias or, when it is no
 * buddy, by the alias of the chat's user, and never by its address.
 */

#include "TeamsNames.h"

#include <gtest/gtest.h>

namespace {

const char* const ORGID = "orgid:f5c8a093-29f3-4c70-a255-43843f4f8c46";
const char* const VISITOR = "teamsvisitor:0a1b2c3d4e5f60718293a4b5c6d7e8f9";

} // namespace

TEST(TeamsNames, AnAddressIsNoName)
{
	EXPECT_TRUE(TeamsNames::isRawId(ORGID));
	EXPECT_TRUE(TeamsNames::isRawId(VISITOR));
	EXPECT_TRUE(TeamsNames::isRawId("8:orgid:f5c8a093-29f3-4c70-a255-43843f4f8c46"));
	EXPECT_TRUE(TeamsNames::isRawId("8:teamsvisitor:0a1b"));
	EXPECT_TRUE(TeamsNames::isRawId("orgid:"));
	EXPECT_FALSE(TeamsNames::isRawId("Ann Example"));
	EXPECT_FALSE(TeamsNames::isRawId("Organised Ann"));
	EXPECT_FALSE(TeamsNames::isRawId("8: a list"));
	EXPECT_FALSE(TeamsNames::isRawId(""));
	EXPECT_FALSE(TeamsNames::isRawId(nullptr));

	EXPECT_TRUE(TeamsNames::isName("Ann Example"));
	EXPECT_TRUE(TeamsNames::isName("8"));
	EXPECT_FALSE(TeamsNames::isName(ORGID));
	EXPECT_FALSE(TeamsNames::isName(""));
	EXPECT_FALSE(TeamsNames::isName(" \t\r\n"));
	EXPECT_FALSE(TeamsNames::isName(nullptr));
}

// A buddy: libpurple hands its alias over
TEST(TeamsNames, ABuddyIsNamedByItsAlias)
{
	EXPECT_EQ("Ann Example", TeamsNames::senderName(ORGID, "Ann Example", nullptr));
	EXPECT_EQ("Ann Example", TeamsNames::senderName(ORGID, "Ann Example", "Ann E. (Guest)"));
}

// Someone of another organisation in a group chat is no buddy: libpurple hands the address over
// as the alias, and the name the message carried is on the chat's user.
TEST(TeamsNames, SomeoneWhoIsNoBuddyIsNamedByTheChatUser)
{
	EXPECT_EQ("Bob Outside", TeamsNames::senderName(ORGID, ORGID, "Bob Outside"));
	EXPECT_EQ("Bob Outside", TeamsNames::senderName(ORGID, nullptr, "Bob Outside"));
	EXPECT_EQ("Bob Outside", TeamsNames::senderName(ORGID, "", "Bob Outside"));
	EXPECT_EQ("Bob Outside", TeamsNames::senderName(ORGID, "  ", "Bob Outside"));
	EXPECT_EQ("Guest", TeamsNames::senderName(VISITOR, VISITOR, "Guest"));
}

TEST(TeamsNames, NoNameIsNoneAndNeverAnAddress)
{
	EXPECT_EQ("", TeamsNames::senderName(ORGID, ORGID, nullptr));
	EXPECT_EQ("", TeamsNames::senderName(ORGID, ORGID, ORGID));
	EXPECT_EQ("", TeamsNames::senderName(ORGID, nullptr, nullptr));
	EXPECT_EQ("", TeamsNames::senderName(ORGID, "", " "));
	// another address than the sender's is no name either
	EXPECT_EQ("", TeamsNames::senderName(ORGID, VISITOR, "8:orgid:0000"));
	// an alias that only repeats what the sender is called is none
	EXPECT_EQ("", TeamsNames::senderName("ann", "ann", "ann"));
	EXPECT_EQ("Ann", TeamsNames::senderName("ann", "ann", "Ann"));
	EXPECT_EQ("Ann", TeamsNames::senderName(nullptr, "Ann", nullptr));
}
