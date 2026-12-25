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

#include <QObject>
#include <QPointer>
#include <QThreadPool>

#include <functional>
#include <utility>

namespace bililive {

// The server can report LIVE/PREPARING while an HTTP request is still outstanding.
// Keep that observation separate from the one operation allowed to change the room.
class BroadcastState {
public:
	enum class Phase { Ready, Loading, Starting, Verifying, SwitchingTarget, Stopping, Exiting };
	enum class Action { None, CancelVerification, Stop, Restart };

	Phase phase() const { return phase_; }
	bool live() const { return live_; }
	bool exiting() const { return phase_ == Phase::Exiting; }
	bool busy() const { return phase_ != Phase::Ready; }
	bool stopPending() const { return stopPending_; }
	bool canStop() const { return live_ && (!busy() || phase_ == Phase::SwitchingTarget); }

	bool load();
	bool start(bool verified);
	bool verify();
	void observe(bool live);
	void switchTarget();
	bool stop(bool streaming);
	Action streamStopped(bool autoStop, bool autoStart);
	void streamStarted();
	// Releases the operation and reports whether an OBS stop arrived in the meantime.
	bool finish();
	void reset();
	// True exactly once when shutdown needs a final stop request.
	bool beginExit(bool autoStop);

private:
	Phase phase_ = Phase::Ready;
	bool live_ = false;
	bool stopPending_ = false;
	bool ownStop_ = false;
};

// Owned by the plugin, not the dock. Worker jobs run in order, never wait for a GUI callback,
// and are drained before the module or libcurl is unloaded. Only the GUI thread reads QPointer.
class BroadcastQueue : public QObject {
public:
	BroadcastQueue();
	~BroadcastQueue() override;

	template<typename Work, typename Done> void run(QObject *receiver, Work work, Done done)
	{
		QPointer<QObject> guard(receiver);
		pool_.start([this, guard, work = std::move(work), done = std::move(done)]() {
			auto result = work();
			QMetaObject::invokeMethod(
				this,
				[guard, done, result = std::move(result)]() {
					if (guard)
						done(result);
				},
				Qt::QueuedConnection);
		});
	}

	void finishOnExit(std::function<void()> work);

private:
	QThreadPool pool_;
};

} // namespace bililive
