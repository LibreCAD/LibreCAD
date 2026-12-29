/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2024 LibreCAD.org
 Copyright (C) 2024 sand1024

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

#include "lc_optionswidgetsholder.h"

#include <QStyleOptionToolButton>
#include <QToolBar>

#include "lc_shortcuts_manager.h"
#include "rs_debug.h"
#include "rs_settings.h"
#include "ui_lc_optionswidgetsholder.h"

LC_OptionsWidgetsHolder::LC_OptionsWidgetsHolder(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::LC_OptionsWidgetsHolder){
    ui->setupUi(this);
    ui->snapOptionsHolder->setLocatedOnLeft(true);

    ui->vCurrentActionLine->setVisible(false);
    ui->lCurrentAction->setToolTip(tr("Current Action:")+ " " + tr("Default"));

    if (auto* toolbar = qobject_cast<QToolBar*>(parent)) {
        connect(toolbar, &QToolBar::iconSizeChanged, this, [this] { updateGeometry(); });
        connect(toolbar, &QToolBar::orientationChanged, this, [this] { updateGeometry(); });
    }
}

QSize LC_OptionsWidgetsHolder::minimumSizeHint() const {
    QSize size = QWidget::minimumSizeHint();
    const auto* toolbar = qobject_cast<QToolBar*>(parentWidget());
    if (toolbar != nullptr && toolbar->orientation() == Qt::Horizontal) {
        // Keep an empty options row at least as tall as a normal toolbar button.
        QStyleOptionToolButton option;
        option.initFrom(toolbar);
        option.iconSize = toolbar->iconSize();
        option.toolButtonStyle = Qt::ToolButtonIconOnly;
        const QSize buttonSize = toolbar->style()->sizeFromContents(
            QStyle::CT_ToolButton, &option, option.iconSize, toolbar);
        size.setHeight(qMax(size.height(), buttonSize.height()));
    }
    return size;
}

LC_OptionsWidgetsHolder::~LC_OptionsWidgetsHolder(){
    delete ui;
}

LC_SnapOptionsWidgetsHolder *LC_OptionsWidgetsHolder::getSnapOptionsHolder() const {
    return ui->snapOptionsHolder;
}

#define DEBUG_WIDGETS_COUNT_

void LC_OptionsWidgetsHolder::addOptionsWidget(QWidget *optionsWidget) const {
    if (optionsWidget != nullptr) {
        if (m_hasActionIcon) {
            ui->vCurrentActionLine->setVisible(true);
        }
        ui->wOptionsWidgetsContainer->layout()->addWidget(optionsWidget);
#ifdef DEBUG_WIDGETS_COUNT
        const QObjectList &list = ui->wOptionsWidgetsContainer->children();
        if (!list.isEmpty()) {
            int size = list.size();
            LC_ERR << "OPTION WIDGETS: " << size;
        }
#endif
    }
}

void LC_OptionsWidgetsHolder::removeOptionsWidget(QWidget *optionsWidget) const {
    ui->vCurrentActionLine->setVisible(false);
    if (optionsWidget != nullptr) {
#ifdef DEBUG_WIDGETS_COUNT
        const QObjectList &list = ui->wOptionsWidgetsContainer->children();
        LC_ERR << "OPTION WIDGETS BEFORE: " << list.size();
#endif
        ui->wOptionsWidgetsContainer->layout()->removeWidget(optionsWidget);
        optionsWidget->setParent(nullptr);
        // optionsWidget->deleteLater();
#ifdef DEBUG_WIDGETS_COUNT
        const QObjectList &listAfter = ui->wOptionsWidgetsContainer->children();
        LC_ERR << "OPTION WIDGETS AFTER: " << listAfter.size();
#endif
    }
}

void LC_OptionsWidgetsHolder::clearActionIcon() {
   const auto i  = QIcon();
   m_hasActionIcon = false;
   doSetIcon(i,"");
}

void LC_OptionsWidgetsHolder::setCurrentQAction(const QAction *a) {
    QIcon icon;
    QString text="";
    bool showIcon = a != nullptr && LC_GET_ONE_BOOL("Appearance", "ShowActionIconInOptions", true);
    if (showIcon) {
        // check for actions those icons should not be shown
        const auto property = a->property("_SetAsCurrentActionInView");
        if (property.isValid()) {
            showIcon = property.toBool();
        }
    }
    if (showIcon){
        icon = a->icon();
        text = LC_ShortcutsManager::getPlainActionToolTip(a);
        m_hasActionIcon = true;
        ui->vCurrentActionLine->setVisible(!icon.isNull());
    }
    else{
        icon  = QIcon();
        m_hasActionIcon = false;
        ui->vCurrentActionLine->setVisible(false);
        text =tr("Default");
    }
    doSetIcon(icon, text);
}

void LC_OptionsWidgetsHolder::doSetIcon(const QIcon &icon, const QString& text) const {
    ui->lCurrentAction->setPixmap(icon.pixmap(m_iconSize));
    ui->lCurrentAction->setToolTip(tr("Current Action:")+ " " + text);
}
