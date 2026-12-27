#include "window.h"
#include "rapoo.h"
#include "usb_mice.h"
#include "binding_dialog.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QToolTip>
#include <QLineEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QSlider>
#include <QProgressBar>
#include <QGridLayout>
#include <QPointer>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>
#include <QCursor>
#include <cerrno>
#include <QBuffer>
#include <QImageReader>
#include <QFileDialog>
#include <QSocketNotifier>
#include <QEvent>
#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <unistd.h>
#endif
#include <algorithm>

namespace {
enum Page { Overview, Dpi, Buttons, Advanced, Polling, Profiles, Settings, DevicePicker };
enum Glyph { Mouse, Crosshair, Sliders, Wave, Gear, Layers, Refresh, BackIcon };

#ifdef Q_OS_LINUX
QString autostartPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + "/autostart/tuxclicker.desktop";
}

bool autostartEnabled() {
    const auto path = autostartPath();
    if (!QFileInfo::exists(path)) return false;
    QSettings entry(path, QSettings::IniFormat);
    return !entry.value("Desktop Entry/Hidden", false).toBool()
        && entry.value("Desktop Entry/X-GNOME-Autostart-enabled", true).toBool();
}

bool setAutostartEnabled(bool enabled) {
    const auto path = autostartPath();
    if (!enabled) return !QFileInfo::exists(path) || QFile::remove(path);

    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    const QString executable = QCoreApplication::applicationFilePath();
    // Desktop entry strings and quoted Exec arguments have separate escaping rules.
    auto escapeValue = [](QString value) {
        return value.replace("\\", "\\\\").replace("\n", "\\n")
            .replace("\r", "\\r").replace("\t", "\\t");
    };
    QString argument = executable;
    argument.replace("\\", "\\\\").replace("\"", "\\\"")
        .replace("$", "\\$").replace("`", "\\`").replace("%", "%%");
    const QString entry = "[Desktop Entry]\nType=Application\nName=TuxClicker\n"
        "Icon=tuxclicker\nTerminal=false\nStartupNotify=false\n"
        "TryExec=" + escapeValue(executable) + "\nExec="
        + escapeValue("\"" + argument + "\" --minimized") + "\n";
    QSaveFile file(path);
    const auto data = entry.toUtf8();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
#endif

QIcon icon(Glyph glyph, QColor color) {
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.scale(2, 2);
    switch (glyph) {
    case Mouse:
        painter.drawRoundedRect(QRectF(7, 3, 18, 26), 9, 9);
        painter.drawLine(QPointF(16, 5), QPointF(16, 13));
        break;
    case Crosshair:
        painter.drawEllipse(QPointF(16, 16), 9, 9);
        painter.drawLine(16,2,16,9); painter.drawLine(16,23,16,30);
        painter.drawLine(2,16,9,16); painter.drawLine(23,16,30,16);
        painter.drawPoint(16,16);
        break;
    case Sliders:
        for (int i=0; i<3; ++i) {
            int y = 7 + i*9, x = i == 1 ? 10 : 21;
            painter.drawLine(3,y,27,y);
            painter.setBrush(color); painter.drawEllipse(QPointF(x,y), 2, 2); painter.setBrush(Qt::NoBrush);
        }
        break;
    case Wave: {
        QPainterPath line;
        line.moveTo(2,16); line.lineTo(9,16); line.lineTo(13,5); line.lineTo(20,27); line.lineTo(24,16); line.lineTo(30,16);
        painter.drawPath(line);
        break;
    }
    case Gear:
        painter.drawEllipse(QPointF(16,16), 10,10); painter.drawEllipse(QPointF(16,16), 4,4);
        for(int i=0;i<8;++i) { painter.save(); painter.translate(16,16); painter.rotate(i*45); painter.drawLine(0,-10,0,-14); painter.restore(); }
        break;
    case Layers:
        for(int i=0;i<3;++i) painter.drawRoundedRect(QRectF(5+i*3,4+i*7,22-i*6,7),2,2);
        break;
    case Refresh:
        painter.drawArc(QRectF(5,5,22,22), 45*16, 300*16);
        painter.drawLine(QPointF(26,5),QPointF(26,12)); painter.drawLine(QPointF(26,12),QPointF(19,12));
        break;
    case BackIcon:
        painter.drawLine(25,16,6,16); painter.drawLine(6,16,14,8); painter.drawLine(6,16,14,24);
        break;
    }
    return QIcon(pixmap);
}

QIcon logoIcon(const QString &resource = ":/tuxclicker-tray.png") {
    const QPixmap logo(resource);
    QIcon result;
    // Use the complete artwork at each native tray size without adding
    // a second frame or extra margins.
    for (int size : {16, 18, 20, 22, 24, 28, 32, 40, 48, 64, 96, 128})
        result.addPixmap(logo.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    return result;
}

QLabel *label(const QString &text, const char *role = nullptr) {
    auto *value = new QLabel(text);
    value->setTextFormat(Qt::PlainText);
    if (role) value->setObjectName(role);
    return value;
}

QPushButton *button(const QString &text, const char *role = nullptr) {
    auto *value = new QPushButton(text);
    value->setCursor(Qt::PointingHandCursor);
    if (role) value->setObjectName(role);
    return value;
}

QFrame *card(QVBoxLayout **layout) {
    auto *frame = new QFrame;
    frame->setObjectName("card");
    *layout = new QVBoxLayout(frame);
    (*layout)->setContentsMargins(16, 12, 16, 12);
    (*layout)->setSpacing(8);
    return frame;
}

QComboBox *combo(const QList<Choice> &choices, const QVariant &value) {
    auto *box = new QComboBox;
    for (const auto &choice : choices) box->addItem(choice.label, choice.value);
    const int index = box->findData(value);
    if (index < 0) {
        box->addItem(value.isValid() ? "Current device value" : "Unavailable", value);
        box->setCurrentIndex(box->count() - 1);
    } else box->setCurrentIndex(index);
    return box;
}

QSpinBox *spin(int min, int max, int value, const QString &suffix = {}, int step = 1) {
    auto *box = new QSpinBox;
    box->setRange(min, max);
    box->setSingleStep(step);
    box->setSuffix(suffix);
    box->setValue(value);
    return box;
}

void row(QVBoxLayout *layout, const QString &title, QWidget *control, const QString &tooltip = {}) {
    auto *line = new QHBoxLayout;
    line->setSpacing(10);
    auto *name = label(title);
    line->addWidget(name);
    if (!tooltip.isEmpty()) {
        auto *info = label("?", "help");
        info->setAlignment(Qt::AlignCenter);
        info->setFixedSize(20,20);
        info->setToolTip(tooltip);
        info->setAccessibleName("About " + title);
        line->addWidget(info);
        name->setToolTip(tooltip);
    }
    line->addStretch(1);
    control->setMinimumWidth(150);
    line->addWidget(control);
    layout->addLayout(line);
}

QColor mix(const QColor &a, const QColor &b, double fraction) {
    return QColor::fromRgbF(a.redF()*(1-fraction)+b.redF()*fraction,
                            a.greenF()*(1-fraction)+b.greenF()*fraction,
                            a.blueF()*(1-fraction)+b.blueF()*fraction);
}

bool lightColor(const QColor &color) {
    return (color.red()*299 + color.green()*587 + color.blue()*114) / 1000 > 155;
}

QString profileGroup(const Device &device) { return "profiles/" + device.profileKey(); }

QImage trimAlpha(const QImage &source) {
    if (source.isNull() || !source.hasAlphaChannel()) return source;
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    int left=image.width(), top=image.height(), right=-1, bottom=-1;
    for (int y=0; y<image.height(); ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x=0; x<image.width(); ++x) if (qAlpha(row[x]) > 24) {
            left=qMin(left,x); top=qMin(top,y); right=qMax(right,x); bottom=qMax(bottom,y);
        }
    }
    return right >= left ? image.copy(QRect(QPoint(left,top),QPoint(right,bottom))) : source;
}

class MousePhoto : public QWidget {
public:
    MousePhoto(const QString &path, bool composite, bool both, const QColor &accent, QWidget *parent = nullptr)
        : QWidget(parent), showBoth(both), accentColor(accent) {
        const QImage image(path);
        if (composite && image.width() > image.height() * 1.3 && image.hasAlphaChannel()) {
            front = QPixmap::fromImage(trimAlpha(image.copy(0,0,image.width()/2,image.height())));
            back = QPixmap::fromImage(trimAlpha(image.copy(image.width()/2,0,image.width()-image.width()/2,image.height())));
        } else front = QPixmap::fromImage(trimAlpha(image));
        setMinimumSize(145, 180);
        setMaximumWidth(both ? 265 : 290);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void highlight(const ButtonCapability *binding) {
        shown = binding != nullptr;
        if (binding) { marker = binding->marker; underside = binding->underside; }
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.setRenderHint(QPainter::Antialiasing);
        if (front.isNull()) {
            painter.drawPixmap(QRect(width()/2-35,height()/2-35,70,70),icon(Mouse,accentColor).pixmap(70,70));
            return;
        }
        auto draw = [&](const QPixmap &photo, const QRect &area, bool rear) {
            if (photo.isNull()) return;
            QSize size = photo.size();
            const QSize limit(qMin(area.width(),photo.width()),qMin(qMin(area.height(),photo.height()),showBoth?290:300));
            size.scale(limit,Qt::KeepAspectRatio);
            QRect rect(QPoint(area.center().x()-size.width()/2,area.center().y()-size.height()/2), size);
            painter.drawPixmap(rect,photo);
            if (shown && underside == rear) {
                QPointF point(rect.x()+marker.x()*rect.width(),rect.y()+marker.y()*rect.height());
                painter.setPen(QPen(QColor(255,255,255,220),2));
                painter.setBrush(accentColor);
                painter.drawEllipse(point,8,8);
                painter.setPen(QPen(accentColor,2));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(point,13,13);
            }
        };
        if (showBoth && !back.isNull()) {
            if (underside && shown) draw(back,rect().adjusted(8,8,-8,-30),true);
            else draw(front,rect().adjusted(8,8,-8,-30),false);
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(QRect(0,height()-26,width(),26),Qt::AlignCenter,underside && shown ? "Underside" : "Top view");
        } else {
            draw(front,rect().adjusted(8,4,-8,-4),false);
            if(showBoth && shown && underside && back.isNull())
                painter.drawText(QRect(0,height()-25,width(),25),Qt::AlignCenter,"Underside image unavailable");
        }
    }
private:
    QPixmap front, back;
    bool showBoth, shown=false, underside=false;
    QColor accentColor;
    QPointF marker;
};

class BindingHover : public QObject {
public:
    BindingHover(QWidget *parent, MousePhoto *photo, const ButtonCapability &binding)
        : QObject(parent), photo(photo), binding(binding) {}
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (photo && (event->type()==QEvent::Enter || event->type()==QEvent::FocusIn)) photo->highlight(&binding);
        if (photo && event->type()==QEvent::Leave && watched==parent()) photo->highlight(nullptr);
        return QObject::eventFilter(watched,event);
    }
private:
    QPointer<MousePhoto> photo;
    ButtonCapability binding;
};

class NavCard : public QPushButton {
public:
    NavCard(const QString &title, const QString &description, Glyph glyph, const QColor &color) {
        setObjectName("navCard");
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(94);
        setAccessibleName(title);
        auto *line = new QHBoxLayout(this);
        line->setContentsMargins(18, 14, 18, 14);
        line->setSpacing(16);
        auto *symbol = new QLabel;
        symbol->setPixmap(::icon(glyph,color).pixmap(34,34));
        line->addWidget(symbol);
        auto *separator = new QFrame;
        separator->setObjectName("separator");
        separator->setFixedWidth(1);
        line->addWidget(separator);
        auto *copy = new QVBoxLayout;
        copy->setSpacing(4);
        copy->addWidget(label(title, "cardTitle"));
        if (!description.isEmpty()) copy->addWidget(label(description, "muted"));
        line->addLayout(copy,1);
        line->addWidget(label("›", "chevron"));
        for (QLabel *child : findChildren<QLabel *>()) child->setAttribute(Qt::WA_TransparentForMouseEvents);
        separator->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
};
}

Window::Window(bool demo, bool nagaPreview) : demoMode(demo || nagaPreview), settings("TuxClicker", nagaPreview ? "DemoNaga" : demo ? "Demo" : "TuxClicker") {
    setWindowTitle("TuxClicker");
    setWindowIcon(logoIcon());
    resize(1100, 740);
    setMinimumSize(850, 580);
    auto *root = new QWidget;
    root->setObjectName("root");
    auto *outer = new QHBoxLayout(root);
    outer->setContentsMargins(0,0,0,0);
    outer->setSpacing(0);

    auto *side = new QFrame;
    side->setObjectName("sidebar");
    side->setFixedWidth(226);
    auto *sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(15, 22, 15, 16);
    sideLayout->setSpacing(12);
    auto *brand = new QHBoxLayout;
    auto *logo = new QLabel;
    logo->setPixmap(windowIcon().pixmap(34,34));
    brand->addWidget(logo);
    brand->addWidget(label("TuxClicker", "brand"));
    brand->addStretch();
    sideLayout->addLayout(brand);
    sideLayout->addSpacing(16);
    auto *devicesHeader = new QHBoxLayout;
    auto *deviceHeading = label("DEVICES","section");
    devicesHeader->addWidget(deviceHeading,1);
    refresh = button("", "refresh");
    refresh->setIcon(icon(Refresh,QColor("#9ca6b4")));
    refresh->setIconSize(QSize(20,20));
    refresh->setFixedSize(30,30);
    refresh->setToolTip("Refresh devices");
    refresh->setAccessibleName("Refresh devices");
    connect(refresh,&QPushButton::clicked,this,[this]{scan();readDevice();});
    devicesHeader->addWidget(refresh);
    sideLayout->addLayout(devicesHeader);
    deviceList = new QListWidget;
    deviceList->setObjectName("devices");
    deviceList->setSelectionMode(QAbstractItemView::SingleSelection);
    deviceList->setSpacing(4);
    deviceList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    deviceList->setTextElideMode(Qt::ElideRight);
    deviceList->setUniformItemSizes(true);
    deviceList->setSelectionRectVisible(false);
    deviceList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(deviceList,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){
        const int index=deviceList->row(item);
        if(index==selected) {pendingDevice=-1;navigate(Overview);}
        else selectDevice(index);
    });
    connect(deviceList,&QListWidget::itemActivated,this,[this](QListWidgetItem *item){if(deviceList->row(item)==selected)navigate(Overview);});
    connect(deviceList,&QListWidget::customContextMenuRequested,this,[this](const QPoint &position){
        auto *item=deviceList->itemAt(position);
        if(!item || operation.isRunning()) return;
        const int index=deviceList->row(item);
        const Device device=devices[index];
        QMenu menu(this);
        auto *rename=menu.addAction("Rename device");
        auto *reset=menu.addAction("Reset device name");
        const auto *choice=menu.exec(deviceList->viewport()->mapToGlobal(position));
        if(choice==rename) {
            bool ok=false;
            QString name=QInputDialog::getText(this,"Rename device","Device name",QLineEdit::Normal,displayName(device),&ok).trimmed();
            if(ok && !name.isEmpty()) settings.setValue("names/"+device.profileKey(),name.left(80));
        } else if(choice==reset) settings.remove("names/"+device.profileKey());
        else return;
        refreshDeviceNames(); rebuild();
    });
    sideLayout->addWidget(deviceList, 1);
    auto *settingsButton = button("Settings", "sideButton");
    settingsButton->setIcon(icon(Gear, QColor("#9ca6b4")));
    connect(settingsButton, &QPushButton::clicked, this, [this] { navigate(Settings); });
    sideLayout->addWidget(settingsButton);
    outer->addWidget(side);

    auto *content = new QWidget;
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0,0,0,0);
    contentLayout->setSpacing(0);
    stack = new QStackedWidget;
    contentLayout->addWidget(stack,1);
    status = label("", "status");
    status->setWordWrap(true);
    status->setContentsMargins(28, 10, 28, 10);
    contentLayout->addWidget(status);
    outer->addWidget(content,1);
    setCentralWidget(root);

    network = new QNetworkAccessManager(this);
    tray = new QSystemTrayIcon(logoIcon(), this);
    tray->setToolTip("TuxClicker");
    trayMenu = new QMenu(this);
    trayMenu->addAction("Open TuxClicker", this, &Window::openWindow);
    trayProfiles = trayMenu->addMenu("Profiles");
    trayMenu->addSeparator();
    trayMenu->addAction("Quit", this, [this] {
        quitting = true;
        QApplication::quit();
    });
    tray->setContextMenu(trayMenu);
    connect(tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) openWindow();
    });
    if (!demoMode && QSystemTrayIcon::isSystemTrayAvailable()) tray->show();

    connect(deviceList, &QListWidget::currentRowChanged, this, [this](int index){selectDevice(index);});
    connect(&operation, &QFutureWatcher<Result>::finished, this, &Window::finishOperation);
    connect(&discovery, &QFutureWatcher<QList<Device>>::finished, this, [this] {
        const auto found = discovery.result();
        if (operation.isRunning()) return;
        if (found == devices) {
            if (devices.isEmpty()) setStatus("Connect a supported mouse or receiver.");
            return;
        }
        const Device previous = selected >= 0 && selected < devices.size() ? devices[selected] : Device{};
        devices = found;
        const int next = devices.indexOf(previous);
        if(next>=0 && previous.backend=="logitech") devices[next].name=previous.name;
        {
            QSignalBlocker blocker(deviceList);
            deviceList->clear();
            for (const auto &device : devices) {
                auto *item = new QListWidgetItem(icon(Mouse, accent), displayName(device));
                item->setToolTip(displayName(device));
                item->setSizeHint(QSize(0, 48));
                deviceList->addItem(item);
            }
            deviceList->setCurrentRow(next >= 0 ? next : (devices.isEmpty() ? -1 : 0));
        }
        if (next >= 0) { selected = next; refreshDeviceNames(); updateTray(); if(currentPage==DevicePicker)rebuild(); return; }
        selectDevice(deviceList->currentRow());
    });
    discoveryTimer.setTimerType(Qt::VeryCoarseTimer);
    discoveryTimer.setInterval(5000);
    connect(&discoveryTimer, &QTimer::timeout, this, &Window::scan);
    refreshTimer.setTimerType(Qt::VeryCoarseTimer);
    refreshTimer.setInterval(20000);
    connect(&refreshTimer, &QTimer::timeout, this, [this] {
        if (isVisible() && (currentPage == Overview || currentPage == Profiles) && error.isEmpty() && selected >= 0) readDevice();
    });
    theme();
    if (demoMode) {
        devices = {nagaPreview ? Device{"razer","demo","Razer Naga X","demo","Wired",0x1532,0x96} : demoDevice()};
        deviceList->addItem(new QListWidgetItem(icon(Mouse, accent), displayName(devices[0])));
        deviceList->item(0)->setSizeHint(QSize(0,48));
        deviceList->setCurrentRow(0);
    } else {
        rebuild();
        setStatus("Searching for supported devices…");
        scan();
        discoveryTimer.start();
        refreshTimer.start();
    }
}

