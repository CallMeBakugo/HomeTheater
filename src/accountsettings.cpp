#include "accountsettings.h"
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>

QVariantMap savedAccountSettings(const QString &databasePath) {
    if (!QFileInfo::exists(databasePath))
        return {};

    // Read the existing profile without starting a catalog refresh or opening the keyring.
    const QString connection = QStringLiteral("HomeTheater account settings");
    QVariantMap settings;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(databasePath);
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=50");
        if (db.open()) {
            QSqlQuery query(db);
            if (query.exec("SELECT k, v FROM settings WHERE k IN ('base', 'user', 'scope')")) {
                while (query.next())
                    settings.insert(query.value(0).toString(), query.value(1));
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return settings;
}
