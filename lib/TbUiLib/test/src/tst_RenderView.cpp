/*
 Copyright (C) 2026 Kristian Duske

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
#include <QEvent>
#include <QHideEvent>
#include <QMouseEvent>

#include "ui/AppControllerFixture.h"
#include "ui/CatchConfig.h"
#include "ui/InputEvent.h"
#include "ui/RenderView.h"

#include <ostream>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

[[maybe_unused]] std::ostream& operator<<(std::ostream& lhs, const InputEvent& rhs)
{
  std::visit([&](const auto& x) { lhs << x; }, rhs);
  return lhs;
}

class TestRenderView : public RenderView
{
public:
  std::vector<InputEvent> processedEvents;

  explicit TestRenderView(AppController& appController)
    : RenderView{appController}
  {
  }

  void processEvent(const KeyEvent& event) override
  {
    processedEvents.emplace_back(event);
  }

  void processEvent(const MouseEvent& event) override
  {
    processedEvents.emplace_back(event);
  }

  void processEvent(const ScrollEvent& event) override
  {
    processedEvents.emplace_back(event);
  }

  void processEvent(const GestureEvent& event) override
  {
    processedEvents.emplace_back(event);
  }

  void processEvent(const CancelEvent& event) override
  {
    processedEvents.emplace_back(event);
  }

private:
  bool shouldRenderFocusIndicator() const override { return false; }
  void renderContents(gl::Gl&) override {}
};

void sendMouseEvent(
  QWidget& widget,
  const QEvent::Type type,
  const QPointF& pos,
  const Qt::MouseButton button)
{
  auto event = QMouseEvent{type, pos, pos, pos, button, button, Qt::NoModifier};
  QApplication::sendEvent(&widget, &event);
}

void sendHideEvent(QWidget& widget)
{
  auto event = QHideEvent{};
  QApplication::sendEvent(&widget, &event);
}

void sendWindowDeactivateEvent(QWidget& widget)
{
  auto event = QEvent{QEvent::WindowDeactivate};
  QApplication::sendEvent(&widget, &event);
}

} // namespace

TEST_CASE("RenderView")
{
  auto appControllerFixture = AppControllerFixture{};
  auto view = TestRenderView{appControllerFixture.appController()};

  SECTION("hideEvent")
  {
    SECTION("processes recorded events")
    {
      sendMouseEvent(view, QEvent::MouseButtonPress, {2, 5}, Qt::LeftButton);
      sendMouseEvent(view, QEvent::MouseButtonRelease, {2, 5}, Qt::LeftButton);
      REQUIRE(view.processedEvents.empty());

      sendHideEvent(view);

      CHECK(
        view.processedEvents
        == std::vector<InputEvent>{
          MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 2, 5},
          MouseEvent{MouseEvent::Type::Click, MouseEvent::Button::Left, 2, 5},
          MouseEvent{MouseEvent::Type::Up, MouseEvent::Button::Left, 2, 5},
        });
    }

    SECTION("cancels a drag in progress")
    {
      sendMouseEvent(view, QEvent::MouseButtonPress, {2, 5}, Qt::LeftButton);
      sendMouseEvent(view, QEvent::MouseMove, {12, 8}, Qt::LeftButton);
      REQUIRE(view.processedEvents.empty());

      sendHideEvent(view);

      CHECK(
        view.processedEvents
        == std::vector<InputEvent>{
          MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 2, 5},
          MouseEvent{MouseEvent::Type::DragStart, MouseEvent::Button::Left, 2, 5},
          MouseEvent{MouseEvent::Type::Drag, MouseEvent::Button::Left, 12, 8},
          CancelEvent{},
        });
    }
  }

  SECTION("event")
  {
    SECTION("WindowDeactivate")
    {
      SECTION("processes recorded events")
      {
        sendMouseEvent(view, QEvent::MouseButtonPress, {2, 5}, Qt::LeftButton);
        sendMouseEvent(view, QEvent::MouseButtonRelease, {2, 5}, Qt::LeftButton);
        REQUIRE(view.processedEvents.empty());

        sendWindowDeactivateEvent(view);

        CHECK(
          view.processedEvents
          == std::vector<InputEvent>{
            MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::Click, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::Up, MouseEvent::Button::Left, 2, 5},
          });
      }

      SECTION("cancels a drag in progress")
      {
        sendMouseEvent(view, QEvent::MouseButtonPress, {2, 5}, Qt::LeftButton);
        sendMouseEvent(view, QEvent::MouseMove, {12, 8}, Qt::LeftButton);
        REQUIRE(view.processedEvents.empty());

        sendWindowDeactivateEvent(view);

        CHECK(
          view.processedEvents
          == std::vector<InputEvent>{
            MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::DragStart, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::Drag, MouseEvent::Button::Left, 12, 8},
            CancelEvent{},
          });
      }

      SECTION("starts the next drag if the mouse up of the cancelled drag is lost")
      {
        sendMouseEvent(view, QEvent::MouseButtonPress, {2, 5}, Qt::LeftButton);
        sendMouseEvent(view, QEvent::MouseMove, {12, 8}, Qt::LeftButton);
        sendWindowDeactivateEvent(view);

        sendMouseEvent(view, QEvent::MouseButtonPress, {20, 5}, Qt::LeftButton);
        sendMouseEvent(view, QEvent::MouseMove, {30, 8}, Qt::LeftButton);
        sendWindowDeactivateEvent(view);

        CHECK(
          view.processedEvents
          == std::vector<InputEvent>{
            MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::DragStart, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::Drag, MouseEvent::Button::Left, 12, 8},
            CancelEvent{},
            MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 20, 5},
            MouseEvent{MouseEvent::Type::DragStart, MouseEvent::Button::Left, 20, 5},
            MouseEvent{MouseEvent::Type::Drag, MouseEvent::Button::Left, 30, 8},
            CancelEvent{},
          });
      }

      SECTION("doesn't start a drag on mouse motion if the mouse up is lost")
      {
        sendMouseEvent(view, QEvent::MouseButtonPress, {2, 5}, Qt::LeftButton);
        sendWindowDeactivateEvent(view);

        sendMouseEvent(view, QEvent::MouseMove, {12, 8}, Qt::NoButton);
        sendWindowDeactivateEvent(view);

        CHECK(
          view.processedEvents
          == std::vector<InputEvent>{
            MouseEvent{MouseEvent::Type::Down, MouseEvent::Button::Left, 2, 5},
            MouseEvent{MouseEvent::Type::Motion, MouseEvent::Button::None, 12, 8},
          });
      }
    }
  }
}

} // namespace tb::ui
