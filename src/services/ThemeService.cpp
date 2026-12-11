// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/ThemeService.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmapCache>
#include <QPlainTextEdit>
#include <QProxyStyle>
#include <QPushButton>
#include <QScrollArea>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOptionButton>
#include <QStyleOptionFrame>
#include <QStyleOptionViewItem>
#include <QSvgRenderer>
#include <QTextEdit>
#include <QWidget>
#include <algorithm>
#include <atomic>

namespace moodboost {

namespace {

constexpr int kThemedIconPathRole = Qt::UserRole + 77;
constexpr const char* kThemedIconProp = "themedIconPath";
constexpr const char* kThemedIconSizeProp = "themedIconSize";

std::atomic<bool> g_darkThemeActive{false};

QColor bannerTextColorForAncestor(const QWidget* w, bool dark) {
    for (const QWidget* p = w ? w->parentWidget() : nullptr; p != nullptr; p = p->parentWidget()) {
        const QString name = p->objectName();
        if (name == QLatin1String("BannerInfo")) {
            return dark ? QColor(QStringLiteral("#DCEBFF")) : QColor(QStringLiteral("#1D3E66"));
        }
        if (name == QLatin1String("BannerSupport")) {
            return dark ? QColor(QStringLiteral("#DDF2D4")) : QColor(QStringLiteral("#234E18"));
        }
        if (name == QLatin1String("BannerWarning")) {
            return dark ? QColor(QStringLiteral("#FAD2D2")) : QColor(QStringLiteral("#7F1D1D"));
        }
        if (p->property("card").toBool() || name == QLatin1String("Card") || name == QLatin1String("PageCanvas")) {
            break;
        }
    }
    return {};
}

QPixmap renderTintedSvgPixmap(const QString& svgResourcePath, int sizePx, const QString& hexColor, int dpr) {
    const QString cacheKey = QStringLiteral("mb_svg_%1_%2_%3_%4x")
                                 .arg(svgResourcePath, hexColor)
                                 .arg(sizePx)
                                 .arg(dpr);
    QPixmap cached;
    if (QPixmapCache::find(cacheKey, &cached)) {
        return cached;
    }

    QFile file(svgResourcePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QByteArray svgData = file.readAll();
    svgData.replace("currentColor", hexColor.toUtf8());

    QSvgRenderer renderer(svgData);
    if (!renderer.isValid()) {
        return {};
    }

    const int px = qMax(1, sizePx * dpr);
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(static_cast<qreal>(dpr));
    pm.fill(Qt::transparent);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(0.0, 0.0, static_cast<qreal>(sizePx), static_cast<qreal>(sizePx)));
    painter.end();

    QPixmapCache::insert(cacheKey, pm);
    return pm;
}

void refreshThemedIconsOnWidget(QWidget* w, bool dark) {
    if (!w) {
        return;
    }

    if (auto* btn = qobject_cast<QAbstractButton*>(w)) {
        const QString iconPath = btn->property(kThemedIconProp).toString();
        if (!iconPath.isEmpty()) {
            btn->setIcon(ThemeService::themedIcon(iconPath, dark));
        }
    } else if (auto* lbl = qobject_cast<QLabel*>(w)) {
        const QString iconPath = lbl->property(kThemedIconProp).toString();
        if (!iconPath.isEmpty()) {
            const int sz = qMax(12, lbl->property(kThemedIconSizeProp).toInt());
            lbl->setPixmap(ThemeService::themedPixmap(iconPath, sz, dark));
        }
    } else if (auto* list = qobject_cast<QListWidget*>(w)) {
        for (int i = 0; i < list->count(); ++i) {
            if (QListWidgetItem* item = list->item(i)) {
                const QString iconPath = item->data(kThemedIconPathRole).toString();
                if (!iconPath.isEmpty()) {
                    item->setIcon(ThemeService::themedIcon(iconPath, dark));
                }
            }
        }
    }

    const auto actions = w->actions();
    for (QAction* act : actions) {
        if (!act) {
            continue;
        }
        const QString iconPath = act->property(kThemedIconProp).toString();
        if (!iconPath.isEmpty()) {
            act->setIcon(ThemeService::themedIcon(iconPath, dark));
        }
        if (QMenu* subMenu = act->menu()) {
            const QString menuIconPath = subMenu->menuAction()->property(kThemedIconProp).toString();
            if (!menuIconPath.isEmpty()) {
                subMenu->setIcon(ThemeService::themedIcon(menuIconPath, dark));
            }
        }
    }
}

/// Pure native Qt QProxyStyle over Fusion cloning KeePassXC's visual style (100% QSS-free).
class MoodBoostNativeStyle final : public QProxyStyle {
public:
    explicit MoodBoostNativeStyle(bool darkMode, int textScalePercent)
        : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion")))
        , m_dark(darkMode)
        , m_textScale(std::clamp(textScalePercent, 85, 150)) {}