Window::~Window() {
    stopStatusListener();
    discovery.waitForFinished();
    operation.waitForFinished();
}

void Window::openWindow() {
    showNormal();
    raise();
    activateWindow();
}

void Window::closeEvent(QCloseEvent *event) {
    if (!quitting && tray->isVisible() && settings.value("closeToTray", true).toBool()) {
        event->ignore();
        hide();
        discoveryTimer.setInterval(15000);
        refreshTimer.stop();
    } else {
        event->accept();
        QApplication::quit();
    }
}

void Window::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    if (!demoMode) {
        discoveryTimer.setInterval(5000);
        refreshTimer.start();
        scan();
    }
}

void Window::scan() {
    if (!demoMode && !discovery.isRunning() && !operation.isRunning())
        discovery.setFuture(QtConcurrent::run(discoverDevices));
}

void Window::selectDevice(int index,bool readNow) {
    if (operation.isRunning()) {
        if(index>=0 && index!=selected) {
            pendingDevice=index;
            QSignalBlocker block(deviceList);
            deviceList->setCurrentRow(selected);
        } else if(index==selected) navigate(Overview);
        return;
    }
    selected = index;
    stopStatusListener();
    profileSlot=-1; profileNames.clear(); connection.clear();
    supportedRates.clear();
    onboardStages=readOnlyDpi=false;
    values.clear();
    battery = -1;
    error.clear();
    activeProfile.clear();
    if (selected < 0 || selected >= devices.size()) {
        selected = -1;
        currentPage = Overview;
        setStatus("Connect a supported mouse or receiver.");
        rebuild();
        return;
    }
    currentPage = Overview;
    const auto &device=devices[selected];
    const QString migrationKey="migrated/"+device.profileKey();
    if(!settings.value(migrationKey,false).toBool() && device.legacyProfileKey()!=device.profileKey()) {
        settings.beginGroup("profiles/"+device.legacyProfileKey());
        QVariantMap old;
        for(const auto &name:settings.childKeys())old[name]=settings.value(name);
        settings.endGroup();
        for(auto it=old.cbegin();it!=old.cend();++it) {
            const QString key=profileGroup(device)+"/"+it.key();
            if(!settings.contains(key))settings.setValue(key,it.value());
        }
        settings.setValue(migrationKey,true);
    }
    if (demoMode) {
        if(device.backend=="razer") {
            const QVariantList dpi{400,800,1600,3200,6400};
            values={{"dpiX",dpi},{"dpiY",dpi},{"dpiIndex",2},{"polling",1000},
                    {"wheelLight",75},{"sideLight",75}};
        } else {
            values = demoValues();
            battery = 87;
            profileSlot=0; profileNames={"Default","FPS","","","","","",""};
            connection="Wireless";
            demoProfiles.clear();demoProfiles[0]=values;
            demoProfiles[1]=values;demoProfiles[1]["dpiIndex"]=1;
        }
        setStatus("Demo mode · changes are local to this preview");
        rebuild();
    } else {
        listenForStatus();
        rebuild();
        if(readNow) readDevice();
    }
}

