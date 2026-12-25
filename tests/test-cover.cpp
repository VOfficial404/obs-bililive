// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#include "async.hpp"
#include "ui/cover-image.hpp"

#include <QBuffer>
#include <QImageReader>
#include <QTemporaryFile>
#include <QTest>
#include <QThread>

using namespace bililive;

namespace {
constexpr QSize kButton(112, 63);

class FailedOutput : public QIODevice {
	qint64 readData(char *, qint64) override { return -1; }
	qint64 writeData(const char *, qint64) override { return -1; }
};
} // namespace

class CoverTest : public QObject {
	Q_OBJECT

private slots:
	void upload()
	{
		QTemporaryFile file;
		QVERIFY(file.open());
		QImage source(2560, 1440, QImage::Format_ARGB32);
		source.fill(Qt::green);
		QVERIFY(source.save(&file, "PNG"));
		file.close();
		bool done = false;
		QObject receiver;
		AsyncRunner runner(&receiver);
		runner.run(
			[path = file.fileName(), owner = receiver.thread()]() {
				if (QThread::currentThread() == owner)
					return QImage();
				const auto result = cover::prepareUpload(path, 1920, kButton);
				if (result.thumbnail.size() != kButton ||
				    QImage::fromData(result.jpeg, "JPEG").size() != QSize(1920, 1080))
					return QImage();
				return cover::decodeThumbnail(result.jpeg, kButton);
			},
			[&](const QImage &image) {
				done = true;
				QCOMPARE(QThread::currentThread(), receiver.thread());
				QCOMPARE(image.size(), kButton);
			});
		QTRY_VERIFY(done);
	}

	void orientation()
	{
		QImage source(80, 40, QImage::Format_RGB32);
		source.fill(Qt::blue);
		QByteArray jpeg;
		QBuffer buffer(&jpeg);
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		QVERIFY(cover::writeJpeg(source, buffer));
		buffer.close();
		// APP1 Exif with one little-endian IFD entry, orientation 6 (90 degrees clockwise).
		jpeg.insert(2, QByteArray::fromHex(
				       "ffe1002245786966000049492a0008000000010012010300010000000600000000000000"));
		QTemporaryFile file;
		QVERIFY(file.open());
		QCOMPARE(file.write(jpeg), qint64(jpeg.size()));
		file.close();
		const auto result = cover::prepareUpload(file.fileName(), 20, kButton);
		QCOMPARE(QImage::fromData(result.jpeg).size(), QSize(20, 40));
	}

	void centerCrop()
	{
		QImage source(300, 63, QImage::Format_RGB32);
		source.fill(Qt::red);
		for (int y = 0; y < source.height(); ++y)
			for (int x = 94; x < 206; ++x)
				source.setPixelColor(x, y, Qt::green);
		QBuffer buffer;
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		QVERIFY(source.save(&buffer, "PNG"));
		const auto image = cover::decodeThumbnail(buffer.data(), kButton);
		QCOMPARE(image.size(), kButton);
		QCOMPARE(image.pixelColor(0, 0), QColor(Qt::green));
		QCOMPARE(image.pixelColor(111, 62), QColor(Qt::green));
	}

	void invalidInput()
	{
		QVERIFY(cover::decodeThumbnail({}, kButton).isNull());
		QVERIFY(cover::decodeThumbnail("broken", kButton).isNull());
		QTemporaryFile file;
		QVERIFY(file.open());
		QVERIFY(file.write("broken") == 6);
		file.close();
		const auto result = cover::prepareUpload(file.fileName(), 1920, kButton);
		QVERIFY(result.jpeg.isEmpty());
		QVERIFY(result.thumbnail.isNull());
	}

	void oversized()
	{
		const int limit = QImageReader::allocationLimit();
		QImage source(16385, 8, QImage::Format_RGB32);
		source.fill(Qt::blue);
		QBuffer buffer;
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		QVERIFY(source.save(&buffer, "PNG"));
		QVERIFY(cover::decodeThumbnail(buffer.data(), kButton).isNull());
		QCOMPARE(QImageReader::allocationLimit(), limit);
	}

	void writeFailure()
	{
		QImage image(32, 32, QImage::Format_RGB32);
		image.fill(Qt::blue);
		FailedOutput output;
		QVERIFY(!cover::writeJpeg(image, output));
		QVERIFY(output.open(QIODevice::WriteOnly));
		QVERIFY(!cover::writeJpeg(image, output));
	}
};

QTEST_GUILESS_MAIN(CoverTest)
#include "test-cover.moc"
