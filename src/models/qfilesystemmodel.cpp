#include "qfilesystemmodel.h"
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QDebug>

QFileBrowserModel::QFileBrowserModel(QObject *parent)
    : QFileSystemModel(parent)
{
    setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable);

    m_audioFilters = {
        "*.mp3", "*.mp2", "*.mp1",
        "*.flac",
        "*.ogg", "*.oga", "*.opus",
        "*.m4a", "*.mp4", "*.aac",
        "*.ape",
        "*.wv",
        "*.wav"
    };

    setNameFilters(m_audioFilters);
    setNameFilterDisables(false); // Show directories even if no audio files
}

QUrl QFileBrowserModel::rootPath() const
{
    return m_rootPath;
}

void QFileBrowserModel::setRootPath(const QUrl &path)
{
    if (m_rootPath == path) return;

    m_rootPath = path;
    QString localPath = path.isLocalFile() ? path.toLocalFile() : path.path();

    if (QDir(localPath).exists()) {
        QFileSystemModel::setRootPath(localPath);
    } else {
        // Default to home directory
        QFileSystemModel::setRootPath(QDir::homePath());
    }

    emit rootPathChanged();
}

QVariantMap QFileBrowserModel::get(int row, const QModelIndex &parent) const
{
    QVariantMap map;
    QModelIndex index = this->index(row, 0, parent);
    if (!index.isValid()) return map;

    QFileInfo info = fileInfo(index);
    map["name"] = info.fileName();
    map["path"] = info.absoluteFilePath();
    map["url"] = QUrl::fromLocalFile(info.absoluteFilePath()).toString();
    map["isDir"] = info.isDir();
    map["size"] = info.size();
    map["modified"] = info.lastModified().toSecsSinceEpoch();

    return map;
}

bool QFileBrowserModel::isDir(const QModelIndex &index) const
{
    if (!index.isValid()) return false;
    return fileInfo(index).isDir();
}

QString QFileBrowserModel::fileName(const QModelIndex &index) const
{
    if (!index.isValid()) return QString();
    return fileInfo(index).fileName();
}

QString QFileBrowserModel::filePath(const QModelIndex &index) const
{
    if (!index.isValid()) return QString();
    return fileInfo(index).absoluteFilePath();
}

QUrl QFileBrowserModel::fileUrl(const QModelIndex &index) const
{
    if (!index.isValid()) return QUrl();
    return QUrl::fromLocalFile(fileInfo(index).absoluteFilePath());
}