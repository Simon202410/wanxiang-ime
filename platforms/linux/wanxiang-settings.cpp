#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMap>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyleHints>
#include <QStyleOptionComboBox>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

struct SettingsSchema {
    QString id;
    QString label;
    bool initial = false;
};

struct SettingChoice {
    QString value;
    QString label;
    bool selected = false;
};

enum SettingMode : qint32 { Boolean, Single, Multiple };

struct SettingGroup {
    QString id;
    QString label;
    qint32 mode = Single;
    bool fixed = false;
    QList<SettingChoice> choices;
};

Q_DECLARE_METATYPE(SettingsSchema)
Q_DECLARE_METATYPE(SettingChoice)
Q_DECLARE_METATYPE(SettingGroup)

QDBusArgument &operator<<(QDBusArgument &arg, const SettingsSchema &schema) {
    arg.beginStructure();
    arg << schema.id << schema.label << schema.initial;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg,
                                SettingsSchema &schema) {
    arg.beginStructure();
    arg >> schema.id >> schema.label >> schema.initial;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const SettingChoice &choice) {
    arg.beginStructure();
    arg << choice.value << choice.label << choice.selected;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SettingChoice &choice) {
    arg.beginStructure();
    arg >> choice.value >> choice.label >> choice.selected;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const SettingGroup &group) {
    arg.beginStructure();
    arg << group.id << group.label << group.mode << group.fixed << group.choices;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SettingGroup &group) {
    arg.beginStructure();
    arg >> group.id >> group.label >> group.mode >> group.fixed >> group.choices;
    arg.endStructure();
    return arg;
}

