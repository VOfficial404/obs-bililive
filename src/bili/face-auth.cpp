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

#include "bili/api.hpp"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>

namespace bililive::bili {

namespace {

// The V2 registration response is scoped to the voucher from this account's startLive call.
// Wire format reference: Radekyspec/StartLive, startlive/core/workers/face_auth and sign/captcha_codec.
QJsonObject registrationData(const QString &voucher, const QString &content)
{
	if (content.isEmpty() || content.size() > 64 * 1024)
		return {};
	const auto decode = [](const QByteArray &s) {
		return QByteArray::fromBase64(s, QByteArray::AbortOnBase64DecodingErrors);
	};
	const auto fields = decode(content.toLatin1()).split('|');
	if (fields.size() != 4 || fields[0].isEmpty() || fields[1].isEmpty())
		return {};

	// The low two set bits specify the range of the voucher used for this response.
	bool valid = false;
	const qint64 index = fields[2].toLongLong(&valid);
	if (!valid || index < -2147483648LL || index > 4294967295LL)
		return {};
	const quint32 bits = static_cast<quint32>(index);
	if (!bits || !(bits & (bits - 1)))
		return {};
	const int first = static_cast<int>(qCountTrailingZeroBits(bits));
	const int end = static_cast<int>(qCountTrailingZeroBits(bits & (bits - 1)));
	const QString body = voucher.size() > 8 ? voucher.mid(8) : voucher;
	if (first >= body.size())
		return {};
	const QByteArray prefix = body.mid(first, end - first).toUtf8();
	const QByteArray mask = QCryptographicHash::hash(prefix + fields[0], QCryptographicHash::Sha256).left(16);
	QByteArray json = decode(fields[3]);
	for (qsizetype i = 0; i < json.size(); ++i)
		json[i] = static_cast<char>(json.at(i) ^ mask.at(i % mask.size()));
	return QJsonDocument::fromJson(json).object();
}

// The mobile page and status endpoint take independently wrapped copies of the same registration token.
QByteArray wrapToken(const QByteArray &token)
{
	auto *random = QRandomGenerator::system();
	const char mask = static_cast<char>(random->bounded(256));
	QByteArray salt(8, '\0');
	for (char &byte : salt)
		byte = static_cast<char>(random->bounded(256));
	QByteArray wrapped(1, mask);
	wrapped.reserve(token.size() + 9);
	for (qsizetype i = 0; i < token.size(); ++i)
		wrapped += static_cast<char>(token.at(i) ^ mask ^ salt.at(i % salt.size()));
	return (wrapped + salt).toBase64();
}

FaceAuthChallenge realNameChallenge(const QJsonObject &data)
{
	const QByteArray token = data.value(QLatin1String("token")).toString().toUtf8();
	if (data.value(QLatin1String("type")).toString() != QLatin1String("realname") || token.isEmpty() ||
	    token.size() > 1024 || token.contains('\0'))
		return {};
	// The app decodes the link once before handing it to the H5 page.
	const QByteArray arg = wrapToken(token).toPercentEncoding("/").toPercentEncoding("/");
	return {kFaceAuthV2Required,
		QStringLiteral("https://www.bilibili.com/h5/risk-control/realname?t=") + QString::fromLatin1(arg),
		QString::fromLatin1(wrapToken(token))};
}

} // namespace

FaceAuthChallenge BiliApi::beginFaceAuth(const StartLiveResult &start) const
{
	if (!start.needsVerification())
		return {};
	const Credentials session = credentials();
	const QJsonObject data = start.result.object();
	const int code = start.result.code;
	const QJsonValue risk = data.value(QLatin1String("risk_extra"));
	if (code == kFaceAuthV2Required && risk.toObject().contains(QLatin1String("v_voucher"))) {
		const QString voucher = risk.toObject().value(QLatin1String("v_voucher")).toString();
		if (voucher.isEmpty() || voucher.size() > 4096 || !session.loggedIn())
			return {};
		HttpRequest request = webRequest("https://api.bilibili.com/x/gaia-vgate/v2/register", session);
		request.post = true;
		request.redirects = RedirectPolicy::None;
		request.body = encodeForm({{QStringLiteral("v_voucher"), voucher},
					   {QStringLiteral("dm_track"), QStringLiteral("[]")},
					   {QStringLiteral("csrf"), session.biliJct}});
		const ApiResult result = perform(request);
		if (!result.ok())
			return {result.code, {}, {}};
		const QString content = result.object().value(QLatin1String("content")).toString();
		return realNameChallenge(registrationData(voucher, content));
	}

	QString url = data.value(QLatin1String("qr")).toString();
	if (url.isEmpty() && code == kFaceAuthV2Required && risk.isUndefined() && session.loggedIn()) {
		// Some room-level checks return only 60043, without a per-start voucher.
		const qint64 uid = session.uid.toLongLong();
		if (uid > 0)
			url = QStringLiteral("https://www.bilibili.com/blackboard/live/face-auth-middle.html?"
					     "source_event=400&mid=%1")
				      .arg(uid);
	}
	if (!isBilibiliQrUrl(url))
		return {};
	return {code, url, {}};
}

FaceAuthState BiliApi::faceAuthStatus(qint64 roomId, const FaceAuthChallenge &challenge)
{
	const Credentials session = credentials();
	if (!session.loggedIn())
		return FaceAuthState::LoginExpired;
	if (roomId <= 0 || challenge.url.isEmpty() ||
	    (challenge.code != kFaceAuthRequired && challenge.code != kFaceAuthV2Required))
		return FaceAuthState::Failed;

	const bool realName = !challenge.pollToken.isEmpty();
	HttpRequest request;
	if (realName) {
		request = webRequest("https://api.bilibili.com/x/gaia-vgate/v2/validatePreCheck", session);
		// Unlike registration, pre-check expects a JSON object. The native Qt dialog has no WebGL
		// canvas. Do not collect input events or send a made-up browser fingerprint.
		const QJsonObject track{{QStringLiteral("dm_img_list"), QJsonArray()},
					{QStringLiteral("dm_img_str"), QString()},
					{QStringLiteral("dm_cover_img_str"), QString()},
					{QStringLiteral("dm_img_inter"),
					 QStringLiteral(R"({"ds":[],"wh":[],"of":[]})")}};
		const QString metadata = QString::fromUtf8(QJsonDocument(track).toJson(QJsonDocument::Compact));
		request.body = encodeForm({{QStringLiteral("token"), challenge.pollToken},
					   {QStringLiteral("dm_track"), metadata},
					   {QStringLiteral("csrf"), session.biliJct}});
	} else {
		request = livehimeRequest("https://api.live.bilibili.com/xlive/app-blink/v1/preLive/"
					  "IsUserIdentifiedByFaceAuth",
					  livehimeVersion(), session);
		request.body = encodeForm({{QStringLiteral("room_id"), QString::number(roomId)},
					   {QStringLiteral("face_auth_code"), QString::number(challenge.code)},
					   {QStringLiteral("csrf_token"), session.biliJct},
					   {QStringLiteral("csrf"), session.biliJct},
					   {QStringLiteral("visit_id"), QString()}});
	}
	request.post = true;
	request.redirects = RedirectPolicy::None;
	const ApiResult result = perform(request);
	if (result.code == kNetworkError)
		return FaceAuthState::NetworkError;
	if (result.code == kNotLoggedIn)
		return FaceAuthState::LoginExpired;
	if (!result.ok())
		return FaceAuthState::Failed;

	if (realName) {
		const int status = result.object().value(QLatin1String("status")).toInt(-1);
		if (status == 1)
			return FaceAuthState::Verified;
		if (status >= 2)
			return FaceAuthState::Expired;
		return status == 0 ? FaceAuthState::Waiting : FaceAuthState::Failed;
	}
	const QJsonValue identified = result.object().value(QLatin1String("is_identified"));
	if (!identified.isBool())
		return FaceAuthState::Failed;
	return identified.toBool() ? FaceAuthState::Verified : FaceAuthState::Waiting;
}

} // namespace bililive::bili
