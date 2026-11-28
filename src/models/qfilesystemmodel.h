#ifndef QFILEBROWSERMODEL_H
#define QFILEBROWSERMODEL_H

#include <QFileSystemModel>
#include <QObject>
#include <QUrl>
#include <QDir>
#include <QFileInfo>

class QFileBrowserModel : public QFileSystemModel
{
    Q_OBJECT
    Q_PROPERTY(QUrl rootPath READ rootPath WRITE setRootPath NOTIFY rootPathChanged)

public:
    explicit QFileBrowserModel(QObject *parent = nullptr);
    ~QFileBrowserModel() override = default;

    QUrl rootPath() const;
    void setRootPath(const QUrl &path);

    Q_INVOKABLE QVariantMap get(int row, const QModelIndex &parent = QModelIndex()) const;
    Q_INVOKABLE bool isDir(const QModelIndex &index) const;
    Q_INVOKABLE QString fileName(const QModelIndex &index) const;
    Q_INVOKABLE QString filePath(const QModelIndex &index) const;
    Q_INVOKABLE QUrl fileUrl(const QModelIndex &index) const;

Q_SIGNALS:
    void rootPathChanged();

private:
    QUrl m_rootPath;
    QStringList m_audioFilters;
};

#endif // FILESYSTEMMODEL_H