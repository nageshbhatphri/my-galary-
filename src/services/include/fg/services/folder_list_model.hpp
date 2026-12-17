#pragma once

#include "fg/types.hpp"

#include <QAbstractListModel>
#include <vector>

namespace fg::services {

class FolderListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        FolderIdRole = Qt::UserRole + 1,
        NameRole,
        PathRole,
        IncludeSubfoldersRole,
        EnabledRole,
        StatusTextRole,
        StatusCodeRole,
        ItemCountRole,
        LastScanTextRole
    };

    explicit FolderListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setFolders(std::vector<fg::LibraryFolder> folders);

signals:
    void countChanged();

private:
    std::vector<fg::LibraryFolder> folders_;
};

} // namespace fg::services
