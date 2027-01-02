/*
 * MessagesInFlight.h
 *
 * Part of imlibpurpleservice (webOS libpurple IM transport).
 *
 * This program is free software and licensed under the terms of the GNU
 * General Public License Version 2 as published by the Free Software
 * Foundation.
 *
 * The incoming messages that are being looked up in db8 or written to it. IncomingIMHandler asks
 * db8 whether it has a message before it writes it, but a history can bring the same message twice
 * in one burst: both lookups are answered before the first write, and both copies were written.
 *
 * Main loop only: no locking.
 */

#ifndef MESSAGESINFLIGHT_H_
#define MESSAGESINFLIGHT_H_

#include <set>
#include <string>
#include <tuple>

class MessagesInFlight
{
public:
	typedef std::tuple<std::string, std::string, std::string> Key;  // serviceName, username, serviceMessageId

	// false: that message is on its way already.
	bool begin(const Key& key) { return m_keys.insert(key).second; }
	void end(const Key& key) { m_keys.erase(key); }

private:
	std::set<Key> m_keys;
};

#endif /* MESSAGESINFLIGHT_H_ */
