/*
 * TeamsNames.h
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * The name the sender of a Teams message is shown by. purple-teams names a sender by its MRI
 * without the "8:": "orgid:<GUID>" for someone of an organisation, "teamsvisitor:<GUID>" for a
 * guest. That is an address and no name. Its name reaches the transport in two places:
 *
 *   - libpurple's alias for the message, which is the sender's buddy alias. Only someone in the
 *     buddy list has one; without it libpurple hands the MRI over as the alias.
 *   - the alias of the chat's user, which purple-teams sets from the name the message itself
 *     carries (imdisplayname). Someone of another organisation in a group chat is no buddy, and is
 *     named only here. libpurple would pass it on as the alias if the plug-in had get_cb_alias,
 *     which it leaves out.
 *
 * Nothing here touches libpurple or db8, so it can be tested on its own.
 */

#ifndef TEAMSNAMES_H_
#define TEAMSNAMES_H_

#include <string>

namespace TeamsNames {

// s is a Teams address and no name: "orgid:..." or "teamsvisitor:...", also behind "8:"
bool isRawId(const char* s);

// s is the name of a person: not empty or blank, and no address
bool isName(const char* s);

// The name an incoming message gives its sender (from.name): the buddy alias libpurple hands
// over when that is a name, else the alias of the chat's user (NULL for a 1:1) when that is one,
// else none (empty). Never the sender's address (usernameFrom) or another one.
std::string senderName(const char* usernameFrom, const char* alias, const char* chatUserAlias);

} // namespace TeamsNames

#endif /* TEAMSNAMES_H_ */