namespace {

const auto FcitxService = QStringLiteral("org.fcitx.Fcitx5");
const auto EnginePath = QStringLiteral("/wanxiang_ime");
const auto EngineInterface = QStringLiteral("org.fcitx.Fcitx.WanxiangIme1");
const auto SettingsService = QStringLiteral("org.wanxiang.IME.Settings");
const auto SettingsPath = QStringLiteral("/Settings");

constexpr std::array CommonSettings{
    QStringView(u"input_types"), QStringView(u"aux_types"),
    QStringView(u"direct_aux_mode"), QStringView(u"page_size"),
    QStringView(u"enable_correction"), QStringView(u"user_dict_mode"),
    QStringView(u"english_user_dict_mode"), QStringView(u"fuzzy_types")
};

int displayOrder(const QString &id) {
    return std::distance(CommonSettings.begin(),
                         std::find(CommonSettings.begin(), CommonSettings.end(), id));
}

class SettingCombo final : public QComboBox {
public:
    using QComboBox::QComboBox;

protected:
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const auto area = style()->subControlRect(
            QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
        const auto center = QPointF(area.center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPen stroke(palette().color(QPalette::ButtonText), 1.5);
        stroke.setCapStyle(Qt::RoundCap);
        stroke.setJoinStyle(Qt::RoundJoin);
        painter.setPen(stroke);
        QPainterPath chevron;
        chevron.moveTo(center + QPointF(-4, -2));
        chevron.lineTo(center + QPointF(0, 2));
        chevron.lineTo(center + QPointF(4, -2));
        painter.drawPath(chevron);
    }
};

class SettingSwitch final : public QCheckBox {
public:
    explicit SettingSwitch(QWidget *parent = nullptr) : QCheckBox(parent) {
        setFixedSize(45, 28);
    }

protected:
    bool hitButton(const QPoint &position) const override {
        return rect().contains(position);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = palette();
        const QRectF track(2, 3, 41, 22);
        if (hasFocus() && isEnabled()) {
            painter.setPen(QPen(colors.color(QPalette::Highlight), 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5),
                                    12.5, 12.5);
        }
        painter.setPen(Qt::NoPen);
        if (!isEnabled()) {
            painter.setOpacity(0.55);
        }
        painter.setBrush(colors.color(isChecked() ? QPalette::Highlight
                                                  : QPalette::Mid));
        painter.drawRoundedRect(track, 11, 11);
        painter.setBrush(colors.color(isChecked() ? QPalette::HighlightedText
                                                  : QPalette::Base));
        const auto x = isChecked() ? track.right() - 11 : track.left() + 11;
        painter.drawEllipse(QPointF(x, track.center().y()), 7.5, 7.5);
    }
};

bool sameControls(const SettingGroup &left, const SettingGroup &right) {
    return left.id == right.id && left.label == right.label &&
           left.mode == right.mode && left.fixed == right.fixed &&
           std::equal(left.choices.begin(), left.choices.end(),
                      right.choices.begin(), right.choices.end(),
                      [](const SettingChoice &a, const SettingChoice &b) {
                          return a.value == b.value && a.label == b.label;
                      });
}

class SettingsWindow final : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wanxiang.IME.Settings")

public:
    explicit SettingsWindow(const QDBusConnection &bus) : bus_(bus) {
        setWindowTitle(tr("万象设置"));
        setObjectName(QStringLiteral("settingsWindow"));
        setWindowIcon(QIcon(QStringLiteral(":/settings/wanxiang.svg")));
        setMinimumSize(500, 460);
        resize(810, 646);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(25, 21, 25, 15);
        layout->setSpacing(14);

        auto *header = new QHBoxLayout;
        header->setSpacing(12);
        auto *brandTile = new QFrame;
        brandTile->setObjectName(QStringLiteral("brandTile"));
        auto *brandLayout = new QHBoxLayout(brandTile);
        brandLayout->setContentsMargins(7, 7, 7, 7);
        brand_ = new QLabel;
        brand_->setFixedSize(29, 29);
        brand_->setAlignment(Qt::AlignCenter);
        brandLayout->addWidget(brand_);
        header->addWidget(brandTile);
        auto *title = new QLabel(tr("万象设置"));
        title->setObjectName(QStringLiteral("settingsTitle"));
        header->addWidget(title, 1);
        reload_ = new QPushButton(tr("刷新"));
        reload_->setToolTip(tr("重新读取输入方案和设置"));
        header->addWidget(reload_);
        layout->addLayout(header);

        auto *schemaCard = new QFrame;
        schemaCard->setProperty("settingCard", true);
        auto *schemeRow = new QHBoxLayout(schemaCard);
        schemeRow->setContentsMargins(17, 10, 17, 10);
        auto *schemeLabel = new QLabel(tr("输入方案"));
        schemeLabel->setProperty("sectionTitle", true);
        schemeRow->addWidget(schemeLabel, 1);
        schemas_ = new SettingCombo;
        schemas_->setObjectName(QStringLiteral("inputSchema"));
        schemas_->setMinimumWidth(220);
        schemeLabel->setBuddy(schemas_);
        schemeRow->addWidget(schemas_);
        layout->addWidget(schemaCard);

        scroll_ = new QScrollArea;
        scroll_->setObjectName(QStringLiteral("settingsScroll"));
        scroll_->setWidgetResizable(true);
        scroll_->setFrameShape(QFrame::NoFrame);
        scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll_->viewport()->setAutoFillBackground(false);
        layout->addWidget(scroll_, 1);

        status_ = new QLabel;
        status_->setObjectName(QStringLiteral("settingsStatus"));
        status_->setWordWrap(true);
        status_->setMinimumHeight(19);
        layout->addWidget(status_);

        updateAppearance();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                this, &SettingsWindow::updateAppearance);
#endif

        connect(reload_, &QPushButton::clicked, this, &SettingsWindow::queueRefresh);
        connect(schemas_, &QComboBox::currentIndexChanged, this, [this](int) {
            notice({});
            placeholder(tr("正在读取方案设置…"));
            readCurrentSchema();
        });

        refreshTimer_.setSingleShot(true);
        refreshTimer_.setInterval(70);
        connect(&refreshTimer_, &QTimer::timeout, this,
                &SettingsWindow::refresh);
        auto *manager = new QDBusServiceWatcher(
            FcitxService, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(manager, &QDBusServiceWatcher::serviceOwnerChanged, this,
                &SettingsWindow::queueRefresh);
        bus_.connect(FcitxService, EnginePath, EngineInterface,
                     QStringLiteral("RuntimeSettingsChanged"), this,
                     SLOT(queueRefresh()));

        placeholder(tr("正在读取输入方案…"));
        queueRefresh();
    }

public slots:
    Q_SCRIPTABLE void Activate() {
        if (isMinimized()) {
            showNormal();
        } else {
            show();
        }
        raise();
        activateWindow();
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        updateColumns();
    }

    bool event(QEvent *event) override {
        const bool handled = QWidget::event(event);
        if (brand_ && event->type() == QEvent::ApplicationPaletteChange) {
            updateAppearance();
        }
        return handled;
    }

private slots:
    void queueRefresh() {
        if (busy_) {
            refreshPending_ = true;
        } else {
            refreshTimer_.start();
        }
    }

private:
    struct Control {
        SettingGroup setting;
        QWidget *field = nullptr;
        QComboBox *select = nullptr;
        QList<QAbstractButton *> checks;
    };