    void setThemeState(bool darkMode, int textScalePercent) {
        m_dark = darkMode;
        m_textScale = std::clamp(textScalePercent, 85, 150);
    }

    void polish(QWidget* widget) override {
        QProxyStyle::polish(widget);
        if (!widget) {
            return;
        }
        applyNativeWidgetAppearance(widget);
    }

    void drawPrimitive(PrimitiveElement element,
                       const QStyleOption* option,
                       QPainter* painter,
                       const QWidget* widget) const override {
        // KeePassXC clean 1px bordered Unlock / Setup box
        if (element == PE_Frame && widget && widget->property("unlockBox").toBool()) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, false);
            const QRect r = option->rect.adjusted(0, 0, -1, -1);
            const QColor fill = m_dark ? QColor(QStringLiteral("#2E2E2E"))
                                       : QColor(QStringLiteral("#FBFBFB"));
            const QColor border = m_dark ? QColor(QStringLiteral("#484848"))
                                         : QColor(QStringLiteral("#D2D2D2"));
            painter->fillRect(option->rect, fill);
            painter->setPen(QPen(border, 1));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(r);
            painter->restore();
            return;
        }

        // Crisp visible border for QPlainTextEdit, QTextEdit, and scroll views (fixes dark-on-dark black border in Dark Mode)
        if (element == PE_Frame && widget) {
            const bool isTextInput = (qobject_cast<const QPlainTextEdit*>(widget) != nullptr)
                                     || (qobject_cast<const QTextEdit*>(widget) != nullptr);
            const auto* scrollArea = qobject_cast<const QAbstractScrollArea*>(widget);
            if (isTextInput || (scrollArea && scrollArea->frameShape() != QFrame::NoFrame)) {
                const bool enabled = (option->state & QStyle::State_Enabled);
                const bool focused = isTextInput && (option->state & QStyle::State_HasFocus);
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);
                const QRectF r = QRectF(option->rect).adjusted(0.75, 0.75, -0.75, -0.75);
                QColor border;
                qreal penWidth = 1.0;
                if (focused && enabled) {
                    border = m_dark ? QColor(QStringLiteral("#6CAC4D"))
                                    : QColor(QStringLiteral("#5B8F22"));
                    penWidth = 1.5;
                } else {
                    border = m_dark ? QColor(QStringLiteral("#505050"))
                                    : QColor(QStringLiteral("#BDBDBD"));
                }
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(border, penWidth));
                painter->drawRoundedRect(r, 2.0, 2.0);
                painter->restore();
                return;
            }
        }

        // KeePassXC crisp green focus outline on QLineEdit (matching the Unlock password box)
        if (element == PE_PanelLineEdit) {
            if (const auto* frameOpt = qstyleoption_cast<const QStyleOptionFrame*>(option)) {
                const bool enabled = (frameOpt->state & QStyle::State_Enabled);
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);
                const QRectF r = QRectF(frameOpt->rect).adjusted(0.75, 0.75, -0.75, -0.75);
                const QColor bg = enabled
                                      ? frameOpt->palette.color(QPalette::Base)
                                      : frameOpt->palette.color(QPalette::Disabled, QPalette::Window);
                painter->setBrush(bg);
                painter->setPen(Qt::NoPen);
                painter->drawRoundedRect(r, 2.0, 2.0);
                painter->restore();
                if (frameOpt->lineWidth > 0) {
                    drawPrimitive(PE_FrameLineEdit, option, painter, widget);
                }
                return;
            }
        }

        if (element == PE_FrameLineEdit) {
            if (const auto* frameOpt = qstyleoption_cast<const QStyleOptionFrame*>(option)) {
                const bool enabled = (frameOpt->state & QStyle::State_Enabled);
                const bool focused = (frameOpt->state & QStyle::State_HasFocus);
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);
                const QRectF r = QRectF(frameOpt->rect).adjusted(0.75, 0.75, -0.75, -0.75);
                QColor border;
                qreal penWidth = 1.0;
                if (focused && enabled) {
                    border = m_dark ? QColor(QStringLiteral("#6CAC4D"))
                                    : QColor(QStringLiteral("#5B8F22"));
                    penWidth = 1.5;
                } else {
                    border = m_dark ? QColor(QStringLiteral("#505050"))
                                    : QColor(QStringLiteral("#BDBDBD"));
                }
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(border, penWidth));
                painter->drawRoundedRect(r, 2.0, 2.0);
                painter->restore();
                return;
            }
        }

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    void drawControl(ControlElement element,
                     const QStyleOption* option,
                     QPainter* painter,
                     const QWidget* widget) const override {
        if (element == CE_PushButton) {
            if (const auto* btnOpt = qstyleoption_cast<const QStyleOptionButton*>(option)) {
                const bool isMoodOrChip = widget && (widget->property("mood").toBool() || widget->property("chip").toBool());
                const bool isDanger = widget && widget->property("danger").toBool();
                const bool isPrimary = widget && widget->property("primary").toBool();
                const bool isChecked = (btnOpt->state & QStyle::State_On);
                const bool isEnabled = (btnOpt->state & QStyle::State_Enabled);
                const bool isHovered = (btnOpt->state & QStyle::State_MouseOver);
                const bool isSunken = (btnOpt->state & QStyle::State_Sunken);

                // KeePassXC solid forest-green primary action button ("Unlock", "Create Vault", etc.)
                if (isPrimary && isEnabled) {
                    QColor fill = QColor(QStringLiteral("#5B8F22"));
                    if (isSunken) {
                        fill = QColor(QStringLiteral("#4B761B"));
                    } else if (isHovered) {
                        fill = QColor(QStringLiteral("#67A028"));
                    }
                    const QColor border = fill.darker(112);

                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing, true);
                    const QRectF r = QRectF(btnOpt->rect).adjusted(0.5, 0.5, -0.5, -0.5);
                    painter->setBrush(fill);
                    painter->setPen(QPen(border, 1.0));
                    painter->drawRoundedRect(r, 3.0, 3.0);

                    QStyleOptionButton labelOpt(*btnOpt);
                    labelOpt.palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#FFFFFF")));
                    QProxyStyle::drawControl(CE_PushButtonLabel, &labelOpt, painter, widget);
                    painter->restore();
                    return;
                }

                if (isMoodOrChip && isChecked) {
                    QColor fill = QColor(QStringLiteral("#5B8F22"));
                    if (isSunken) {
                        fill = fill.darker(115);
                    } else if (isHovered) {
                        fill = fill.lighter(108);
                    }
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing, true);
                    const QRectF r = QRectF(btnOpt->rect).adjusted(0.5, 0.5, -0.5, -0.5);
                    painter->setBrush(fill);
                    painter->setPen(QPen(fill.darker(115), 1.0));
                    painter->drawRoundedRect(r, 3.0, 3.0);

                    QStyleOptionButton labelOpt(*btnOpt);
                    labelOpt.palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#FFFFFF")));
                    QFont f = painter->font();
                    f.setWeight(QFont::DemiBold);
                    painter->setFont(f);
                    QProxyStyle::drawControl(CE_PushButtonLabel, &labelOpt, painter, widget);
                    painter->restore();
                    return;
                }

                if (isDanger && isEnabled) {
                    QStyleOptionButton dangerOpt(*btnOpt);
                    dangerOpt.palette.setColor(QPalette::ButtonText,
                                               m_dark ? QColor(QStringLiteral("#F27979"))
                                                      : QColor(QStringLiteral("#B91C1C")));
                    painter->save();
                    QFont f = painter->font();
                    f.setWeight(QFont::DemiBold);
                    painter->setFont(f);
                    QProxyStyle::drawControl(element, &dangerOpt, painter, widget);
                    painter->restore();
                    return;
                }
            }
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }

    QSize sizeFromContents(ContentsType type,
                           const QStyleOption* option,
                           const QSize& contentsSize,
                           const QWidget* widget) const override {
        QSize sz = QProxyStyle::sizeFromContents(type, option, contentsSize, widget);
        if (type == CT_ItemViewItem && widget && widget->objectName() == QLatin1String("NavSidebar")) {
            sz.setHeight(std::max(sz.height(), 30));
        }
        return sz;
    }