void Window::readDevice() {
    if (selected < 0 || operation.isRunning() || demoMode) return;
    const Device device = devices[selected];
    error.clear();
    startOperation([device]{return backendFor(device).read(device);},"Reading device settings…");
}

void Window::startOperation(const std::function<Result()> &work, const QString &message) {
    if (operation.isRunning()) return;
    setStatus(message);
    stack->setEnabled(false);
    refresh->setEnabled(false);
    trayProfiles->setEnabled(false);
    operation.setFuture(QtConcurrent::run(work));
}

void Window::apply(const QVariantMap &patch, const QString &profile) {
    if (selected < 0 || operation.isRunning() || patch.isEmpty()) return;
    if (demoMode) {
        const QVariantMap previous=values;
        for (auto it = patch.cbegin(); it != patch.cend(); ++it) values[it.key()] = it.value();
        if(profileSlot>=0) demoProfiles[profileSlot]=values;
        activeProfile = profile;
        notifyChanges(previous,profileSlot);
        setStatus("Demo mode · settings updated locally");
        rebuild();
        return;
    }
    const Device device = devices[selected];
    pendingProfile = profile;
    const int slot=profileSlot;
    startOperation([device,patch,slot]{return backendFor(device).apply(device,patch,slot);},"Applying settings to device…");
}

void Window::finishOperation() {
    const QVariantMap previous=values;
    const int previousSlot=profileSlot;
    const auto result = operation.result();
    values = result.values;
    supportedRates=result.rates;
    onboardStages=result.onboardStages;
    readOnlyDpi=result.readOnlyDpi;
    if(!result.model.isEmpty() && selected>=0) {
        devices[selected].name=result.model;
        refreshDeviceNames();
    }
    if(values.isEmpty() && !result.error.isEmpty() && selected>=0 && devices[selected].backend!="rapoo")
        currentPage=Overview;
    if (result.profileSlot >= 0) profileSlot = result.profileSlot;
    if (!result.profileNames.isEmpty()) profileNames = result.profileNames;
    if(selected>=0 && profileSlot>=0 && !profileNames.isEmpty()) {
        knownProfiles[devices[selected].profileKey()]=profileNames;
        knownSlots[devices[selected].profileKey()]=profileSlot;
    }
    if (!result.connection.isEmpty()) connection = result.connection;
    if (result.battery >= 0 || (selected>=0 && devices[selected].backend!="rapoo")) battery = result.battery;
    error = result.error;
    if (!pendingProfile.isEmpty() && error.isEmpty()) activeProfile = pendingProfile;
    else if (!activeProfile.isEmpty() && selected >= 0) {
        const auto saved = settings.value(profileGroup(devices[selected]) + "/" + activeProfile).toMap();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) {
            if (values.value(it.key()) != it.value()) {
                activeProfile.clear();
                break;
            }
        }
    }
    if (!error.isEmpty()) activeProfile.clear();
    else {
        notifyChanges(previous,previousSlot);
        if(statusFd<0 && !demoMode)listenForStatus();
    }
    pendingProfile.clear();
    setStatus(error.isEmpty() ? "Device settings synchronized" : error, !error.isEmpty());
    stack->setEnabled(true);
    refresh->setEnabled(true);
    trayProfiles->setEnabled(true);
    rebuild();
    if(pendingDevice>=0) {
        const int next=pendingDevice;pendingDevice=-1;
        if(next<devices.size() && next!=selected)deviceList->setCurrentRow(next);
    }
    if (!isVisible() && !error.isEmpty() && tray->isVisible())
        tray->showMessage("TuxClicker", error, QSystemTrayIcon::Warning);
}

void Window::setStatus(const QString &text, bool isError) {
    status->setText(text);
    status->setStyleSheet(isError ? "color:#e07878;" : "");
}

void Window::navigate(int pageIndex) {
    if (operation.isRunning() && pageIndex!=Overview) return;
    animateNext = pageIndex != currentPage;
    currentPage = pageIndex;
    rebuild();
}

void Window::rebuild() {
    while (stack->count()) {
        QWidget *old = stack->widget(0);
        stack->removeWidget(old);
        old->deleteLater();
    }
    QWidget *widget = nullptr;
    switch (currentPage) {
    case Dpi: widget = dpiPage(); break;
    case Buttons: widget = buttonsPage(); break;
    case Advanced: widget = advancedPage(); break;
    case Polling: widget = pollingPage(); break;
    case Profiles: widget = profilesPage(); break;
    case Settings: widget = settingsPage(); break;
    case DevicePicker: widget = devicesPage(); break;
    default: widget = overview(); break;
    }
    stack->addWidget(widget);
    if (animateNext && settings.value("animations",true).toBool() && isVisible()) {
        auto *effect=new QGraphicsOpacityEffect(widget);
        widget->setGraphicsEffect(effect);
        auto *animation=new QPropertyAnimation(effect,"opacity",effect);
        animation->setDuration(150);
        animation->setStartValue(0.35);
        animation->setEndValue(1.0);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation,&QPropertyAnimation::finished,widget,[widget]{QTimer::singleShot(0,widget,[widget]{widget->setGraphicsEffect(nullptr);});});
        animation->start();
    }
    animateNext=false;
    updateTray();
    updateTrayIcon();
}

QWidget *Window::page(const QString &title, const QString &subtitle, QVBoxLayout **layout, bool back) {
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *body = new QWidget;
    *layout = new QVBoxLayout(body);
    (*layout)->setContentsMargins(26, 17, 26, 18);
    (*layout)->setSpacing(10);
    if (back) {
        auto *backButton = button("Devices", "back");
        backButton->setIcon(icon(BackIcon, foreground));
        backButton->setIconSize(QSize(16,16));
        backButton->setFixedHeight(24);
        connect(backButton, &QPushButton::clicked, this, &Window::goToDevices);
        (*layout)->addWidget(backButton,0,Qt::AlignLeft);
    }
    (*layout)->addWidget(label(title, "heading"));
    if (!subtitle.isEmpty()) {
        auto *sub = label(subtitle, "muted");
        sub->setWordWrap(true);
        (*layout)->addWidget(sub);
    }
    scroll->setWidget(body);
    return scroll;
}

