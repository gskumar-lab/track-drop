#pragma once

#include <QObject>
#include <QString>

// Abstract folder picker so tests can inject a fake instead of D-Bus.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    virtual void pickDirectory(const QString &currentPath) = 0;

signals:
    void directorySelected(const QString &path);
    void failed(const QString &message);
};
