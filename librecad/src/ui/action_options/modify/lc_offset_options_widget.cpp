/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2011 Dongxu Li ( dongxuli2011@gmail.com )
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
**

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

** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include "lc_offset_options_widget.h"

#include "lc_action_modify_offset.h"
#include "rs_modification.h"
#include <QSignalBlocker>
#include "ui_lc_offset_options_widget.h"

/*
 *  Constructs a QG_ModifyOffsetOptions
 */
LC_OffsetOptionsWidget::LC_OffsetOptionsWidget(): ui(new Ui::LC_OffsetOptionsWidget{}) {
    ui->setupUi(this);
    connect(ui->cbKeepOriginals, &QCheckBox::clicked, this, &LC_OffsetOptionsWidget::cbKeepOriginalsClicked);
    connect(ui->cbMultipleCopies, &QCheckBox::clicked, this, &LC_OffsetOptionsWidget::cbMultipleCopiesClicked);
    connect(ui->cbCurrentAttr, &QCheckBox::clicked, this, &LC_OffsetOptionsWidget::cbUseCurrentAttributesClicked);
    connect(ui->cbCurrentLayer, &QCheckBox::clicked, this, &LC_OffsetOptionsWidget::cbUseCurrentLayerClicked);
    connect(ui->leDist, &QLineEdit::editingFinished, this, &LC_OffsetOptionsWidget::onDistEditingFinished);
    connect(ui->sbNumberOfCopies, &QSpinBox::valueChanged, this, &LC_OffsetOptionsWidget::onNumberOfCopiesValueChanged);
    connect(ui->cbFixedDistance, &QCheckBox::clicked, this, &LC_OffsetOptionsWidget::onFixedDistanceClicked);
    connect(ui->cbOffsetMode, &QComboBox::currentIndexChanged, this, [this](int index) {
        const QPointer<LC_ActionModifyOffset> action(m_action);
        action->setOffsetMode(index == 1 ? LC_OffsetMode::Area : LC_OffsetMode::Curve);
        if (action) action->updateOptions();
    });
    connect(ui->cbFillRule, &QComboBox::currentIndexChanged, this, [this](int index) {
        const QPointer<LC_ActionModifyOffset> action(m_action);
        action->setFillRule(index == 1 ? LC_CurveFillRule::EvenOdd : LC_CurveFillRule::NonZero);
        if (action) action->updateOptions();
    });
    connect(ui->cbOffsetJoin, &QComboBox::currentIndexChanged, this, [this](int index) {
        const QPointer<LC_ActionModifyOffset> action(m_action);
        action->setOffsetJoin(index == 1 ? LC_OffsetJoin::Round : LC_OffsetJoin::Miter);
        if (action) action->updateOptions();
    });
    connect(ui->cbEditableOffsetCurve, &QCheckBox::clicked, this,
        &LC_OffsetOptionsWidget::onEditableOffsetCurveClicked);
    pickDistanceSetup("distance", ui->tbPickDistance, ui->leDist);
}

/*
 *  Destroys the object and frees any allocated resources
 */
LC_OffsetOptionsWidget::~LC_OffsetOptionsWidget() = default;

/*
 *  Sets the strings of the subwidgets using the current
 *  language.
 */
void LC_OffsetOptionsWidget::languageChange() {
    ui->retranslateUi(this);
}

void LC_OffsetOptionsWidget::doUpdateByAction(RS_ActionInterface* a) {
    m_action = static_cast<LC_ActionModifyOffset*>(a);

    const QString dist = fromDouble(m_action->getDistance());
    const bool distanceFixed = m_action->isFixedDistance();
    const bool useCurrentLayer = m_action->isUseCurrentLayer();
    const bool useCurrentAttributes = m_action->isUseCurrentAttributes();
    const int copiesNumber = m_action->getCopiesNumber();
    const bool keepOriginals = m_action->isKeepOriginals();
    const bool useMultipleCopies = m_action->isUseMultipleCopies();

    const QSignalBlocker distanceSignals(ui->leDist), fixedSignals(ui->cbFixedDistance),
        multipleSignals(ui->cbMultipleCopies), numberSignals(ui->sbNumberOfCopies),
        layerSignals(ui->cbCurrentLayer), attributeSignals(ui->cbCurrentAttr),
        originalSignals(ui->cbKeepOriginals), nativeSignals(ui->cbEditableOffsetCurve),
        modeSignals(ui->cbOffsetMode), fillSignals(ui->cbFillRule), joinSignals(ui->cbOffsetJoin);
    ui->leDist->setText(dist);
    ui->leDist->setEnabled(distanceFixed);
    ui->tbPickDistance->setEnabled(distanceFixed);
    ui->cbFixedDistance->setChecked(distanceFixed);
    ui->cbMultipleCopies->setChecked(useMultipleCopies);
    ui->sbNumberOfCopies->setEnabled(useMultipleCopies);

    ui->sbNumberOfCopies->setValue(copiesNumber);
    ui->cbCurrentLayer->setChecked(useCurrentLayer);
    ui->cbCurrentAttr->setChecked(useCurrentAttributes);
    ui->cbKeepOriginals->setChecked(keepOriginals);
    const bool area = m_action->offsetMode() == LC_OffsetMode::Area;
    ui->cbOffsetMode->setCurrentIndex(area ? 1 : 0);
    ui->cbFillRule->setVisible(area);
    ui->cbFillRule->setCurrentIndex(m_action->fillRule() == LC_CurveFillRule::EvenOdd ? 1 : 0);
    ui->cbOffsetJoin->setVisible(!area);
    ui->cbOffsetJoin->setEnabled(!area);
    ui->cbOffsetJoin->setCurrentIndex(m_action->offsetJoin() == LC_OffsetJoin::Round ? 1 : 0);
    ui->cbEditableOffsetCurve->setEnabled(!area);
    ui->cbEditableOffsetCurve->setChecked(m_action->isEditableOffsetCurve());
}

void LC_OffsetOptionsWidget::onDistEditingFinished() {
    const auto val = ui->leDist->text();
    double distance;
    if (toDouble(val, distance, 1.0, true)) { // its size: the side comes from the point
        m_action->setDistance(distance);
    }
}

void LC_OffsetOptionsWidget::onFixedDistanceClicked(const bool val) {
    const QPointer<LC_ActionModifyOffset> action(m_action);
    action->setDistanceFixed(val);
    if (action) action->updateOptions();
}

void LC_OffsetOptionsWidget::onEditableOffsetCurveClicked(bool enabled) {
    m_action->setEditableOffsetCurve(enabled);
    m_action->updateOptions();
}

void LC_OffsetOptionsWidget::cbKeepOriginalsClicked(const bool val) {
    m_action->setKeepOriginals(val);
    m_action->updateOptions();
}

void LC_OffsetOptionsWidget::cbMultipleCopiesClicked(const bool val) {
    const QPointer<LC_ActionModifyOffset> action(m_action);
    action->setUseMultipleCopies(val);
    if (action) action->updateOptions();
}

void LC_OffsetOptionsWidget::cbUseCurrentAttributesClicked(const bool val) {
    m_action->setUseCurrentAttributes(val);
    m_action->updateOptions();
}

void LC_OffsetOptionsWidget::cbUseCurrentLayerClicked(const bool val) {
    m_action->setUseCurrentLayer(val);
    m_action->updateOptions();
}

void LC_OffsetOptionsWidget::onNumberOfCopiesValueChanged(int number) {
    if (number < 1) {
        number = 1;
    }
    const QPointer<LC_ActionModifyOffset> action(m_action);
    action->setCopiesNumber(number);
    if (action) action->updateOptions();
}
