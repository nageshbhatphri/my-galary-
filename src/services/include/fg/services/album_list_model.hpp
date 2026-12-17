#pragma once

#include "fg/media_repository.hpp"
#include "fg/types.hpp"

#include <QAbstractListModel>
#include <QVariantList>
#include <vector>

namespace fg::services {

class AlbumListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY albumsChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY breadcrumbsChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY breadcrumbsChanged)

public:
    enum Roles {
        AlbumIdRole = Qt::UserRole + 1,
        TitleRole,
        PathRole,
        FolderIdRole,
        ItemCountRole,
        CoverThumbUrlRole,
        IsSystemRole,
        HasSubfoldersRole
    };

    explicit AlbumListModel(fg::MediaRepository& repo, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QVariantList breadcrumbs() const { return breadcrumbs_; }
    QString currentPath() const { return currentPath_; }

    Q_INVOKABLE void reload();
    Q_INVOKABLE void openNestedFolder(const QString& title, const QString& path);
    Q_INVOKABLE void navigateToBreadcrumb(int idx);

signals:
    void albumsChanged();
    void breadcrumbsChanged();

private:
    fg::MediaRepository& repo_;
    std::vector<fg::AlbumEntry> albums_;
    QVariantList breadcrumbs_;
    QString currentPath_;
};

} // namespace fg::services
