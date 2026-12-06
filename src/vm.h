#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <libvirt/libvirt.h>

struct Snapshot
{
    QString name;
    QString parent;
    qint64 created = 0;
};

class Vm : public QObject
{
    Q_OBJECT

public:
    static QString lastError();

    void setDomain(virDomainPtr domain) { dom = domain; }
    bool isNull() const { return !dom; }

    QString name() const;
    int state() const;
    int id() const;
    QString currentSnapshot() const;
    QList<Snapshot> snapshots() const;
    QStringList snapshotNames() const;
    int spiceIndex() const;
    int openGraphicsFd(int index) const;

    void start();
    void suspend();
    void shutdown();
    void destroy();
    void takeSnapshot(const QString &name);
    void revertToSnapshot(const QString &name);
    void deleteSnapshot(const QString &name);

Q_SIGNALS:
    void changed();
    void errorOccurred(const QString &message);

private:
    virDomainPtr dom = nullptr;
};
