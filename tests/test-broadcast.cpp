// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#include "bili/api.hpp"
#include "broadcast.hpp"

#include <QSemaphore>
#include <QTest>

#include <atomic>

using bililive::BroadcastQueue;
using bililive::BroadcastState;
using Action = BroadcastState::Action;
using Phase = BroadcastState::Phase;

class BroadcastTest : public QObject {
	Q_OBJECT

private slots:
	void verificationAndDuplicateClicks()
	{
		BroadcastState state;
		QVERIFY(!state.start(true));
		QVERIFY(state.start(false));
		QVERIFY(!state.start(false));
		QVERIFY(!state.load());
		QVERIFY(state.verify());
		QCOMPARE(state.streamStopped(true, true), Action::CancelVerification);
		QVERIFY(!state.finish());
		QVERIFY(!state.start(true)); // late approval after cancellation
		QVERIFY(state.start(false));
		QVERIFY(state.verify());
		QVERIFY(state.start(true));
		QVERIFY(!state.start(true));
		state.observe(true);
		QVERIFY(!state.finish());
		QVERIFY(!state.start(false));
		QVERIFY(state.canStop());
	}

	void deferredStop()
	{
		BroadcastState state;
		QVERIFY(state.start(false));
		QCOMPARE(state.streamStopped(true, true), Action::None);
		QVERIFY(state.stopPending());
		QVERIFY(!state.verify());
		state.observe(true);
		QVERIFY(state.finish());
		QVERIFY(!state.finish());
		QVERIFY(state.load());
		QCOMPARE(state.streamStopped(true, false), Action::None);
		QVERIFY(state.finish());
		QVERIFY(state.stop(false));
		QVERIFY(!state.stop(false));
		QCOMPARE(state.streamStopped(true, true), Action::None);
		QVERIFY(!state.finish()); // failed stop leaves the broadcast available for retry
		QVERIFY(state.canStop());
	}

	void reconnectDuringStart()
	{
		BroadcastState state;
		QVERIFY(state.start(false));
		QCOMPARE(state.streamStopped(true, true), Action::None);
		QVERIFY(state.stopPending());
		state.streamStarted();
		QVERIFY(!state.stopPending());
		state.observe(true);
		QVERIFY(!state.finish());
		state.switchTarget();
		state.streamStarted(); // late STARTED must not swallow the expected STOPPED
		QCOMPARE(state.streamStopped(true, true), Action::Restart);
		QCOMPARE(state.phase(), Phase::Ready);
	}

	void switchingTarget()
	{
		BroadcastState state;
		state.observe(true);
		state.switchTarget();
		QVERIFY(!state.load());
		QCOMPARE(state.streamStopped(true, true), Action::Restart);
		state.streamStarted();
		QCOMPARE(state.streamStopped(false, true), Action::None);
		QCOMPARE(state.streamStopped(true, true), Action::Stop);
		state.switchTarget();
		QCOMPARE(state.streamStopped(true, false), Action::None);
		state.switchTarget();
		QVERIFY(state.stop(true)); // manually ended while OBS was switching targets
		QCOMPARE(state.streamStopped(true, true), Action::None);
		state.observe(false);
		QVERIFY(!state.finish());
		QVERIFY(!state.live());
	}

	void exitIsTerminal()
	{
		BroadcastState state;
		QVERIFY(state.start(false));
		QVERIFY(state.beginExit(true));
		QVERIFY(!state.beginExit(true));
		QVERIFY(!state.finish());
		state.reset();
		state.observe(true);
		QVERIFY(!state.start(false));
		QVERIFY(!state.stop(true));
		QCOMPARE(state.phase(), Phase::Exiting);
		QCOMPARE(state.streamStopped(true, true), Action::None);
	}

	void noExtraExitStop()
	{
		BroadcastState manual, verifying, stopping, switched;
		manual.observe(true);
		QVERIFY(!manual.beginExit(false));
		QVERIFY(verifying.start(false));
		QVERIFY(verifying.verify());
		QVERIFY(!verifying.beginExit(true));
		stopping.observe(true);
		QVERIFY(stopping.stop(true));
		QVERIFY(!stopping.beginExit(true));
		switched.observe(true);
		switched.switchTarget();
		QVERIFY(switched.beginExit(true));
		QCOMPARE(switched.streamStopped(true, true), Action::None);
	}

	void shutdownQueueIsOrderedAndSurvivesReceiver()
	{
		QSemaphore started, release, stopped;
		std::atomic<int> order{0};
		bool delivered = false;
		BroadcastQueue queue;
		{
			QObject receiver;
			queue.run(
				&receiver,
				[&]() {
					started.release();
					if (release.tryAcquire(1, 5000))
						order = 1;
					return 1;
				},
				[&](int) { delivered = true; });
			QVERIFY(started.tryAcquire(1, 2000));
			queue.finishOnExit([&]() {
				order = order == 1 ? 2 : -1;
				stopped.release();
			});
			QVERIFY(!stopped.tryAcquire());
		}
		release.release();
		QVERIFY(stopped.tryAcquire(1, 2000));
		QCOMPARE(order.load(), 2);
		QCoreApplication::processEvents();
		QVERIFY(!delivered);
	}

	void stopWithoutVersionRoundTrip()
	{
		QList<bililive::bili::HttpRequest> requests;
		bililive::bili::BiliApi api([&](const auto &request) {
			requests.append(request);
			return bililive::bili::HttpResponse{200, "{\"code\":0}", {}, {}};
		});
		QVERIFY(api.stopLive(42).ok());
		QCOMPARE(requests.size(), 1);
		QVERIFY(requests.first().url.endsWith("/Room/stopLive"));
		QVERIFY(requests.first().finishOnExit);
		QVERIFY(requests.first().body.contains("room_id=42"));
	}
};

QTEST_GUILESS_MAIN(BroadcastTest)
#include "test-broadcast.moc"