private:
    void applyNativeWidgetAppearance(QWidget* w) const {
        const double scale = static_cast<double>(m_textScale) / 100.0;
        const QFont baseFont = QApplication::font();
        const double basePt = baseFont.pointSizeF() > 0.0 ? baseFont.pointSizeF() : 9.0;
        const QPalette appPal = QApplication::palette();

        if (auto* scroll = qobject_cast<QScrollArea*>(w)) {
            scroll->setFrameShape(QFrame::NoFrame);
        }

        // Native KeePassXC-style frames & subtle alert banners
        if (auto* frame = qobject_cast<QFrame*>(w)) {
            const QString objName = frame->objectName();
            if (frame->property("unlockBox").toBool()) {
                frame->setFrameShape(QFrame::StyledPanel);
                frame->setFrameShadow(QFrame::Plain);
                frame->setLineWidth(1);
                frame->setAutoFillBackground(false);
            } else if (frame->property("card").toBool() || objName == QLatin1String("Card")) {
                frame->setFrameShape(QFrame::StyledPanel);
                frame->setFrameShadow(QFrame::Plain);
                frame->setAutoFillBackground(true);
                QPalette p = appPal;
                p.setColor(QPalette::Window, appPal.color(QPalette::Base));
                p.setColor(QPalette::WindowText, appPal.color(QPalette::WindowText));
                frame->setPalette(p);
            } else if (objName == QLatin1String("BannerInfo")) {
                frame->setFrameShape(QFrame::StyledPanel);
                frame->setFrameShadow(QFrame::Plain);
                frame->setAutoFillBackground(true);
                QPalette p = appPal;
                p.setColor(QPalette::Window, m_dark ? QColor(QStringLiteral("#233240")) : QColor(QStringLiteral("#EBF3FC")));
                p.setColor(QPalette::WindowText, m_dark ? QColor(QStringLiteral("#DCEBFF")) : QColor(QStringLiteral("#1D3E66")));
                frame->setPalette(p);
            } else if (objName == QLatin1String("BannerSupport")) {
                frame->setFrameShape(QFrame::StyledPanel);
                frame->setFrameShadow(QFrame::Plain);
                frame->setAutoFillBackground(true);
                QPalette p = appPal;
                p.setColor(QPalette::Window, m_dark ? QColor(QStringLiteral("#253622")) : QColor(QStringLiteral("#EEF7E9")));
                p.setColor(QPalette::WindowText, m_dark ? QColor(QStringLiteral("#DDF2D4")) : QColor(QStringLiteral("#234E18")));
                frame->setPalette(p);
            } else if (objName == QLatin1String("BannerWarning")) {
                frame->setFrameShape(QFrame::StyledPanel);
                frame->setFrameShadow(QFrame::Plain);
                frame->setAutoFillBackground(true);
                QPalette p = appPal;
                p.setColor(QPalette::Window, m_dark ? QColor(QStringLiteral("#3D2424")) : QColor(QStringLiteral("#FDECEC")));
                p.setColor(QPalette::WindowText, m_dark ? QColor(QStringLiteral("#FAD2D2")) : QColor(QStringLiteral("#7F1D1D")));
                frame->setPalette(p);
            }
        }

        if (auto* list = qobject_cast<QListWidget*>(w)) {
            if (list->objectName() == QLatin1String("NavSidebar")) {
                list->setFrameShape(QFrame::StyledPanel);
                list->setFrameShadow(QFrame::Plain);
            }
        }

        // Native KeePassXC typography hierarchy derived strictly from fresh appPal (never stale parent palette!)
        if (auto* lbl = qobject_cast<QLabel*>(w)) {
            const QString role = lbl->property("role").toString();
            const QColor bannerFg = bannerTextColorForAncestor(lbl, m_dark);

            if (!role.isEmpty()) {
                QFont f = baseFont;
                QPalette p = appPal;
                if (bannerFg.isValid()) {
                    p.setColor(QPalette::WindowText, bannerFg);
                }

                if (role == QLatin1String("pageTitle")) {
                    f.setPointSizeF(basePt * 1.48);
                    f.setWeight(QFont::Bold);
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("dialogTitle")) {
                    f.setPointSizeF(basePt * 1.30);
                    f.setWeight(QFont::Bold);
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("cardTitle")) {
                    f.setPointSizeF(basePt * 1.12);
                    f.setWeight(QFont::DemiBold);
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("sectionLabel")) {
                    f.setPointSizeF(basePt);
                    f.setWeight(QFont::DemiBold);
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("metricValue")) {
                    f.setPointSizeF(basePt * 1.45);
                    f.setWeight(QFont::Bold);
                    p.setColor(QPalette::WindowText, appPal.color(QPalette::Link));
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("affirmationText")) {
                    f.setPointSizeF(basePt * 1.12);
                    f.setWeight(QFont::Normal);
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("link")) {
                    f.setPointSizeF(basePt);
                    f.setWeight(QFont::Normal);
                    p.setColor(QPalette::Link, appPal.color(QPalette::Link));
                    p.setColor(QPalette::WindowText, appPal.color(QPalette::Link));
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("muted")) {
                    f.setPointSizeF(std::max(7.5, basePt * 0.94));
                    f.setWeight(QFont::Normal);
                    p.setColor(QPalette::WindowText,
                               bannerFg.isValid() ? bannerFg : appPal.color(QPalette::PlaceholderText));
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("error")) {
                    f.setPointSizeF(basePt);
                    f.setWeight(QFont::DemiBold);
                    p.setColor(QPalette::WindowText, m_dark ? QColor(QStringLiteral("#F27979")) : QColor(QStringLiteral("#C62828")));
                    lbl->setAutoFillBackground(false);
                } else if (role == QLatin1String("moodBadge")) {
                    f.setPointSizeF(std::max(7.5, basePt * 0.92));
                    f.setWeight(QFont::DemiBold);
                    lbl->setFrameShape(QFrame::StyledPanel);
                    lbl->setFrameShadow(QFrame::Plain);
                    lbl->setMargin(3);
                    lbl->setAutoFillBackground(true);
                    if (lbl->property("active").toBool()) {
                        p.setColor(QPalette::Window, appPal.color(QPalette::Highlight));
                        p.setColor(QPalette::WindowText, appPal.color(QPalette::HighlightedText));
                    } else {
                        p.setColor(QPalette::Window, appPal.color(QPalette::AlternateBase));
                        p.setColor(QPalette::WindowText, appPal.color(QPalette::WindowText));
                    }
                }

                lbl->setFont(f);
                lbl->setPalette(p);
            } else if (bannerFg.isValid()) {
                QPalette p = appPal;
                p.setColor(QPalette::WindowText, bannerFg);
                lbl->setPalette(p);
            }
        }

        if (auto* btn = qobject_cast<QPushButton*>(w)) {
            if (btn->property("star").toBool()) {
                QFont f = baseFont;
                f.setPointSizeF(13.0 * scale);
                btn->setFont(f);
                btn->setFixedSize(34, 34);
            }
        }

        refreshThemedIconsOnWidget(w, m_dark);
    }

    bool m_dark = false;
    int m_textScale = 100;
};