    void updateAppearance() {
        const auto desktop = QApplication::palette();
        bool dark = desktop.color(QPalette::Window).lightness() < 128;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        const auto scheme = QGuiApplication::styleHints()->colorScheme();
        dark = dark || scheme == Qt::ColorScheme::Dark;
#endif
        if (dark_ == dark) {
            return;
        }
        dark_ = dark;
        const QMap<QByteArray, QByteArray> colors{
            {"canvas", dark ? "#181818" : "#f5f5f5"},
            {"surface", dark ? "#232323" : "#ffffff"},
            {"field", dark ? "#292929" : "#fafafa"},
            {"ink", dark ? "#efefef" : "#202020"},
            {"muted", dark ? "#acacac" : "#646464"},
            {"border", dark ? "#454545" : "#dedede"},
            {"divider", dark ? "#3a3a3a" : "#eaeaea"},
            {"outline", dark ? "#777777" : "#999999"},
            {"hover", dark ? "#353535" : "#eeeeee"},
            {"disabled", dark ? "#262626" : "#f1f1f1"},
            {"focus", dark ? "#a3bdf7" : "#325b9a"},
            {"accent", dark ? "#eaeaea" : "#242424"},
            {"onAccent", dark ? "#202020" : "#ffffff"},
            {"success", dark ? "#83c6a8" : "#286649"},
        };

        const auto shade = [&](const QByteArray &role) {
            return QColor(QString::fromLatin1(colors.value(role)));
        };
        auto colorsForWidgets = desktop;
        colorsForWidgets.setColor(QPalette::Text, shade("ink"));
        colorsForWidgets.setColor(QPalette::ButtonText, shade("muted"));
        colorsForWidgets.setColor(QPalette::Base, shade("surface"));
        colorsForWidgets.setColor(QPalette::Mid, shade("outline"));
        colorsForWidgets.setColor(QPalette::Highlight, shade("accent"));
        colorsForWidgets.setColor(QPalette::HighlightedText, shade("onAccent"));
        colorsForWidgets.setColor(QPalette::Disabled, QPalette::ButtonText, shade("outline"));
        setPalette(colorsForWidgets);

        QFile sheet(QStringLiteral(":/settings/wanxiang-settings.qss"));
        if (sheet.open(QIODevice::ReadOnly)) {
            auto css = sheet.readAll();
            for (auto [name, value] : colors.asKeyValueRange()) {
                css.replace("@" + name + "@", value);
            }
            setStyleSheet(QString::fromUtf8(css));
        }

        const auto scale = brand_->devicePixelRatioF();
        QPixmap logo(brand_->size() * scale);
        logo.setDevicePixelRatio(scale);
        logo.fill(Qt::transparent);
        QSvgRenderer renderer(QStringLiteral(":/settings/wanxiang.svg"));
        QPainter painter(&logo);
        const QRect bounds(QPoint(0, 0), brand_->size());
        renderer.render(&painter, bounds);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(bounds, shade("ink"));
        painter.end();
        brand_->setPixmap(logo);
    }

    void updateColumns() {
        if (!overview_) {
            return;
        }
        const auto direction = width() >= 724 ? QBoxLayout::LeftToRight
                                               : QBoxLayout::TopToBottom;
        if (overview_->direction() != direction) {
            overview_->setDirection(direction);
        }
    }

    template <class Handler>
    void receive(const QDBusPendingCall &call, Handler handler) {
        auto *watch = new QDBusPendingCallWatcher(call, this);
        connect(watch, &QDBusPendingCallWatcher::finished, this,
                [handler = std::move(handler)](QDBusPendingCallWatcher *reply) {
                    handler(*reply);
                    reply->deleteLater();
                });
    }

    QDBusPendingCall engineCall(const QString &method,
                                const QVariantList &arguments = {}) {
        auto message = QDBusMessage::createMethodCall(
            FcitxService, EnginePath, EngineInterface, method);
        message.setArguments(arguments);
        return bus_.asyncCall(message);
    }

    void setBusy(bool busy) {
        busy_ = busy;
        reload_->setEnabled(!busy);
        schemas_->setEnabled(!busy && schemas_->count() > 0);
        if (auto *pane = scroll_->widget()) {
            pane->setEnabled(!busy);
        }
        if (!busy && std::exchange(refreshPending_, false)) {
            refreshTimer_.start();
        }
    }

