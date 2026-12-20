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

#include <QApplication>
#include <QComboBox>
#include <QCommandLineParser>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QMenuBar>
#include <QMessageBox>
#include <QPalette>
#include <QProxyStyle>
#include <QSettings>
#include <QString>
#include <QStyleHints>
#include <QStyleOption>
#include <QSurfaceFormat>
#include <QTimer>
#include <QtGlobal>

#include "base/PreferenceManager.h"
#include "prefs/Preferences.h"
#include "ui/Action.h"
#include "ui/ActionBuilder.h"
#include "ui/ActionExecutionContext.h"
#include "ui/AppController.h"
#include "ui/Contracts.h"
#include "ui/CrashReporter.h"
#include "ui/FileEventFilter.h"
#include "ui/MapWindow.h"
#include "ui/MapWindowManager.h"
#include "ui/QPathUtils.h"
#include "ui/QPreferenceStore.h"
#include "ui/RecentDocuments.h"
#include "ui/SystemPaths.h"

#if !defined(Q_OS_MACOS)
#include "singleinstance/SingleInstance.h"

#include <chrono>
#include <deque>
#endif

using namespace std::chrono_literals;
using namespace tb;
using namespace tb::ui;

static_assert(
  QT_VERSION >= QT_VERSION_CHECK(6, 8, 0), "TrenchBroom requires Qt 6.8.0 or later");

extern void qt_set_sequence_auto_mnemonic(bool b);

namespace
{

bool loadStyleSheets()
{
  const auto path = SystemPaths::findResourceFile("stylesheets/base.qss");
  if (auto file = QFile{pathAsQPath(path)}; file.exists())
  {
    // closed automatically by destructor
    contract_assert(file.open(QFile::ReadOnly | QFile::Text));
    qApp->setStyleSheet(QTextStream{&file}.readAll());

    return true;
  }
  return false;
}

QPalette darkPalette()
{
  const auto button = QColor{35, 35, 35};
  const auto text = QColor{207, 207, 207};
  const auto highlight = QColor{62, 112, 205};

  // Build an initial palette based on the button color
  auto palette = QPalette{button};

  // Window colors
  palette.setColor(QPalette::Active, QPalette::Window, QColor{50, 50, 50});
  palette.setColor(QPalette::Inactive, QPalette::Window, QColor{40, 40, 40});
  palette.setColor(QPalette::Disabled, QPalette::Window, QColor{50, 50, 50}.darker(200));

  // List box backgrounds, text entry backgrounds, menu backgrounds
  palette.setColor(QPalette::Base, button.darker(130));

  // Button text
  palette.setColor(QPalette::Active, QPalette::ButtonText, text);
  palette.setColor(QPalette::Inactive, QPalette::ButtonText, text);
  palette.setColor(QPalette::Disabled, QPalette::ButtonText, text.darker(200));

  // WindowText is supposed to be against QPalette::Window
  palette.setColor(QPalette::Active, QPalette::WindowText, text);
  palette.setColor(QPalette::Inactive, QPalette::WindowText, text);
  palette.setColor(QPalette::Disabled, QPalette::WindowText, text.darker(200));

  // Menu text, text edit text, table cell text
  palette.setColor(QPalette::Active, QPalette::Text, text.darker(115));
  palette.setColor(QPalette::Inactive, QPalette::Text, text.darker(115));

  // Disabled menu item text color
  palette.setColor(QPalette::Disabled, QPalette::Text, QColor{102, 102, 102});

  // Disabled menu item text shadow
  palette.setColor(QPalette::Disabled, QPalette::Light, button.darker(200));

  // Highlight (selected list box row, selected grid cell background, selected tab text
  palette.setColor(QPalette::Active, QPalette::Highlight, highlight);
  palette.setColor(QPalette::Inactive, QPalette::Highlight, highlight);
  palette.setColor(QPalette::Disabled, QPalette::Highlight, highlight);

  return palette;
}

void loadStyle(QApplication& app)
{
  // We can't use auto mnemonics in TrenchBroom. e.g. by default with Qt, Alt+D opens
  // the "Debug" menu, Alt+S activates the "Show default properties" checkbox in the
  // entity inspector. Flying with Alt held down and pressing WASD is a fundamental
  // behaviour in TB, so we can't have shortcuts randomly activating.
  //
  // Previously were calling `qt_set_sequence_auto_mnemonic(false);` in main(), but it
  // turns out we also need to suppress an Alt press followed by release from focusing
  // the menu bar (https://github.com/TrenchBroom/TrenchBroom/issues/3140), so the
  // following QProxyStyle disables that completely.

  class TrenchBroomProxyStyle : public QProxyStyle
  {
  public:
    explicit TrenchBroomProxyStyle(const QString& key)
      : QProxyStyle{key}
    {
    }

    explicit TrenchBroomProxyStyle(QStyle* style = nullptr)
      : QProxyStyle{style}
    {
    }

    int styleHint(
      StyleHint hint,
      const QStyleOption* option = nullptr,
      const QWidget* widget = nullptr,
      QStyleHintReturn* returnData = nullptr) const override
    {
      return hint == QStyle::SH_MenuBar_AltKeyNavigation
               ? 0
               : QProxyStyle::styleHint(hint, option, widget, returnData);
    }

#if defined(Q_OS_MACOS)
    QRect subElementRect(
      SubElement element,
      const QStyleOption* option,
      const QWidget* widget = nullptr) const override
    {
      auto rect = QProxyStyle::subElementRect(element, option, widget);

      // The macOS style draws small non-editable combo boxes further down than their
      // layout item rect suggests, so their text ends up below the text of the other
      // widgets in a row. Move the layout item rect so that it is vertically centered
      // on the text again.
      if (element == QStyle::SE_ComboBoxLayoutItem && rect.isValid())
      {
        if (const auto* comboBox = qobject_cast<const QComboBox*>(widget);
            comboBox && !comboBox->isEditable())
        {
          auto comboBoxOption = QStyleOptionComboBox{};
          comboBoxOption.initFrom(comboBox);
          comboBoxOption.rect = option->rect;

          const auto textRect = subControlRect(
            QStyle::CC_ComboBox, &comboBoxOption, QStyle::SC_ComboBoxEditField, widget);
          rect.translate(0, textRect.center().y() - rect.center().y());
        }
      }

      // Since macOS 26, the macOS style also draws the text of push buttons further down
      // than their layout item rect suggests; before that, the offset determined here is
      // zero. Where the text is drawn depends on the height of the button, which isn't
      // final yet when the layout item rect is requested, so determine the offset for a
      // button of the preferred height.
      if (element == QStyle::SE_PushButtonLayoutItem && rect.isValid())
      {
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option))
        {
          const auto textSize = QSize{0, button->fontMetrics.height()};
          const auto size =
            sizeFromContents(QStyle::CT_PushButton, button, textSize, widget);

          auto sizedButton = *button;
          sizedButton.rect.setHeight(size.height());

          const auto textRect =
            subElementRect(QStyle::SE_PushButtonContents, &sizedButton, widget);
          const auto itemRect =
            QProxyStyle::subElementRect(element, &sizedButton, widget);

          // subtract the doubled centers so that the offset is rounded only once
          const auto offset =
            (textRect.top() + textRect.bottom() - itemRect.top() - itemRect.bottom()) / 2;
          rect.translate(0, offset);
        }
      }

      return rect;
    }
#endif
  };

  // Apply either the Fusion style + dark palette, or the system style
  if (pref(Preferences::Theme) == Preferences::DarkTheme)
  {
    app.setStyle(new TrenchBroomProxyStyle{"Fusion"});
    app.setPalette(darkPalette());
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
  }
  else
  {
    // System
    app.setStyle(new TrenchBroomProxyStyle{});
  }
}

