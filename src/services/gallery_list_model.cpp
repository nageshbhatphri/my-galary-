#include "fg/services/gallery_list_model.hpp"

#include <QDate>
#include <QDateTime>
#include <QUrl>

namespace fg::services {

GalleryListModel::GalleryListModel(fg::MediaRepository& repo, QObject* parent)
    : QAbstractListModel(parent), repo_(repo) {}

int GalleryListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return totalCount_;
}

QString GalleryListModel::formatDateGroup(qint64 epochMs) {
    if (epochMs <= 0) return QStringLiteral("Unknown Date");
    const QDate itemDate = QDateTime::fromMSecsSinceEpoch(epochMs).date();
    const QDate today = QDate::currentDate();
    if (itemDate == today) return QStringLiteral("Today");
    if (itemDate == today.addDays(-1)) return QStringLiteral("Yesterday");
    if (itemDate.year() == today.year()) return itemDate.toString(QStringLiteral("MMM d"));
    return itemDate.toString(QStringLiteral("MMM d, yyyy"));
}

QString GalleryListModel::formatDuration(qint64 ms) {
    if (ms <= 0) return {};
    const qint64 totalSec = ms / 1000;
    const qint64 hrs = totalSec / 3600;
    const qint64 mins = (totalSec % 3600) / 60;
    const qint64 secs = totalSec % 60;
    if (hrs > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hrs)
            .arg(mins, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(mins)
        .arg(secs, 2, 10, QLatin1Char('0'));
}

QVariant GalleryListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= totalCount_) {
        return {};
    }

    const int row = index.row();
    const int pageIndex = row / kPageSize;
    const int pageOffset = row % kPageSize;

    if (!pageCache_.contains(pageIndex)) {
        fetchPage(pageIndex);
    }

    const auto it = pageCache_.constFind(pageIndex);
    if (it == pageCache_.constEnd() || pageOffset >= static_cast<int>(it->size())) {
        return {};
    }

    const auto& item = (*it)[static_cast<size_t>(pageOffset)];
    switch (role) {
        case MediaIdRole: return static_cast<qint64>(item.id);
        case NameRole: return QString::fromStdString(item.name);
        case PathRole: return QString::fromStdString(item.path);
        case FileUrlRole: return QUrl::fromLocalFile(QString::fromStdString(item.path));
        case ExtRole: return QString::fromStdString(item.ext);
        case MediaTypeRole: return static_cast<int>(item.mediaType);
        case SizeBytesRole: return static_cast<qint64>(item.sizeBytes);
        case DateTakenMsRole: return static_cast<qint64>(item.dateTakenMs);
        case DateGroupLabelRole: return formatDateGroup(item.dateTakenMs);
        case DurationMsRole: return static_cast<qint64>(item.durationMs);
        case DurationTextRole: return formatDuration(item.durationMs);
        case LocationNameRole: return QString::fromStdString(item.locationName);
        case WidthRole: return item.width;
        case HeightRole: return item.height;
        case FavouriteRole: return item.favourite;
        case RatingRole: return item.rating;
        case BurstGroupIdRole: return static_cast<qint64>(item.burstGroupId);
        case ResumePosMsRole: return static_cast<qint64>(item.resumePosMs);
        case DecodeFailedRole: return item.decodeFailed;
        case ThumbUrlRole:
            return QStringLiteral("image://fgthumb/item/%1?rev=%2")
                .arg(item.id)
                .arg(item.modifiedTimeNs);
        default:
            return {};
    }
}

QHash<int, QByteArray> GalleryListModel::roleNames() const {
    return {
        {MediaIdRole, "mediaId"},
        {NameRole, "name"},
        {PathRole, "path"},
        {FileUrlRole, "fileUrl"},
        {ExtRole, "ext"},
        {MediaTypeRole, "mediaType"},
        {SizeBytesRole, "sizeBytes"},
        {DateTakenMsRole, "dateTakenMs"},
        {DateGroupLabelRole, "dateGroupLabel"},
        {DurationMsRole, "durationMs"},
        {DurationTextRole, "durationText"},
        {LocationNameRole, "locationName"},
        {WidthRole, "width"},
        {HeightRole, "height"},
        {FavouriteRole, "favourite"},
        {RatingRole, "rating"},
        {BurstGroupIdRole, "burstGroupId"},
        {ResumePosMsRole, "resumePosMs"},
        {DecodeFailedRole, "decodeFailed"},
        {ThumbUrlRole, "thumbUrl"}
    };
}

QVariantMap GalleryListModel::get(int row) const {
    QVariantMap m;
    if (row < 0 || row >= totalCount_) return m;
    const QModelIndex idx = index(row, 0);
    const auto roles = roleNames();
    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it) {
        m.insert(QString::fromUtf8(it.value()), data(idx, it.key()));
    }
    return m;
}

int GalleryListModel::indexOfMediaId(qint64 mediaId) const {
    for (int r = 0; r < totalCount_; ++r) {
        if (data(index(r, 0), MediaIdRole).toLongLong() == mediaId) {
            return r;
        }
    }
    return -1;
}

void GalleryListModel::setQueryOptions(const fg::GalleryQueryOptions& opts) {
    queryOpts_ = opts;
    reload();
}

void GalleryListModel::reload() {
    beginResetModel();
    pageCache_.clear();
    totalCount_ = static_cast<int>(repo_.countGallery(queryOpts_));
    endResetModel();
    emit totalCountChanged();
}

void GalleryListModel::refreshItemById(qint64 mediaId) {
    for (auto it = pageCache_.begin(); it != pageCache_.end(); ++it) {
        auto& vec = it.value();
        for (size_t i = 0; i < vec.size(); ++i) {
            if (vec[i].id == mediaId) {
                if (auto fresh = repo_.getMediaById(mediaId)) {
                    vec[i] = *fresh;
                    const int row = it.key() * kPageSize + static_cast<int>(i);
                    const QModelIndex idx = index(row, 0);
                    emit dataChanged(idx, idx);
                }
                return;
            }
        }
    }
}

void GalleryListModel::fetchPage(int pageIndex) const {
    if (pageCache_.size() > 16) {
        pageCache_.clear();
    }
    fg::GalleryQueryOptions paged = queryOpts_;
    paged.limit = kPageSize;
    paged.offset = pageIndex * kPageSize;
    pageCache_.insert(pageIndex, repo_.queryGallery(paged));
}

} // namespace fg::services
