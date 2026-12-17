#pragma once

#include <QObject>
#include <QString>

namespace fg::services {

class AppInfo : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString appName READ appName CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    explicit AppInfo(QObject* parent = nullptr);

    QString appName() const;
    QString version() const;
};

} // namespace fg::services
