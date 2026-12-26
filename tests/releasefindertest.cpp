// SPDX-License-Identifier: GPL-2.0-or-later
#include "releasefinder.h"

#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

class ReleaseFinderTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    static QString metainfo(const QString &releases, const QString &type = u"operating-system"_s)
    {
        return u"<?xml version=\"1.0\"?><component type=\"%1\"><id>org.example.os</id><name>Example</name><summary>A system</summary>"
               "<metadata_license>CC0-1.0</metadata_license><releases>%2</releases></component>"_s.arg(type, releases);
    }
    QString write(const QString &name, const QString &text)
    {
        QFile file(m_dir.filePath(name));
        (void)file.open(QIODevice::WriteOnly);
        file.write(text.toUtf8());
        return file.fileName();
    }
    static QString chosen(const QList<SystemRelease> &releases, const QString &current)
    {
        const auto next = ReleaseFinder::choose(releases, current, QDateTime(QDate(2026, 12, 26), QTime(12, 0)));
        return next ? next->version : QString();
    }

    // Answers every request with the same text, and remembers the last request.
    struct WebServer : QTcpServer {
        QByteArray answer;
        QByteArray request;
        int requests = 0;
        WebServer()
        {
            listen(QHostAddress::LocalHost);
            connect(this, &QTcpServer::newConnection, this, [this] {
                QTcpSocket *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    request = socket->readAll();
                    ++requests;
                    socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(answer.size()) + "\r\n\r\n" + answer);
                    socket->disconnectFromHost();
                });
            });
        }
        QUrl url() const
        {
            return QUrl(u"http://127.0.0.1:%1/"_s.arg(serverPort()));
        }
    };

    // The shape of Fedora's list.
    static constexpr auto Collections = R"({"collections": [
        {"name": "Fedora EPEL", "version": "99", "status": "Active"},
        {"name": "Fedora Linux", "version": "devel", "status": "Under Development"},
        {"name": "Fedora Linux", "version": "47", "status": "Under Development"},
        {"name": "Fedora Linux", "version": "46", "status": "Active"},
        {"name": "Fedora Linux", "version": "45", "status": "Active"},
        {"name": "Fedora Linux", "version": "44", "status": "EOL"}]})";

