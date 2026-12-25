// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#include "danmaku/events.hpp"
#include "danmaku/stats.hpp"

#include <QTest>

using namespace bililive::danmaku;

class StatsTest : public QObject {
	Q_OBJECT

private slots:
	void timestamps();
	void clockSkew();
	void distribution();
	void resetAndIdle();
	void boundedBurst();
	void paint();
};

void StatsTest::timestamps()
{
	const auto chat = parseCommand(R"({"cmd":"DANMU_MSG","info":[[0,1,2,3,1800000000012],"test",[12,"Bob"]]})");
	QVERIFY(chat.has_value());
	QCOMPARE(chat->serverMs, 1800000000012LL);
	const auto missing = parseCommand(R"({"cmd":"DANMU_MSG","info":[[],"test",[12,"Bob"]]})");
	QVERIFY(missing.has_value());
	QCOMPARE(missing->serverMs, 0);
	ChatStats stats;
	stats.received({1000, 1800000000212LL}, chat->serverMs, 1501000);
	QCOMPARE(stats.summary(ChatStats::Upstream, 1501000).median, 200.0);
	QCOMPARE(stats.summary(ChatStats::Dispatch, 1501000).median, 1.5);
}

void StatsTest::clockSkew()
{
	ChatStats stats;
	const Receipt receipt{1000, 1800000000000LL};
	stats.received(receipt, 0, 2000);
	stats.received(receipt, 1800000000LL, 2000);
	stats.received(receipt, receipt.unixMs + 1, 2000);
	stats.received(receipt, receipt.unixMs - 60001, 2000);
	stats.received(receipt, receipt.unixMs, 999);
	QCOMPARE(stats.summary(ChatStats::Upstream, 2000).samples, 0);
	QCOMPARE(stats.messages(), 4ULL);
	QCOMPARE(stats.summary(ChatStats::Dispatch, 2000).samples, 4);
}

void StatsTest::distribution()
{
	ChatStats stats;
	for (int i = 1; i <= 100; ++i)
		stats.interval(ChatStats::Panel, (101 - i) * 1000000LL, 101000000);
	const auto summary = stats.summary(ChatStats::Panel, 102000000);
	QCOMPARE(summary.samples, 100);
	QCOMPARE(summary.median, 50.5);
	QCOMPARE(summary.p95, 95.0);
}

void StatsTest::resetAndIdle()
{
	ChatStats stats;
	stats.received({1000, 0}, 0, 2000);
	QCOMPARE(stats.summary(ChatStats::Dispatch, 1999 + ChatStats::kWindow).samples, 1);
	QCOMPARE(stats.summary(ChatStats::Dispatch, 2000 + ChatStats::kWindow).samples, 0);
	stats.reset(3000);
	stats.received({2999, 0}, 0, 4000);
	stats.interval(ChatStats::Overlay, 2999, 4000);
	stats.interval(ChatStats::Overlay, 0, 4000);
	QCOMPARE(stats.messages(), 0ULL);
	QCOMPARE(stats.summary(ChatStats::Overlay, 4000).samples, 0);
}

void StatsTest::boundedBurst()
{
	ChatStats stats;
	for (int i = 1; i <= 50000; ++i)
		stats.received({i, 0}, 0, i + 10);
	QCOMPARE(stats.messages(), 50000ULL);
	QCOMPARE(stats.summary(ChatStats::Dispatch, 50010).samples, ChatStats::kLimit);
}

void StatsTest::paint()
{
	ChatStats stats;
	stats.prepared(2500000, 25, 3000000);
	stats.prepared(2500000, 1001, 3000000);
	stats.interval(ChatStats::Paint, 3000000, 3500000);
	stats.interval(ChatStats::Overlay, 2000000, 3500000);
	QCOMPARE(stats.summary(ChatStats::Dirty, 4000000).samples, 1);
	QCOMPARE(stats.summary(ChatStats::Dirty, 4000000).median, 2.5);
	QCOMPARE(stats.summary(ChatStats::Prepare, 4000000).median, 2.5);
	QCOMPARE(stats.summary(ChatStats::Paint, 4000000).median, 0.5);
	QCOMPARE(stats.summary(ChatStats::Overlay, 4000000).median, 1.5);
}

QTEST_APPLESS_MAIN(StatsTest)
#include "test-stats.moc"