    void notice(const QString &text, const QString &detail = {}) {
        status_->setText(text);
        status_->setToolTip(detail);
        const bool success = text == tr("已应用");
        if (status_->property("success").toBool() != success) {
            status_->setProperty("success", success);
            status_->style()->unpolish(status_);
            status_->style()->polish(status_);
        }
    }

    void placeholder(const QString &text) {
        auto *label = new QLabel(text);
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        overview_ = nullptr;
        scroll_->setWidget(label);
        controls_.clear();
        shownSchema_.clear();
    }

    QString readError(const QDBusError &error) {
        if (error.name().endsWith(QStringLiteral(".Busy"))) {
            return tr("正在部署方案，请稍候。");
        }
        if (error.type() == QDBusError::ServiceUnknown || !bus_.isConnected()) {
            return tr("请启动 Fcitx5，再点击刷新。");
        }
        return tr("无法读取万象方案，请点击刷新重试。");
    }

    void showReadError(const QDBusError &error) {
        placeholder(readError(error));
        scroll_->widget()->setToolTip(error.message());
        notice({});
        setBusy(false);
    }

    void refresh() {
        if (busy_) {
            refreshPending_ = true;
            return;
        }
        setBusy(true);
        readSchemas(true);
    }

    void readSchemas(bool mayLoadAddon) {
        receive(engineCall(QStringLiteral("ListSettingsSchemas")),
                [this, mayLoadAddon](const QDBusPendingCall &call) {
            const QDBusPendingReply<QList<SettingsSchema>> reply(call);
            if (reply.isError()) {
                const auto error = reply.error();
                if (mayLoadAddon && (error.type() == QDBusError::UnknownObject ||
                                     error.type() == QDBusError::UnknownMethod)) {
                    loadAddon();
                } else {
                    showReadError(error);
                }
                return;
            }
            const auto selected = schemas_->currentData().toString();
            {
                const QSignalBlocker blocker(schemas_);
                schemas_->clear();
                int initialIndex = 0;
                for (const auto &schema : reply.value()) {
                    if (schema.initial) {
                        initialIndex = schemas_->count();
                    }
                    schemas_->addItem(schema.label, schema.id);
                }
                const auto index = schemas_->findData(selected);
                schemas_->setCurrentIndex(index >= 0 ? index : initialIndex);
            }
            readCurrentSchema();
        });
    }

    void loadAddon() {
        auto message = QDBusMessage::createMethodCall(
            FcitxService, QStringLiteral("/controller"),
            QStringLiteral("org.fcitx.Fcitx.Controller1"),
            QStringLiteral("GetConfig"));
        message << QStringLiteral("fcitx://config/addon/wanxiang-ime");
        receive(bus_.asyncCall(message), [this](const QDBusPendingCall &call) {
            if (call.isError()) {
                showReadError(call.error());
            } else {
                readSchemas(false);
            }
        });
    }

    void readCurrentSchema() {
        const auto schema = schemas_->currentData().toString();
        if (schema.isEmpty()) {
            placeholder(tr("暂无已部署的输入方案。"));
            setBusy(false);
            return;
        }
        setBusy(true);
        receive(engineCall(QStringLiteral("GetRuntimeSettings"), {schema}),
                [this, schema](const QDBusPendingCall &call) {
            const QDBusPendingReply<QList<SettingGroup>> reply(call);
            if (reply.isError()) {
                showReadError(reply.error());
                return;
            }
            auto groups = reply.value();
            std::stable_sort(groups.begin(), groups.end(),
                             [](const SettingGroup &a, const SettingGroup &b) {
                                 return displayOrder(a.id) < displayOrder(b.id);
                             });
            showGroups(schema, groups);
            setBusy(false);
        });
    }

