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

#include "ui/qr-dialog.hpp"

#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

using bililive::QrDialog;

class QrDialogTest : public QObject {
	Q_OBJECT

	const QString url = QStringLiteral("https://live.bilibili.com/demo");

private slots:
	void cancelIgnoresLateSuccess()
	{
		QrDialog dialog(QStringLiteral("Verify"), QStringLiteral("Scan"), QStringLiteral("Cancel"));
		dialog.setAttribute(Qt::WA_DeleteOnClose, false);
		QSignalSpy accepted(&dialog, &QDialog::accepted);
		QSignalSpy finished(&dialog, &QDialog::finished);
		dialog.show();
		dialog.setContent(url);
		QVERIFY(dialog.active());
		QLabel *image = nullptr;
		for (auto *label : dialog.findChildren<QLabel *>()) {
			if (!label->pixmap().isNull())
				image = label;
		}
		QVERIFY(image);
		const QImage qr = image->pixmap().toImage();
		QCOMPARE(qr.width(), qr.height());
		QCOMPARE(qr.pixelColor(0, 0), QColor(Qt::white));
		QVERIFY(qr.width() >= 200);
		auto *cancel = dialog.findChild<QPushButton *>();
		QVERIFY(cancel);
		cancel->click();
		QVERIFY(!dialog.active());
		dialog.setContent(url);
		dialog.accept();
		QVERIFY(image->pixmap().isNull());
		QCOMPARE(accepted.count(), 0);
		QCOMPARE(finished.count(), 1);
		QCOMPARE(dialog.result(), int(QDialog::Rejected));
	}

	void timeoutDuringRegistration()
	{
		QrDialog dialog({}, {}, {}, nullptr, 30);
		dialog.setAttribute(Qt::WA_DeleteOnClose, false);
		QSignalSpy finished(&dialog, &QDialog::finished);
		QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
		dialog.setContent(url);
		dialog.accept();
		QCOMPARE(dialog.result(), int(QrDialog::Expired));
		QVERIFY(!dialog.active());
	}

	void networkFailureBudgetResets()
	{
		QrDialog dialog({}, {}, {});
		dialog.setAttribute(Qt::WA_DeleteOnClose, false);
		dialog.pollAgain({}, true);
		dialog.pollAgain({}, true);
		dialog.pollAgain({});
		dialog.pollAgain({}, true);
		dialog.pollAgain({}, true);
		QVERIFY(dialog.active());
		dialog.pollAgain({}, true);
		QVERIFY(!dialog.active());
		QCOMPARE(dialog.result(), int(QrDialog::ConnectionLost));
	}

	void unrenderableQrStopsImmediately()
	{
		QrDialog dialog({}, {}, {});
		dialog.setAttribute(Qt::WA_DeleteOnClose, false);
		dialog.setContent(QString(4096, QLatin1Char('x')));
		QVERIFY(!dialog.active());
		QCOMPARE(dialog.result(), int(QrDialog::TooLong));
	}

	void pollDoesNotOverlapAndSuccessIsFinal()
	{
		QrDialog dialog({}, {}, {});
		dialog.setAttribute(Qt::WA_DeleteOnClose, false);
		QSignalSpy poll(&dialog, &QrDialog::pollRequested);
		QSignalSpy accepted(&dialog, &QDialog::accepted);
		dialog.setContent(url);
		QTRY_COMPARE_WITH_TIMEOUT(poll.count(), 1, 4000);
		// No reply has scheduled a second poll.
		QTest::qWait(1800);
		QCOMPARE(poll.count(), 1);
		dialog.accept();
		dialog.accept();
		dialog.pollAgain({});
		QCOMPARE(accepted.count(), 1);
		QVERIFY(!dialog.active());
	}
};

QTEST_MAIN(QrDialogTest)
#include "test-qr-dialog.moc"
