#include "spiceview.h"

#include "vm.h"

#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>

#include <spice-client.h>

namespace {

unsigned scancode(const QKeyEvent *e)
{
    static const QHash<int, unsigned> extended = { { 96, 0x11C },  { 97, 0x11D },  { 98, 0x135 },
                                                   { 99, 0x137 },  { 100, 0x138 }, { 102, 0x147 },
                                                   { 103, 0x148 }, { 104, 0x149 }, { 105, 0x14B },
                                                   { 106, 0x14D }, { 107, 0x14F }, { 108, 0x150 },
                                                   { 109, 0x151 }, { 110, 0x152 }, { 111, 0x153 },
                                                   { 125, 0x15B }, { 126, 0x15C }, { 127, 0x15D } };
    const int evdev = int(e->nativeScanCode()) - 8;
    return evdev > 0 && evdev < 89 ? unsigned(evdev) : extended.value(evdev);
}

int buttonCode(Qt::MouseButton b)
{
    switch (b) {
    case Qt::LeftButton:
        return SPICE_MOUSE_BUTTON_LEFT;
    case Qt::MiddleButton:
        return SPICE_MOUSE_BUTTON_MIDDLE;
    case Qt::RightButton:
        return SPICE_MOUSE_BUTTON_RIGHT;
    default:
        return 0;
    }
}

int buttonMask(const QSinglePointEvent *e)
{
    const Qt::MouseButtons b = e->buttons();
    return (b & Qt::LeftButton ? SPICE_MOUSE_BUTTON_MASK_LEFT : 0)
            | (b & Qt::MiddleButton ? SPICE_MOUSE_BUTTON_MASK_MIDDLE : 0)
            | (b & Qt::RightButton ? SPICE_MOUSE_BUTTON_MASK_RIGHT : 0);
}

} // namespace

void SpiceView::channelNew(SpiceSession *, SpiceChannel *channel, gpointer data)
{
    auto *v = static_cast<SpiceView *>(data);
    v->channels << SPICE_CHANNEL(g_object_ref(channel));
    g_signal_connect(channel, "open-fd", G_CALLBACK(channelOpenFd), v);
    if (SPICE_IS_MAIN_CHANNEL(channel)) {
        g_signal_connect(channel, "channel-event", G_CALLBACK(channelEvent), v);
    } else if (SPICE_IS_DISPLAY_CHANNEL(channel) && !v->display) {
        v->display = SPICE_DISPLAY_CHANNEL(channel);
        g_signal_connect(channel, "display-primary-create", G_CALLBACK(primaryCreate), v);
        g_signal_connect(channel, "display-primary-destroy", G_CALLBACK(primaryDestroy), v);
        g_signal_connect(channel, "display-invalidate", G_CALLBACK(invalidate), v);
        spice_channel_connect(channel);
    } else if (SPICE_IS_INPUTS_CHANNEL(channel)) {
        v->inputs = SPICE_INPUTS_CHANNEL(channel);
        spice_channel_connect(channel);
    }
}

void SpiceView::channelOpenFd(SpiceChannel *channel, gint, gpointer data)
{
    auto *v = static_cast<SpiceView *>(data);
    const int fd = v->openFd();
    if (fd >= 0)
        spice_channel_open_fd(channel, fd);
}

void SpiceView::channelEvent(SpiceChannel *, int event, gpointer data)
{
    auto *v = static_cast<SpiceView *>(data);
    if (event != SPICE_CHANNEL_OPENED)
        v->showMessage(QStringLiteral("Disconnected"));
}

void SpiceView::primaryCreate(SpiceChannel *, gint format, gint width, gint height, gint stride,
                              gint, gpointer imgdata, gpointer data)
{
    auto *v = static_cast<SpiceView *>(data);
    QImage::Format f = QImage::Format_Invalid;
    switch (format) {
    case SPICE_SURFACE_FMT_32_xRGB:
        f = QImage::Format_RGB32;
        break;
    case SPICE_SURFACE_FMT_32_ARGB:
        f = QImage::Format_ARGB32;
        break;
    case SPICE_SURFACE_FMT_16_555:
        f = QImage::Format_RGB555;
        break;
    case SPICE_SURFACE_FMT_16_565:
        f = QImage::Format_RGB16;
        break;
    }
    v->img = QImage(static_cast<uchar *>(imgdata), width, height, stride, f);
    v->update();
}

void SpiceView::primaryDestroy(SpiceChannel *, gpointer data)
{
    auto *v = static_cast<SpiceView *>(data);
    v->img = QImage();
    v->update();
}

