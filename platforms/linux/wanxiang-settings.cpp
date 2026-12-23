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
#include <QDBusVariant>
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
#include <QStackedWidget>
#include <QStyleHints>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <initializer_list>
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

struct FcitxConfigOption {
    QString id;
    QString type;
    QString label;
    QDBusVariant defaultValue;
    QVariantMap attributes;
};

struct FcitxConfigSection {
    QString name;
    QList<FcitxConfigOption> options;
};

Q_DECLARE_METATYPE(FcitxConfigOption)
Q_DECLARE_METATYPE(FcitxConfigSection)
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

QDBusArgument &operator<<(QDBusArgument &arg, const FcitxConfigOption &option) {
    arg.beginStructure();
    arg << option.id << option.type << option.label << option.defaultValue << option.attributes;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, FcitxConfigOption &option) {
    arg.beginStructure();
    arg >> option.id >> option.type >> option.label >> option.defaultValue >> option.attributes;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const FcitxConfigSection &section) {
    arg.beginStructure();
    arg << section.name << section.options;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, FcitxConfigSection &section) {
    arg.beginStructure();
    arg >> section.name >> section.options;
    arg.endStructure();
    return arg;
}

namespace {

const auto FcitxService = QStringLiteral("org.fcitx.Fcitx5");
const auto EnginePath = QStringLiteral("/wanxiang_ime");
const auto EngineInterface = QStringLiteral("org.fcitx.Fcitx.WanxiangIme1");
const auto SettingsService = QStringLiteral("org.wanxiang.IME.Settings");
const auto SettingsPath = QStringLiteral("/Settings");
const auto AddonConfigUri = QStringLiteral("fcitx://config/addon/wanxiang-ime");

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

struct SwitchColors {
    QColor offTrack;
    QColor onTrack;
    QColor offThumb;
    QColor onThumb;
    QColor focus;
};

class SettingSwitch final : public QCheckBox {
public:
    explicit SettingSwitch(const SwitchColors &colors) : colors_(colors) {
        setFixedSize(45, 28);
    }

protected:
    bool hitButton(const QPoint &position) const override {
        return rect().contains(position);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool checked = isChecked();
        const QRectF track(2, 3, 41, 22);
        if (hasFocus() && isEnabled()) {
            painter.setPen(QPen(colors_.focus, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5),
                                    12.5, 12.5);
        }
        painter.setPen(Qt::NoPen);
        if (!isEnabled()) {
            painter.setOpacity(0.55);
        }
        painter.setBrush(checked ? colors_.onTrack : colors_.offTrack);
        painter.drawRoundedRect(track, 11, 11);
        painter.setBrush(checked ? colors_.onThumb : colors_.offThumb);
        const auto x = checked ? track.right() - 11 : track.left() + 11;
        painter.drawEllipse(QPointF(x, track.center().y()), 7.5, 7.5);
    }

private:
    const SwitchColors &colors_;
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
        resize(810, 686);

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
        reload_->setToolTip(tr("重新读取当前页面的设置"));
        header->addWidget(reload_);
        layout->addLayout(header);

        tabs_ = new QTabBar;
        tabs_->setObjectName(QStringLiteral("settingsTabs"));
        tabs_->setExpanding(false);
        tabs_->setDrawBase(false);
        tabs_->setAccessibleName(tr("设置页面"));
        tabs_->addTab(tr("方案设置"));
        tabs_->addTab(tr("通用设置"));
        layout->addWidget(tabs_);

        auto *pages = new QStackedWidget;
        layout->addWidget(pages, 1);
        auto *schemaPage = new QWidget;
        auto *schemaLayout = new QVBoxLayout(schemaPage);
        schemaLayout->setContentsMargins(0, 0, 0, 0);
        schemaLayout->setSpacing(14);
        pages->addWidget(schemaPage);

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
        schemas_->setToolTip(tr("本页设置按选中的输入方案保存"));
        schemeLabel->setBuddy(schemas_);
        schemeRow->addWidget(schemas_);
        schemaLayout->addWidget(schemaCard);