void polishSubtreeTopDown(QWidget* root, QStyle* style) {
    if (!root || !style) {
        return;
    }
    style->polish(root);
    root->update();
    const auto children = root->children();
    for (QObject* child : children) {
        if (auto* cw = qobject_cast<QWidget*>(child)) {
            polishSubtreeTopDown(cw, style);
        }
    }
}

QPalette buildKeePassXcPalette(bool dark) {
    QPalette pal;
    if (dark) {
        // KeePassXC official Dark theme palette (#2B2B2B window, #202020 base, #5B8F22 / #7AC143 green)
        pal.setColor(QPalette::Window, QColor(QStringLiteral("#2B2B2B")));
        pal.setColor(QPalette::WindowText, QColor(QStringLiteral("#F0F0F0")));
        pal.setColor(QPalette::Base, QColor(QStringLiteral("#202020")));
        pal.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#262626")));
        pal.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#202020")));
        pal.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#F0F0F0")));
        pal.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#A8A8A8")));
        pal.setColor(QPalette::Text, QColor(QStringLiteral("#F0F0F0")));
        pal.setColor(QPalette::Button, QColor(QStringLiteral("#3B3B3B")));
        pal.setColor(QPalette::ButtonText, QColor(QStringLiteral("#F0F0F0")));
        pal.setColor(QPalette::BrightText, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(QPalette::Light, QColor(QStringLiteral("#4A4A4A")));
        pal.setColor(QPalette::Midlight, QColor(QStringLiteral("#3F3F3F")));
        pal.setColor(QPalette::Mid, QColor(QStringLiteral("#454545")));
        pal.setColor(QPalette::Dark, QColor(QStringLiteral("#1E1E1E")));
        pal.setColor(QPalette::Shadow, QColor(QStringLiteral("#141414")));
        pal.setColor(QPalette::Highlight, QColor(QStringLiteral("#5B8F22")));
        pal.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(QPalette::Link, QColor(QStringLiteral("#7AC143")));

        pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QStringLiteral("#7A7A7A")));
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#7A7A7A")));
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#7A7A7A")));
        pal.setColor(QPalette::Disabled, QPalette::Button, QColor(QStringLiteral("#2E2E2E")));
        pal.setColor(QPalette::Disabled, QPalette::Highlight, QColor(QStringLiteral("#3E4A3A")));
        pal.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(QStringLiteral("#9E9E9E")));
    } else {
        // KeePassXC Light theme palette (#F9F9F9 canvas, #FFFFFF base, #DCDFE4 button, #5B8F22 green)
        pal.setColor(QPalette::Window, QColor(QStringLiteral("#F9F9F9")));
        pal.setColor(QPalette::WindowText, QColor(QStringLiteral("#1E1E1E")));
        pal.setColor(QPalette::Base, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#F2F3F5")));
        pal.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#FFFFDC")));
        pal.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#1E1E1E")));
        pal.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#5A5A5A")));
        pal.setColor(QPalette::Text, QColor(QStringLiteral("#1E1E1E")));
        pal.setColor(QPalette::Button, QColor(QStringLiteral("#DCDFE4")));
        pal.setColor(QPalette::ButtonText, QColor(QStringLiteral("#1E1E1E")));
        pal.setColor(QPalette::BrightText, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(QPalette::Light, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(QPalette::Midlight, QColor(QStringLiteral("#ECEEF1")));
        pal.setColor(QPalette::Mid, QColor(QStringLiteral("#C8CCD2")));
        pal.setColor(QPalette::Dark, QColor(QStringLiteral("#969AA2")));
        pal.setColor(QPalette::Shadow, QColor(QStringLiteral("#646870")));
        pal.setColor(QPalette::Highlight, QColor(QStringLiteral("#5B8F22")));
        pal.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(QPalette::Link, QColor(QStringLiteral("#5B8F22")));

        pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QStringLiteral("#8E8E8E")));
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#8E8E8E")));
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#8E8E8E")));
        pal.setColor(QPalette::Disabled, QPalette::Button, QColor(QStringLiteral("#EAECEF")));
        pal.setColor(QPalette::Disabled, QPalette::Highlight, QColor(QStringLiteral("#C5C5C5")));
        pal.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(QStringLiteral("#6E6E6E")));
    }
    return pal;
}

} // namespace

