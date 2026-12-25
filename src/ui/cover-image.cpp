// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#include "ui/cover-image.hpp"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>

namespace bililive::cover {
namespace {

// Some handlers decode at full resolution even with setScaledSize. Bound the source too,
// without changing Qt's process-wide allocation limit in the OBS host.
constexpr qint64 kMaxBytes = 32 * 1024 * 1024;
constexpr int kMaxSide = 16384;
constexpr int kMaxHeight = 4096;

QImage readImage(QIODevice &source, int maxWidth, int maxHeight)
{
	if (source.size() <= 0 || source.size() > kMaxBytes || maxWidth <= 0 || maxHeight <= 0)
		return {};
	QImageReader reader(&source);
	reader.setDecideFormatFromContent(true);
	reader.setAutoTransform(true);
	if (!reader.canRead())
		return {};
	const QByteArray format = reader.format();
	const bool jpeg = format == "jpeg" || format == "jpg";
	if (!jpeg && format != "png" && format != "bmp" && format != "webp")
		return {};
	const QSize raw = reader.size();
	const qint64 maxPixels = (jpeg ? 32LL : 16LL) * 1024 * 1024;
	if (raw.isEmpty() || raw.width() > kMaxSide || raw.height() > kMaxSide ||
	    qint64(raw.width()) * raw.height() > maxPixels)
		return {};

	// The handler scales before Qt applies EXIF rotation.
	QSize bounds(maxWidth, maxHeight);
	if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
		bounds.transpose();
	if (raw.width() > bounds.width() || raw.height() > bounds.height()) {
		const QSize scaled = raw.scaled(bounds, Qt::KeepAspectRatio);
		if (scaled.isEmpty())
			return {};
		reader.setScaledSize(scaled);
	}
	QImage image = reader.read();
	if (image.width() > maxWidth || image.height() > maxHeight)
		image = image.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	return image;
}

QImage thumbnail(const QImage &image, QSize size)
{
	if (image.isNull() || size.isEmpty())
		return {};
	// Crop first so a panoramic image cannot produce an enormous intermediate bitmap.
	QSize crop = size.scaled(image.size(), Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
	return image
		.copy((image.width() - crop.width()) / 2, (image.height() - crop.height()) / 2, crop.width(),
		      crop.height())
		.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

} // namespace

QImage decodeThumbnail(const QByteArray &data, QSize size)
{
	QBuffer buffer;
	buffer.setData(data);
	if (!buffer.open(QIODevice::ReadOnly))
		return {};
	return thumbnail(readImage(buffer, 320, 320), size);
}

bool writeJpeg(const QImage &image, QIODevice &output)
{
	if (image.isNull() || !output.isWritable())
		return false;
	const qint64 start = output.pos();
	QImageWriter writer(&output, "jpeg");
	writer.setQuality(90);
	return writer.write(image.convertToFormat(QImage::Format_RGB888)) &&
	       (output.isSequential() || output.pos() > start);
}

Upload prepareUpload(const QString &path, int maxWidth, QSize thumbnailSize)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return {};
	const QImage image = readImage(file, maxWidth, kMaxHeight);
	Upload result;
	result.thumbnail = thumbnail(image, thumbnailSize);
	QBuffer buffer(&result.jpeg);
	if (result.thumbnail.isNull() || !buffer.open(QIODevice::WriteOnly) || !writeJpeg(image, buffer) ||
	    result.jpeg.isEmpty())
		return {};
	return result;
}

} // namespace bililive::cover