    void showGroups(const QString &schema, const QList<SettingGroup> &groups) {
        if (groups.isEmpty()) {
            placeholder(tr("此方案没有声明运行时设置。"));
            return;
        }
        if (schema == shownSchema_ &&
            std::equal(controls_.begin(), controls_.end(),
                       groups.begin(), groups.end(),
                       [](const Control &control, const SettingGroup &group) {
                           return sameControls(control.setting, group);
                       })) {
            for (qsizetype index = 0; index < groups.size(); ++index) {
                controls_[index].setting = groups[index];
                updateControl(controls_[index]);
            }
            return;
        }

        auto *pane = new QWidget;
        pane->setObjectName(QStringLiteral("settingsPane"));
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(14);

        overview_ = new QBoxLayout(QBoxLayout::TopToBottom);
        overview_->setSpacing(14);
        stack->addLayout(overview_);
        updateColumns();

        QVBoxLayout *inputCard = nullptr;
        QVBoxLayout *candidateCard = nullptr;
        QVBoxLayout *otherCard = nullptr;
        controls_.clear();
        for (const auto &group : groups) {
            const auto index = controls_.size();
            controls_.append(Control{.setting = group});
            auto &control = controls_.last();
            createControl(control, index);

            const int order = displayOrder(group.id);
            if (group.mode == Multiple) {
                auto *card = addCard(stack, group.fixed
                    ? tr("%1（方案固定）").arg(group.label) : group.label);
                card->addWidget(control.field);
            } else if (order < 3) {
                if (!inputCard) {
                    inputCard = addCard(overview_, tr("拼音与辅助码"), 1);
                }
                addRow(inputCard, control);
            } else if (order < 7) {
                if (!candidateCard) {
                    candidateCard = addCard(overview_, tr("候选与学习"), 1);
                }
                addRow(candidateCard, control);
            } else {
                if (!otherCard) {
                    otherCard = addCard(stack, tr("其他设置"));
                }
                addRow(otherCard, control);
            }
            updateControl(control);
        }

        if (overview_->count() == 0) {
            stack->removeItem(overview_);
            delete overview_;
            overview_ = nullptr;
        }
        stack->addStretch(1);
        scroll_->setWidget(pane);
        shownSchema_ = schema;
    }

    QVBoxLayout *addCard(QBoxLayout *parent, const QString &name, int stretch = 0) {
        auto *card = new QFrame;
        card->setProperty("settingCard", true);
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(16, 13, 16, 12);
        layout->setSpacing(9);
        auto *title = new QLabel(name);
        title->setProperty("sectionTitle", true);
        layout->addWidget(title);
        auto *body = new QVBoxLayout;
        body->setSpacing(0);
        layout->addLayout(body);
        layout->addStretch(1);
        parent->addWidget(card, stretch);
        return body;
    }

    void addRow(QVBoxLayout *body, const Control &control) {
        if (body->count() > 0) {
            auto *divider = new QFrame;
            divider->setProperty("settingDivider", true);
            divider->setFixedHeight(1);
            body->addWidget(divider);
        }

        auto *row = new QHBoxLayout;
        row->setSpacing(10);
        row->setContentsMargins(0, 6, 0, 6);
        auto *label = new QLabel(control.setting.label);
        label->setWordWrap(true);
        label->setBuddy(control.field);
        if (control.setting.fixed) {
            auto *description = new QVBoxLayout;
            description->setSpacing(2);
            description->addWidget(label);
            auto *fixed = new QLabel(tr("方案固定"));
            fixed->setProperty("secondaryText", true);
            description->addWidget(fixed);
            row->addLayout(description, 1);
        } else {
            row->addWidget(label, 1);
        }
        row->addWidget(control.field);
        body->addLayout(row);
    }

    void createControl(Control &control, qsizetype index) {
        const auto &group = control.setting;
        if (group.mode == Multiple) {
            auto *box = new QWidget;
            auto *grid = new QGridLayout(box);
            grid->setContentsMargins(0, 2, 0, 1);
            grid->setSpacing(8);
            const QFontMetrics metrics(font());
            const bool longLabels = std::any_of(
                group.choices.begin(), group.choices.end(), [&](const auto &item) {
                    return metrics.horizontalAdvance(item.label) > 84;
                });
            const int columns = longLabels ? 2 : 4;
            for (const auto &item : group.choices) {
                auto *chip = new QPushButton(item.label);
                chip->setCheckable(true);
                chip->setProperty("settingChoice", true);
                const auto cell = control.checks.size();
                grid->addWidget(chip, cell / columns, cell % columns);
                control.checks.append(chip);
                connect(chip, &QPushButton::toggled, this, [this, index] {
                    QStringList values;
                    const auto &control = controls_[index];
                    for (qsizetype i = 0; i < control.checks.size(); ++i) {
                        if (control.checks[i]->isChecked()) {
                            values.append(control.setting.choices[i].value);
                        }
                    }
                    apply(index, values);
                });
            }
            for (int column = 0; column < columns; ++column) {
                grid->setColumnStretch(column, 1);
            }
            control.field = box;
        } else if (group.mode == Boolean) {
            auto *toggle = new SettingSwitch;
            control.checks.append(toggle);
            control.field = toggle;
            connect(toggle, &QCheckBox::toggled, this, [this, index](bool value) {
                apply(index, {value ? QStringLiteral("true")
                                    : QStringLiteral("false")});
            });
        } else {
            auto *select = new SettingCombo;
            select->setMinimumWidth(142);
            select->setMaximumWidth(200);
            select->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            select->setMinimumContentsLength(9);
            for (const auto &item : group.choices) {
                select->addItem(item.label, item.value);
            }
            control.select = select;
            control.field = select;
            connect(select, &QComboBox::activated, this, [this, index, select](int row) {
                apply(index, {select->itemData(row).toString()});
            });
        }
        control.field->setObjectName(group.id);
        control.field->setAccessibleName(group.label);
        control.field->setEnabled(!group.fixed);
    }

