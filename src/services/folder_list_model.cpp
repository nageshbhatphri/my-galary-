#include "fg/services/folder_list_model.hpp"

#include <QDateTime>

namespace fg::services {

FolderListModel::FolderListModel(QObject* parent) : QAbstractListModel(parent) {}

int FolderListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(folders_.size());
}

QVariant FolderListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(folders_.size())) {
        return {};
    }
    const auto& f = folders_[static_cast<size_t>(index.row())];
    switch (role) {
        case FolderIdRole:
            return static_cast<qint64>(f.id);
        case NameRole:
            return QString::fromStdString(f.name);
        case PathRole:
            return QString::fromStdString(f.path);
        case IncludeSubfoldersRole:
            return f.includeSubfolders;
        case EnabledRole:
            return f.enabled;
        case StatusCodeRole:
            return static_cast<int>(f.status);
        case StatusTextRole:
            switch (f.status) {
                case fg::FolderStatus::Ok: return QStringLiteral("OK");
                case fg::FolderStatus::Offline: return QStringLiteral("Offline");
                case fg::FolderStatus::Missing: return QStringLiteral("Missing");
            }
            return QStringLiteral("Unknown");
        case ItemCountRole:
            return static_cast<qint64>(f.itemCount);
        case LastScanTextRole:
            if (f.lastScanAtMs <= 0) return QStringLiteral("Never");
            return QDateTime::fromMSecsSinceEpoch(f.lastScanAtMs).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        default:
            return {};
    }
}

QHash<int, QByteArray> FolderListModel::roleNames() const {
    return {
        {FolderIdRole, "folderId"},
        {NameRole, "name"},
        {PathRole, "path"},
        {IncludeSubfoldersRole, "includeSubfolders"},
        {EnabledRole, "enabled"},
        {StatusTextRole, "statusText"},
        {StatusCodeRole, "statusCode"},
        {ItemCountRole, "itemCount"},
        {LastScanTextRole, "lastScanText"}
    };
}

void FolderListModel::setFolders(std::vector<fg::LibraryFolder> folders) {
    beginResetModel();
    folders_ = std::move(folders);
    endResetModel();
    emit countChanged();
}

} // namespace fg::services
