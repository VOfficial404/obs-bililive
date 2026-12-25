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

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>

#include <atomic>

using namespace bililive::bili;

class FaceAuthTest : public QObject {
	Q_OBJECT

private slots:
	void directQr();
	void legacyMiddlePage();
	void realName();
	void rejectedChallenges();
	void registrationErrors();
	void pollStates();
	void qrUrls();
	void credentialsStayOutOfLogs();
};

namespace {

constexpr qint64 room = 9000000007LL;
const QByteArray directUrl = "https://api.live.bilibili.com/xlive/app-blink/v1/preLive/IsUserIdentifiedByFaceAuth";
const QByteArray registerUrl = "https://api.bilibili.com/x/gaia-vgate/v2/register";
const QByteArray checkUrl = "https://api.bilibili.com/x/gaia-vgate/v2/validatePreCheck";
const QByteArray refused = R"({"code":60043,"data":{"risk_extra":{"v_voucher":"offline-abc"}}})";
// Synthetic StartLive captcha_codec compatibility vector for offline-abc, type realname, token fake.
const QByteArray registered =
	R"({"code":0,"data":{"content":"YmN8ZGVtb3wzfHdWcGl4djlrN2RCak15Vy9NY0JEVHQ5YU9wMzdicVNQTDJONi9EdlBTVWFZQlE9PQ=="}})";

struct OfflineApi {
	QList<HttpRequest> calls;
	HttpResponse start{200, refused, {}, {}};
	HttpResponse registration{200, registered, {}, {}};
	HttpResponse poll{200, R"({"code":0,"data":{"status":1}})", {}, {}};
	BiliApi api{[this](const HttpRequest &request) -> HttpResponse {
		if (request.url.startsWith("https://api.live.bilibili.com/xlive/app-blink/v1/liveVersionInfo/"
					   "getHomePageLiveVersion?"))
			return {200, R"({"code":0,"data":{"curr_version":"1.0","build":1}})", {}, {}};
		calls.append(request);
		if (request.url == "https://api.live.bilibili.com/room/v1/Room/startLive")
			return start;
		if (request.url == registerUrl)
			return registration;
		if (request.url == directUrl || request.url == checkUrl)
			return poll;
		return {404, {}, {}, {}};
	}};

	OfflineApi()
	{
		api.setCredentials(
			{QStringLiteral("demo-session"), QStringLiteral("demo-csrf"), QStringLiteral("8000000003"), {}});
	}

	FaceAuthChallenge begin() { return api.beginFaceAuth(api.startLive(room, 7)); }
};

bool hasField(const HttpRequest &request, const QString &key, const QString &value)
{
	const QUrlQuery form(QString::fromLatin1(request.body));
	return form.allQueryItemValues(key, QUrl::FullyDecoded) == QStringList{value};
}

// Fail on any Qt logging during credential handling without replaying the message in test output.
std::atomic_bool logged{false};
struct LogGuard {
	QtMessageHandler previous =
		qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) { logged = true; });
	~LogGuard() { qInstallMessageHandler(previous); }
};

} // namespace

void FaceAuthTest::directQr()
{
	for (int code : {60024, 60043}) {
		OfflineApi mock;
		mock.start.body = "{\"code\":" + QByteArray::number(code) +
				  R"(,"data":{"qr":"https://live.bilibili.com/demo?id=offline"}})";
		mock.poll.body = R"({"code":0,"data":{"is_identified":true}})";
		const auto challenge = mock.begin();
		QCOMPARE(challenge.code, code);
		QVERIFY(challenge.url == QStringLiteral("https://live.bilibili.com/demo?id=offline"));
		QVERIFY(challenge.pollToken.isEmpty());
		QCOMPARE(mock.api.faceAuthStatus(room, challenge), FaceAuthState::Verified);
		QCOMPARE(mock.calls.size(), 2);
		const auto &request = mock.calls.last();
		QVERIFY(request.url == directUrl);
		QVERIFY(request.post && request.redirects == RedirectPolicy::None);
		QVERIFY(hasField(request, QStringLiteral("room_id"), QStringLiteral("9000000007")));
		QVERIFY(hasField(request, QStringLiteral("face_auth_code"), QString::number(code)));
		QVERIFY(hasField(request, QStringLiteral("csrf_token"), QStringLiteral("demo-csrf")));
	}
}