ThemeService::ThemeService(QObject* parent)
    : QObject(parent) {
    if (QStyleHints* hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
            if (m_prefs.theme == QLatin1String("system")) {
                applyStylesheetAndFont();
                emit themeChanged(isEffectiveDark(), m_prefs.theme, false);
            }
        });
    }
}

void ThemeService::initializeFonts() {
    const QFont sysFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    m_baseFontFamily = sysFont.family();
}

void ThemeService::applyUiPrefs(const VaultUiPrefs& prefs, bool emitConfirmation) {
    VaultUiPrefs normalized;
    const QString themeLower = prefs.theme.trimmed().toLower();
    if (themeLower == QLatin1String("light") || themeLower == QLatin1String("dark") ||
        themeLower == QLatin1String("system")) {
        normalized.theme = themeLower;
    } else {
        normalized.theme = QStringLiteral("system");
    }

    const QString langLower = prefs.language.trimmed().toLower();
    normalized.language = langLower.isEmpty() ? QStringLiteral("en") : langLower;
    normalized.textScale = std::clamp(prefs.textScale, 85, 150);

    const bool langChanged = (m_prefs.language != normalized.language);
    m_prefs = normalized;

    applyLanguage(m_prefs.language);
    applyStylesheetAndFont();

    emit themeChanged(isEffectiveDark(), m_prefs.theme, emitConfirmation);
    if (langChanged) {
        emit languageChanged(m_prefs.language);
    }
}