auto createAppController()
{
  return AppController::create() | kdl::if_error([](auto e) {
           const auto msg =
             fmt::format(R"(Game configurations could not be loaded: {})", e.msg);

           QMessageBox::critical(
             nullptr, "TrenchBroom", QString::fromStdString(msg), QMessageBox::Ok);
           QCoreApplication::exit(1);
         })
         | kdl::value();
}


[[maybe_unused]] void populateMainMenu(AppController& appController)
{
  auto* menuBar = new QMenuBar{};
  auto actionMap = std::unordered_map<const Action*, QAction*>{};

  auto menuBuilderResult = populateMenuBar(
    appController.actionManager(), *menuBar, actionMap, [&](const Action& action) {
      auto context = ActionExecutionContext{appController, nullptr, nullptr};
      action.execute(context);
    });

  appController.recentDocuments().addMenu(*menuBuilderResult.recentDocumentsMenu);

  auto context = ActionExecutionContext{appController, nullptr, nullptr};
  for (auto [tbAction, qtAction] : actionMap)
  {
    qtAction->setEnabled(tbAction->enabled(context));
    if (qtAction->isCheckable())
    {
      qtAction->setChecked(tbAction->checked(context));
    }
  }
}

[[maybe_unused]] void installFileEventFilter(AppController& appController)
{
  qApp->installEventFilter(new FileEventFilter{appController, qApp});
}

bool openFiles(AppController& appController, const QStringList& fileNames)
{
  auto anyDocumentOpened = false;
  for (const auto& fileName : fileNames)
  {
    const auto path = ui::pathFromQString(fileName);
    if (!path.empty() && appController.openDocument(path))
    {
      anyDocumentOpened = true;
    }
  }

  return anyDocumentOpened;
}

