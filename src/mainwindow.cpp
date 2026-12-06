#include "mainwindow.h"

#include "spiceview.h"

#include <QAction>
#include <QComboBox>
#include <QDateTime>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

MainWindow::MainWindow(const QList<virDomainPtr> &list, QWidget *parent)
    : QMainWindow(parent), domains(list)
{
    std::stable_sort(domains.begin(), domains.end(), [](virDomainPtr a, virDomainPtr b) {
        return QString::fromUtf8(virDomainGetName(a))
                       .compare(QString::fromUtf8(virDomainGetName(b)), Qt::CaseInsensitive)
                < 0;
    });

    connect(&vm, &Vm::errorOccurred, this, &MainWindow::showError);
    connect(&vm, &Vm::changed, this, &MainWindow::refresh);

    auto *combo = new QComboBox;
    for (virDomainPtr d : domains)
        combo->addItem(QString::fromUtf8(virDomainGetName(d)));
    auto *tools = new QToolBar;
    tools->setIconSize(QSize(16, 16));
    aRun = tools->addAction(QIcon::fromTheme(QIcon::ThemeIcon::MediaPlaybackStart,
                                             style()->standardIcon(QStyle::SP_MediaPlay)),
                            QStringLiteral("Run"), &vm, &Vm::start);
    aPause = tools->addAction(QIcon::fromTheme(QIcon::ThemeIcon::MediaPlaybackPause,
                                               style()->standardIcon(QStyle::SP_MediaPause)),
                              QStringLiteral("Pause"), &vm, &Vm::suspend);
    aOff = tools->addAction(QIcon::fromTheme(QIcon::ThemeIcon::SystemShutdown,
                                             style()->standardIcon(QStyle::SP_MediaStop)),
                            QStringLiteral("Shut down"), &vm, &Vm::shutdown);
    aKill = tools->addAction(QIcon::fromTheme(QIcon::ThemeIcon::ProcessStop,
                                              style()->standardIcon(QStyle::SP_BrowserStop)),
                             QStringLiteral("Force off"), &vm, &Vm::destroy);
    auto *top = new QHBoxLayout;
    top->setSpacing(2);
    top->addWidget(combo, 1);
    top->addWidget(tools);

    tree = new QTreeWidget;
    tree->setHeaderHidden(true);
    connect(tree, &QTreeWidget::itemSelectionChanged, this, &MainWindow::selectionChanged);

    table = new QTableWidget(2, 2);
    table->horizontalHeader()->hide();
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->setDefaultSectionSize(22);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->setItem(0, 0, new QTableWidgetItem(QStringLiteral("Name")));
    table->setItem(1, 0, new QTableWidgetItem(QStringLiteral("Created")));
    table->setItem(0, 1, new QTableWidgetItem);
    table->setItem(1, 1, new QTableWidgetItem);
    table->item(0, 0)->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
    table->item(1, 0)->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
    table->setFixedHeight(2 * 22 + 2 * table->frameWidth());

    auto *bSnap = new QPushButton(QStringLiteral("Take snapshot"));
    connect(bSnap, &QPushButton::clicked, this, &MainWindow::takeSnapshot);
    bRevert = new QPushButton(QStringLiteral("Revert"));
    connect(bRevert, &QPushButton::clicked, this, &MainWindow::revertSnapshot);
    bDelete = new QPushButton(QStringLiteral("Delete"));
    connect(bDelete, &QPushButton::clicked, this, &MainWindow::deleteSnapshot);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(bSnap);
    buttons->addWidget(bRevert);
    buttons->addWidget(bDelete);
    buttons->addStretch();

    auto *left = new QWidget;
    left->setEnabled(!domains.isEmpty());
    auto *col = new QVBoxLayout(left);
    col->setContentsMargins(4, 4, 0, 4);
    col->addLayout(top);
    col->addWidget(tree);
    col->addWidget(table);
    col->addLayout(buttons);

    view = new SpiceView;
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(view);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({ left->minimumSizeHint().width(), 10000 });
    setCentralWidget(split);

    connect(combo, &QComboBox::currentIndexChanged, this, &MainWindow::domainChanged);
    domainChanged(combo->currentIndex());

    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::refresh);
    timer->start(2000);
}

