#pragma once

#include "vm.h"

#include <QMainWindow>

#include <optional>
#include <utility>

class QAction;
class QTableWidget;
class QPushButton;
class QTreeWidget;
class SpiceView;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const QList<virDomainPtr> &list, QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    void domainChanged(int index);
    void refresh();
    void rebuildTree(const QString &current);
    QString selected() const;
    void selectionChanged();
    void takeSnapshot();
    void revertSnapshot();
    void deleteSnapshot();
    void showError(const QString &message);

    QList<virDomainPtr> domains;
    Vm vm;
    std::optional<std::pair<QStringList, QString>> shown;

    QAction *aRun, *aPause, *aOff, *aKill;
    QTreeWidget *tree;
    QTableWidget *table;
    QPushButton *bRevert, *bDelete;
    SpiceView *view;
};