bool ThemeService::isEffectiveDark() const {
    if (m_prefs.theme == QLatin1String("dark")) {
        return true;
    }
    if (m_prefs.theme == QLatin1String("light")) {
        return false;
    }
    if (const QStyleHints* hints = QGuiApplication::styleHints()) {
        return hints->colorScheme() == Qt::ColorScheme::Dark;
    }
    return false;
}

bool ThemeService::isDarkThemeActive() {
    return g_darkThemeActive.load(std::memory_order_relaxed);
}

QIcon ThemeService::themedIcon(const QString& svgResourcePath, bool darkMode) {
    // KeePassXC-style monochrome icon colors: crisp ash white (#D8D8D8) in Dark Mode,
    // crisp charcoal (#2B2B2B) in Light Mode, pure white (#FFFFFF) on green selected items.
    const QString normalHex = darkMode ? QStringLiteral("#D8D8D8") : QStringLiteral("#2B2B2B");
    const QString disabledHex = darkMode ? QStringLiteral("#6E6E6E") : QStringLiteral("#9E9E9E");
    const QString selectedHex = QStringLiteral("#FFFFFF");

    QIcon icon;
    for (int sz : {16, 24, 32}) {
        for (int dpr : {1, 2}) {
            if (const QPixmap pm = renderTintedSvgPixmap(svgResourcePath, sz, normalHex, dpr); !pm.isNull()) {
                icon.addPixmap(pm, QIcon::Normal, QIcon::Off);
                icon.addPixmap(pm, QIcon::Active, QIcon::Off);
            }
            if (const QPixmap pmSel = renderTintedSvgPixmap(svgResourcePath, sz, selectedHex, dpr); !pmSel.isNull()) {
                icon.addPixmap(pmSel, QIcon::Selected, QIcon::Off);
                icon.addPixmap(pmSel, QIcon::Selected, QIcon::On);
            }
            if (const QPixmap pmDis = renderTintedSvgPixmap(svgResourcePath, sz, disabledHex, dpr); !pmDis.isNull()) {
                icon.addPixmap(pmDis, QIcon::Disabled, QIcon::Off);
            }
        }
    }
    return icon.isNull() ? QIcon(svgResourcePath) : icon;
}

