// File: src/Web/LocalWebServer.cpp
#include "LocalWebServer.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

namespace SpaceEngine::Web {

namespace {

bool IsPathInsideRoot(const QString& canonicalRoot, const QString& canonicalCandidate) {
    if (canonicalRoot.isEmpty() || canonicalCandidate.isEmpty()) return false;
#ifdef _WIN32
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (QString::compare(canonicalRoot, canonicalCandidate, cs) == 0) {
        return true;
    }
    const QString prefix = canonicalRoot.endsWith('/') ? canonicalRoot : (canonicalRoot + '/');
    return canonicalCandidate.startsWith(prefix, cs);
}

bool ParseByteRange(const QByteArray& headerValue, qint64 fileSize, qint64& outStart, qint64& outEnd) {
    if (fileSize <= 0) return false;
    const QByteArray trimmed = headerValue.trimmed();
    if (!trimmed.startsWith("bytes=")) return false;
    const QByteArray spec = trimmed.mid(6);
    const int commaIdx = spec.indexOf(',');
    const QByteArray firstRange = (commaIdx >= 0) ? spec.left(commaIdx) : spec;
    const int dashIdx = firstRange.indexOf('-');
    if (dashIdx < 0) return false;

    const QByteArray startPart = firstRange.left(dashIdx).trimmed();
    const QByteArray endPart = firstRange.mid(dashIdx + 1).trimmed();

    if (startPart.isEmpty()) {
        bool ok = false;
        const qint64 suffix = endPart.toLongLong(&ok);
        if (!ok || suffix <= 0) return false;
        outStart = qMax<qint64>(0, fileSize - suffix);
        outEnd = fileSize - 1;
        return true;
    }

    bool okStart = false;
    const qint64 start = startPart.toLongLong(&okStart);
    if (!okStart || start < 0 || start >= fileSize) return false;

    qint64 end = fileSize - 1;
    if (!endPart.isEmpty()) {
        bool okEnd = false;
        const qint64 parsedEnd = endPart.toLongLong(&okEnd);
        if (!okEnd || parsedEnd < start) return false;
        end = qMin(parsedEnd, fileSize - 1);
    }

    outStart = start;
    outEnd = end;
    return true;
}

} // namespace

LocalWebServer::LocalWebServer(QObject* parent) : QObject(parent) {}

LocalWebServer::~LocalWebServer() {
    Stop();
}

bool LocalWebServer::Start(const QString& projectDir, const QString& sdkDir,
                           const QString& libraryDir, QString* outError) {
    Stop();

    const QFileInfo projInfo(projectDir);
    if (!projInfo.exists() || !projInfo.isDir()) {
        if (outError) *outError = QStringLiteral("Project directory does not exist: %1").arg(projectDir);
        return false;
    }

    m_ProjectDir = projInfo.canonicalFilePath();
    const QFileInfo sdkInfo(sdkDir);
    m_SdkDir = (sdkInfo.exists() && sdkInfo.isDir()) ? sdkInfo.canonicalFilePath() : QString{};
    const QFileInfo libInfo(libraryDir);
    m_LibraryDir = (libInfo.exists() && libInfo.isDir()) ? libInfo.canonicalFilePath() : QString{};

    m_Server = new QTcpServer(this);
    connect(m_Server, &QTcpServer::newConnection, this, &LocalWebServer::OnNewConnection);
    if (!m_Server->listen(QHostAddress::LocalHost, 0)) {
        if (outError) {
            *outError = QStringLiteral("Failed to bind local HTTP server: %1").arg(m_Server->errorString());
        }
        delete m_Server;
        m_Server = nullptr;
        return false;
    }
    return true;
}

void LocalWebServer::Stop() {
    if (m_Server) {
        m_Server->close();
        m_Server->deleteLater();
        m_Server = nullptr;
    }
    m_ProjectDir.clear();
    m_SdkDir.clear();
    m_LibraryDir.clear();
}

bool LocalWebServer::IsRunning() const {
    return m_Server && m_Server->isListening();
}

quint16 LocalWebServer::Port() const {
    return IsRunning() ? m_Server->serverPort() : 0;
}

QString LocalWebServer::BaseUrlString() const {
    if (!IsRunning()) return {};
    return QStringLiteral("http://127.0.0.1:%1").arg(m_Server->serverPort());
}

QUrl LocalWebServer::EntryUrl(const QString& relativePath) const {
    if (!IsRunning()) return {};
    QString clean = relativePath.startsWith('/') ? relativePath : ("/" + relativePath);
    return QUrl(BaseUrlString() + clean);
}

void LocalWebServer::OnNewConnection() {
    if (!m_Server) return;
    while (m_Server->hasPendingConnections()) {
        QTcpSocket* socket = m_Server->nextPendingConnection();
        if (socket) {
            HandleClientSocket(socket);
        }
    }
}

void LocalWebServer::HandleClientSocket(QTcpSocket* socket) {
    auto buffer = std::make_shared<QByteArray>();
    auto handled = std::make_shared<bool>(false);

    connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled]() {
        if (*handled) return;
        buffer->append(socket->readAll());
        if (buffer->size() > 65536) {
            *handled = true;
            SendErrorResponse(socket, 431, "Request Header Fields Too Large", "Header too large");
            return;
        }
        const int headerEnd = buffer->indexOf("\r\n\r\n");
        if (headerEnd >= 0) {
            *handled = true;
            ProcessHttpRequest(socket, buffer->left(headerEnd));
        }
    });
}