        scroll_ = makeScroll(QStringLiteral("settingsScroll"));
        schemaLayout->addWidget(scroll_, 1);
        pages->addWidget(createGeneralPage());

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
        connect(tabs_, &QTabBar::currentChanged, this, [this, pages](int page) {
            pages->setCurrentIndex(page);
            notice({});
            refreshTimer_.stop();
            refresh();
        });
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
                     SLOT(onSchemaSettingsChanged()));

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
    void onSchemaSettingsChanged() {
        if (tabs_->currentIndex() == SchemePage) {
            queueRefresh();
        }
    }

    void queueRefresh() {
        if (busy_) {
            refreshPending_ = true;
        } else {
            refreshTimer_.start();
        }
    }

private:
    enum Page { SchemePage, GeneralPage };

    struct Control {
        SettingGroup setting;
        QWidget *field = nullptr;
        QComboBox *select = nullptr;
        QList<QAbstractButton *> checks;
    };

    struct GeneralControl {
        Control control;
        QString saved;
        QString defaultValue;
    };

    static QScrollArea *makeScroll(const QString &name) {
        auto *scroll = new QScrollArea;
        scroll->setObjectName(name);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        return scroll;
    }

    QWidget *createGeneralPage() {
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(14);
        generalScroll_ = makeScroll(QStringLiteral("generalSettingsScroll"));
        layout->addWidget(generalScroll_, 1);

        auto *actions = new QHBoxLayout;
        restoreGeneral_ = new QPushButton(tr("恢复默认"));
        restoreGeneral_->setObjectName(QStringLiteral("restoreGeneralSettings"));
        restoreGeneral_->setToolTip(tr("将本页设置恢复为默认值，点击应用后生效"));
        actions->addWidget(restoreGeneral_);
        actions->addStretch(1);

        applyGeneral_ = new QPushButton(tr("应用"));
        applyGeneral_->setObjectName(QStringLiteral("applyGeneralSettings"));
        applyGeneral_->setProperty("settingsPrimary", true);
        actions->addWidget(applyGeneral_);
        layout->addLayout(actions);

        connect(restoreGeneral_, &QPushButton::clicked, this, [this] {
            for (qsizetype index = 0; index < generalControls_.size(); ++index) {
                stageGeneralValue(index, generalControls_[index].defaultValue);
            }
            updateGeneralDraftStatus();
        });
        connect(applyGeneral_, &QPushButton::clicked, this, &SettingsWindow::applyGeneralSettings);
        updateGeneralButtons();
        return page;
    }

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
        switchColors_ = {
            .offTrack = shade("muted"),
            .onTrack = shade("accent"),
            .offThumb = shade("surface"),
            .onThumb = shade("onAccent"),
            .focus = shade("focus"),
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

    QDBusPendingCall addonConfigCall(const QString &method,
                                    const QVariantList &arguments = {}) {
        auto message = QDBusMessage::createMethodCall(
            FcitxService, QStringLiteral("/controller"),
            QStringLiteral("org.fcitx.Fcitx.Controller1"), method);
        message.setArguments(QVariantList{AddonConfigUri} + arguments);
        return bus_.asyncCall(message);
    }

    void setBusy(bool busy) {
        busy_ = busy;
        tabs_->setEnabled(!busy);
        reload_->setEnabled(!busy);
        schemas_->setEnabled(!busy && schemas_->count() > 0);
        for (auto *scroll : {scroll_, generalScroll_}) {
            if (auto *pane = scroll->widget()) {
                pane->setEnabled(!busy);
            }
        }
        updateGeneralButtons();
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

    static QLabel *centeredMessage(const QString &text) {
        auto *label = new QLabel(text);
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        return label;
    }

    void placeholder(const QString &text) {
        overview_ = nullptr;
        scroll_->setWidget(centeredMessage(text));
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
        if (tabs_->currentIndex() == GeneralPage) {
            readGeneralSettings();
        } else {
            readSchemas(true);
        }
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
        receive(addonConfigCall(QStringLiteral("GetConfig")), [this](const QDBusPendingCall &call) {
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

    void readGeneralSettings(const QVariantMap &expected = {}) {
        receive(addonConfigCall(QStringLiteral("GetConfig")),
                [this, expected](const QDBusPendingCall &call) {
            const QDBusPendingReply<QDBusVariant, QList<FcitxConfigSection>> reply(call);
            if (reply.isError()) {
                generalControls_.clear();
                generalScroll_->setWidget(centeredMessage(
                    tr("无法读取万象通用设置。请确认 Fcitx5 已启动，再点击刷新。")));
                generalScroll_->widget()->setToolTip(reply.error().message());
                notice(expected.isEmpty() ? QString{} : tr("设置已提交，暂时无法确认结果。"));
            } else {
                const auto values = qdbus_cast<QVariantMap>(reply.argumentAt<0>().variant());
                showGeneralSettings(reply.argumentAt<1>(), values);
                if (expected.isEmpty()) {
                    updateGeneralDraftStatus();
                } else {
                    bool applied = true;
                    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
                        if (values.value(it.key()).toString() != it.value().toString()) {
                            applied = false;
                            break;
                        }
                    }
                    notice(applied ? tr("已应用") : tr("部分设置与提交值不一致。"));
                }
            }
            setBusy(false);
        });
    }

    QString generalChoiceLabel(const QString &value, const QString &fallback) const {
        static const QMap<QString, QString> labels{
            {QStringLiteral("Do not show"), tr("关闭")},
            {QStringLiteral("Composing text"), tr("显示编辑文本")},
            {QStringLiteral("Commit preview"), tr("显示上屏预览")},
            {QStringLiteral("Follow Global Configuration"), tr("跟随 Fcitx5 设置")},
            {QStringLiteral("All"), tr("所有应用共享")},
            {QStringLiteral("Program"), tr("同一应用共享")},
            {QStringLiteral("No"), tr("每个输入框独立")},
            {QStringLiteral("Clear"), tr("清除输入")},
            {QStringLiteral("Commit raw input"), tr("上屏原始编码")},
            {QStringLiteral("Commit composing text"), tr("上屏编辑文本")},
            {QStringLiteral("Commit commit preview"), tr("上屏预览结果")},
        };
        return labels.value(value, fallback);
    }

    void showGeneralSettings(const QList<FcitxConfigSection> &sections, const QVariantMap &values) {
        QMap<QString, const FcitxConfigOption *> options;
        for (const auto &section : sections) {
            for (const auto &option : section.options) {
                options.insert(option.id, &option);
            }
        }

        auto *pane = new QWidget;
        pane->setObjectName(QStringLiteral("settingsPane"));
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(14);
        generalControls_.clear();
        const auto staged = std::exchange(generalDraft_, {});

        const auto addSettings = [&](const QString &title,
                                     std::initializer_list<std::pair<QString, QString>> fields) {
            QVBoxLayout *body = nullptr;
            for (const auto &[id, label] : fields) {
                const auto *option = options.value(id);
                if (!option) {
                    continue;
                }

                GeneralControl entry;
                auto &setting = entry.control.setting;
                setting.id = id;
                setting.label = label;
                const auto initial = option->defaultValue.variant();
                entry.saved = values.value(id, initial).toString();
                entry.defaultValue = initial.toString();
                if (option->type == QStringLiteral("Boolean")) {
                    setting.mode = Boolean;
                    setting.choices = {{QStringLiteral("false"), {}}, {QStringLiteral("true"), {}}};
                    entry.saved = entry.saved.toLower();
                    entry.defaultValue = entry.defaultValue.toLower();
                } else if (option->type == QStringLiteral("Enum")) {
                    const auto items = qdbus_cast<QVariantMap>(option->attributes.value(QStringLiteral("Enum")));
                    const auto labels = qdbus_cast<QVariantMap>(option->attributes.value(QStringLiteral("EnumI18n")));
                    for (qsizetype row = 0; row < items.size(); ++row) {
                        const auto key = QString::number(row);
                        const auto value = items.value(key).toString();
                        if (!value.isEmpty()) {
                            setting.choices.append({value,
                                generalChoiceLabel(value, labels.value(key, value).toString())});
                        }
                    }
                }
                if (setting.choices.isEmpty()) {
                    continue;
                }

                if (!body) {
                    body = addCard(stack, title);
                }
                const auto index = generalControls_.size();
                generalControls_.append(std::move(entry));
                auto &saved = generalControls_.last();
                createScalarControl(saved.control, [this, index](const QString &value) {
                    stageGeneralValue(index, value);
                    updateGeneralDraftStatus();
                });
                addRow(body, saved.control);
                stageGeneralValue(index, staged.value(id, saved.saved).toString());
            }
        };

        addSettings(tr("预编辑"), {
            {QStringLiteral("PreeditMode"), tr("输入框内的预编辑")},
            {QStringLiteral("PreeditCursorPositionAtBeginning"), tr("预编辑光标固定在开头")},
        });
        addSettings(tr("输入状态"), {
            {QStringLiteral("InputState"), tr("共享中英文状态")},
            {QStringLiteral("SwitchInputMethodBehavior"), tr("切换输入法时")},
            {QStringLiteral("LatinModeNameFromSchema"), tr("使用方案的英文模式名称")},
        });
        if (generalControls_.isEmpty()) {
            stack->addWidget(centeredMessage(tr("当前版本暂无可修改的通用设置。")), 1);
        } else {
            stack->addStretch(1);
        }
        generalScroll_->setWidget(pane);
    }

    void stageGeneralValue(qsizetype index, const QString &value) {
        auto &entry = generalControls_[index];
        auto &setting = entry.control.setting;
        const auto available = std::any_of(setting.choices.begin(), setting.choices.end(),
                                           [&](const auto &choice) { return choice.value == value; });
        const auto &selected = available ? value : entry.saved;
        if (selected == entry.saved) {
            generalDraft_.remove(setting.id);
        } else {
            generalDraft_.insert(setting.id, selected);
        }
        for (auto &choice : setting.choices) {
            choice.selected = choice.value == selected;
        }
        updateControl(entry.control);
    }

    void updateGeneralButtons() {
        applyGeneral_->setEnabled(!busy_ && !generalControls_.isEmpty() && !generalDraft_.isEmpty());
        restoreGeneral_->setEnabled(!busy_ && std::any_of(
            generalControls_.begin(), generalControls_.end(), [this](const auto &entry) {
                return generalDraft_.value(entry.control.setting.id, entry.saved).toString() != entry.defaultValue;
            }));
    }

    void updateGeneralDraftStatus() {
        updateGeneralButtons();
        notice(generalDraft_.isEmpty() ? QString{} : tr("有未应用的更改"));
    }

    void applyGeneralSettings() {
        if (!applyGeneral_->isEnabled()) {
            return;
        }
        auto changes = generalDraft_;
        for (const auto &entry : generalControls_) {
            const auto &setting = entry.control.setting;
            if (setting.mode == Boolean && changes.contains(setting.id)) {
                changes[setting.id] = changes.value(setting.id).toString() == QStringLiteral("true")
                    ? QStringLiteral("True") : QStringLiteral("False");
            }
        }

        setBusy(true);
        notice(tr("正在应用…"));
        receive(addonConfigCall(QStringLiteral("SetConfig"), {QVariant::fromValue(QDBusVariant(changes))}),
                [this, changes](const QDBusPendingCall &call) {
            if (call.isError()) {
                notice(tr("通用设置未应用。"), call.error().message());
                setBusy(false);
                return;
            }
            readGeneralSettings(changes);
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
            if (group.choices.isEmpty()) {
                control.field = centeredMessage(tr("暂无可选项"));
                prepareField(control);
                return;
            }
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
        } else {
            createScalarControl(control, [this, index](const QString &value) {
                apply(index, {value});
            });
            return;
        }
        prepareField(control);
    }

    template <class Change>
    void createScalarControl(Control &control, Change change) {
        const auto &group = control.setting;
        if (group.mode == Boolean) {
            auto *toggle = new SettingSwitch(switchColors_);
            control.checks.append(toggle);
            control.field = toggle;
            connect(toggle, &QCheckBox::toggled, this, [change](bool value) {
                change(value ? QStringLiteral("true") : QStringLiteral("false"));
            });
        } else {
            auto *select = new SettingCombo;
            select->setMinimumWidth(142);
            select->setMaximumWidth(200);
            select->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            select->setMinimumContentsLength(9);
            select->setPlaceholderText(group.choices.isEmpty()
                ? tr("暂无可选项") : tr("未选择"));
            for (const auto &item : group.choices) {
                select->addItem(item.label, item.value);
            }
            control.select = select;
            control.field = select;
            connect(select, &QComboBox::activated, this, [change, select](int row) {
                change(select->itemData(row).toString());
            });
        }
        prepareField(control);
    }

    static void prepareField(const Control &control) {
        control.field->setObjectName(control.setting.id);
        control.field->setAccessibleName(control.setting.label);
        control.field->setEnabled(!control.setting.fixed && !control.setting.choices.isEmpty());
    }

    void updateControl(const Control &control) {
        const auto &group = control.setting;
        if (group.mode == Multiple) {
            for (qsizetype i = 0; i < control.checks.size(); ++i) {
                const QSignalBlocker blocker(control.checks[i]);
                control.checks[i]->setChecked(group.choices[i].selected);
            }
            return;
        }

        const auto selected = std::find_if(group.choices.begin(), group.choices.end(),
                                           [](const SettingChoice &item) { return item.selected; });
        if (control.select) {
            const QSignalBlocker blocker(control.select);
            control.select->setCurrentIndex(selected == group.choices.end()
                ? -1 : std::distance(group.choices.begin(), selected));
            return;
        }

        auto *toggle = control.checks.front();
        const QSignalBlocker blocker(toggle);
        const bool on = selected != group.choices.end() && selected->value == QStringLiteral("true");
        const bool valid = on || (selected != group.choices.end() && selected->value == QStringLiteral("false"));
        toggle->setChecked(on);
        toggle->setEnabled(valid && !group.fixed);
    }

    void apply(qsizetype index, const QStringList &values) {
        auto &control = controls_[index];
        QStringList previous;
        for (const auto &choice : control.setting.choices) {
            if (choice.selected) {
                previous.append(choice.value);
            }
        }
        if (busy_ || control.setting.fixed || shownSchema_.isEmpty() ||
            shownSchema_ != schemas_->currentData().toString() || previous == values) {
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
                notice(tr("已应用"));
                auto group = reply.value();
                if (!sameControls(control.setting, group)) {
                    readCurrentSchema();
                    return;
                }
                control.setting = std::move(group);
            }
            updateControl(control);
            setBusy(false);
        });
    }

    QDBusConnection bus_;
    QTimer refreshTimer_;
    QTabBar *tabs_ = nullptr;
    QComboBox *schemas_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QScrollArea *generalScroll_ = nullptr;
    QPushButton *reload_ = nullptr;
    QPushButton *restoreGeneral_ = nullptr;
    QPushButton *applyGeneral_ = nullptr;
    QLabel *brand_ = nullptr;
    QLabel *status_ = nullptr;
    QBoxLayout *overview_ = nullptr;
    std::optional<bool> dark_;
    SwitchColors switchColors_;
    QList<Control> controls_;
    QList<GeneralControl> generalControls_;
    QVariantMap generalDraft_;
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
    qDBusRegisterMetaType<FcitxConfigOption>();
    qDBusRegisterMetaType<QList<FcitxConfigOption>>();
    qDBusRegisterMetaType<FcitxConfigSection>();
    qDBusRegisterMetaType<QList<FcitxConfigSection>>();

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
