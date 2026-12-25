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

#include "broadcast.hpp"

namespace bililive {

bool BroadcastState::load()
{
	if (busy())
		return false;
	phase_ = Phase::Loading;
	return true;
}

bool BroadcastState::start(bool verified)
{
	if (live_ || phase_ != (verified ? Phase::Verifying : Phase::Ready))
		return false;
	phase_ = Phase::Starting;
	return true;
}

bool BroadcastState::verify()
{
	if (phase_ != Phase::Starting || stopPending_ || live_)
		return false;
	phase_ = Phase::Verifying;
	return true;
}

void BroadcastState::observe(bool live)
{
	if (exiting())
		return;
	live_ = live;
	if (!live && phase_ == Phase::SwitchingTarget)
		phase_ = Phase::Ready;
}

void BroadcastState::switchTarget()
{
	if (!live_ || phase_ != Phase::Ready)
		return;
	phase_ = Phase::SwitchingTarget;
	ownStop_ = true;
}

bool BroadcastState::stop(bool streaming)
{
	if (!canStop())
		return false;
	phase_ = Phase::Stopping;
	ownStop_ = ownStop_ || streaming;
	return true;
}

BroadcastState::Action BroadcastState::streamStopped(bool autoStop, bool autoStart)
{
	if (exiting())
		return Action::None;
	if (ownStop_) {
		ownStop_ = false;
		if (phase_ == Phase::SwitchingTarget) {
			phase_ = Phase::Ready;
			if (live_ && autoStart)
				return Action::Restart;
		}
		return Action::None;
	}
	if (!autoStop || phase_ == Phase::Stopping)
		return Action::None;
	if (phase_ == Phase::Verifying)
		return Action::CancelVerification;
	if (phase_ == Phase::Starting || (phase_ == Phase::Loading && live_)) {
		stopPending_ = true;
		return Action::None;
	}
	return canStop() ? Action::Stop : Action::None;
}

void BroadcastState::streamStarted()
{
	// OBS may have reconnected while the room request was still in flight.
	stopPending_ = false;
	if (phase_ != Phase::SwitchingTarget && phase_ != Phase::Stopping)
		ownStop_ = false;
}

bool BroadcastState::finish()
{
	if (exiting())
		return false;
	phase_ = Phase::Ready;
	return std::exchange(stopPending_, false) && live_;
}

void BroadcastState::reset()
{
	if (!exiting())
		*this = BroadcastState{};
}

bool BroadcastState::beginExit(bool autoStop)
{
	const bool stop = !exiting() && autoStop && phase_ != Phase::Stopping && (live_ || phase_ == Phase::Starting);
	phase_ = Phase::Exiting;
	stopPending_ = false;
	ownStop_ = false;
	return stop;
}

BroadcastQueue::BroadcastQueue()
{
	pool_.setMaxThreadCount(1);
}

BroadcastQueue::~BroadcastQueue()
{
	pool_.waitForDone();
}

void BroadcastQueue::finishOnExit(std::function<void()> work)
{
	pool_.start(std::move(work));
}

} // namespace bililive