    void updateControl(const Control &control) {
        const auto &group = control.setting;
        if (control.select) {
            const QSignalBlocker blocker(control.select);
            const auto selected = std::find_if(group.choices.begin(), group.choices.end(),
                                               [](const SettingChoice &item) {
                                                   return item.selected;
                                               });
            control.select->setCurrentIndex(selected == group.choices.end()
                ? -1 : std::distance(group.choices.begin(), selected));
            return;
        }
        for (qsizetype i = 0; i < control.checks.size(); ++i) {
            const QSignalBlocker blocker(control.checks[i]);
            const auto value = group.mode == Boolean ? QStringLiteral("true")
                                                     : group.choices[i].value;
            control.checks[i]->setChecked(std::any_of(
                group.choices.begin(), group.choices.end(),
                [&](const SettingChoice &item) {
                    return item.value == value && item.selected;
                }));
        }
    }

    void apply(qsizetype index, const QStringList &values) {
        auto &control = controls_[index];
        QStringList previous;
        for (const auto &choice : control.setting.choices) {
            if (choice.selected) {
                previous.append(choice.value);
            }
        }
        if (busy_ || previous == values) {
            return;
        }

        setBusy(true);
        notice(tr("正在应用…"));
        receive(engineCall(QStringLiteral("SetRuntimeSetting"),
                           {shownSchema_, control.setting.id, values}),
                [this, index](const QDBusPendingCall &call) {
            const QDBusPendingReply<SettingGroup> reply(call);
            auto &control = controls_[index];
            if (reply.isError()) {
                const auto error = reply.error();
                const bool partial = error.name().endsWith(QStringLiteral(".PartialUpdate"));
                notice(partial ? tr("部分会话未恢复，正在重新读取设置。")
                               : tr("这项设置未应用。"), error.message());
                refreshPending_ = refreshPending_ || partial;
            } else {
                control.setting = reply.value();
                notice(tr("已应用"));
            }
            updateControl(control);
            setBusy(false);
        });
    }

    QDBusConnection bus_;
    QTimer refreshTimer_;
    QComboBox *schemas_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QPushButton *reload_ = nullptr;
    QLabel *brand_ = nullptr;
    QLabel *status_ = nullptr;
    QBoxLayout *overview_ = nullptr;
    std::optional<bool> dark_;
    QList<Control> controls_;
    QString shownSchema_;
    bool busy_ = false;
    bool refreshPending_ = false;
};

} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("wanxiang-settings"));
    app.setDesktopFileName(QStringLiteral("org.wanxiang.IME.Settings"));

    qDBusRegisterMetaType<SettingsSchema>();
    qDBusRegisterMetaType<SettingChoice>();
    qDBusRegisterMetaType<QList<SettingChoice>>();
    qDBusRegisterMetaType<SettingGroup>();
    qDBusRegisterMetaType<QList<SettingGroup>>();
    qDBusRegisterMetaType<QList<SettingsSchema>>();

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && !bus.registerService(SettingsService)) {
        const auto activate = QDBusMessage::createMethodCall(
            SettingsService, SettingsPath, SettingsService,
            QStringLiteral("Activate"));
        if (bus.call(activate, QDBus::Block, 2000).type() == QDBusMessage::ReplyMessage) {
            return 0;
        }
        if (!bus.registerService(SettingsService)) {
            return 1;
        }
    }

    SettingsWindow window(bus);
    if (bus.isConnected()) {
        bus.registerObject(SettingsPath, &window, QDBusConnection::ExportScriptableSlots);
    }
    window.Activate();
    return app.exec();
}

#include "wanxiang-settings.moc"
