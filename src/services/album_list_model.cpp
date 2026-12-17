#include "fg/services/album_list_model.hpp"

#include <QVariantMap>

namespace fg::services {

AlbumListModel::AlbumListModel(fg::MediaRepository& repo, QObject* parent)
    : QAbstractListModel(parent), repo_(repo) {
    QVariantMap root;
    root.insert(QStringLiteral("title"), QStringLiteral("Albums"));
    root.insert(QStringLiteral("path"), QString());
    breadcrumbs_.push_back(root);
}

int AlbumListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(albums_.size());
}

QVariant AlbumListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(albums_.size())) {
        return {};
    }
    const auto& a = albums_[static_cast<size_t>(index.row())];
    switch (role) {
        case AlbumIdRole: return QString::fromStdString(a.id);
        case TitleRole: return QString::fromStdString(a.title);
        case PathRole: return QString::fromStdString(a.path);
        case FolderIdRole: return static_cast<qint64>(a.folderId);
        case ItemCountRole: return static_cast<qint64>(a.itemCount);
        case CoverThumbUrlRole:
            if (a.coverMediaId > 0) {
                return QStringLiteral("image://fgthumb/item/%1").arg(a.coverMediaId);
            }
            return QString();
        case IsSystemRole: return a.isSystem;
        case HasSubfoldersRole: return a.hasSubfolders;
        default: return {};
    }
}

QHash<int, QByteArray> AlbumListModel::roleNames() const {
    return {
        {AlbumIdRole, "albumId"},
        {TitleRole, "title"},
        {PathRole, "path"},
        {FolderIdRole, "folderId"},
        {ItemCountRole, "itemCount"},
        {CoverThumbUrlRole, "coverThumbUrl"},
        {IsSystemRole, "isSystem"},
        {HasSubfoldersRole, "hasSubfolders"}
    };
}

void AlbumListModel::reload() {
    beginResetModel();
    albums_ = repo_.listAlbums(currentPath_.toStdString());
    endResetModel();
    emit albumsChanged();
}

void AlbumListModel::openNestedFolder(const QString& title, const QString& path) {
    currentPath_ = path;
    QVariantMap crumb;
    crumb.insert(QStringLiteral("title"), title);
    crumb.insert(QStringLiteral("path"), path);
    breadcrumbs_.push_back(crumb);
    emit breadcrumbsChanged();
    reload();
}

void AlbumListModel::navigateToBreadcrumb(int idx) {
    if (idx < 0 || idx >= breadcrumbs_.size()) return;
    while (breadcrumbs_.size() > idx + 1) {
        breadcrumbs_.pop_back();
    }
    currentPath_ = breadcrumbs_.back().toMap().value(QStringLiteral("path")).toString();
    emit breadcrumbsChanged();
    reload();
}

} // namespace fg::services
