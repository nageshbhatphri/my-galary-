#include "fg/services/app_info.hpp"
#include "fg/services/library_controller.hpp"
#include "fg/services/thumbnail_image_provider.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QStandardPaths>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("FolderGallery"));
    app.setApplicationName(QStringLiteral("Folder Gallery"));

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);

    fg::services::AppInfo appInfo;
    fg::services::LibraryController libraryController(dataDir);

    QQmlApplicationEngine engine;
    engine.addImageProvider(
        QStringLiteral("fgthumb"),
        new fg::services::ThumbnailImageProvider(libraryController.thumbnailPipeline()));

    engine.rootContext()->setContextProperty(QStringLiteral("AppInfo"), &appInfo);
    engine.rootContext()->setContextProperty(QStringLiteral("Library"), &libraryController);
    engine.rootContext()->setContextProperty(QStringLiteral("Settings"), libraryController.settings());
    engine.rootContext()->setContextProperty(QStringLiteral("MediaActions"), libraryController.mediaActions());

    const QUrl url(QStringLiteral("qrc:/FolderGallery/src/qml/Main.qml"));
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreated,
        &app,
        [url](QObject* obj, const QUrl& objUrl) {
            if (!obj && url == objUrl) {
                QCoreApplication::exit(-1);
            }
        },
        Qt::QueuedConnection);

    engine.load(url);
    libraryController.initializeInstantStartup();
    return app.exec();
}