QWidget *Window::overview() {
    auto *scroll=new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    scroll->setWidget(body);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(30, 28, 30, 25);
    layout->setSpacing(22);
    if (selected < 0) {
        layout->addWidget(label("Mouse Manager", "heading"));
        layout->addStretch();
        auto *emptyIcon = new QLabel;
        emptyIcon->setPixmap(icon(Mouse, accent).pixmap(76,76));
        emptyIcon->setAlignment(Qt::AlignCenter);
        layout->addWidget(emptyIcon);
        auto *title = label("No supported mouse connected", "cardTitle");
        title->setAlignment(Qt::AlignCenter);
        layout->addWidget(title);
        auto *description = label("Connect a supported USB mouse or receiver.\nDevice settings appear here when the configuration interface is available.", "muted");
        description->setAlignment(Qt::AlignCenter);
        description->setWordWrap(true);
        layout->addWidget(description);
        auto *retry = button("Scan for devices", "primary");
        retry->setMaximumWidth(200);
        connect(retry, &QPushButton::clicked, this, &Window::scan);
        layout->addWidget(retry, 0, Qt::AlignHCenter);
        layout->addStretch(2);
        return scroll;
    }

    auto *header = new QHBoxLayout;
    auto *heading = label(displayName(devices[selected]), "heading");
    heading->setWordWrap(true);
    header->addWidget(heading,1);
    auto *connectionLabel = label(connection.isEmpty()?devices[selected].connection:connection, "connection");
    header->addWidget(connectionLabel);
    auto *batterySymbol = new QLabel;
    QPixmap batteryPixmap(34, 22);
    batteryPixmap.fill(Qt::transparent);
    {
        QPainter painter(&batteryPixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(muted, 2));
        painter.drawRoundedRect(QRectF(2, 4, 27, 14), 3, 3);
        painter.drawLine(QPointF(31, 9), QPointF(31, 13));
        if (battery >= 0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(battery <= 15 ? QColor("#e1765c") : QColor("#50c880"));
            painter.drawRoundedRect(QRectF(5, 7, 21 * battery / 100.0, 8), 1, 1);
        }
    }
    batterySymbol->setPixmap(batteryPixmap);
    header->addWidget(batterySymbol);
    auto *charge = label(battery < 0 ? "—" : QString("%1%").arg(battery), "battery");
    charge->setToolTip(battery < 0 ? "Waiting for an unsolicited battery report. The receiver may only report when mouse state changes." : "Last battery status reported by the device");
    header->addWidget(charge);
    const auto &device=devices[selected];
    const auto &adapter=backendFor(device);
    if(device.backend!="rapoo" && battery<0) {
        batterySymbol->hide();
        charge->hide();
    }
    layout->addLayout(header);
    if (demoMode) layout->addWidget(label("DEMO DEVICE", "section"));
    else if (values.isEmpty()) {
        auto *message = label(error.isEmpty() ? "Reading the mouse configuration…" : error, "muted");
        message->setWordWrap(true);
        layout->addWidget(message);
    }

    auto *main = new QHBoxLayout;
    main->setSpacing(26);
    auto *imageColumn = new QVBoxLayout;
    imageColumn->setSpacing(8);
    auto *overviewPhoto=new MousePhoto(deviceImage(devices[selected]),deviceImageIsComposite(devices[selected]),false,accent);
    overviewPhoto->setFixedSize(205,310);
    imageColumn->addStretch(1);
    imageColumn->addWidget(overviewPhoto,0,Qt::AlignHCenter);
    auto *caption = label(displayName(devices[selected]), "muted");
    caption->setAlignment(Qt::AlignCenter);
    imageColumn->addWidget(caption);
    auto *fetch=button("Fetch image…","quiet");
    fetch->setToolTip("Download an official product image or choose a local image");
    connect(fetch,&QPushButton::clicked,this,&Window::fetchImage);
    imageColumn->addWidget(fetch,0,Qt::AlignHCenter);
    QString profileName=profileSlot>=0?profileNames.value(profileSlot):QString();
    if(profileName.isEmpty()) profileName=activeProfile;
    auto *profile=button(profileName.isEmpty()?"Profiles":"Profile: "+profileName,"quiet");
    profile->setIcon(icon(Layers,accent));
    profile->setEnabled(!values.isEmpty());
    connect(profile,&QPushButton::clicked,this,[this]{navigate(Profiles);});
    imageColumn->addWidget(profile,0,Qt::AlignHCenter);
    imageColumn->addStretch(1);
    main->addLayout(imageColumn, 4);
    auto *cards = new QVBoxLayout;
    cards->setSpacing(16);
    cards->addStretch(1);
    const auto x = values.value("dpiX").toList();
    int index = values.value("dpiIndex", -1).toInt();
    QString dpi = index >= 0 && index < x.size() ? QString("%1 DPI").arg(x[index].toInt()) : "DPI stages";
    const QString polling = values.contains("polling") ? QString("%1 Hz").arg(values["polling"].toInt()) : "Report frequency";
    const auto advanced=adapter.advanced();
    const bool lighting=device.backend=="razer";
    const bool hasAdvanced=std::any_of(advanced.cbegin(),advanced.cend(),[this](const Setting &s){return values.contains(s.key);});
    const QList<QString> descriptions{dpi, "Configure buttons", lighting?"Wheel and thumb grid lighting":"Sensor and power settings", polling};
    const QList<QString> titles{"DPI", "Button Binding", "Advanced", "Polling Rate"};
    const QList<Glyph> glyphs{Crosshair, Mouse, Sliders, Wave};
    const QList<int> pages{Dpi, Buttons, Advanced, Polling};
    for (int i = 0; i < titles.size(); ++i) {
        if(pages[i]==Buttons && adapter.buttons().isEmpty()) continue;
        if(pages[i]==Advanced && !hasAdvanced) continue;
        if(pages[i]==Dpi && !values.isEmpty() && x.isEmpty()) continue;
        if(pages[i]==Polling && !values.isEmpty() && !values.contains("polling")) continue;
        auto *tile = new NavCard(titles[i], descriptions[i], glyphs[i], foreground);
        tile->setEnabled(!values.isEmpty());
        connect(tile, &QPushButton::clicked, this, [this, p=pages[i]] { navigate(p); });
        cards->addWidget(tile);
    }
    cards->addStretch(1);
    main->addLayout(cards, 6);
    layout->addLayout(main,1);
    return scroll;
}

void Window::addApply(QVBoxLayout *layout, const std::function<QVariantMap()> &collect, bool enabled) {
    auto *applyButton = button("Apply changes", "primary");
    applyButton->setEnabled(enabled);
    connect(applyButton, &QPushButton::clicked, this, [this, collect] { apply(collect()); });
    layout->addWidget(applyButton, 0, Qt::AlignRight);
    layout->addStretch(1);
}

QWidget *Window::dpiPage() {
    QVBoxLayout *layout;
    const bool live=devices[selected].backend=="logitech" && !onboardStages;
    auto *widget = page("DPI", onboardStages ? "Select a DPI stage stored in the active onboard profile."
        : readOnlyDpi ? "The Superstrike reports live DPI but requires onboard settings to change it."
        : live ? "Adjust the current sensitivity in host mode." : "Adjust sensitivity for each DPI stage.", &layout);
    const auto x = values.value("dpiX").toList(), y = values.value("dpiY").toList();
    if (x.isEmpty() || x.size() != y.size()) {
        layout->addWidget(label("DPI configuration is unavailable on this device.", "muted"));
        layout->addStretch(); return widget;
    }
    QVBoxLayout *form;
    layout->addWidget(card(&form));
    form->setSpacing(3);
    const auto caps = backendFor(devices[selected]).dpiCapabilities();
    if(onboardStages) {
        auto *stage=new QComboBox;
        for(int i=0;i<x.size();++i) stage->addItem(QString("Stage %1 · %2 DPI").arg(i+1).arg(x[i].toInt()));
        stage->setCurrentIndex(values.value("dpiIndex").toInt());
        row(form,"Active stage",stage);
        addApply(layout,[stage,x,y]{
            return QVariantMap{{"dpiX",x},{"dpiY",y},{"dpiIndex",stage->currentIndex()}};
        });
        return widget;
    }
    if(readOnlyDpi) {
        form->addWidget(label(QString("%1 DPI").arg(x.first().toInt()),"cardTitle"));
        layout->addStretch();
        return widget;
    }
    auto *count=spin(1,live?1:caps.stages,x.size());
    count->setObjectName("dpiInput");
    if(!live) row(form,"Number of stages",count); else { count->setParent(widget); count->hide(); }
    auto *active=new QComboBox;
    active->setObjectName("dpiInput");
    if(!live) row(form,"Active stage",active); else { active->setParent(widget); active->hide(); }
    QList<QSpinBox *> inputs;
    QList<QWidget *> lines;
    for(int i=0;i<count->maximum();++i) {
        auto *stage=new QWidget;
        auto *stageLayout=new QVBoxLayout(stage);
        stageLayout->setContentsMargins(0,0,0,0);
        stageLayout->setSpacing(2);
        auto *value=spin(caps.minimum,caps.maximum,i<x.size()?x[i].toInt():qBound(caps.minimum,800,caps.maximum)," DPI",caps.step);
        value->setObjectName("dpiInput");
        row(stageLayout,live?"Sensitivity":QString("Stage %1").arg(i+1),value);
        auto *slider=new QSlider(Qt::Horizontal);
        slider->setFixedHeight(25);
        slider->setRange(caps.minimum/caps.step,caps.maximum/caps.step);
        slider->setValue(value->value()/caps.step);
        slider->setSingleStep(1);
        slider->setPageStep(qMax(1,100/caps.step));
        slider->setAccessibleName(QString("Stage %1 DPI").arg(i+1));
        connect(slider,&QSlider::valueChanged,value,[value,caps](int v){value->setValue(v*caps.step);});
        connect(value,qOverload<int>(&QSpinBox::valueChanged),slider,[slider,caps](int v){QSignalBlocker block(slider);slider->setValue(v/caps.step);});
        connect(value,&QSpinBox::editingFinished,value,[value,caps]{
            value->setValue(qBound(caps.minimum,((value->value()+caps.step/2)/caps.step)*caps.step,caps.maximum));
        });
        stageLayout->addWidget(slider);
        inputs.append(value); lines.append(stage);
        form->addWidget(stage);
    }
    auto changeCount=[active,lines](int n){
        int old=active->currentIndex(); active->clear();
        for(int i=0;i<lines.size();++i){lines[i]->setVisible(i<n);if(i<n)active->addItem(QString("Stage %1").arg(i+1));}
        active->setCurrentIndex(qBound(0,old,n-1));
    };
    changeCount(count->value());
    active->setCurrentIndex(values.value("dpiIndex").toInt());
    connect(count,qOverload<int>(&QSpinBox::valueChanged),active,changeCount);
    const bool segmented=devices[selected].backend=="atk";
    addApply(layout,[count,active,inputs,caps,segmented]{
        QVariantList xList,yList;
        for(int i=0;i<count->value();++i){
            const int v=inputs[i]->value();
            const int step=segmented && v>10000?(v>30000?100:50):caps.step;
            const int dpi=qBound(caps.minimum,((v+step/2)/step)*step,caps.maximum);
            xList.append(dpi);
            yList.append(dpi);
        }
        return QVariantMap{{"dpiX",xList},{"dpiY",yList},{"dpiIndex",active->currentIndex()}};
    });
    return widget;
}

QWidget *Window::buttonsPage() {
    QVBoxLayout *layout;
    auto *widget = page("Button Binding", "Assign a single hardware action to each physical button.", &layout);
    auto *content=new QHBoxLayout;
    content->setSpacing(16);
    auto *photo=new MousePhoto(deviceImage(devices[selected]),deviceImageIsComposite(devices[selected]),true,accent);
    content->addStretch(1);
    photo->setFixedSize(185,330);
    content->addWidget(photo,0,Qt::AlignTop);
    auto *right=new QVBoxLayout;
    right->setSpacing(10);
    QVBoxLayout *form;
    auto *frame=card(&form);
    frame->setMinimumWidth(330);
    frame->setMaximumWidth(420);
    right->addWidget(frame);
    content->addLayout(right,2);
    content->addStretch(1);
    layout->addLayout(content);
    QMap<QString,QPushButton *> controls;
    const auto &backend=backendFor(devices[selected]);
    const auto choices=backend.actions();
    for(const auto &binding:backend.buttons()) {
        if(!values.contains(binding.key)) continue;
        auto *item=new QWidget;
        auto *line=new QHBoxLayout(item);
        line->setContentsMargins(0,0,0,0);
        line->setSpacing(12);
        auto *title=label(binding.label);
        line->addWidget(title,1);
        auto *control=button(bindingLabel(choices,values.value(binding.key)),"mapping");
        control->setProperty("binding",values.value(binding.key));
        control->setFixedWidth(174);
        control->setEnabled(binding.writable);
        control->setToolTip(binding.writable?"Choose an input, keyboard key or action":"Primary click is protected");
        line->addWidget(control);
        form->addWidget(item);
        auto *hover=new BindingHover(item,photo,binding);
        item->installEventFilter(hover);
        title->installEventFilter(hover);
        control->installEventFilter(hover);
        if(binding.writable) {
            controls[binding.key]=control;
            connect(control,&QPushButton::clicked,this,[this,control,choices,photo,binding]{
                QPointer<QPushButton> target(control);
                QPointer<MousePhoto> image(photo);
                const int slot=profileSlot;
                photo->highlight(&binding);
                const QVariant chosen=chooseBinding(this,choices,control->property("binding"));
                if(target && chosen.isValid() && slot==profileSlot){
                    target->setProperty("binding",chosen);
                    target->setText(bindingLabel(choices,chosen));
                }
                if(image)image->highlight(nullptr);
            });
        }
    }
    addApply(right,[controls]{
        QVariantMap patch;
        for(auto it=controls.cbegin();it!=controls.cend();++it)patch[it.key()]=it.value()->property("binding");
        return patch;
    },!controls.isEmpty());
    layout->addStretch(1);
    return widget;
}