/**
 * Parses the command line, applies any options, and returns the files to open.
 */
QStringList parseCommandLine()
{
  auto parser = QCommandLineParser{};
  parser.addOption(QCommandLineOption("portable"));
  parser.addOption(QCommandLineOption("enableDraftReleaseUpdates"));
  parser.process(*qApp);

  if (parser.isSet("enableDraftReleaseUpdates"))
  {
    auto& prefs = PreferenceManager::instance();
    prefs.set(Preferences::EnableDraftReleaseUpdates, true);
    prefs.set(Preferences::IncludeDraftReleaseUpdates, true);
    prefs.saveChanges();
  }

  return parser.positionalArguments();
}

#if !defined(Q_OS_MACOS)

/**
 * Returns the key that identifies instances of TrenchBroom which should not run at the
 * same time.
 *
 * Separate installations of TrenchBroom can run side by side, but the same executable
 * can only run once, since the updater cannot replace it otherwise. A portable instance
 * uses its own user data, so it may run alongside a regular instance.
 */
QString singleInstanceKey()
{
  // the AppImage is mounted at a different path every time it is started
  const auto appPath =
    pathAsQString(SystemPaths::appImageFile().value_or(SystemPaths::appFile()));

  auto canonicalAppPath = QFileInfo{appPath}.canonicalFilePath();
  if (canonicalAppPath.isEmpty())
  {
    canonicalAppPath = appPath;
  }

#if defined(Q_OS_WIN)
  // paths are case insensitive on Windows
  canonicalAppPath = canonicalAppPath.toLower();
#endif

  return singleinstance::makeKey(
    u"TrenchBroom",
    {canonicalAppPath, SystemPaths::isPortable() ? "portable" : "regular"});
}

QStringList toAbsolutePaths(const QStringList& fileNames)
{
  auto result = QStringList{};
  for (const auto& fileName : fileNames)
  {
    result.push_back(QFileInfo{fileName}.absoluteFilePath());
  }
  return result;
}

void activateWindow(QWidget& window)
{
  window.setWindowState(window.windowState() & ~Qt::WindowMinimized);
  window.show();
  window.raise();
  window.activateWindow();
}

/**
 * Opens the files sent by other instances of TrenchBroom.
 *
 * Requests are handled one at a time, and only when no modal dialog is open. Opening a
 * file can show dialogs of its own, and new requests can arrive while they are open, e.g.
 * when several files are opened from the file explorer at once.
 */
class ForwardedFileOpener : public QObject
{
private:
  AppController& m_appController;
  std::deque<QStringList> m_pendingRequests;
  bool m_processing = false;

public:
  explicit ForwardedFileOpener(AppController& appController)
    : m_appController{appController}
  {
  }

  void enqueue(QStringList fileNames)
  {
    m_pendingRequests.push_back(std::move(fileNames));

    if (auto* modalWidget = QApplication::activeModalWidget();
        modalWidget && !m_processing)
    {
      // let the user know why the request isn't handled yet
      activateWindow(*modalWidget);
    }

    scheduleProcessing(0ms);
  }

private:
  void scheduleProcessing(const std::chrono::milliseconds delay)
  {
    QTimer::singleShot(delay, this, [this]() { processNextRequest(); });
  }

  void processNextRequest()
  {
    if (m_processing || m_pendingRequests.empty())
    {
      return;
    }

    if (QApplication::activeModalWidget())
    {
      scheduleProcessing(250ms);
      return;
    }

    m_processing = true;

    const auto fileNames = std::move(m_pendingRequests.front());
    m_pendingRequests.pop_front();

    if (!openFiles(m_appController, fileNames))
    {
      // the other instance was started without files, or none of them could be opened
      if (auto* mapWindow = m_appController.mapWindowManager().topMapWindow())
      {
        activateWindow(*mapWindow);
      }
      else
      {
        m_appController.showWelcomeWindow();
      }
    }

    m_processing = false;

    if (!m_pendingRequests.empty())
    {
      scheduleProcessing(0ms);
    }
  }
};

#endif


} // namespace

