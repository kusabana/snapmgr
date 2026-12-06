#include "mainwindow.h"

#include <QApplication>
#include <QMessageBox>

#include <cstdlib>

#include <libvirt/virterror.h>

namespace {

void ignoreVirtError(void *, virErrorPtr) { }

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("snapmgr"));
    app.setStyle(QStringLiteral("Fusion"));

    virInitialize();
    virSetErrorFunc(nullptr, ignoreVirtError);

    const QStringList args = app.arguments().mid(1);
    QString uri = args.isEmpty() ? qEnvironmentVariable("LIBVIRT_DEFAULT_URI") : args.first();
    if (uri.isEmpty())
        uri = QStringLiteral("qemu:///system");

    virConnectPtr conn = virConnectOpen(uri.toUtf8().constData());
    virDomainPtr *domains = nullptr;
    const int count = conn ? virConnectListAllDomains(conn, &domains, 0) : -1;
    if (count < 0) {
        QMessageBox::critical(nullptr, QStringLiteral("snapmgr"),
                              QStringLiteral("Can't connect to %1.\n%2").arg(uri, Vm::lastError()));
        return 1;
    }

    MainWindow win(QList<virDomainPtr>(domains, domains + count));
    free(domains);
    win.resize(1200, 750);
    win.show();
    const int rc = app.exec();
    virConnectClose(conn);
    return rc;
}