private Q_SLOTS:
    void ownFile()
    {
        const auto releases = ReleaseFinder::fromMetainfo(write(u"a.xml"_s, metainfo(u"<release version=\"47\" type=\"development\" date=\"2026-12-01\"/>"
                                                                                       "<release version=\"46\" type=\"stable\" date=\"2026-11-01\" date_eol=\"2027-12-01\">"
                                                                                       "<url type=\"details\">https://example.org/46</url></release>"
                                                                                       "<release version=\"45\" date=\"2026-04-01\"/>"_s)));
        QCOMPARE(releases.size(), 3);
        QCOMPARE(chosen(releases, u"45"_s), u"46"_s);
        QCOMPARE(ReleaseFinder::choose(releases, u"45"_s, QDateTime::currentDateTime())->details, u"https://example.org/46"_s);
        QCOMPARE(chosen(releases, u"46"_s), QString());
    }

    void uselessFiles()
    {
        QVERIFY(ReleaseFinder::fromMetainfo({}).isEmpty());
        QVERIFY(ReleaseFinder::fromMetainfo(m_dir.filePath(u"missing"_s)).isEmpty());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"Could not read"_s));
        QVERIFY(ReleaseFinder::fromMetainfo(write(u"b.xml"_s, u"<component"_s)).isEmpty());
        // A program has releases too.
        QVERIFY(ReleaseFinder::fromMetainfo(write(u"c.xml"_s, metainfo(u"<release version=\"99\" date=\"2026-01-01\"/>"_s, u"desktop-application"_s))).isEmpty());
        // Only web pages are opened.
        const auto odd = ReleaseFinder::fromMetainfo(write(u"d.xml"_s, metainfo(u"<release version=\"46\" date=\"2026-01-01\"><url type=\"details\">file:///etc</url></release>"_s)));
        QCOMPARE(odd.size(), 1);
        QVERIFY(odd.first().details.isEmpty());
    }

    void choosing()
    {
        const QDateTime past(QDate(2026, 1, 1), QTime(0, 0));
        const QDateTime future(QDate(2027, 1, 1), QTime(0, 0));
        // One after the other, also over a tenth or with parts.
        QCOMPARE(chosen({{.version = u"47"_s}, {.version = u"46"_s}}, u"45"_s), u"46"_s);
        QCOMPARE(chosen({{.version = u"10"_s}}, u"9"_s), u"10"_s);
        QCOMPARE(chosen({{.version = u"27.04"_s}, {.version = u"26.10"_s}}, u"26.04"_s), u"26.10"_s);
        QCOMPARE(chosen({{.version = u"46"_s, .released = future}}, u"45"_s), QString());
        QCOMPARE(chosen({{.version = u"46"_s, .stable = false}}, u"45"_s), QString());
        // Too late for this one, so skip it.
        QCOMPARE(chosen({{.version = u"46"_s, .endOfLife = past}, {.version = u"47"_s, .released = past, .endOfLife = future}}, u"45"_s), u"47"_s);
        // No numbers, or something that has no place in a command.
        QCOMPARE(chosen({{.version = u"rolling"_s}, {.version = u"46; reboot"_s}, {.version = u"46 beta"_s}}, u"45"_s), QString());
        QCOMPARE(chosen({{.version = u"46"_s}}, {}), QString());
        QCOMPARE(chosen({{.version = u"46"_s}}, u"rawhide"_s), QString());
    }

    void downloads()
    {
        const auto fedora = ReleaseFinder::fromDownload(Collections, u"Fedora Linux"_s);
        QCOMPARE(chosen(fedora, u"45"_s), u"46"_s);
        QCOMPARE(chosen(fedora, u"44"_s), u"45"_s);
        QCOMPARE(chosen(fedora, u"46"_s), QString());
        QVERIFY(ReleaseFinder::fromDownload(metainfo(u"<release version=\"46\" date=\"2026-01-01\"/>"_s).toUtf8(), {}).size() == 1);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"unknown format"_s));
        QVERIFY(ReleaseFinder::fromDownload("Not found", u"Fedora Linux"_s).isEmpty());
    }

    void wholeWay()
    {
        WebServer server;
        server.answer = Collections;
        UpdateMemory memory(m_dir.filePath(u"state"_s));
        const ReleaseFinder::System system{.name = u"Fedora Linux"_s, .version = u"45"_s, .homepage = u"https://example.org/"_s, .metainfo = {}};
        {
            ReleaseFinder finder(system, server.url(), &memory);
            QSignalSpy changed(&finder, &ReleaseFinder::changed);
            finder.setEnabled(true);
            QVERIFY(changed.wait());
            QCOMPARE(finder.next()->version, u"46"_s);
            QCOMPARE(finder.detailsUrl(), u"https://example.org/"_s);
            QVERIFY(server.request.contains("User-Agent: Upsy\r\n"));
            finder.setEnabled(false);
            QVERIFY(!finder.next());
        }
        // Known at once after the next login, without asking again on the same day.
        {
            ReleaseFinder finder(system, server.url(), &memory);
            finder.setEnabled(true);
            QCOMPARE(finder.next()->version, u"46"_s);
            QTest::qWait(100);
            QCOMPARE(server.requests, 1);
        }
        // Without a network, what is known stays.
        server.close();
        {
            ReleaseFinder finder(system, server.url(), &memory);
            finder.setEnabled(true);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"Could not look for new versions"_s));
            finder.look();
            QTest::qWait(200);
            QCOMPARE(finder.next()->version, u"46"_s);
        }
        // After the upgrade it is no news.
        {
            auto upgraded = system;
            upgraded.version = u"46"_s;
            ReleaseFinder finder(upgraded, server.url(), &memory);
            finder.setEnabled(true);
            QVERIFY(!finder.next());
        }
    }
};

QTEST_GUILESS_MAIN(ReleaseFinderTest)
#include "releasefindertest.moc"
