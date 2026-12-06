#pragma once

#include <QImage>
#include <QList>
#include <QSet>
#include <QWidget>


struct _SpiceSession;
struct _SpiceChannel;
struct _SpiceDisplayChannel;
struct _SpiceInputsChannel;
class Vm;

class SpiceView : public QWidget {
    Q_OBJECT

public:
    explicit SpiceView(QWidget *parent = nullptr);
    ~SpiceView() override;

    void open(int key, const Vm *vm, int graphicsIndex);
    void showMessage(const QString &text);
    bool isOpen(int key) const;

protected:
    void paintEvent(QPaintEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    bool focusNextPrevChild(bool next) override;
    void focusOutEvent(QFocusEvent *e) override;

private:
    static void channelNew(_SpiceSession *session, _SpiceChannel *channel, void *data);
    static void channelOpenFd(_SpiceChannel *channel, int withTls, void *data);
    static void channelEvent(_SpiceChannel *channel, int event, void *data);
    static void primaryCreate(_SpiceChannel *channel, int format, int width, int height, int stride, int shmid,
                              void *imgdata, void *data);
    static void primaryDestroy(_SpiceChannel *channel, void *data);
    static void invalidate(_SpiceChannel *channel, int x, int y, int w, int h, void *data);

    void disconnectSession();
    int openFd();
    QRect screenRect() const;

    _SpiceSession *session = nullptr;
    _SpiceDisplayChannel *display = nullptr;
    _SpiceInputsChannel *inputs = nullptr;
    QList<_SpiceChannel *> channels;
    const Vm *vm = nullptr;
    int graphicsIndex = -1;
    int currentKey = -1;
    QString msg;
    QImage img;
    QSet<unsigned> held;
};
