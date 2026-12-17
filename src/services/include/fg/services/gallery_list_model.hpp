#pragma once

#include "fg/media_repository.hpp"
#include "fg/types.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QVariantMap>
#include <vector>

namespace fg::services {

class GalleryListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int totalCount READ totalCount NOTIFY totalCountChanged)

public:
    enum Roles {
        MediaIdRole = Qt::UserRole + 1,
        NameRole,
        PathRole,
        FileUrlRole,
        ExtRole,
        MediaTypeRole,
        SizeBytesRole,
        DateTakenMsRole,
        DateGroupLabelRole,
        DurationMsRole,
        DurationTextRole,
        LocationNameRole,
        WidthRole,
        HeightRole,
        FavouriteRole,
        RatingRole,
        BurstGroupIdRole,
        ResumePosMsRole,
        DecodeFailedRole,
        ThumbUrlRole
    };

    explicit GalleryListModel(fg::MediaRepository& repo, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int totalCount() const { return totalCount_; }

    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfMediaId(qint64 mediaId) const;

    void setQueryOptions(const fg::GalleryQueryOptions& opts);
    const fg::GalleryQueryOptions& queryOptions() const { return queryOpts_; }
    void reload();
    void refreshItemById(qint64 mediaId);

signals:
    void totalCountChanged();

private:
    void fetchPage(int pageIndex) const;
    static QString formatDateGroup(qint64 epochMs);
    static QString formatDuration(qint64 ms);

    static constexpr int kPageSize = 256;
    fg::MediaRepository& repo_;
    fg::GalleryQueryOptions queryOpts_;
    int totalCount_ = 0;
    mutable QHash<int, std::vector<fg::MediaItem>> pageCache_;
};

} // namespace fg::services