QWidget *Window::advancedPage() {
    QVBoxLayout *layout;
    auto *widget=page("Advanced", devices[selected].backend=="razer"?
        "Adjust the brightness of each lighting zone.":"Tune sensor behavior, responsiveness and power management.",&layout);
    QVBoxLayout *form;
    layout->addWidget(card(&form));
    form->setSpacing(5);
    QMap<QString,std::function<QVariant()>> controls;
    QMap<QString,std::function<void(const QVariant &)>> setters;
    const auto &backend=backendFor(devices[selected]);
    for(const Setting &setting:backend.advanced()) {
        if (!values.contains(setting.key)) continue;
        QWidget *control;
        if(setting.toggle) {
            auto *check=new QCheckBox("Enabled");
            check->setChecked(values.value(setting.key).toBool());
            controls[setting.key]=[check]{return QVariant(check->isChecked());};
            setters[setting.key]=[check](const QVariant &value){check->setChecked(value.toBool());};
            control=check;
        } else if(!setting.choices.isEmpty()) {
            auto *box=combo(setting.choices,values.value(setting.key));
            controls[setting.key]=[box]{return box->currentData();};
            setters[setting.key]=[box](const QVariant &value){const int i=box->findData(value);if(i>=0)box->setCurrentIndex(i);};
            control=box;
        } else {
            auto *box=spin(setting.minimum,setting.maximum,values.value(setting.key).toInt(),setting.suffix,setting.step);
            controls[setting.key]=[box]{return QVariant(box->value());};
            setters[setting.key]=[box](const QVariant &value){box->setValue(value.toInt());};
            control=box;
        }
        control->setObjectName("advancedControl");
        row(form,setting.label,control,setting.tooltip);
    }
    if(controls.isEmpty()) form->addWidget(label("No advanced settings were returned by the firmware.","muted"));
    auto *reset=button("Reset to defaults","quiet");
    reset->setVisible(!backend.advancedDefaults().isEmpty());
    reset->setEnabled(!controls.isEmpty() && !backend.advancedDefaults().isEmpty());
    reset->setToolTip("Restore TuxClicker's advanced defaults; apply to save");
    connect(reset,&QPushButton::clicked,this,[this,setters,defaults=backend.advancedDefaults()]{
        for(auto it=defaults.cbegin();it!=defaults.cend();++it)
            if(setters.contains(it.key()))setters.value(it.key())(it.value());
        setStatus("Advanced defaults selected. Apply changes to save.");
    });
    auto *footer=new QHBoxLayout;
    footer->addWidget(reset);
    footer->addStretch();
    auto *applyButton=button("Apply changes","primary");
    applyButton->setEnabled(!controls.isEmpty());
    connect(applyButton,&QPushButton::clicked,this,[this,controls]{
        QVariantMap patch;
        for(auto it=controls.cbegin();it!=controls.cend();++it)patch[it.key()]=it.value()();
        apply(patch);
    });
    footer->addWidget(applyButton);
    layout->addLayout(footer);
    layout->addStretch(1);
    return widget;
}

QWidget *Window::pollingPage() {
    QVBoxLayout *layout;
    auto *widget=page("Polling Rate","Choose how frequently the mouse reports to the computer.",&layout);
    QVBoxLayout *form;
    layout->addWidget(card(&form));
    const auto *backend=&backendFor(devices[selected]);
    if(onboardStages) {
        form->addWidget(label(QString("%1 Hz").arg(values.value("polling").toInt()),"cardTitle"));
        form->addWidget(label("The onboard profile controls the report rate. This value is read-only.","muted"));
        layout->addStretch();
        return widget;
    }
    auto rates=backend->pollingRates();
    if(!supportedRates.isEmpty()) rates.removeIf([this](const Choice &c){return !supportedRates.contains(c.value.toInt());});
    auto *rate=combo(rates,values.value("polling"));
    row(form,"Report rate",rate,"Higher rates can reduce report latency and increase power and host CPU usage. Available rates depend on the receiver and firmware.");
    if(!values.contains("performance")) {
        addApply(layout,[rate]{return QVariantMap{{"polling",rate->currentData()}};},values.contains("polling"));
        return widget;
    }
    const QVariant originalMode=values.value("performance");
    auto *mode=combo(backend->performanceModes(rate->currentData().toInt()),originalMode);
    mode->setEnabled(originalMode.isValid());
    row(form,"Performance mode",mode,"Controls the sensor's performance and power consumption. Available modes depend on the selected polling rate.");
    connect(rate,qOverload<int>(&QComboBox::currentIndexChanged),mode,[rate,mode,originalMode,backend](int){
        mode->clear();
        for(const auto &choice:backend->performanceModes(rate->currentData().toInt())) mode->addItem(choice.label,choice.value);
        int index=mode->findData(originalMode);
        mode->setCurrentIndex(index>=0?index:0);
    });
    QVBoxLayout *power;
    layout->addWidget(card(&power));
    power->addWidget(label("Estimated battery impact","cardTitle"));
    auto *estimate=new QProgressBar;
    estimate->setRange(0,100);
    estimate->setTextVisible(false);
    estimate->setFixedHeight(15);
    power->addWidget(estimate);
    auto *summary=label("","muted");
    summary->setWordWrap(true);
    power->addWidget(summary);
    const bool vt7=devices[selected].product==0x1416 || devices[selected].product==0x4616;
    auto updateEstimate=[estimate,summary,rate,mode,vt7]{
        const int hz=rate->currentData().toInt();
        const int performance=mode->currentData().toInt();
        // Published VT7 MAX runtime at 1/2/4/8 kHz. Relative demand uses
        // reciprocal runtime; the mode weighting is a qualitative estimate.
        const QMap<int,int> runtime{{1000,750},{2000,550},{4000,150},{8000,120}};
        const int hours=vt7?runtime.value(hz,0):0;
        const int radio=hours>0?qRound(12000.0/hours):qBound(5,qRound(hz/80.0),100);
        const int sensor=performance==5?100:performance==4?75:performance==2?40:15;
        const int impact=qBound(0,qRound(0.8*radio+0.2*sensor),100);
        const QString level=impact>=70?"High":impact>=35?"Moderate":"Low";
        const QString color=impact>=70?"#ef6464":impact>=35?"#e8bd50":"#50c880";
        estimate->setStyleSheet("QProgressBar::chunk{background:"+color+";border-radius:5px;}");
        estimate->setValue(impact);
        summary->setText(hours>0?QString("%1 relative demand · manufacturer reference: up to %2 h at %3 Hz. Actual runtime varies by mode and use.").arg(level).arg(hours).arg(hz)
                                :level+" relative demand · estimated from report rate and sensor mode.");
    };
    connect(rate,qOverload<int>(&QComboBox::currentIndexChanged),estimate,[updateEstimate](int){updateEstimate();});
    connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),estimate,[updateEstimate](int){updateEstimate();});
    updateEstimate();
    addApply(layout,[rate,mode]{
        QVariantMap patch{{"polling",rate->currentData()}};
        if(mode->isEnabled()) patch["performance"]=mode->currentData();
        return patch;
    },values.contains("polling"));
    return widget;
}