void FaceAuthTest::legacyMiddlePage()
{
	OfflineApi mock;
	mock.start.body = R"({"code":60043})";
	const auto start = mock.api.startLive(room, 7);
	const auto challenge = mock.api.beginFaceAuth(start);
	QCOMPARE(challenge.code, 60043);
	QVERIFY(challenge.url == QStringLiteral("https://www.bilibili.com/blackboard/live/face-auth-middle.html?"
						"source_event=400&mid=8000000003"));
	QVERIFY(challenge.pollToken.isEmpty());
	auto session = mock.api.credentials();
	for (const char *uid : {"", "0", "-1", "12&mid=3", "9223372036854775808"}) {
		session.uid = QString::fromLatin1(uid);
		mock.api.setCredentials(session);
		QVERIFY(mock.api.beginFaceAuth(start).url.isEmpty());
	}
	QCOMPARE(mock.calls.size(), 1);
}

void FaceAuthTest::realName()
{
	OfflineApi mock;
	const auto challenge = mock.begin();
	QCOMPARE(challenge.code, 60043);
	QVERIFY(isBilibiliQrUrl(challenge.url));
	const QString prefix = QStringLiteral("https://www.bilibili.com/h5/risk-control/realname?t=");
	QVERIFY(challenge.url.startsWith(prefix));
	const auto arg = challenge.url.mid(prefix.size()).toLatin1();
	QVERIFY(arg.endsWith("%253D%253D"));
	const auto mobile = QByteArray::fromPercentEncoding(QByteArray::fromPercentEncoding(arg));
	const auto token = challenge.pollToken.toLatin1();
	QVERIFY(mobile != token);
	for (const auto &wrapped : {mobile, token}) {
		const auto bytes = QByteArray::fromBase64(wrapped, QByteArray::AbortOnBase64DecodingErrors);
		QVERIFY(bytes.size() == 13 && bytes.toBase64() == wrapped);
	}
	QCOMPARE(mock.api.faceAuthStatus(room, challenge), FaceAuthState::Verified);
	QCOMPARE(mock.calls.size(), 3);
	const auto &reg = mock.calls.at(1);
	const auto &check = mock.calls.at(2);
	QVERIFY(reg.url == registerUrl && check.url == checkUrl);
	for (const auto *request : {&reg, &check}) {
		QVERIFY(request->post && request->redirects == RedirectPolicy::None);
		QVERIFY(request->cookie.contains("SESSDATA=demo-session"));
		QVERIFY(hasField(*request, QStringLiteral("csrf"), QStringLiteral("demo-csrf")));
		QCOMPARE(QUrlQuery(QString::fromLatin1(request->body)).queryItems().size(), 3);
	}
	QVERIFY(hasField(reg, QStringLiteral("dm_track"), QStringLiteral("[]")));
	const QUrlQuery form(QString::fromLatin1(check.body));
	const auto metadata = form.queryItemValue(QStringLiteral("dm_track"), QUrl::FullyDecoded).toUtf8();
	const auto events = QJsonDocument::fromJson(metadata).object().value(QStringLiteral("dm_img_list"));
	QVERIFY(events.isArray() && events.toArray().isEmpty());
	QVERIFY(hasField(reg, QStringLiteral("v_voucher"), QStringLiteral("offline-abc")));
	QVERIFY(hasField(check, QStringLiteral("token"), challenge.pollToken));
	QVERIFY(!check.body.contains('+'));
}

