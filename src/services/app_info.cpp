#include "fg/services/app_info.hpp"
#include "fg/version.hpp"

namespace fg::services {

AppInfo::AppInfo(QObject* parent) : QObject(parent) {}

QString AppInfo::appName() const {
    return QStringLiteral(FG_APP_NAME);
}

QString AppInfo::version() const {
    return QStringLiteral(FG_VERSION_STRING);
}

} // namespace fg::services