QWidget *Window::profilesPage() {
    QVBoxLayout *layout;
    auto *widget=page("Profiles",selected>=0?displayName(devices[selected]):QString(),&layout);
    if(selected<0) {
        layout->addWidget(label("Connect a supported mouse to manage profiles.","muted"));
        layout->addStretch(); return widget;
    }
    if (!profileNames.isEmpty()) {
        QVBoxLayout *native;
        layout->addWidget(card(&native));
        native->addWidget(label("Onboard profiles","cardTitle"));
        auto *grid=new QGridLayout;
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(7);
        int position=0;
        for(int i=0;i<profileNames.size();++i) {
            if(profileNames[i].isEmpty())continue;
            const QString name=profileNames[i];
            auto *entry=new QWidget;
            auto *entryLayout=new QHBoxLayout(entry);
            entryLayout->setContentsMargins(0,0,0,0);
            entryLayout->setSpacing(5);
            auto *action=button(name,i==profileSlot?"activeProfile":"profile");
            action->setToolTip(i==profileSlot?"Active profile":"Activate "+name);
            action->setFixedHeight(37);
            action->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            connect(action,&QPushButton::clicked,this,[this,i]{if(i!=profileSlot)switchOnboardProfile(i);});
            entryLayout->addWidget(action,1);
            auto *remove=button("×","removeProfile");
            remove->setFixedSize(34,37);
            remove->setToolTip(i==0?"The default hardware profile is protected":"Delete "+name);
            remove->setAccessibleName("Delete "+name);
            remove->setEnabled(i!=0);
            connect(remove,&QPushButton::clicked,this,[this,i,name]{
                if(QMessageBox::question(this,"Delete onboard profile","Delete “"+name+"” from the mouse?")!=QMessageBox::Yes)return;
                if(demoMode){
                    profileNames[i].clear();demoProfiles.remove(i);
                    if(profileSlot==i){profileSlot=0;values=demoProfiles.value(0,demoValues());}
                    rebuild();return;
                }
                const Device device=devices[selected];
                startOperation([device,i,name]{return backendFor(device).removeProfile(device,i,name);},"Deleting onboard profile…");
            });
            entryLayout->addWidget(remove);
            grid->addWidget(entry,position/2,position%2);
            ++position;
        }
        grid->setColumnStretch(0,1);grid->setColumnStretch(1,1);
        native->addLayout(grid);
        auto *create=button("Create profile","primary");
        create->setEnabled(profileNames.contains(QString()) && !values.isEmpty());
        connect(create,&QPushButton::clicked,this,[this]{
            bool ok=false;
            QString name=QInputDialog::getText(this,"Create onboard profile","Name (up to 16 UTF-8 bytes)",QLineEdit::Normal,{},&ok).trimmed();
            if(!ok || name.isEmpty()) return;
            if(name.toUtf8().size()>16 || profileNames.contains(name)){setStatus("Choose a unique profile name of up to 16 UTF-8 bytes.",true);return;}
            if(demoMode) {int i=profileNames.indexOf(QString()); if(i>=0){profileNames[i]=name;profileSlot=i;demoProfiles[i]=values;rebuild();}return;}
            const Device device=devices[selected];
            const int slot=profileSlot;
            startOperation([device,name,slot]{return backendFor(device).createProfile(device,name,slot);},"Creating onboard profile…");
        });
        create->setFixedSize(150,37);
        native->addWidget(create,0,Qt::AlignLeft);
        native->addWidget(label("Profile switch button","cardTitle"));

        QList<Choice> buttonChoices;
        QString currentBinding;
        const auto &backend=backendFor(devices[selected]);
        for(const auto &binding:backend.buttons()) {
            if(!binding.writable || !values.contains(binding.key))continue;
            buttonChoices.append({binding.label,binding.key});
            if(values.value(binding.key).toString()=="0a000200") currentBinding=binding.key;
        }
        auto *bind=combo(buttonChoices,currentBinding);
        if(currentBinding.isEmpty() && !buttonChoices.isEmpty()) bind->setCurrentIndex(0);
        auto *bindRow=new QHBoxLayout;
        bindRow->setSpacing(8);
        bind->setMinimumWidth(150);
        bindRow->addWidget(bind);
        auto *assign=button("Bind in all profiles","quiet");
        assign->setEnabled(!buttonChoices.isEmpty() && !values.isEmpty());
        connect(assign,&QPushButton::clicked,this,[this,bind]{
            const QString key=bind->currentData().toString();
            if(key.isEmpty())return;
            if(demoMode) {
                for(auto it=demoProfiles.begin();it!=demoProfiles.end();++it)it.value()[key]="0a000200";
                values=demoProfiles.value(profileSlot);rebuild();return;
            }
            const Device device=devices[selected];
            startOperation([device,key]{return backendFor(device).bindProfileCycle(device,key);},"Binding profile switch in onboard profiles…");
        });
        bindRow->addWidget(assign);
        bindRow->addStretch();
        native->addLayout(bindRow);
    }
    layout->addWidget(label("Local backups","cardTitle"));
    auto *save=button("Save current configuration","quiet");
    save->setEnabled(!values.isEmpty());
    connect(save,&QPushButton::clicked,this,&Window::saveProfile);
    layout->addWidget(save,0,Qt::AlignLeft);
    settings.beginGroup(profileGroup(devices[selected]));
    QStringList names=settings.childKeys();
    settings.endGroup();
    if(names.isEmpty()) layout->addWidget(label("No saved profiles yet.","muted"));
    for(const auto &name:names) {
        QVBoxLayout *form;
        auto *frame=card(&form);
        auto *line=new QHBoxLayout;
        line->addWidget(label(name,"cardTitle"),1);
        auto *activate=button(activeProfile==name?"Active":"Apply","primary");
        activate->setEnabled(!values.isEmpty());
        connect(activate,&QPushButton::clicked,this,[this,name]{activateProfile(name);});
        line->addWidget(activate);
        auto *remove=button("Delete","quiet");
        connect(remove,&QPushButton::clicked,this,[this,name]{
            if(QMessageBox::question(this,"Delete profile","Delete “"+name+"”?")!=QMessageBox::Yes) return;
            settings.remove(profileGroup(devices[selected])+"/"+name);
            if(activeProfile==name) activeProfile.clear();
            rebuild();
        });
        line->addWidget(remove);
        form->addLayout(line);
        layout->addWidget(frame);
    }
    layout->addStretch();
    return widget;
}

void Window::saveProfile() {
    bool ok=false;
    QString name=QInputDialog::getText(this,"Save profile","Profile name",QLineEdit::Normal,{},&ok).trimmed();
    if(!ok || name.isEmpty()) return;
    if(name.contains('/') || name.contains('\\')) { setStatus("Profile names cannot contain slashes.",true); return; }
    QString key=profileGroup(devices[selected])+"/"+name;
    if(settings.contains(key) && QMessageBox::question(this,"Replace profile","Replace “"+name+"”?")!=QMessageBox::Yes) return;
    auto profile=values;
    if(onboardStages) profile.remove("polling");
    if(readOnlyDpi) {
        profile.remove("dpiX");
        profile.remove("dpiY");
        profile.remove("dpiIndex");
    }
    const auto &backend = backendFor(devices[selected]);
    const auto actions=backend.actions();
    for(const auto &binding : backend.buttons()) {
        const auto value=profile.value(binding.key);
        if(!binding.writable || std::none_of(actions.begin(),actions.end(),[&](const Choice &c){return c.value==value;}))
            profile.remove(binding.key);
    }
    settings.setValue(key,profile);
    settings.sync();
    if (settings.status() != QSettings::NoError) { setStatus("Could not save the profile to disk.", true); return; }
    activeProfile=name;
    setStatus("Profile saved");
    rebuild();
}

void Window::activateProfile(const QString &name) {
    if(selected<0 || operation.isRunning()) return;
    auto profile=settings.value(profileGroup(devices[selected])+"/"+name).toMap();
    if(profile.isEmpty()) return;
    apply(profile,name);
}

void Window::updateTray() {
    trayProfiles->clear();
    for(int deviceIndex=0;deviceIndex<devices.size();++deviceIndex) {
        const auto &device=devices[deviceIndex];
        const QString key=device.profileKey();
        auto *menu=trayProfiles->addMenu(displayName(device));
        const auto names=deviceIndex==selected?profileNames:knownProfiles.value(key);
        const int active=deviceIndex==selected?profileSlot:knownSlots.value(key,-1);
        for(int slot=0;slot<names.size();++slot) {
            if(names[slot].isEmpty()) continue;
            auto *action=menu->addAction(names[slot],this,[this,deviceIndex,slot]{switchDeviceProfile(deviceIndex,slot);});
            action->setCheckable(true);action->setChecked(slot==active);
            action->setEnabled(!operation.isRunning() && (slot!=active || deviceIndex!=selected));
        }
        if(deviceIndex==selected) {
            settings.beginGroup(profileGroup(device));
            const auto backups=settings.childKeys();
            settings.endGroup();
            if(!backups.isEmpty()) {
                auto *backupMenu=menu->addMenu("Local backups");
                for(const QString &name:backups) {
                    auto *action=backupMenu->addAction(name,this,[this,name]{activateProfile(name);});
                    action->setCheckable(true);action->setChecked(name==activeProfile);
                    action->setEnabled(!values.isEmpty());
                }
            }
        }
        if(menu->isEmpty()) menu->addAction("Open device",this,[this,deviceIndex]{
            if(deviceIndex!=selected)deviceList->setCurrentRow(deviceIndex);
            else navigate(Overview);
            openWindow();
        });
    }
    if(trayProfiles->isEmpty()) trayProfiles->addAction("No connected devices")->setEnabled(false);
}

void Window::switchDeviceProfile(int deviceIndex,int slot) {
    if(operation.isRunning() || deviceIndex<0 || deviceIndex>=devices.size()) return;
    if(deviceIndex==selected) {switchOnboardProfile(slot);return;}
    const Device device=devices[deviceIndex];
    {
        QSignalBlocker blocker(deviceList);
        deviceList->setCurrentRow(deviceIndex);
    }
    selectDevice(deviceIndex,false);
    startOperation([device,slot]{return backendFor(device).switchProfile(device,slot);},"Switching onboard profile…");
}

void Window::switchOnboardProfile(int slot) {
    if(selected<0 || operation.isRunning() || slot<0 || slot>=profileNames.size() || profileNames[slot].isEmpty()) return;
    if(demoMode){const auto previous=values;const int old=profileSlot;profileSlot=slot;values=demoProfiles.value(slot,demoValues());notifyChanges(previous,old);rebuild();return;}
    const Device device=devices[selected];
    startOperation([device,slot]{return backendFor(device).switchProfile(device,slot);},"Switching onboard profile…");
}

QWidget *Window::settingsPage() {
    QVBoxLayout *layout;
    auto *widget=page("Settings","Personalize TuxClicker and its background behavior.",&layout);
    QVBoxLayout *appearance;
    layout->addWidget(card(&appearance));
    appearance->addWidget(label("Appearance","cardTitle"));
    auto *mode=combo({{"Dark","dark"},{"Light","light"},{"Custom","custom"}},settings.value("theme","dark"));
    row(appearance,"Theme",mode);
    auto colorPicker=[this,appearance](const QString &title,const QString &key,const QColor &current,bool enabled,const QStringList &presets) {
        auto *group=new QWidget;
        auto *column=new QVBoxLayout(group);column->setContentsMargins(0,0,0,0);column->setSpacing(9);
        column->addWidget(label(title));
        auto *paletteRow=new QHBoxLayout;
        for(const QString &hex:presets) {
            auto *swatch=button("","swatch");
            swatch->setFixedSize(30,30);
            swatch->setAccessibleName(hex);
            swatch->setToolTip(hex);
            const bool chosen=QColor(hex)==current;
            swatch->setStyleSheet(QString("background:%1;border:2px solid %2;border-radius:15px;").arg(hex,chosen?foreground.name():border.name()));
            connect(swatch,&QPushButton::clicked,this,[this,key,hex]{settings.setValue(key,hex);theme();rebuild();});
            paletteRow->addWidget(swatch);
        }
        auto *more=button("More…","quiet");
        connect(more,&QPushButton::clicked,this,[this,key,title,current]{
            QColor color=QColorDialog::getColor(current,this,title,QColorDialog::DontUseNativeDialog);
            if(color.isValid()){settings.setValue(key,color.name());theme();rebuild();}
        });
        paletteRow->addWidget(more);paletteRow->addStretch();
        column->addLayout(paletteRow);
        auto *hexField=new QLineEdit(current.name());
        hexField->setMaxLength(7);
        hexField->setFixedWidth(130);
        auto *line=new QHBoxLayout;
        line->addWidget(label("Hex","muted"));line->addWidget(hexField);line->addStretch();
        connect(hexField,&QLineEdit::editingFinished,this,[this,key,hexField,current]{
            QColor color(hexField->text());
            if(color.isValid() && color!=current){settings.setValue(key,color.name());theme();rebuild();}
            else hexField->setText(current.name());
        });
        column->addLayout(line);
        group->setEnabled(enabled);appearance->addWidget(group);
    };
    colorPicker("Accent color","accent",accent,true,{"#2fa9ff","#725eff","#e05283","#e88a38","#35b978","#ef6262","#c9cbd2"});
    colorPicker("Custom background","background",QColor(settings.value("background","#171b23").toString()),mode->currentData().toString()=="custom",{"#171b23","#202020","#19273b","#28213a","#18352e","#e9edf3","#ffffff"});
    connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,mode]{
        settings.setValue("theme",mode->currentData()); theme(); rebuild();
    });
    QVBoxLayout *behavior;
    layout->addWidget(card(&behavior));
    behavior->addWidget(label("Background","cardTitle"));
    auto *close=new QCheckBox("Keep running in the system tray");
    close->setChecked(settings.value("closeToTray",true).toBool());
    close->setEnabled(tray->isVisible() || demoMode);
    connect(close,&QCheckBox::toggled,this,[this](bool checked){settings.setValue("closeToTray",checked);});
    behavior->addWidget(close);
