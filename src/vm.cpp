#include "vm.h"

#include <QDomDocument>

#include <algorithm>
#include <cstdlib>

#include <libvirt/virterror.h>

namespace {

QDomElement xmlRoot(char *xml)
{
    QDomDocument doc;
    if (xml)
        doc.setContent(QByteArray(xml));
    free(xml);
    return doc.documentElement();
}

QList<virDomainSnapshotPtr> allSnapshots(virDomainPtr dom)
{
    virDomainSnapshotPtr *list = nullptr;
    const int n = virDomainListAllSnapshots(dom, &list, 0);
    const QList<virDomainSnapshotPtr> out(list, list + std::max(n, 0));
    free(list);
    return out;
}

} // namespace

QString Vm::lastError()
{
    return QString::fromUtf8(virGetLastErrorMessage());
}

QString Vm::name() const
{
    return QString::fromUtf8(virDomainGetName(dom));
}

int Vm::state() const
{
    int st = 0;
    if (virDomainGetState(dom, &st, nullptr, 0) < 0)
        return -1;
    return st;
}

int Vm::id() const
{
    virDomainPtr current = virDomainLookupByName(virDomainGetConnect(dom), virDomainGetName(dom));
    if (!current)
        return -1;
    const int id = int(virDomainGetID(current));
    virDomainFree(current);
    return id;
}

QString Vm::currentSnapshot() const
{
    virDomainSnapshotPtr current = virDomainSnapshotCurrent(dom, 0);
    if (!current)
        return { };
    const QString name = QString::fromUtf8(virDomainSnapshotGetName(current));
    virDomainSnapshotFree(current);
    return name;
}

QList<Snapshot> Vm::snapshots() const
{
    QList<Snapshot> out;
    for (virDomainSnapshotPtr s : allSnapshots(dom)) {
        const QDomElement e = xmlRoot(virDomainSnapshotGetXMLDesc(s, 0));
        virDomainSnapshotFree(s);
        out.append({ e.firstChildElement(QStringLiteral("name")).text(),
                     e.firstChildElement(QStringLiteral("parent"))
                             .firstChildElement(QStringLiteral("name"))
                             .text(),
                     e.firstChildElement(QStringLiteral("creationTime")).text().toLongLong() });
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Snapshot &a, const Snapshot &b) { return a.created < b.created; });
    return out;
}

QStringList Vm::snapshotNames() const
{
    QStringList out;
    for (virDomainSnapshotPtr s : allSnapshots(dom)) {
        out << QString::fromUtf8(virDomainSnapshotGetName(s));
        virDomainSnapshotFree(s);
    }
    out.sort();
    return out;
}

int Vm::spiceIndex() const
{
    const QString graphics = QStringLiteral("graphics");
    QDomElement g = xmlRoot(virDomainGetXMLDesc(dom, 0))
                            .firstChildElement(QStringLiteral("devices"))
                            .firstChildElement(graphics);
    for (int index = 0; !g.isNull(); g = g.nextSiblingElement(graphics), ++index) {
        if (g.attribute(QStringLiteral("type")) == QLatin1String("spice"))
            return index;
    }
    return -1;
}

int Vm::openGraphicsFd(int index) const
{
    return virDomainOpenGraphicsFD(dom, unsigned(index), VIR_DOMAIN_OPEN_GRAPHICS_SKIPAUTH);
}

void Vm::start()
{
    const int rc = state() == VIR_DOMAIN_PAUSED ? virDomainResume(dom) : virDomainCreate(dom);
    if (rc < 0)
        Q_EMIT errorOccurred(lastError());
    Q_EMIT changed();
}

void Vm::suspend()
{
    if (virDomainSuspend(dom) < 0)
        Q_EMIT errorOccurred(lastError());
    Q_EMIT changed();
}

void Vm::shutdown()
{
    if (virDomainShutdown(dom) < 0)
        Q_EMIT errorOccurred(lastError());
    Q_EMIT changed();
}

void Vm::destroy()
{
    if (virDomainDestroy(dom) < 0)
        Q_EMIT errorOccurred(lastError());
    Q_EMIT changed();
}

void Vm::takeSnapshot(const QString &name)
{
    const QString xml = QStringLiteral("<domainsnapshot><name>%1</name></domainsnapshot>")
                                .arg(name.toHtmlEscaped());
    virDomainSnapshotPtr snapshot = virDomainSnapshotCreateXML(dom, xml.toUtf8().constData(), 0);
    if (!snapshot)
        Q_EMIT errorOccurred(lastError());
    else
        virDomainSnapshotFree(snapshot);
    Q_EMIT changed();
}

void Vm::revertToSnapshot(const QString &name)
{
    virDomainSnapshotPtr snapshot =
            virDomainSnapshotLookupByName(dom, name.toUtf8().constData(), 0);
    if (!snapshot || virDomainRevertToSnapshot(snapshot, 0) < 0)
        Q_EMIT errorOccurred(lastError());
    if (snapshot)
        virDomainSnapshotFree(snapshot);
    Q_EMIT changed();
}

void Vm::deleteSnapshot(const QString &name)
{
    virDomainSnapshotPtr snapshot =
            virDomainSnapshotLookupByName(dom, name.toUtf8().constData(), 0);
    if (!snapshot || virDomainSnapshotDelete(snapshot, 0) < 0)
        Q_EMIT errorOccurred(lastError());
    if (snapshot)
        virDomainSnapshotFree(snapshot);
    Q_EMIT changed();
}
