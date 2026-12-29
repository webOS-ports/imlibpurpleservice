/*
 * TeamsNames.cpp
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * See TeamsNames.h.
 */

#include "TeamsNames.h"

#include <cstring>

namespace TeamsNames {

namespace {

bool startsWith(const char* s, const char* prefix)
{
	return strncmp(s, prefix, strlen(prefix)) == 0;
}

bool isBlank(const char* s)
{
	for (; *s != '\0'; ++s)
		if (*s != ' ' && *s != '\t' && *s != '\r' && *s != '\n')
			return false;
	return true;
}

} // namespace

bool isRawId(const char* s)
{
	if (s == NULL)
		return false;
	if (startsWith(s, "8:"))
		s += 2;
	return startsWith(s, "orgid:") || startsWith(s, "teamsvisitor:");
}

bool isName(const char* s)
{
	return s != NULL && !isBlank(s) && !isRawId(s);
}

std::string senderName(const char* usernameFrom, const char* alias, const char* chatUserAlias)
{
	const char* const candidates[] = { alias, chatUserAlias };
	for (const char* candidate : candidates)
	{
		if (isName(candidate) && (usernameFrom == NULL || strcmp(candidate, usernameFrom) != 0))
			return candidate;
	}
	return std::string();
}

} // namespace TeamsNames
