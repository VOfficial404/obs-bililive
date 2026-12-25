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

#include "ui/overlay.hpp"

#include <QPaintEvent>
#include <QPixmap>
#include <QSignalSpy>
#include <QTest>

using bililive::DanmakuOverlay;

// Run with QT_QPA_PLATFORM=offscreen and repeat with QT_SCALE_FACTOR=1.5 and 2.
class ObservedOverlay : public DanmakuOverlay {
public:
	QRegion painted;

	void paintEvent(QPaintEvent *event) override
	{
		painted += event->region();
		DanmakuOverlay::paintEvent(event);
	}
};

class OverlayTest : public QObject {
	Q_OBJECT

	static QImage snapshot(DanmakuOverlay &overlay) { return overlay.grab().toImage(); }

private slots:
	void partialUpdateAndClear()
	{
		ObservedOverlay overlay;
		overlay.setLocked(true);
		overlay.setHeader(QStringLiteral("Header"));
		overlay.show();
		QTRY_VERIFY(!overlay.painted.isEmpty());
		const QImage initial = snapshot(overlay);
		overlay.painted = {};
		QSignalSpy frames(&overlay, &DanmakuOverlay::frameRendered);
		QSignalSpy paints(&overlay, &DanmakuOverlay::framePainted);
		overlay.appendLine(QStringLiteral("history"));
		overlay.appendLine(QStringLiteral("one"), 300);
		overlay.appendLine(QStringLiteral("two"), 200);
		QTRY_COMPARE(frames.size(), 1);
		QVERIFY(frames.first().at(0).toLongLong() > 0);
		QCOMPARE(frames.first().at(1).toLongLong(), 200);
		const int area = frames.first().at(2).toInt();
		QVERIFY(area > 0 && area < 1000);
		QTRY_VERIFY(!overlay.painted.isEmpty());
		QVERIFY(overlay.painted.boundingRect().height() < overlay.height());
		const QRegion added = overlay.painted;
		QVERIFY(!paints.isEmpty());
		QCOMPARE(paints.last().at(1).toLongLong(), 200);
		QVERIFY(snapshot(overlay) != initial);
		QCOMPARE(paints.last().at(1).toLongLong(), 0); // repainting history is not a second sample
		overlay.painted = {};
		overlay.clearLines();
		QTRY_COMPARE(frames.size(), 2);
		QTRY_VERIFY(added.subtracted(overlay.painted).isEmpty());
		QCOMPARE(frames.last().at(1).toLongLong(), 0);
		QCOMPARE(snapshot(overlay), initial);
		overlay.clearLines();
		QTest::qWait(80);
		QCOMPARE(frames.size(), 2);
	}

	void scrollAndHiddenHistory()
	{
		DanmakuOverlay overlay;
		overlay.setLocked(true);
		overlay.resize(320, 50);
		overlay.show();
		const QImage empty = snapshot(overlay);
		QSignalSpy frames(&overlay, &DanmakuOverlay::frameRendered);
		overlay.appendLine(QStringLiteral("old wide message"), 100);
		overlay.appendLine(QStringLiteral("new"), 200);
		QTRY_VERIFY(!frames.isEmpty());
		QCOMPARE(frames.last().at(1).toLongLong(), 200);
		const QImage latest = snapshot(overlay);
		QVERIFY(latest != empty);
		overlay.appendLine(QStringLiteral("another wide message"), 300);
		QTRY_VERIFY(snapshot(overlay) != latest);
		overlay.appendLine(QStringLiteral("new"));
		QTRY_COMPARE(snapshot(overlay), latest);
		QCOMPARE(frames.last().at(1).toLongLong(), 0);
		overlay.hide();
		frames.clear();
		overlay.clearLines();
		overlay.appendLine(QStringLiteral("new"), 400);
		QTest::qWait(80);
		QVERIFY(frames.isEmpty());
		overlay.show();
		QTRY_VERIFY(!frames.isEmpty());
		QCOMPARE(frames.last().at(1).toLongLong(), 0);
		QCOMPARE(snapshot(overlay), latest);
		overlay.hide();
		overlay.clearLines();
		overlay.show();
		QCOMPARE(snapshot(overlay), empty);
	}

	void fade()
	{
		DanmakuOverlay overlay;
		overlay.setLocked(true);
		overlay.setFadeSeconds(1);
		overlay.show();
		const QImage empty = snapshot(overlay);
		QSignalSpy frames(&overlay, &DanmakuOverlay::frameRendered);
		overlay.appendLine(QStringLiteral("fade"), 100);
		QTRY_VERIFY(!frames.isEmpty());
		const QImage full = snapshot(overlay);
		QVERIFY(full != empty);
		QTRY_VERIFY(frames.size() > 1);
		const QImage fading = snapshot(overlay);
		QVERIFY(fading != full && fading != empty);
		QCOMPARE(frames.last().at(1).toLongLong(), 0);
		QVERIFY(frames.last().at(2).toInt() < 1000);
		QTRY_COMPARE(snapshot(overlay), empty);
	}

	void scaleWrapAndFixedRows()
	{
		DanmakuOverlay overlay;
		overlay.setLocked(true);
		overlay.resize(360, 400);
		overlay.appendLine(QStringLiteral("wrap this message across several lines"));
		overlay.show();
		const QImage original = snapshot(overlay);
		QCOMPARE(original.size(), overlay.size() * overlay.devicePixelRatioF());
		overlay.setPendingSend(QStringLiteral("sending"));
		QTRY_VERIFY(snapshot(overlay) != original);
		overlay.setPendingSend({});
		QTRY_COMPARE(snapshot(overlay), original);
		overlay.setFontPixelSize(24);
		QTRY_VERIFY(snapshot(overlay) != original);
		QSignalSpy frames(&overlay, &DanmakuOverlay::frameRendered);
		overlay.resize(140, 400);
		QTRY_VERIFY(!frames.isEmpty());
		const QImage narrow = snapshot(overlay);
		QCOMPARE(narrow.size(), overlay.size() * overlay.devicePixelRatioF());
		QVERIFY(narrow.pixelColor(qRound(20 * overlay.devicePixelRatioF()),
					  qRound(60 * overlay.devicePixelRatioF()))
				.alpha() > 0);
		overlay.resize(360, 400);
		overlay.setFontPixelSize(16);
		QTRY_COMPARE(snapshot(overlay), original);
	}
};

QTEST_MAIN(OverlayTest)
#include "test-overlay.moc"
