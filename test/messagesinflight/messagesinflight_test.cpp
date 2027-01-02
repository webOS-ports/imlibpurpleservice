/*
 * messagesinflight_test.cpp
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * MessagesInFlight.h: a message on its way to db8 is taken once, and can be taken again afterwards.
 */

#include "MessagesInFlight.h"

#include <gtest/gtest.h>

typedef MessagesInFlight::Key Key;

TEST(MessagesInFlight, TakesAMessageOnceUntilItIsDone)
{
	MessagesInFlight inFlight;
	const Key key("type_whatsapp", "me", "id1");
	EXPECT_TRUE(inFlight.begin(key));
	EXPECT_FALSE(inFlight.begin(key));
	inFlight.end(key);
	EXPECT_TRUE(inFlight.begin(key));
}

TEST(MessagesInFlight, TheSameIdOfAnotherAccountIsAnotherMessage)
{
	MessagesInFlight inFlight;
	EXPECT_TRUE(inFlight.begin(Key("type_whatsapp", "me", "id1")));
	EXPECT_TRUE(inFlight.begin(Key("type_whatsapp", "other", "id1")));
	EXPECT_TRUE(inFlight.begin(Key("type_signal", "me", "id1")));
	EXPECT_TRUE(inFlight.begin(Key("type_whatsapp", "me", "id2")));
}