QIcon ThemeService::themedIcon(const QString& svgResourcePath) {
    return themedIcon(svgResourcePath, isDarkThemeActive());
}

QPixmap ThemeService::themedPixmap(const QString& svgResourcePath, int sizePx, bool darkMode) {
    const QString hex = darkMode ? QStringLiteral("#D8D8D8") : QStringLiteral("#2B2B2B");
    const QPixmap pm = renderTintedSvgPixmap(svgResourcePath, qMax(12, sizePx), hex, 2);
    return pm.isNull() ? QIcon(svgResourcePath).pixmap(sizePx, sizePx) : pm;
}

QPixmap ThemeService::themedPixmap(const QString& svgResourcePath, int sizePx) {
    return themedPixmap(svgResourcePath, sizePx, isDarkThemeActive());
}

void ThemeService::setThemedIcon(QAbstractButton* button, const QString& svgResourcePath) {
    if (!button) {
        return;
    }
    button->setProperty(kThemedIconProp, svgResourcePath);
    button->setIcon(themedIcon(svgResourcePath));
}

void ThemeService::setThemedIcon(QAction* action, const QString& svgResourcePath) {
    if (!action) {
        return;
    }
    action->setProperty(kThemedIconProp, svgResourcePath);
    action->setIcon(themedIcon(svgResourcePath));
}