void LocalWebServer::ProcessHttpRequest(QTcpSocket* socket, const QByteArray& rawHeader) {
    const QList<QByteArray> lines = rawHeader.split('\n');
    if (lines.isEmpty()) {
        SendErrorResponse(socket, 400, "Bad Request", "Malformed request");
        return;
    }

    const QList<QByteArray> reqLine = lines.first().trimmed().split(' ');
    if (reqLine.size() < 2) {
        SendErrorResponse(socket, 400, "Bad Request", "Malformed request line");
        return;
    }

    const QByteArray method = reqLine[0].toUpper();
    if (method != "GET" && method != "HEAD" && method != "OPTIONS") {
        SendErrorResponse(socket, 405, "Method Not Allowed", "Only GET/HEAD/OPTIONS supported");
        return;
    }

    if (method == "OPTIONS") {
        const QByteArray resp =
            "HTTP/1.1 204 No Content\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: GET, HEAD, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Range\r\n"
            "Connection: close\r\n\r\n";
        socket->write(resp);
        socket->disconnectFromHost();
        return;
    }

    QByteArray rangeHeader;
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const int colon = line.indexOf(':');
        if (colon > 0) {
            const QByteArray key = line.left(colon).trimmed().toLower();
            if (key == "range") {
                rangeHeader = line.mid(colon + 1).trimmed();
            }
        }
    }

    const QUrl parsedUrl = QUrl::fromEncoded(reqLine[1]);
    QString reqPath = parsedUrl.path(QUrl::FullyDecoded);
    if (reqPath == QStringLiteral("/favicon.ico")) {
        const QByteArray resp = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
        socket->write(resp);
        socket->disconnectFromHost();
        return;
    }
    if (reqPath == QStringLiteral("/api/models")) {
        const QByteArray body = BuildModelsApiJson();
        QByteArray hdr =
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: application/json; charset=utf-8\r\n"
            "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
            "Cache-Control: no-store, no-cache, must-revalidate\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Connection: close\r\n\r\n";
        socket->write(hdr);
        if (method == "GET") socket->write(body);
        socket->flush();
        socket->disconnectFromHost();
        return;
    }
    if (reqPath.isEmpty() || reqPath == "/") {
        reqPath = QStringLiteral("/web/index.html");
    }

    const QString resolvedFile = ResolveRequestedPath(reqPath);
    if (resolvedFile.isEmpty()) {
        SendErrorResponse(socket, 404, "Not Found", "Asset not found");
        return;
    }

    QFile file(resolvedFile);
    if (!file.open(QIODevice::ReadOnly)) {
        SendErrorResponse(socket, 403, "Forbidden", "Unable to open asset");
        return;
    }

    const qint64 totalSize = file.size();
    const QByteArray mime = MimeTypeForFile(resolvedFile);

    qint64 rangeStart = 0;
    qint64 rangeEnd = (totalSize > 0) ? (totalSize - 1) : 0;
    bool isPartial = false;

    if (!rangeHeader.isEmpty() && totalSize > 0) {
        if (!ParseByteRange(rangeHeader, totalSize, rangeStart, rangeEnd)) {
            QByteArray resp =
                "HTTP/1.1 416 Range Not Satisfiable\r\n"
                "Content-Range: bytes */" + QByteArray::number(totalSize) + "\r\n"
                "Connection: close\r\n\r\n";
            socket->write(resp);
            socket->disconnectFromHost();
            return;
        }
        isPartial = true;
    }

    const qint64 contentLen = (totalSize == 0) ? 0 : (rangeEnd - rangeStart + 1);
    QByteArray header;
    header += isPartial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
    header += "Content-Type: " + mime + "\r\n";
    header += "Content-Length: " + QByteArray::number(contentLen) + "\r\n";
    header += "Accept-Ranges: bytes\r\n";
    if (isPartial) {
        header += "Content-Range: bytes " + QByteArray::number(rangeStart) + "-" +
                  QByteArray::number(rangeEnd) + "/" + QByteArray::number(totalSize) + "\r\n";
    }
    header += "Cache-Control: no-store, no-cache, must-revalidate\r\n";
    header += "Access-Control-Allow-Origin: *\r\n";
    header += "Connection: close\r\n\r\n";
    socket->write(header);

    if (method == "GET" && contentLen > 0) {
        if (rangeStart > 0) {
            file.seek(rangeStart);
        }
        qint64 remaining = contentLen;
        constexpr qint64 kChunk = 65536;
        while (remaining > 0) {
            const QByteArray chunk = file.read(qMin(remaining, kChunk));
            if (chunk.isEmpty()) break;
            socket->write(chunk);
            remaining -= chunk.size();
        }
    }

    socket->flush();
    socket->disconnectFromHost();
}