#ifdef Q_OS_LINUX
    auto *autostart = new QCheckBox("Start automatically at login");
    autostart->setToolTip("Launch TuxClicker in the system tray when you sign in.");
    autostart->setChecked(demoMode ? settings.value("autostart", false).toBool() : autostartEnabled());
    connect(autostart, &QCheckBox::toggled, this, [this, autostart](bool enabled) {
        if (demoMode) {
            settings.setValue("autostart", enabled);
            return;
        }
        if (!setAutostartEnabled(enabled)) {
            QSignalBlocker blocker(autostart);
            autostart->setChecked(autostartEnabled());
            QMessageBox::warning(this, "Autostart", "Could not update the login startup entry.");
        }
    });
    behavior->addWidget(autostart);
#endif

    auto *animations=new QCheckBox("Enable interface animations");
    animations->setChecked(settings.value("animations",true).toBool());
    connect(animations,&QCheckBox::toggled,this,[this](bool checked){settings.setValue("animations",checked);});
    behavior->addWidget(animations);
    auto *notifications=new QCheckBox("Notify DPI, polling mode and profile changes");
    notifications->setChecked(settings.value("changeNotifications",true).toBool());
    connect(notifications,&QCheckBox::toggled,this,[this](bool checked){settings.setValue("changeNotifications",checked);});
    behavior->addWidget(notifications);
    auto *batteryIcon=new QCheckBox("Color tray icon by battery level");
    batteryIcon->setChecked(settings.value("batteryTrayIcon",false).toBool());
    connect(batteryIcon,&QCheckBox::toggled,this,[this](bool checked){settings.setValue("batteryTrayIcon",checked);updateTrayIcon();});
    behavior->addWidget(batteryIcon);
    if(!tray->isVisible() && !demoMode) behavior->addWidget(label("System tray unavailable in this desktop session.","muted"));
    layout->addStretch();
    return widget;
}

void Window::theme() {
    const QString mode=settings.value("theme","dark").toString();
    background=QColor(mode=="light"?"#f2f5f8":mode=="custom"?settings.value("background","#171b23").toString():"#171b23");
    accent=QColor(settings.value("accent","#2fa9ff").toString());
    if(!background.isValid()) background=QColor("#171b23");
    if(!accent.isValid()) accent=QColor("#2fa9ff");
    const bool light=lightColor(background);
    foreground=light?QColor("#182333"):QColor("#f2f4f8");
    muted=mix(foreground,background,0.32);
    panel=mix(background,foreground,light?0.035:0.055);
    border=mix(background,foreground,0.17);
    const QColor side=mix(background,light?Qt::white:Qt::black,0.18);
    const QColor selectedColor=mix(background,accent,0.24);
    const QColor accentText=lightColor(accent)?QColor("#111820"):Qt::white;
    QPalette palette;
    palette.setColor(QPalette::Window,background);
    palette.setColor(QPalette::WindowText,foreground);
    palette.setColor(QPalette::Base,panel);
    palette.setColor(QPalette::AlternateBase,background);
    palette.setColor(QPalette::Text,foreground);
    palette.setColor(QPalette::Button,panel);
    palette.setColor(QPalette::ButtonText,foreground);
    palette.setColor(QPalette::Highlight,accent);
    palette.setColor(QPalette::HighlightedText,accentText);
    palette.setColor(QPalette::ToolTipBase,panel);
    palette.setColor(QPalette::ToolTipText,foreground);
    qApp->setPalette(palette);
    qApp->setStyleSheet(QString(
        "QWidget{color:%1;font-size:14px;} QMainWindow,QWidget#root,QScrollArea,QScrollArea>QWidget>QWidget{background:%2;}"
        "QFrame#sidebar{background:%3;border-right:1px solid %5;} QLabel{background:transparent;}"
        "QLabel#brand{font-size:21px;font-weight:700;} QLabel#heading{font-size:32px;font-weight:750;}"
        "QLabel#cardTitle{font-size:19px;font-weight:650;} QLabel#muted{color:%6;font-size:14px;}"
        "QLabel#section{color:%6;font-size:12px;font-weight:700;letter-spacing:1px;}"
        "QLabel#status{color:%6;background:%3;border-top:1px solid %5;font-size:12px;}"
        "QLabel#connection{border:1px solid %7;border-radius:7px;padding:9px 11px;font-weight:600;}"
        "QLabel#battery{padding:8px 4px;font-weight:650;} QLabel#chevron{font-size:28px;color:%6;}"
        "QFrame#card,QPushButton#navCard{background:%4;border:1px solid %5;border-radius:12px;}"
        "QPushButton#navCard:hover{background:%8;border-color:%7;} QFrame#separator{background:%5;}"
        "QPushButton,QComboBox,QSpinBox,QLineEdit{background:%4;border:1px solid %5;border-radius:7px;padding:6px 10px;}"
        "QPushButton:hover,QComboBox:hover,QSpinBox:hover{border-color:%7;} QPushButton:disabled,QComboBox:disabled{color:%6;}"
        "QPushButton#primary{background:%7;color:%9;border:1px solid %7;font-weight:650;padding:7px 16px;}"
        "QPushButton#back{background:transparent;border:0;padding:0;text-align:left;color:%6;}"
        "QPushButton#back:hover{color:%1;}"
        "QComboBox#advancedControl,QSpinBox#advancedControl,QComboBox#dpiInput,QSpinBox#dpiInput{padding:4px 10px;}"
        "QPushButton#mapping{padding:5px 10px;text-align:left;min-height:22px;}"
        "QPushButton#profile{background:%7;color:%9;border:1px solid %7;font-weight:600;text-align:left;padding:7px 14px;}"
        "QPushButton#profile:hover{background:%8;color:%1;}"
        "QPushButton#activeProfile{background:%8;border:1px solid %7;color:%1;text-align:left;padding:7px 14px;font-weight:600;}"
        "QPushButton#removeProfile{font-size:20px;padding:0;}"
        "QPushButton#removeProfile:hover{color:#ef6464;border-color:#ef6464;}"
        "QPushButton#removeProfile:disabled{color:%5;}"
        "QPushButton#bindingChoice{padding:3px 5px;}"
        "QPushButton#bindingChoice[keyboard=true]{font-size:11px;padding:3px 4px;}"
        "QPushButton#bindingChoice[chosen=true]{border-color:%7;background:%8;}"
        "QPushButton#captureKey{border:2px solid %7;font-size:20px;}"
        "QTabWidget::pane{border:1px solid %5;border-radius:7px;}"
        "QTabBar::tab{background:%4;padding:9px 18px;border:1px solid %5;}"
        "QTabBar::tab:selected{background:%8;border-bottom:2px solid %7;}"
        "QProgressBar{background:%5;border:0;border-radius:5px;}"
        "QPushButton#primary:disabled{background:%4;color:%6;border-color:%5;}"
        "QPushButton#refresh{background:transparent;border:1px solid transparent;padding:0;text-align:center;}"
        "QPushButton#refresh:hover{background:%4;border-color:%5;}"
        "QPushButton#sideButton,QPushButton#quiet{background:transparent;border-color:transparent;text-align:left;}"
        "QPushButton#sideButton:hover,QPushButton#quiet:hover{background:%4;border-color:%5;}"
        "QListWidget#devices{background:transparent;border:0;outline:none;}"
        "QListWidget#devices::item{padding:8px;border-radius:8px;border:1px solid transparent;}"
        "QListWidget#devices::item:selected{background:%8;border:1px solid %7;border-left:4px solid %7;color:%1;}"
        "QListWidget#devices::item:hover:!selected{background:%4;} QLabel#help{border:1px solid %5;border-radius:9px;color:%6;min-width:18px;min-height:18px;font-size:11px;}"
        "QLabel#help:hover{border-color:%7;color:%7;} QToolTip{background:%4;color:%1;border:1px solid %5;padding:7px;}"
        "QMenu{background:%4;border:1px solid %5;padding:5px;} QMenu::item{padding:7px 18px;} QMenu::item:selected{background:%8;}"
        "QSlider::groove:horizontal{height:6px;background:%5;border-radius:3px;}"
        "QSlider::sub-page:horizontal{background:%7;border-radius:3px;}"
        "QSlider::handle:horizontal{background:%7;border:2px solid %4;width:18px;margin:-7px 0;border-radius:10px;}"
        "QScrollBar:vertical{background:%2;width:9px;} QScrollBar::handle:vertical{background:%5;border-radius:4px;min-height:25px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0px;} QCheckBox{spacing:8px;}"
        "QCheckBox::indicator{width:19px;height:19px;border:1px solid %5;border-radius:5px;background:%2;}"
        "QCheckBox::indicator:checked{background:%7;border-color:%7;image:url(:/check.png);}"
        "QCheckBox::indicator:hover{border-color:%7;}"
        "QComboBox::drop-down{border:0;width:24px;} QComboBox::down-arrow{image:url(:/down.png);width:12px;height:12px;}"
        "QSpinBox::up-button,QSpinBox::down-button{border:0;width:24px;}"
        "QSpinBox::up-arrow{image:url(:/up.png);width:12px;height:12px;} QSpinBox::down-arrow{image:url(:/down.png);width:12px;height:12px;}"
    ).arg(foreground.name(),background.name(),side.name(),panel.name(),border.name(),muted.name(),accent.name(),selectedColor.name(),accentText.name()));
}

