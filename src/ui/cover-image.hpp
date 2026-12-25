// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#pragma once

#include <QByteArray>
#include <QImage>
#include <QIODevice>
#include <QString>

namespace bililive::cover {

struct Upload {
	QByteArray jpeg;
	QImage thumbnail;
};

// Worker-only. Failure returns empty data. Thumbnails are already cropped to the button size.
QImage decodeThumbnail(const QByteArray &data, QSize size);
Upload prepareUpload(const QString &path, int maxWidth, QSize thumbnailSize);
bool writeJpeg(const QImage &image, QIODevice &output);

} // namespace bililive::cover