void FaceAuthTest::rejectedChallenges()
{
	for (const char *body : {R"({"code":60024})", R"({"code":60043,"data":{"risk_extra":{}}})",
				 R"({"code":60043,"data":{"risk_extra":{"v_voucher":""}}})",
				 R"({"code":60043,"data":{"qr":"https://invalid.example/"}})",
				 R"({"code":999,"data":{"qr":"https://live.bilibili.com/"}})"}) {
		OfflineApi mock;
		mock.start.body = body;
		QVERIFY(mock.begin().url.isEmpty());
		QCOMPARE(mock.calls.size(), 1);
	}
	OfflineApi mock;
	const auto start = mock.api.startLive(room, 7);
	mock.api.setCredentials({});
	QVERIFY(mock.api.beginFaceAuth(start).url.isEmpty());
	QCOMPARE(mock.calls.size(), 1);
}

void FaceAuthTest::registrationErrors()
{
	const HttpResponse failures[] = {
		{503, registered, {}, {}},
		{200, registered, {}, QStringLiteral("offline")},
		{200, QByteArray(registered).replace("\"code\":0", "\"code\":-101"), {}, {}},
		{200, R"({"code":0,"data":{"content":"!!!"}})", {}, {}},
		{200, R"({"code":0,"data":{"content":"YWJj"}})", {}, {}},
		{200, R"({"code":0,"data":{}})", {}, {}},
	};
	for (const auto &failure : failures) {
		OfflineApi mock;
		mock.registration = failure;
		const auto challenge = mock.begin();
		QVERIFY(challenge.url.isEmpty() && challenge.pollToken.isEmpty());
		QCOMPARE(mock.api.faceAuthStatus(room, challenge), FaceAuthState::Failed);
		QCOMPARE(mock.calls.size(), 2);
	}
}

void FaceAuthTest::pollStates()
{
	using State = FaceAuthState;
	struct Case {
		const char *body;
		State direct;
		State realName;
	};
	const Case cases[] = {
		{R"({"code":0,"data":{"is_identified":true}})", State::Verified, State::Failed},
		{R"({"code":0,"data":{"is_identified":false,"status":1}})", State::Waiting, State::Verified},
		{R"({"code":0,"data":{"is_identified":true,"status":0}})", State::Verified, State::Waiting},
		{R"({"code":0,"data":{"status":2}})", State::Failed, State::Expired},
		{R"({"code":0,"data":{"status":-1}})", State::Failed, State::Failed},
		{R"({"code":0,"data":{"is_identified":1,"status":"1"}})", State::Failed, State::Failed},
		{R"({"code":0,"data":{"is_identified":"true","status":true}})", State::Failed, State::Failed},
		{R"({"code":-101})", State::LoginExpired, State::LoginExpired},
		{R"({"code":777,"data":{"is_identified":true,"status":1}})", State::Failed, State::Failed},
		{R"({"data":{"is_identified":true,"status":1}})", State::Failed, State::Failed},
		{R"({"code":0})", State::Failed, State::Failed},
		{"{", State::Failed, State::Failed},
	};
	for (bool realName : {false, true}) {
		OfflineApi mock;
		if (!realName)
			mock.start.body = R"({"code":60024,"data":{"qr":"https://live.bilibili.com/demo"}})";
		const auto challenge = mock.begin();
		for (const auto &row : cases) {
			mock.poll.body = row.body;
			QCOMPARE(mock.api.faceAuthStatus(room, challenge), realName ? row.realName : row.direct);
		}
		mock.poll.body = R"({"code":0,"data":{"is_identified":true,"status":1}})";
		mock.poll.status = 300;
		QCOMPARE(mock.api.faceAuthStatus(room, challenge), State::Failed);
		mock.poll.status = 200;
		mock.poll.error = QStringLiteral("offline");
		QCOMPARE(mock.api.faceAuthStatus(room, challenge), State::NetworkError);
		const auto count = mock.calls.size();
		QCOMPARE(mock.api.faceAuthStatus(0, challenge), State::Failed);
		mock.api.setCredentials({});
		QCOMPARE(mock.api.faceAuthStatus(room, challenge), State::LoginExpired);
		QCOMPARE(mock.calls.size(), count);
	}
}

void FaceAuthTest::qrUrls()
{
	QVERIFY(isBilibiliQrUrl(QStringLiteral("https://bilibili.com/")));
	QVERIFY(isBilibiliQrUrl(QStringLiteral("https://A.live.bilibili.com:443/demo?t=%2B")));
	for (const char *url : {"", "http://bilibili.com/", "//bilibili.com/", "https://evilbilibili.com/",
				"https://bilibili.com.example/", "https://evil.example@bilibili.com/",
				"https://bilibili.com:444/", "https://-bad.bilibili.com/", "https://bilibili.com/a b",
				"https://bilibili.com/%zz", "https://bilibili.com/\\a"})
		QVERIFY2(!isBilibiliQrUrl(QString::fromLatin1(url)), url);
	const QString base = QStringLiteral("https://bilibili.com/");
	QVERIFY(!isBilibiliQrUrl(base + QChar(QChar::Null)));
	QVERIFY(!isBilibiliQrUrl(base + QString(4096, QLatin1Char('a'))));
}

void FaceAuthTest::credentialsStayOutOfLogs()
{
	OfflineApi mock;
	logged = false;
	{
		LogGuard guard;
		const auto challenge = mock.begin();
		mock.api.faceAuthStatus(room, challenge);
		mock.poll.error = QStringLiteral("demo-password");
		mock.api.faceAuthStatus(room, challenge);
		mock.registration.body = R"({"code":-101,"message":"demo-password"})";
		mock.begin();
	}
	QVERIFY(!logged.load());
}

QTEST_APPLESS_MAIN(FaceAuthTest)
#include "test-face-auth.moc"