QString Window::displayName(const Device &device) const {
    return settings.value("names/"+device.profileKey(),device.name).toString();
}

void Window::refreshDeviceNames() {
    for(int i=0;i<devices.size();++i) {
        if(auto *item=deviceList->item(i)) {
            item->setText(displayName(devices[i]));
            item->setToolTip(displayName(devices[i]));
        }
    }
}

void Window::goToDevices() {
    if(devices.size()>1) navigate(DevicePicker);
    else navigate(Overview);
}

QWidget *Window::devicesPage() {
    QVBoxLayout *layout;
    auto *widget=page("Devices","Choose a mouse to configure.",&layout,false);
    for(int i=0;i<devices.size();++i) {
        auto *tile=new NavCard(displayName(devices[i]),devices[i].connection,Mouse,foreground);
        connect(tile,&QPushButton::clicked,this,[this,i]{
            if(i==selected) navigate(Overview);
            else deviceList->setCurrentRow(i);
        });
        layout->addWidget(tile);
    }
    layout->addStretch();
    return widget;
}

QString Window::bundledImage(const Device &device) const {
    if(device.backend!="rapoo") return usbMouseImage(device);
    if(device.name.contains("VT7 MAX",Qt::CaseInsensitive)) return ":/vt7-max.png";
    if(device.name.contains("VT3",Qt::CaseInsensitive)) return ":/vt3.png";
    return {};
}

QString Window::deviceImage(const Device &device) const {
    const QString saved=settings.value("images/"+device.profileKey()).toString();
    if(saved=="removed")return {};
    if(!saved.isEmpty() && QFileInfo::exists(saved))return saved;
    return bundledImage(device);
}

bool Window::deviceImageIsComposite(const Device &device) const {
    const QString path=deviceImage(device);
    return path.startsWith(":/") ? device.backend=="rapoo" : settings.value("imageLayouts/"+device.profileKey(),false).toBool();
}

void Window::fetchImage() {
    if(selected<0) return;
    const Device device=devices[selected];
    QMenu menu(this);
    auto *repo=menu.addAction("Fetch from repo");
    repo->setEnabled(!bundledImage(device).isEmpty());
    menu.addAction("Fetch from web…");
    auto *local=menu.addAction("Local image…");
    auto *remove=menu.addAction("Remove");
    auto *choice=menu.exec(QCursor::pos());
    if(!choice) return;
    const QString key=device.profileKey();
    auto storeImage=[this,key](const QImage &image,bool composite) {
        if(image.isNull() || image.width()>4096 || image.height()>4096) {
            setStatus("The file is not a supported product image.",true);return;
        }
        const QString directory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/images";
        if(!QDir().mkpath(directory)){setStatus("Could not create the image cache.",true);return;}
        const QString path=directory+"/"+key+".png";
        QSaveFile output(path);
        if(!output.open(QIODevice::WriteOnly) || !image.save(&output,"PNG") || !output.commit()) {
            setStatus("Could not save the product image.",true);return;
        }
        settings.setValue("images/"+key,path);
        settings.setValue("imageLayouts/"+key,composite);
        setStatus("Product image updated");
        if(selected>=0 && devices[selected].profileKey()==key && (currentPage==Overview || currentPage==Buttons))rebuild();
    };
    if(choice==repo || choice==remove) {
        if(choice==remove)settings.setValue("images/"+key,"removed");
        else settings.remove("images/"+key);
        settings.remove("imageLayouts/"+key);
        rebuild();
        return;
    }
    if(choice==local) {
        const QString path=QFileDialog::getOpenFileName(this,"Choose a product image",{}, "Images (*.png *.jpg *.jpeg *.webp)");
        if(!path.isEmpty()) {
            QImageReader reader(path);
            if(reader.size().width()>4096 || reader.size().height()>4096){setStatus("Choose an image up to 4096 pixels per side.",true);return;}
            storeImage(reader.read(),false);
        }
        return;
    }
    QString model=device.name;
    if(model.startsWith("Rapoo ")) model.remove(0,6);
    QString defaultUrl;
    if(device.backend=="razer" && device.product==0x96) defaultUrl="https://dl.razerzone.com/src/3993-1-EN-V2.png";
    if(model=="VT7 MAX" || model=="VT3" || model=="VT3 MAX")
        defaultUrl="https://hwsoft.rapoo.com/webdriver/AHUB_WEB/dist/manifests/"+QString::fromLatin1(QUrl::toPercentEncoding(model))+"/func_Black.png";
    bool ok=false;
    const QString source=QInputDialog::getText(this,"Fetch product image","Direct HTTPS image URL",QLineEdit::Normal,defaultUrl,&ok).trimmed();
    if(!ok || source.isEmpty()) return;
    const QUrl url(source);
    if(!url.isValid() || url.scheme()!="https" || url.host().isEmpty()) {
        setStatus("Enter a valid HTTPS image URL.",true);return;
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    auto *reply=network->get(request);
    constexpr qint64 maxBytes=8*1024*1024;
    connect(reply,&QNetworkReply::downloadProgress,reply,[reply,maxBytes](qint64 received,qint64 total){
        if(received>maxBytes || total>maxBytes) reply->abort();
    });
    setStatus("Downloading product image…");
    const bool composite=url.host()=="hwsoft.rapoo.com" && url.fileName().startsWith("func_");
    connect(reply,&QNetworkReply::finished,this,[this,reply,storeImage,composite]{
        if(reply->error()!=QNetworkReply::NoError) {
            setStatus("Image download failed: "+reply->errorString(),true);
        } else {
            QByteArray bytes=reply->readAll();
            QBuffer buffer(&bytes);buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer);
            if(reader.size().width()>4096 || reader.size().height()>4096)
                setStatus("Choose an image up to 4096 pixels per side.",true);
            else storeImage(reader.read(),composite);
        }
        reply->deleteLater();
    });
}

void Window::stopStatusListener() {
    if(statusNotifier) {statusNotifier->setEnabled(false);statusNotifier->deleteLater();statusNotifier=nullptr;}
#ifdef Q_OS_LINUX
    if(statusFd>=0) ::close(statusFd);
#endif
    statusFd=-1;
}

void Window::listenForStatus() {
#ifdef Q_OS_LINUX
    if(demoMode || selected<0 || devices[selected].backend!="rapoo") return;
    // Only the matched vendor configuration interface is opened. The kernel
    // notifies us on available reports, so there is no background input polling.
    statusFd=::open(devices[selected].path.toUtf8().constData(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    if(statusFd<0) return;
    statusNotifier=new QSocketNotifier(statusFd,QSocketNotifier::Read,this);
    connect(statusNotifier,&QSocketNotifier::activated,this,[this]{
        unsigned char buffer[64];
        bool changed=false, slotChanged=false;
        int reportedDpiIndex=-1,reportedDpi=-1;
        for(int i=0;i<32;++i) {
            const auto count=::read(statusFd,buffer,sizeof(buffer));
            if(count<=0) {
                if(count==0 || (errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR)) stopStatusListener();
                break;
            }
            const auto status=parseRapooStatus(QByteArray(reinterpret_cast<char *>(buffer),count));
            if(status.battery>=0 && battery!=status.battery){battery=status.battery;changed=true;}
            if(!status.connection.isEmpty() && connection!=status.connection){connection=status.connection;changed=true;}
            if(status.profile>=0 && profileSlot>=0 && status.profile!=profileSlot) slotChanged=true;
            if(status.dpiIndex>=0){reportedDpiIndex=status.dpiIndex;reportedDpi=status.dpi;}
        }
        if(changed)updateTrayIcon();
        if(slotChanged && !operation.isRunning()) readDevice();
        else if(!operation.isRunning()){
            const auto stages=values.value("dpiX").toList();
            if(reportedDpiIndex>=0 && reportedDpiIndex<stages.size() && reportedDpiIndex!=values.value("dpiIndex").toInt()){
                const auto previous=values;
                if(stages[reportedDpiIndex].toInt()==reportedDpi){
                    values["dpiIndex"]=reportedDpiIndex;
                    notifyChanges(previous,profileSlot);
                    changed=true;
                } else readDevice();
            }
            if(changed && isVisible() && currentPage==Overview && !operation.isRunning())rebuild();
        }
    });
#endif
}

void Window::updateTrayIcon() {
    if(!tray)return;
    QString resource = ":/tuxclicker-tray.png";
    if (settings.value("batteryTrayIcon", false).toBool() && battery >= 0)
        resource = battery <= 20 ? ":/tuxlowbat.png" :
                   battery <= 50 ? ":/tuxmediumbat.png" : ":/tuxgoodbat.png";
    tray->setIcon(logoIcon(resource));
    const QString name=selected>=0?displayName(devices[selected]):"TuxClicker";
    tray->setToolTip(battery>=0?QString("%1 · Battery %2%").arg(name).arg(battery):name);
}

void Window::notifyChanges(const QVariantMap &previous,int previousSlot) {
    if(!settings.value("changeNotifications",true).toBool() || !tray->isVisible() ||
       selected<0 || previous.isEmpty() || values.isEmpty())return;
    QStringList changes;
    if(previousSlot>=0 && profileSlot>=0 && previousSlot!=profileSlot)
        changes.append("Profile: "+profileNames.value(profileSlot));
    const auto dpi=[](const QVariantMap &map){
        const auto stages=map.value("dpiX").toList();
        const int index=map.value("dpiIndex",-1).toInt();
        return index>=0 && index<stages.size()?stages[index].toInt():-1;
    };
    const int currentDpi=dpi(values);
    if(currentDpi>0 && (dpi(previous)!=currentDpi || previous.value("dpiIndex")!=values.value("dpiIndex")))
        changes.append(QString("DPI: %1").arg(currentDpi));
    if(values.contains("polling") && values.value("polling")!=previous.value("polling"))
        changes.append(QString("Polling: %1 Hz").arg(values.value("polling").toInt()));
    if(values.contains("performance") && values.value("performance")!=previous.value("performance")) {
        for(const auto &choice:backendFor(devices[selected]).performanceModes(values.value("polling").toInt()))
            if(choice.value==values.value("performance")){changes.append("Mode: "+choice.label);break;}
    }
    if(!changes.isEmpty())tray->showMessage(displayName(devices[selected]),changes.join("  ·  "),QSystemTrayIcon::Information,2200);
}