MainWindow::~MainWindow()
{
    for (virDomainPtr d : domains)
        virDomainFree(d);
}

void MainWindow::domainChanged(int index)
{
    vm.setDomain(domains.value(index));
    shown.reset();
    tree->clear();
    setWindowTitle(vm.isNull() ? QStringLiteral("snapmgr")
                               : vm.name() + QStringLiteral(" - snapmgr"));
    view->showMessage(vm.isNull() ? QStringLiteral("No virtual machines") : QString());
    refresh();
}

void MainWindow::refresh()
{
    if (vm.isNull())
        return;
    const int state = vm.state();
    if (state < 0) {
        view->showMessage(Vm::lastError());
        return;
    }
    const int id = vm.id();
    const bool active = id >= 0;
    const bool running = state == VIR_DOMAIN_RUNNING;
    aRun->setEnabled(!running);
    aPause->setEnabled(running);
    aOff->setEnabled(running);
    aKill->setEnabled(active);

    const std::pair now{ vm.snapshotNames(), vm.currentSnapshot() };
    if (shown != now) {
        rebuildTree(now.second);
        shown = now;
    }

    if (active && view->isOpen(id))
        return;
    const int display = active ? vm.spiceIndex() : -1;
    if (display < 0)
        view->showMessage({ });
    else
        view->open(id, &vm, display);
}

void MainWindow::rebuildTree(const QString &current)
{
    const QList<Snapshot> snaps = vm.snapshots();
    const QString previous = selected();
    tree->clear();
    QHash<QString, QTreeWidgetItem *> items;
    for (const Snapshot &s : snaps) {
        auto *item = new QTreeWidgetItem(QStringList{ s.name });
        item->setData(0, Qt::UserRole, s.created);
        items.insert(s.name, item);
    }
    for (const Snapshot &s : snaps) {
        if (QTreeWidgetItem *parent = items.value(s.parent))
            parent->addChild(items.value(s.name));
        else
            tree->addTopLevelItem(items.value(s.name));
    }
    if (QTreeWidgetItem *item = items.value(current)) {
        QFont bold = item->font(0);
        bold.setBold(true);
        item->setFont(0, bold);
    }
    tree->expandAll();
    tree->setCurrentItem(items.value(previous, items.value(current)));
    selectionChanged();
}

QString MainWindow::selected() const
{
    const QTreeWidgetItem *item = tree->currentItem();
    return item ? item->text(0) : QString();
}

void MainWindow::selectionChanged()
{
    const QTreeWidgetItem *item = tree->currentItem();
    bRevert->setEnabled(item);
    bDelete->setEnabled(item);
    table->item(0, 1)->setText(selected());
    table->item(1, 1)->setText(
            item ? QDateTime::fromSecsSinceEpoch(item->data(0, Qt::UserRole).toLongLong())
                            .toString(QStringLiteral("dd MMM yyyy HH:mm"))
                 : QString());
}

void MainWindow::takeSnapshot()
{
    const QString suggestion = QStringLiteral("snap-")
            + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString snap =
            QInputDialog::getText(this, QStringLiteral("Take snapshot"),
                                  QStringLiteral("Snapshot name"), QLineEdit::Normal, suggestion)
                    .trimmed();
    if (snap.isEmpty())
        return;
    view->showMessage(QStringLiteral("Taking snapshot %1...").arg(snap));
    view->repaint();
    vm.takeSnapshot(snap);
}

void MainWindow::revertSnapshot()
{
    view->showMessage(QStringLiteral("Restoring %1...").arg(selected()));
    view->repaint();
    vm.revertToSnapshot(selected());
}

void MainWindow::deleteSnapshot()
{
    vm.deleteSnapshot(selected());
}

void MainWindow::showError(const QString &message)
{
    QMessageBox::critical(this, QStringLiteral("snapmgr"), message);
}
