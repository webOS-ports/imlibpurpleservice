/*
 * SignalNames.cpp
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * See SignalNames.h.
 */

#include "SignalNames.h"

#include <cstring>

namespace SignalNames {

const char* const UNNAMED = "Signal user";

namespace {

const size_t UUID_LENGTH = 36;

bool isHexDigit(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool isBlank(const char* s)
{
	for (; *s != '\0'; ++s)
		if (*s != ' ' && *s != '\t' && *s != '\r' && *s != '\n')
			return false;
	return true;
}

} // namespace

bool isUuid(const char* s)
{
	if (s == NULL)
		return false;
	// A string that ends early fails the test of the character it ends at.
	for (size_t i = 0; i < UUID_LENGTH; ++i)
	{
		if (i == 8 || i == 13 || i == 18 || i == 23)
		{
			if (s[i] != '-')
				return false;
		}
		else if (!isHexDigit(s[i]))
			return false;
	}
	return s[UUID_LENGTH] == '\0';
}

bool isRawId(const char* s)
{
	if (s == NULL)
		return false;
	if (strncmp(s, "PNI:", 4) == 0 || strncmp(s, "ACI:", 4) == 0)
		s += 4;
	return isUuid(s);
}

bool isPhoneNumber(const char* s)
{
	if (s == NULL || *s != '+')
		return false;
	size_t digits = 0;
	for (++s; *s != '\0'; ++s)
	{
		if (*s >= '0' && *s <= '9')
			++digits;
		else if (*s != ' ' && *s != '-')
			return false;
	}
	return digits > 0;
}

bool isStandIn(const char* s)
{
	return s == NULL || isBlank(s) || isRawId(s) || isPhoneNumber(s) || strcmp(s, UNNAMED) == 0;
}

Display displayName(const char* alias, const char* phoneNumber)
{
	Display display;
	if (!isStandIn(alias))
	{
		display.name = alias;
		return display;
	}
	display.standIn = true;
	display.name = UNNAMED;
	if (isPhoneNumber(alias))
		display.name = alias;
	else if (phoneNumber != NULL)
	{
		// Only what reads as a number: anything else would pass for a name later.
		const std::string number = (*phoneNumber == '+') ? std::string(phoneNumber) : std::string("+") + phoneNumber;
		if (isPhoneNumber(number.c_str()))
			display.name = number;
	}
	return display;
}

std::string senderName(const char* alias)
{
	return isStandIn(alias) ? std::string() : std::string(alias);
}

bool replacesStored(const std::string& stored, const Display& incoming)
{
	if (incoming.name.empty() || incoming.name == stored)
		return false;
	if (!incoming.standIn)
		return true;
	// Of two stand-ins the number says more than UNNAMED, and either more than an account id.
	if (!isStandIn(stored.c_str()))
		return false;
	return !isPhoneNumber(stored.c_str()) || isPhoneNumber(incoming.name.c_str());
}

} // namespace SignalNames
