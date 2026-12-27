// File: src/Web/LocalWebServer.hpp
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

class QTcpServer;
class QTcpSocket;

namespace SpaceEngine::Web {

class LocalWebServer : public QObject {
    Q_OBJECT
public:
    explicit LocalWebServer(QObject* parent = nullptr);
    ~LocalWebServer() override;

    bool Start(const QString& projectDir, const QString& sdkDir,
               const QString& libraryDir = QString(), QString* outError = nullptr);
    void Stop();

    bool IsRunning() const;
    quint16 Port() const;
    QUrl EntryUrl(const QString& relativePath = QStringLiteral("/web/index.html")) const;
    QString BaseUrlString() const;

private slots:
    void OnNewConnection();

private:
    void HandleClientSocket(QTcpSocket* socket);
    void ProcessHttpRequest(QTcpSocket* socket, const QByteArray& rawHeader);
    QString ResolveRequestedPath(const QString& urlPath) const;
    QByteArray BuildModelsApiJson() const;
    static QByteArray MimeTypeForFile(const QString& filePath);
    static void SendErrorResponse(QTcpSocket* socket, int statusCode, const QByteArray& reason, const QByteArray& body);

    QTcpServer* m_Server = nullptr;
    QString m_ProjectDir;
    QString m_SdkDir;
    QString m_LibraryDir;
};

} // namespace SpaceEngine::Web
