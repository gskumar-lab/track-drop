#pragma once

// Adapted from Omacut's src/portalfilepicker.{h,cpp} (MIT, David Heinemeier
// Hansson), simplified to directory selection.

#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void pickDirectory(const QString &currentPath) override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    void connectToRequestPath(const QString &path);
    void closePendingRequest();
    void clearPending();

    QString m_pendingPath;
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