QByteArray LocalWebServer::BuildModelsApiJson() const {
    QJsonArray arr;
    QSet<QString> seen;

    auto scanStore = [&](const QString& scope, const QString& folderPath, const QString& urlBase) {
        if (folderPath.isEmpty()) return;
        const QDir dir(folderPath);
        if (!dir.exists()) return;
        const QStringList files = dir.entryList({QStringLiteral("*.model.json")}, QDir::Files, QDir::Name);
        for (const QString& fname : files) {
            QFile f(dir.filePath(fname));
            if (!f.open(QIODevice::ReadOnly)) continue;
            const auto doc = QJsonDocument::fromJson(f.readAll());
            if (!doc.isObject()) continue;
            const QJsonObject obj = doc.object();
            const QString id = obj.value(QStringLiteral("id")).toString(fname.left(fname.size() - 11)).trimmed();
            if (id.isEmpty()) continue;

            const QString prevName = obj.value(QStringLiteral("previewImage")).toString(id + QStringLiteral(".png"));
            const bool hasPrev = QFileInfo::exists(dir.filePath(prevName));

            QJsonObject entry;
            entry.insert(QStringLiteral("id"), id);
            entry.insert(QStringLiteral("name"), obj.value(QStringLiteral("name")).toString(id));
            entry.insert(QStringLiteral("category"), obj.value(QStringLiteral("category")).toString(QStringLiteral("character")));
            entry.insert(QStringLiteral("version"), obj.value(QStringLiteral("version")).toString(QStringLiteral("1.0.0")));
            entry.insert(QStringLiteral("basePreset"), obj.value(QStringLiteral("basePreset")).toString());
            entry.insert(QStringLiteral("tags"), obj.value(QStringLiteral("tags")).toArray());
            entry.insert(QStringLiteral("scope"), scope);
            entry.insert(QStringLiteral("overriddenByProject"), scope == QStringLiteral("library") && seen.contains(id));
            entry.insert(QStringLiteral("modelUrl"), urlBase + QStringLiteral("/") + fname);
            entry.insert(QStringLiteral("previewUrl"), hasPrev ? (urlBase + QStringLiteral("/") + prevName) : QString());
            seen.insert(id);
            arr.append(entry);
        }
    };

    if (!m_ProjectDir.isEmpty()) {
        scanStore(QStringLiteral("project"), QDir(m_ProjectDir).filePath(QStringLiteral("assets/models")), QStringLiteral("/assets/models"));
    }
    if (!m_LibraryDir.isEmpty()) {
        scanStore(QStringLiteral("library"), QDir(m_LibraryDir).filePath(QStringLiteral("models")), QStringLiteral("/library/models"));
    }

    QJsonObject root;
    root.insert(QStringLiteral("models"), arr);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QString LocalWebServer::ResolveRequestedPath(const QString& urlPath) const {
    QString rel = urlPath;
    while (rel.startsWith('/')) {
        rel.remove(0, 1);
    }

    QString rootDir = m_ProjectDir;
    QString subPath = rel;

    if (rel.startsWith(QStringLiteral("sdk/"))) {
        if (m_SdkDir.isEmpty()) return {};
        rootDir = m_SdkDir;
        subPath = rel.mid(4);
    } else if (rel.startsWith(QStringLiteral("library/"))) {
        if (m_LibraryDir.isEmpty()) return {};
        rootDir = m_LibraryDir;
        subPath = rel.mid(8);
    }

    if (rootDir.isEmpty() || subPath.isEmpty()) return {};

    QFileInfo candidate(QDir(rootDir).filePath(subPath));
    if (candidate.isDir()) {
        candidate = QFileInfo(QDir(candidate.filePath()).filePath(QStringLiteral("index.html")));
    }
    if (!candidate.exists() || !candidate.isFile()) {
        return {};
    }

    const QString canonical = candidate.canonicalFilePath();
    if (!IsPathInsideRoot(rootDir, canonical)) {
        return {};
    }
    return canonical;
}

QByteArray LocalWebServer::MimeTypeForFile(const QString& filePath) {
    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext == "html" || ext == "htm") return "text/html; charset=utf-8";
    if (ext == "js" || ext == "mjs")   return "application/javascript; charset=utf-8";
    if (ext == "css")                  return "text/css; charset=utf-8";
    if (ext == "json")                 return "application/json; charset=utf-8";
    if (ext == "svg")                  return "image/svg+xml";
    if (ext == "png")                  return "image/png";
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "webp")                 return "image/webp";
    if (ext == "wav")                  return "audio/wav";
    if (ext == "mp3")                  return "audio/mpeg";
    if (ext == "ogg")                  return "audio/ogg";
    if (ext == "mp4")                  return "video/mp4";
    if (ext == "ttf")                  return "font/ttf";
    if (ext == "woff2")                return "font/woff2";
    return "application/octet-stream";
}

void LocalWebServer::SendErrorResponse(QTcpSocket* socket, int statusCode, const QByteArray& reason, const QByteArray& body) {
    QByteArray resp;
    resp += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + reason + "\r\n";
    resp += "Content-Type: text/plain; charset=utf-8\r\n";
    resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    resp += "Connection: close\r\n\r\n";
    resp += body;
    socket->write(resp);
    socket->disconnectFromHost();
}

} // namespace SpaceEngine::Web