void SpiceView::invalidate(SpiceChannel *, gint x, gint y, gint w, gint h, gpointer data)
{
    auto *v = static_cast<SpiceView *>(data);
    if (v->img.isNull())
        return;
    const QRect r = v->screenRect();
    const double sx = double(r.width()) / v->img.width(), sy = double(r.height()) / v->img.height();
    v->update(QRect(r.x() + int(x * sx) - 1, r.y() + int(y * sy) - 1, int(w * sx) + 3,
                    int(h * sy) + 3));
}

SpiceView::SpiceView(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

SpiceView::~SpiceView()
{
    disconnectSession();
}

void SpiceView::open(int key, const Vm *newVm, int index)
{
    disconnectSession();
    currentKey = key;
    vm = newVm;
    graphicsIndex = index;
    session = spice_session_new();
    g_signal_connect(session, "channel-new", G_CALLBACK(channelNew), this);
    const int fd = openFd();
    if (fd >= 0)
        spice_session_open_fd(session, fd);
}

int SpiceView::openFd()
{
    const int fd = vm->openGraphicsFd(graphicsIndex);
    if (fd < 0)
        showMessage(Vm::lastError());
    return fd;
}

void SpiceView::showMessage(const QString &text)
{
    disconnectSession();
    msg = text;
    update();
}

bool SpiceView::isOpen(int key) const
{
    return key == currentKey && session;
}

void SpiceView::disconnectSession()
{
    SpiceSession *s = session;
    for (SpiceChannel *c : channels) {
        g_signal_handlers_disconnect_by_data(c, this);
        g_object_unref(c);
    }
    channels.clear();
    session = nullptr;
    display = nullptr;
    inputs = nullptr;
    img = QImage();
    held.clear();
    if (s) {
        g_signal_handlers_disconnect_by_data(s, this);
        spice_session_disconnect(s);
        g_object_unref(s);
    }
}

QRect SpiceView::screenRect() const
{
    const QSize size = img.size().scaled(this->size(), Qt::KeepAspectRatio);
    return QRect((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(),
                 size.height());
}

void SpiceView::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setClipRect(e->rect());
    if (!img.isNull()) {
        const QRect r = screenRect();
        if (!r.contains(e->rect()))
            p.fillRect(e->rect(), Qt::black);
        p.setRenderHint(QPainter::SmoothPixmapTransform, r.size() != img.size());
        p.drawImage(r, img);
    } else {
        p.fillRect(e->rect(), Qt::black);
        p.setPen(Qt::gray);
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, msg);
    }
}

void SpiceView::mouseMoveEvent(QMouseEvent *e)
{
    if (img.isNull() || !inputs)
        return;
    const QRect r = screenRect();
    const QPointF pos = e->position();
    const int x = int((pos.x() - r.x()) * img.width() / r.width());
    const int y = int((pos.y() - r.y()) * img.height() / r.height());
    spice_inputs_channel_position(inputs, std::clamp(x, 0, img.width() - 1),
                                  std::clamp(y, 0, img.height() - 1), 0, buttonMask(e));
}

void SpiceView::mousePressEvent(QMouseEvent *e)
{
    const int button = buttonCode(e->button());
    if (inputs && button)
        spice_inputs_channel_button_press(inputs, button, buttonMask(e));
}

void SpiceView::mouseReleaseEvent(QMouseEvent *e)
{
    const int button = buttonCode(e->button());
    if (inputs && button)
        spice_inputs_channel_button_release(inputs, button, buttonMask(e));
}

void SpiceView::wheelEvent(QWheelEvent *e)
{
    const int dy = e->angleDelta().y();
    if (!inputs || !dy)
        return;
    const int button = dy > 0 ? SPICE_MOUSE_BUTTON_UP : SPICE_MOUSE_BUTTON_DOWN;
    spice_inputs_channel_button_press(inputs, button, buttonMask(e));
    spice_inputs_channel_button_release(inputs, button, buttonMask(e));
}

void SpiceView::keyPressEvent(QKeyEvent *e)
{
    const unsigned code = scancode(e);
    if (!code || !inputs)
        return;
    held.insert(code);
    spice_inputs_channel_key_press(inputs, code);
}

void SpiceView::keyReleaseEvent(QKeyEvent *e)
{
    const unsigned code = scancode(e);
    if (!code || !inputs)
        return;
    held.remove(code);
    spice_inputs_channel_key_release(inputs, code);
}

bool SpiceView::focusNextPrevChild(bool)
{
    return false;
}

void SpiceView::focusOutEvent(QFocusEvent *e)
{
    if (inputs) {
        for (unsigned code : held)
            spice_inputs_channel_key_release(inputs, code);
    }
    held.clear();
    QWidget::focusOutEvent(e);
}
