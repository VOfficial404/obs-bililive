/*
obs-bililive
Copyright (C) 2026 VOfficial404

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <QList>
#include <QString>

namespace bililive::danmaku {

// The dock serializes HTTP sends. Only successful sends can leave a credit for a later push.
class LocalEchoes {
public:
	static constexpr int lifetimeMs = 15000;
	static constexpr int capacity = 128;

	void clear()
	{
		confirmed_.clear();
		pending_.clear();
		received_ = false;
	}

	bool received() const { return received_; }

	// A socket change invalidates old matches, but the HTTP request can still be in flight.
	void setConnected(bool connected)
	{
		connected_ = connected;
		if (!connected) {
			confirmed_.clear();
			awaitPush_ = false;
		}
	}

	void begin(const QString &text, quint64 session)
	{
		selectSession(session);
		received_ = false;
		pending_ = text;
		awaitPush_ = connected_;
	}

	int finish(bool success, qint64 now)
	{
		if (success && awaitPush_ && !pending_.isEmpty()) {
			if (confirmed_.size() >= capacity)
				confirmed_.removeFirst();
			confirmed_.append(Entry{pending_, now + lifetimeMs});
		}
		pending_.clear();
		received_ = false;
		return prune(now);
	}

	bool take(const QString &text, quint64 session, qint64 now)
	{
		selectSession(session);
		prune(now);
		for (qsizetype i = 0; i < confirmed_.size(); ++i) {
			if (confirmed_.at(i).text == text) {
				confirmed_.removeAt(i);
				return true;
			}
		}
		// Display an early server push even if its HTTP acknowledgement gets lost.
		if (pending_.isEmpty() || pending_ != text)
			return false;
		pending_.clear();
		received_ = true;
		return false;
	}

	// Milliseconds until the next expiry, or zero if there is nothing left to expire.
	int prune(qint64 now)
	{
		while (!confirmed_.isEmpty() && confirmed_.first().expires <= now)
			confirmed_.removeFirst();
		return confirmed_.isEmpty() ? 0 : static_cast<int>(confirmed_.first().expires - now);
	}

private:
	void selectSession(quint64 session)
	{
		if (session_ != session) {
			clear();
			session_ = session;
		}
	}

	struct Entry {
		QString text;
		qint64 expires;
	};
	QList<Entry> confirmed_;
	QString pending_;
	quint64 session_ = 0;
	bool received_ = false;
	bool connected_ = false;
	bool awaitPush_ = false;
};

} // namespace bililive::danmaku
