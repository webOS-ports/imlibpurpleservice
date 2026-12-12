/*
 * SignalNames.h
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * The name a Signal buddy is shown by. purple-presage names a buddy by its account id, a UUID
 * ("1594a976-5256-4fc6-b855-d23232cc5579", or "PNI:<uuid>" for someone known by number only), and
 * gives it an alias when it has a name for it: the one in the phone's address book, else the one
 * the person chose for their profile, else their phone number. The alias comes later than the
 * buddy, and not at all when the profile cannot be read, so a buddy can be without one whenever
 * the buddy list is read. Its id is then all there is, and must not be shown as a name: this part
 * says what is shown instead, and when such a stand-in may take the place of a name already kept.
 *
 * Nothing here touches libpurple or db8, so it can be tested on its own.
 */

#ifndef SIGNALNAMES_H_
#define SIGNALNAMES_H_

#include <string>

namespace SignalNames {

// What a Signal buddy without a name and without a number is called
extern const char* const UNNAMED;

// s is a Signal account id as purple-presage writes it: a UUID (8-4-4-4-12 hex digits)
bool isUuid(const char* s);

// s is an account id and no name: a UUID, also behind "PNI:" or "ACI:"
bool isRawId(const char* s);

// s reads as a phone number ("+31611111111"): what purple-presage aliases a buddy to when it
// has no name for it
bool isPhoneNumber(const char* s);

// s is a stand-in and no name of the person: empty or blank, an account id, a phone number, or
// UNNAMED
bool isStandIn(const char* s);

struct Display {
	std::string name;
	bool standIn = false; // name is a stand-in (isStandIn), for want of a real one
};

// What the buddy list gives as a Signal buddy's display name: its alias when that is a name, else
// its phone number ("+" put in front when missing) when that reads as one, else UNNAMED. Never
// the account id, and a stand-in always one that isStandIn knows.
Display displayName(const char* alias, const char* phoneNumber);

// The name an incoming 1:1 message gives its sender, which the chat threader makes the thread's
// name: the alias when that is a name, else none (empty). A stand-in is not given: the threader
// would put it over the name of the contact the thread belongs to.
std::string senderName(const char* alias);

// Whether the name kept for a contact (stored) gives way to the one a buddy list brings
// (incoming). An empty or equal one changes nothing. A stand-in only takes the place of another
// stand-in, never of a name.
bool replacesStored(const std::string& stored, const Display& incoming);

} // namespace SignalNames

#endif /* SIGNALNAMES_H_ */