void ThemeService::setThemedIcon(QListWidgetItem* item, const QString& svgResourcePath) {
    if (!item) {
        return;
    }
    item->setData(kThemedIconPathRole, svgResourcePath);
    item->setIcon(themedIcon(svgResourcePath));
}

void ThemeService::setThemedIconPixmap(QLabel* label, const QString& svgResourcePath, int sizePx) {
    if (!label) {
        return;
    }
    label->setProperty(kThemedIconProp, svgResourcePath);
    label->setProperty(kThemedIconSizeProp, sizePx);
    label->setPixmap(themedPixmap(svgResourcePath, sizePx));
}

void ThemeService::applyStylesheetAndFont() {
    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!app) {
        return;
    }

    const bool dark = isEffectiveDark();
    g_darkThemeActive.store(dark, std::memory_order_relaxed);

    // 100% QSS-free
    if (!app->styleSheet().isEmpty()) {
        app->setStyleSheet(QString());
    }

    app->setPalette(buildKeePassXcPalette(dark));

    // Native OS system UI font scaled strictly by user textScale (default 100% = native system pt size)
    QFont sysFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    if (!m_baseFontFamily.isEmpty()) {
        sysFont.setFamily(m_baseFontFamily);
    }
    const double nativePt = sysFont.pointSizeF() > 0.0 ? sysFont.pointSizeF() : 9.0;
    sysFont.setPointSizeF(nativePt * static_cast<double>(m_prefs.textScale) / 100.0);
    app->setFont(sysFont);

    if (auto* nativeStyle = dynamic_cast<MoodBoostNativeStyle*>(app->style())) {
        nativeStyle->setThemeState(dark, m_prefs.textScale);
    } else {
        app->setStyle(new MoodBoostNativeStyle(dark, m_prefs.textScale));
    }

    if (QStyle* style = app->style()) {
        // Polish strictly top-down (parent before child) so every frame, label, and SVG icon updates cleanly
        const auto topLevels = QApplication::topLevelWidgets();
        for (QWidget* top : topLevels) {
            polishSubtreeTopDown(top, style);
        }
    }
}

void ThemeService::applyLanguage(const QString& langCode) {
    QCoreApplication* coreApp = QCoreApplication::instance();
    if (!coreApp) {
        return;
    }

    if (m_translatorInstalled) {
        coreApp->removeTranslator(&m_translator);
        m_translatorInstalled = false;
    }

    const QString code = langCode.trimmed().toLower();
    if (code.isEmpty()) {
        return;
    }

    const QString qmName = QStringLiteral("moodboost_%1.qm").arg(code);
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QStringLiteral(":/i18n/%1").arg(qmName),
        QDir(appDir).filePath(QStringLiteral("translations/%1").arg(qmName)),
        QDir(appDir).filePath(qmName)
    };

    for (const QString& path : candidates) {
        if (m_translator.load(path)) {
            coreApp->installTranslator(&m_translator);
            m_translatorInstalled = true;
            break;
        }
    }
}

} // namespace moodboost