int main(int argc, char* argv[])
{
  // Set OpenGL defaults
  // Needs to be done here before QApplication is created
  // (see: https://doc.qt.io/qt-5/qsurfaceformat.html#setDefaultFormat)
  QSurfaceFormat format;
  format.setRenderableType(QSurfaceFormat::OpenGL);
  format.setVersion(2, 1);
  format.setProfile(QSurfaceFormat::CompatibilityProfile);
  format.setDepthBufferSize(24);
  // Best-effort hint; not reliably honored by Qt's Wayland QPA plugin (see
  // RenderView::render() for the fix that doesn't depend on this).
  format.setAlphaBufferSize(0);
  format.setSamples(4);
  QSurfaceFormat::setDefaultFormat(format);

  // Makes all QOpenGLWidget in the application share a single context
  // (default behaviour would be for QOpenGLWidget's in a single top-level window to share
  // a context.) see: http://doc.qt.io/qt-5/qopenglwidget.html#context-sharing
  QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

  // Set up Hi DPI scaling
  // Enables non-integer scaling (e.g. 150% scaling on Windows)
  QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
    Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

  // When this flag is enabled, font and palette changes propagate as though the user
  // had manually called the corresponding QWidget methods.
  QGuiApplication::setAttribute(Qt::AA_UseStyleSheetPropagationInWidgetStyles);

  // Don't show icons in menus, they are scaled down and don't look very good.
  QGuiApplication::setAttribute(Qt::AA_DontShowIconsInMenus);

  // Store settings in INI format
  QSettings::setDefaultFormat(QSettings::IniFormat);

  // Workaround bug in Qt's Ctrl+Click = RMB emulation (a macOS feature.)
  // In Qt 5.13.0 / macOS 10.14.6, Ctrl+trackpad click+Drag produces no mouse events at
  // all, but it should produce RMB down/move events. This environment variable disables
  // Qt's emulation so we can implement it ourselves in InputEventRecorder::recordEvent
  qputenv("QT_MAC_DONT_OVERRIDE_CTRL_LMB", "1");

  // Disable Qt OpenGL buglist; since we require desktop OpenGL 2.1 there's no point in
  // having Qt disable it (also we've had reports of some Intel drivers being blocked that
  // actually work with TB.)
  qputenv("QT_OPENGL_BUGLIST", ":/opengl_buglist.json");

  // parse portable arg out manually at first to ensure it's set before any settings load
  if (argc > 1)
  {
    for (int i = 1; i < argc; i++)
    {
      if (strcmp(argv[i], "--portable") == 0)
      {
        SystemPaths::setPortable();
        QSettings::setPath(
          QSettings::IniFormat, QSettings::UserScope, QString("./config"));
      }
    }
  }

  // Needs to be set before creating the preference manager
  QApplication::setApplicationName("TrenchBroom");
  // Needs to be "" otherwise Qt adds this to the paths returned by QStandardPaths
  // which would cause preferences to move from where they were with wx
  QApplication::setOrganizationName("");
  QApplication::setOrganizationDomain("io.github.trenchbroom");
  // Must match the name of the installed desktop file (trenchbroom.desktop), which Linux
  // desktops use to find the application's icon. Under Wayland, GNOME ignores window
  // icons and shows a generic icon if it cannot find the desktop file.
  QApplication::setDesktopFileName("trenchbroom");

  // QApplication must be created before QPreferenceStore because QPreferenceStore uses
  // QFileSystemWatcher, which requires a QApplication instance
  auto app = QApplication{argc, argv};

  // PreferenceManager is destroyed by TrenchBroomApp::~TrenchBroomApp()
  PreferenceManager::createInstance(
    std::make_unique<QPreferenceStore>(pathAsQString(SystemPaths::preferenceFilePath())));

  const auto fileNames = parseCommandLine();

#if !defined(Q_OS_MACOS)
  // On macOS, the system ensures that only one instance is running and sends the files
  // to open via QFileOpenEvent instead (see FileEventFilter).
  auto singleInstance = singleinstance::SingleInstance{singleInstanceKey(), 5s};
  if (
    singleInstance.role() == singleinstance::Role::Secondary
    && singleInstance.sendMessage(toAbsolutePaths(fileNames), 10s))
  {
    return 0;
  }
#endif

  // Style sheets must be loaded before creating the app controller, or they won't apply
  // to the welcome window, which the app controller creates
  loadStyleSheets();
  loadStyle(app);

  auto appController = createAppController();
  auto crashReporter = CrashReporter{*appController};
  setContractViolationHandler(crashReporter);

#if !defined(Q_OS_MACOS)
  // Connect before any event loop runs, or messages could be lost.
  auto forwardedFileOpener = ForwardedFileOpener{*appController};
  QObject::connect(
    &singleInstance,
    &singleinstance::SingleInstance::messageReceived,
    &forwardedFileOpener,
    &ForwardedFileOpener::enqueue);
#endif

#if defined(Q_OS_MACOS)
  app.setQuitOnLastWindowClosed(false);
  populateMainMenu(*appController);
  installFileEventFilter(*appController);
#endif

  appController->askForAutoUpdates();
  appController->triggerAutoUpdateCheck();

  if (!openFiles(*appController, fileNames))
  {
    appController->showWelcomeWindow();
  }

  return app.exec();
}
