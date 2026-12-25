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

#include "danmaku/local-echo.hpp"

#include <QTest>

using bililive::danmaku::LocalEchoes;

class EchoTest : public QObject {
	Q_OBJECT

	LocalEchoes echoes;
	const QString text = QStringLiteral("666");

private slots:
	void init()
	{
		echoes.clear();
		echoes.setConnected(true);
	}

	void earlyPush()
	{
		echoes.begin(text, 1);
		QVERIFY(!echoes.take(QStringLiteral("other"), 1, 10));
		QVERIFY(!echoes.take(text, 1, 20));
		QVERIFY(echoes.received());
		QCOMPARE(echoes.finish(true, 30), 0);
		QVERIFY(!echoes.received());
		QVERIFY(!echoes.take(text, 1, 40));
	}

	void repeatedText()
	{
		echoes.begin(text, 1);
		echoes.finish(true, 0);
		echoes.begin(text, 1);
		QVERIFY(echoes.take(text, 1, 10));
		echoes.finish(true, 20);
		QVERIFY(echoes.take(text, 1, 30));
		QVERIFY(!echoes.take(text, 1, 40));
	}

	void failedRetry()
	{
		echoes.begin(text, 1);
		echoes.finish(true, 0);
		echoes.begin(text, 1);
		echoes.finish(false, 10);
		QVERIFY(echoes.take(text, 1, 20));
		QVERIFY(!echoes.take(text, 1, 30));
		echoes.begin(text, 1);
		QVERIFY(!echoes.take(text, 1, 40));
		QVERIFY(echoes.received());
		QCOMPARE(echoes.finish(false, 50), 0);
		QVERIFY(!echoes.received());
		QVERIFY(!echoes.take(text, 1, 60));
	}

	void noPush()
	{
		for (int i = 0; i < 256; ++i) {
			echoes.begin(QString::number(i), 1);
			echoes.finish(true, i);
		}
		QVERIFY(!echoes.take(QStringLiteral("127"), 1, 256));
		QVERIFY(echoes.take(QStringLiteral("128"), 1, 256));
		QCOMPARE(echoes.prune(15128), 1);
		QVERIFY(!echoes.take(QStringLiteral("129"), 1, 15129));
		QCOMPARE(echoes.prune(15255), 0);
	}

	void disconnect()
	{
		echoes.begin(text, 1);
		echoes.finish(true, 0);
		echoes.begin(text, 1);
		echoes.setConnected(false);
		echoes.setConnected(true);
		QCOMPARE(echoes.finish(true, 10), 0);
		QVERIFY(!echoes.take(text, 1, 20));
		echoes.setConnected(false);
		echoes.begin(text, 1);
		QCOMPARE(echoes.finish(true, 30), 0);
	}

	void reset()
	{
		echoes.begin(text, 1);
		echoes.finish(true, 0);
		echoes.begin(text, 1);
		QVERIFY(!echoes.take(text, 2, 10));
		echoes.begin(text, 2);
		echoes.clear();
		QVERIFY(!echoes.take(text, 2, 20));
	}
};

QTEST_APPLESS_MAIN(EchoTest)
#include "test-echo.moc"
