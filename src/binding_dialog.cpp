#include "binding_dialog.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QGuiApplication>
#include <QHash>
#ifdef Q_OS_LINUX
#include <linux/input-event-codes.h>
#endif
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>

namespace {
int baseKey(int key) {
    // A single physical switch is assigned. Shifted punctuation resolves to
    // its unshifted US USB keyboard usage, never to a modifier sequence.
    switch(key) {
    case Qt::Key_Exclam: return Qt::Key_1;
    case Qt::Key_At: return Qt::Key_2;
    case Qt::Key_NumberSign: return Qt::Key_3;
    case Qt::Key_Dollar: return Qt::Key_4;
    case Qt::Key_Percent: return Qt::Key_5;
    case Qt::Key_AsciiCircum: return Qt::Key_6;
    case Qt::Key_Ampersand: return Qt::Key_7;
    case Qt::Key_Asterisk: return Qt::Key_8;
    case Qt::Key_ParenLeft: return Qt::Key_9;
    case Qt::Key_ParenRight: return Qt::Key_0;
    case Qt::Key_Underscore: return Qt::Key_Minus;
    case Qt::Key_Plus: return Qt::Key_Equal;
    case Qt::Key_BraceLeft: return Qt::Key_BracketLeft;
    case Qt::Key_BraceRight: return Qt::Key_BracketRight;
    case Qt::Key_Bar: return Qt::Key_Backslash;
    case Qt::Key_Colon: return Qt::Key_Semicolon;
    case Qt::Key_QuoteDbl: return Qt::Key_Apostrophe;
    case Qt::Key_Less: return Qt::Key_Comma;
    case Qt::Key_Greater: return Qt::Key_Period;
    case Qt::Key_Question: return Qt::Key_Slash;
    case Qt::Key_AsciiTilde: return Qt::Key_QuoteLeft;
    case Qt::Key_Backtab: return Qt::Key_Tab;
    case Qt::Key_Enter: return Qt::Key_Return;
    default: return key;
    }
}

#ifdef Q_OS_LINUX
int physicalUsage(const QKeyEvent *event) {
    // Qt's XCB and Wayland backends deliver XKB keycodes (evdev + 8).
    // Convert only an event received by our focused dialog. This keeps
    // non-US layouts, keypad keys and right modifiers physically accurate.
    const QString platform=QGuiApplication::platformName();
    if((!platform.startsWith("wayland") && platform!="xcb") || event->nativeScanCode()<8)return 0;
    const int code=int(event->nativeScanCode())-8;
    static const QHash<int,int> usages{
        {KEY_ESC,0x29},{KEY_MINUS,0x2d},{KEY_EQUAL,0x2e},{KEY_BACKSPACE,0x2a},{KEY_TAB,0x2b},
        {KEY_LEFTBRACE,0x2f},{KEY_RIGHTBRACE,0x30},{KEY_ENTER,0x28},{KEY_LEFTCTRL,0xe0},
        {KEY_SEMICOLON,0x33},{KEY_APOSTROPHE,0x34},{KEY_GRAVE,0x35},{KEY_LEFTSHIFT,0xe1},
        {KEY_BACKSLASH,0x31},{KEY_COMMA,0x36},{KEY_DOT,0x37},{KEY_SLASH,0x38},{KEY_RIGHTSHIFT,0xe5},
        {KEY_KPASTERISK,0x55},{KEY_LEFTALT,0xe2},{KEY_SPACE,0x2c},{KEY_CAPSLOCK,0x39},
        {KEY_NUMLOCK,0x53},{KEY_SCROLLLOCK,0x47},{KEY_KP7,0x5f},{KEY_KP8,0x60},{KEY_KP9,0x61},
        {KEY_KPMINUS,0x56},{KEY_KP4,0x5c},{KEY_KP5,0x5d},{KEY_KP6,0x5e},{KEY_KPPLUS,0x57},
        {KEY_KP1,0x59},{KEY_KP2,0x5a},{KEY_KP3,0x5b},{KEY_KP0,0x62},{KEY_KPDOT,0x63},
        {KEY_102ND,0x64},{KEY_F11,0x44},{KEY_F12,0x45},{KEY_RO,0x87},
        {KEY_KPENTER,0x58},{KEY_RIGHTCTRL,0xe4},{KEY_KPSLASH,0x54},{KEY_SYSRQ,0x46},
        {KEY_RIGHTALT,0xe6},{KEY_HOME,0x4a},{KEY_UP,0x52},{KEY_PAGEUP,0x4b},
        {KEY_LEFT,0x50},{KEY_RIGHT,0x4f},{KEY_END,0x4d},{KEY_DOWN,0x51},
        {KEY_PAGEDOWN,0x4e},{KEY_INSERT,0x49},{KEY_DELETE,0x4c},{KEY_PAUSE,0x48},
        {KEY_LEFTMETA,0xe3},{KEY_RIGHTMETA,0xe7},{KEY_COMPOSE,0x65},{KEY_MENU,0x65},
        {KEY_KPEQUAL,0x67},{KEY_KPPLUSMINUS,0xd7},{KEY_KPCOMMA,0x85},{KEY_YEN,0x89},
        {KEY_HENKAN,0x8a},{KEY_MUHENKAN,0x8b},{KEY_KATAKANAHIRAGANA,0x88},
        {KEY_HANGEUL,0x90},{KEY_HANJA,0x91},{KEY_KATAKANA,0x92},{KEY_HIRAGANA,0x93}
    };
    if(code>=KEY_1 && code<=KEY_0)return 0x1e + code-KEY_1;
    if(code>=KEY_F1 && code<=KEY_F10)return 0x3a+code-KEY_F1;
    if(code>=KEY_F13 && code<=KEY_F24)return 0x68+code-KEY_F13;
    const QList<QPair<int,QString>> letterRows{{KEY_Q,"QWERTYUIOP"},{KEY_A,"ASDFGHJKL"},{KEY_Z,"ZXCVBNM"}};
    for(const auto &row:letterRows)if(code>=row.first && code<row.first+row.second.size())
        return 4+row.second[code-row.first].unicode()-'A';
    return usages.value(code,0);
}
#endif

class KeyCapture final : public QPushButton {
public:
    using Callback = std::function<bool(QKeyEvent *)>;
    KeyCapture(Callback capture, QWidget *parent=nullptr)
        : QPushButton("Press a key", parent), captureKey(std::move(capture)) {
        setObjectName("captureKey");
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(100);
        connect(this,&QPushButton::clicked,this,[this]{setFocus();setText("Press a key");});
    }
protected:
    bool event(QEvent *event) override {
        if(event->type()==QEvent::ShortcutOverride){event->accept();return true;}
        if(event->type()==QEvent::KeyPress){keyPressEvent(static_cast<QKeyEvent *>(event));return true;}
        return QPushButton::event(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        event->accept();
        if(event->isAutoRepeat())return;
        if(!captureKey(event))setText("Key unavailable · try another");
    }
private:
    Callback captureKey;
};

QWidget *choiceGrid(const QList<Choice> &choices, ChoiceKind kind, int columns, const QVariant &current,
                    const std::function<void(const Choice &)> &pick) {
    auto *scroll=new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *body=new QWidget;
    auto *grid=new QGridLayout(body);
    grid->setContentsMargins(6,8,6,8);
    grid->setHorizontalSpacing(5);
    grid->setVerticalSpacing(5);
    int n=0;
    for(const auto &choice:choices) {
        if(choice.kind!=kind)continue;
        auto *key=new QPushButton(choice.label);
        key->setObjectName("bindingChoice");
        key->setProperty("chosen",choice.value==current);
        key->setCursor(Qt::PointingHandCursor);
        key->setMinimumHeight(29);
        key->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        if(kind==ChoiceKind::Keyboard) {
            key->setProperty("keyboard",true);
            key->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            key->setMinimumWidth(0);
            QFont font=key->font();
            font.setPixelSize(11);
            key->setFont(font);
        }
        QObject::connect(key,&QPushButton::clicked,key,[pick,choice]{pick(choice);});
        grid->addWidget(key,n/columns,n%columns);
        ++n;
    }
    for(int col=0;col<columns;++col) grid->setColumnStretch(col,1);
    grid->setRowStretch((n+columns-1)/columns,1);
    scroll->setWidget(body);
    return scroll;
}
}

QString bindingLabel(const QList<Choice> &choices,const QVariant &value) {
    for(const auto &choice:choices)if(choice.value==value)return choice.label;
    return value.isValid()?"Current device value":"Unavailable";
}

QVariant chooseBinding(QWidget *parent,const QList<Choice> &choices,const QVariant &current) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Assign button");
    dialog.setModal(true);
    const QSize available=parent->screen()->availableGeometry().size();
    dialog.resize(qMin(780,available.width()-36),qMin(540,available.height()-60));
    auto *layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(18,16,18,14);
    layout->setSpacing(12);
    auto *heading=new QLabel("Assign button");
    heading->setObjectName("cardTitle");
    layout->addWidget(heading);
    QLabel *currentLabel=new QLabel("Current assignment: "+bindingLabel(choices,current));
    currentLabel->setObjectName("muted");
    layout->addWidget(currentLabel);
    auto *tabs=new QTabWidget;
    layout->addWidget(tabs,1);
    QVariant selected;
    const auto pick=[&](const Choice &choice){selected=choice.value;dialog.accept();};
    auto *input=new QWidget;
    auto *inputLayout=new QVBoxLayout(input);
    inputLayout->setContentsMargins(12,20,12,12);
    auto *hint=new QLabel("Press one physical key to select its keyboard action.");
    hint->setWordWrap(true);
    inputLayout->addWidget(hint);
    auto *capture=new KeyCapture([&](QKeyEvent *event){
        const bool keypad=event->modifiers().testFlag(Qt::KeypadModifier);
        const int key=keypad ? event->key() : baseKey(event->key());
#ifdef Q_OS_LINUX
        const int usage=physicalUsage(event);
        if(usage>0) {
            for(const auto &choice:choices) {
                if(choice.kind==ChoiceKind::Keyboard && choice.value.toString().mid(4,2).toInt(nullptr,16)==usage) {
                    pick(choice);return true;
                }
            }
        }
#endif
        for(const auto &choice:choices) {
            if(choice.kind==ChoiceKind::Keyboard && choice.qtKey!=0 &&
               choice.qtKey==key && choice.keypad==keypad) {
                pick(choice);
                return true;
            }
        }
        return false;
    });
    inputLayout->addWidget(capture);
    inputLayout->addStretch();
    tabs->addTab(input,"Input");
    auto *keyboard=new QTabWidget;
    QList<Choice> mainKeys, navigation, extended;
    for(const auto &choice:choices) {
        if(choice.kind!=ChoiceKind::Keyboard)continue;
        bool ok=false;
        const int usage=choice.value.toString().mid(4,2).toInt(&ok,16);
        if(!ok)continue;
        if((usage>=4 && usage<=0x45) || usage==0x65 || usage>=0xe0)mainKeys.append(choice);
        else if(usage>=0x46 && usage<=0x67)navigation.append(choice);
        else extended.append(choice);
    }
    keyboard->addTab(choiceGrid(mainKeys,ChoiceKind::Keyboard,9,current,pick),"Main keyboard");
    keyboard->addTab(choiceGrid(navigation,ChoiceKind::Keyboard,7,current,pick),"Navigation / keypad");
    keyboard->addTab(choiceGrid(extended,ChoiceKind::Keyboard,7,current,pick),"Extended");
    tabs->addTab(keyboard,"Keyboard");
    tabs->addTab(choiceGrid(choices,ChoiceKind::Action,3,current,pick),"Actions");
    tabs->addTab(choiceGrid(choices,ChoiceKind::Device,3,current,pick),"Other");
    QObject::connect(tabs,&QTabWidget::currentChanged,capture,[capture](int index){if(index==0)capture->setFocus();});
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Cancel);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    layout->addWidget(buttons);
    QTimer::singleShot(0,capture,[capture]{capture->setFocus();});
    return dialog.exec()==QDialog::Accepted?selected:QVariant();
}
