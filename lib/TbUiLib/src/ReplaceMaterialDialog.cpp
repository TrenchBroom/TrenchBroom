/*
 Copyright (C) 2010 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ui/ReplaceMaterialDialog.h"

#include <QBoxLayout>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>

#include "gl/Material.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/Map.h"
#include "mdl/Map_Materials.h"
#include "ui/BorderLine.h"
#include "ui/DialogButtonLayout.h"
#include "ui/MapDocument.h"
#include "ui/MaterialBrowser.h"
#include "ui/QStyleUtils.h"
#include "ui/TitledPanel.h"

#include "kd/contracts.h"

#include <fmt/format.h>

#include <string>

namespace tb::ui
{
namespace
{

std::string describeCounts(const size_t faceCount, const size_t patchCount)
{
  const auto faces = fmt::format("{} {}", faceCount, faceCount == 1 ? "face" : "faces");
  const auto patches =
    fmt::format("{} {}", patchCount, patchCount == 1 ? "patch" : "patches");

  return patchCount == 0  ? faces
         : faceCount == 0 ? patches
                          : fmt::format("{} and {}", faces, patches);
}

} // namespace

ReplaceMaterialDialog::ReplaceMaterialDialog(
  AppController& appController, MapDocument& document, QWidget* parent)
  : QDialog{parent}
  , m_document{document}
{
  createGui(appController);
}

void ReplaceMaterialDialog::accept()
{
  const auto* subject = m_subjectBrowser->selectedMaterial();
  contract_assert(subject != nullptr);

  const auto* replacement = m_replacementBrowser->selectedMaterial();
  contract_assert(replacement != nullptr);

  auto& map = m_document.map();
  const auto faces = mdl::collectFacesWithMaterial(map, *subject);
  const auto patchNodes = mdl::collectPatchesWithMaterial(map, *subject);

  if (!faces.empty() || !patchNodes.empty())
  {
    mdl::replaceMaterials(map, faces, patchNodes, replacement->name());

    const auto msg = fmt::format(
      "Replaced material '{}' with '{}' on {}.",
      subject->name(),
      replacement->name(),
      describeCounts(faces.size(), patchNodes.size()));

    QMessageBox::information(this, tr("Replace Succeeded"), QString::fromStdString(msg));
  }
  else
  {
    QMessageBox::warning(
      this,
      tr("Replace Failed"),
      tr("None of the selected faces or patches has the selected material"));
  }
}

void ReplaceMaterialDialog::createGui(AppController& appController)
{
  setWindowIconTB(this);
  setWindowTitle(tr("Replace Material"));

  auto* subjectPanel = new TitledPanel{tr("Find")};
  m_subjectBrowser = new MaterialBrowser{appController, m_document};
  m_subjectBrowser->setHideUnused(true);
  connect(
    m_subjectBrowser,
    &MaterialBrowser::materialSelected,
    this,
    &ReplaceMaterialDialog::subjectSelected);

  auto* subjectPanelLayout = new QVBoxLayout{};
  subjectPanelLayout->setContentsMargins(QMargins{});
  subjectPanelLayout->setSpacing(0);
  subjectPanelLayout->addWidget(m_subjectBrowser);
  subjectPanel->getPanel()->setLayout(subjectPanelLayout);

  auto* replacementPanel = new TitledPanel{tr("Replace with")};
  m_replacementBrowser = new MaterialBrowser{appController, m_document};
  m_replacementBrowser->setSelectedMaterial(nullptr); // Override the current material.
  connect(
    m_replacementBrowser,
    &MaterialBrowser::materialSelected,
    this,
    &ReplaceMaterialDialog::replacementSelected);

  auto* replacementPanelLayout = new QVBoxLayout{};
  replacementPanelLayout->setContentsMargins(QMargins{});
  replacementPanelLayout->setSpacing(0);
  replacementPanelLayout->addWidget(m_replacementBrowser, 1);
  replacementPanel->getPanel()->setLayout(replacementPanelLayout);

  auto* upperLayout = new QHBoxLayout{};
  upperLayout->setContentsMargins(QMargins{});
  upperLayout->setSpacing(0);
  upperLayout->addWidget(subjectPanel, 1);
  upperLayout->addWidget(new BorderLine{BorderLine::Direction::Vertical}, 0);
  upperLayout->addWidget(replacementPanel, 1);

  auto* buttonBox = new QDialogButtonBox{};
  m_replaceButton = buttonBox->addButton(tr("Replace"), QDialogButtonBox::AcceptRole);
  m_replaceButton->setToolTip(
    tr("Perform replacement on all selected faces and patches"));
  m_replaceButton->setEnabled(false);
  auto* closeButton = buttonBox->addButton(tr("Close"), QDialogButtonBox::RejectRole);
  closeButton->setToolTip(tr("Close this window"));

  connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

  auto* outerLayout = new QVBoxLayout{};
  outerLayout->setContentsMargins(QMargins{});
  outerLayout->setSpacing(0);
  outerLayout->addLayout(upperLayout, 1);
  outerLayout->addLayout(wrapDialogButtonBox(buttonBox), 0);
  insertTitleBarSeparator(outerLayout);

  setLayout(outerLayout);

  setMinimumSize(650, 450);
}

void ReplaceMaterialDialog::subjectSelected(const gl::Material* /* subject */)
{
  updateReplaceButton();
}

void ReplaceMaterialDialog::replacementSelected(const gl::Material* /* replacement */)
{
  updateReplaceButton();
}

void ReplaceMaterialDialog::updateReplaceButton()
{
  const auto* subject = m_subjectBrowser->selectedMaterial();
  const auto* replacement = m_replacementBrowser->selectedMaterial();
  m_replaceButton->setEnabled(subject && replacement);
}

} // namespace tb::ui
