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

#include "mdl/EntParser.h"

#include "base/Color.h"
#include "base/FileLocation.h"
#include "base/ParserException.h"
#include "base/ParserStatus.h"
#include "el/Exceptions.h"
#include "el/Expression.h"
#include "el/ParseExpression.h"
#include "el/Types.h"
#include "el/Value.h"
#include "mdl/EntityDefinitionClassInfo.h"
#include "mdl/EntityProperties.h"
#include "mdl/ParseModelDefinition.h"
#include "mdl/PropertyDefinition.h"

#include "kd/functional.h"
#include "kd/ranges/generate_view.h"
#include "kd/string_compare.h"
#include "kd/string_format.h"
#include "kd/string_utils.h"

#include "vm/vec_io.h"

#include <fmt/format.h>
#include <tinyxml2.h>

#include <cstdlib>
#include <functional>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <utility>

namespace tb::mdl
{
namespace
{

std::string_view getName(const tinyxml2::XMLElement& element)
{
  return element.Name() ? std::string_view{element.Name()} : std::string_view{};
}

/**
 * Returns a view of the child elements of the given element that have the given name, or
 * of all of its child elements if no name is given.
 */
auto childElements(const tinyxml2::XMLElement& parent, const char* name = nullptr)
{
  const auto nextElement = [element = parent.FirstChildElement(name), name]() mutable {
    return std::exchange(element, element ? element->NextSiblingElement(name) : nullptr);
  };

  return kdl::views::generate(nextElement) | std::views::take_while(kdl::is_not_null)
         | std::views::transform(kdl::deref);
}

bool hasAttribute(
  const tinyxml2::XMLElement& element, const std::string_view attributeName)
{
  return element.Attribute(attributeName.data()) != nullptr;
}

std::string_view getAttribute(
  const tinyxml2::XMLElement& element, const std::string_view attributeName)
{
  const auto* attribute = element.Attribute(attributeName.data());
  return attribute ? std::string_view{attribute} : std::string_view{};
}

void warn(
  const tinyxml2::XMLElement& element, const std::string_view msg, ParserStatus& status)
{
  const auto str = fmt::format("{}: {}", msg, getName(element));
  if (element.GetLineNum() > 0)
  {
    status.warn(FileLocation{static_cast<size_t>(element.GetLineNum() - 1)}, str);
  }
  else
  {
    status.warn(str);
  }
}

bool expectAttribute(
  const tinyxml2::XMLElement& element,
  const std::string& attributeName,
  ParserStatus& status)
{
  if (!hasAttribute(element, attributeName))
  {
    warn(element, fmt::format("Expected attribute '{}'", attributeName), status);
    return false;
  }
  return true;
}

std::string getText(const tinyxml2::XMLElement& element)
{
  // I assume that only the initial and the last text is meaningful.

  auto str = std::stringstream{};
  const auto* first = element.FirstChild();
  const auto* last = element.LastChild();

  if (first && first->ToText())
  {
    str << first->Value();
  }

  if (last && last != first && last->ToText())
  {
    str << last->Value();
  }

  return str.str();
}

std::string parseString(
  const tinyxml2::XMLElement& element, const std::string& attributeName)
{
  return std::string{getAttribute(element, attributeName)};
}

std::optional<size_t> parseSize(
  const tinyxml2::XMLElement& element, const std::string& attributeName)
{
  return kdl::str_to_size(getAttribute(element, attributeName));
}

std::optional<int> parseInteger(
  const tinyxml2::XMLElement& element, const std::string& attributeName)
{
  return kdl::str_to_int(getAttribute(element, attributeName));
}

std::optional<bool> parseBoolean(
  const tinyxml2::XMLElement& element, const std::string& attributeName)
{
  const auto strValue = getAttribute(element, attributeName);
  if (kdl::ci::str_is_equal(strValue, "true"))
  {
    return true;
  }
  if (kdl::ci::str_is_equal(strValue, "false"))
  {
    return false;
  }

  const auto intValue = kdl::str_to_int(strValue);
  if (intValue != 0)
  {
    return true;
  }
  if (intValue == 0)
  {
    return false;
  }

  return std::nullopt;
}

std::optional<float> parseFloat(
  const tinyxml2::XMLElement& element, const std::string& attributeName)
{
  return kdl::str_to_float(getAttribute(element, attributeName));
}

std::optional<Color> parseColor(
  const tinyxml2::XMLElement& element, const std::string& attributeName)
{
  return Color::parse(parseString(element, attributeName))
         | kdl::if_error([&](const auto& e) {
             const auto line = size_t(element.GetLineNum());
             throw ParserException{FileLocation{line}, e.msg};
           })
         | kdl::value();
}

std::optional<vm::bbox3d> parseBounds(
  const tinyxml2::XMLElement& element,
  const std::string& attributeName,
  ParserStatus& status)
{
  const auto parts = kdl::str_split(parseString(element, attributeName), " ");
  if (parts.size() == 6)
  {
    const auto it = std::begin(parts);
    const auto mid = std::next(it, 3);
    const auto end = std::end(parts);

    const auto min = vm::parse<double, 3>(kdl::str_join(it, mid, " "));
    const auto max = vm::parse<double, 3>(kdl::str_join(mid, end, " "));
    if (min && max)
    {
      return vm::bbox3d{*min, *max};
    }
  }

  warn(element, "Invalid bounding box", status);
  return std::nullopt;
}

std::optional<PropertyDefinition> parseListDeclaration(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  if (expectAttribute(element, "name", status))
  {
    auto name = parseString(element, "name");
    auto options = std::vector<PropertyValueTypes::ChoiceOption>{};

    for (const auto& itemElement : childElements(element, "item"))
    {
      if (
        expectAttribute(itemElement, "name", status)
        && expectAttribute(itemElement, "value", status))
      {
        auto itemName = parseString(itemElement, "name");
        auto itemValue = parseString(itemElement, "value");
        options.push_back(
          PropertyValueTypes::ChoiceOption{std::move(itemValue), std::move(itemName)});
      }
    }
    return PropertyDefinition{
      std::move(name), PropertyValueTypes::Choice{std::move(options)}, "", ""};
  }
  return std::nullopt;
}

std::optional<PropertyDefinition> parsePropertyDeclaration(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  return getName(element) == "list" ? parseListDeclaration(element, status)
                                    : std::nullopt;
}

using PropertyDefinitionFactory =
  std::function<std::optional<PropertyDefinition>(std::string, std::string, std::string)>;

std::optional<PropertyDefinition> parsePropertyDefinition(
  const tinyxml2::XMLElement& element,
  const PropertyDefinitionFactory& factory,
  ParserStatus& status)
{
  if (expectAttribute(element, "key", status) && expectAttribute(element, "name", status))
  {
    auto key = parseString(element, "key");
    auto shortDesc = parseString(element, "name");
    auto longDesc = getText(element);

    return factory(std::move(key), std::move(shortDesc), std::move(longDesc));
  }
  return std::nullopt;
}

auto withDefaultValue(
  const tinyxml2::XMLElement& element, const PropertyValueType& valueType)
{
  return std::visit(
    kdl::overload(
      [](const PropertyValueTypes::LinkTarget& targetSourceValueType)
        -> PropertyValueType { return targetSourceValueType; },
      [](const PropertyValueTypes::LinkSource& targetDestinationValueType)
        -> PropertyValueType { return targetDestinationValueType; },
      [&](PropertyValueTypes::String stringValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          stringValueType.defaultValue = parseString(element, "value");
        }
        return stringValueType;
      },
      [&](PropertyValueTypes::Boolean booleanValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          booleanValueType.defaultValue = parseBoolean(element, "value");
        }
        return booleanValueType;
      },
      [&](PropertyValueTypes::Integer integerValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          integerValueType.defaultValue = parseInteger(element, "value");
        }
        return integerValueType;
      },
      [&](PropertyValueTypes::Float floatValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          floatValueType.defaultValue = parseFloat(element, "value");
        }
        return floatValueType;
      },
      [&](PropertyValueTypes::Choice choiceValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          choiceValueType.defaultValue = parseString(element, "value");
        }
        return choiceValueType;
      },
      [&](PropertyValueTypes::Flags flagValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          flagValueType.defaultValue = parseInteger(element, "value").value_or(0);
        }
        return flagValueType;
      },
      [&](PropertyValueTypes::Origin originValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          originValueType.defaultValue = parseString(element, "value");
        }
        return originValueType;
      },
      [](PropertyValueTypes::Input inputValueType) -> PropertyValueType {
        return inputValueType;
      },
      [](PropertyValueTypes::Output outputValueType) -> PropertyValueType {
        return outputValueType;
      },
      [&]<typename T>(PropertyValueTypes::Color<T> colorValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          colorValueType.defaultValue = parseString(element, "value");
        }
        return colorValueType;
      },
      [&](PropertyValueTypes::Unknown unknownValueType) -> PropertyValueType {
        if (hasAttribute(element, "value"))
        {
          unknownValueType.defaultValue = parseString(element, "value");
        }
        return unknownValueType;
      }),
    valueType);
}

std::optional<PropertyDefinition> parseDeclaredPropertyDefinition(
  const tinyxml2::XMLElement& element,
  const PropertyDefinition& propertyDeclaration,
  ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    return PropertyDefinition{
      std::move(key),
      withDefaultValue(element, propertyDeclaration.valueType),
      std::move(shortDesc),
      std::move(longDesc)};
  };
  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseTargetNamePropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [](std::string name, std::string shortDesc, std::string longDesc) {
    return PropertyDefinition{
      std::move(name),
      PropertyValueTypes::LinkTarget{},
      std::move(shortDesc),
      std::move(longDesc)};
  };
  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseTargetPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [](std::string name, std::string shortDesc, std::string longDesc) {
    return PropertyDefinition{
      std::move(name),
      PropertyValueTypes::LinkSource{},
      std::move(shortDesc),
      std::move(longDesc)};
  };
  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseRealPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    if (hasAttribute(element, "value"))
    {
      if (auto floatDefaultValue = parseFloat(element, "value"))
      {
        return PropertyDefinition{
          std::move(key),
          PropertyValueTypes::Float{floatDefaultValue},
          std::move(shortDesc),
          std::move(longDesc)};
      }

      auto strDefaultValue = parseString(element, "value");
      warn(
        element,
        fmt::format(
          "Invalid default value '{}' for float property definition", strDefaultValue),
        status);
      return PropertyDefinition{
        std::move(key),
        PropertyValueTypes::Unknown{std::move(strDefaultValue)},
        std::move(shortDesc),
        std::move(longDesc)};
    }

    return PropertyDefinition{
      std::move(key),
      PropertyValueTypes::Float{},
      std::move(shortDesc),
      std::move(longDesc)};
  };

  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseIntegerPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    if (hasAttribute(element, "value"))
    {
      if (auto intDefaultValue = parseInteger(element, "value"))
      {
        return PropertyDefinition{
          std::move(key),
          PropertyValueTypes::Integer{intDefaultValue},
          std::move(shortDesc),
          std::move(longDesc)};
      }

      auto strDefaultValue = parseString(element, "value");
      warn(
        element,
        fmt::format(
          "Invalid default value '{}' for integer property definition", strDefaultValue),
        status);
      return PropertyDefinition{
        std::move(key),
        PropertyValueTypes::Unknown{std::move(strDefaultValue)},
        std::move(shortDesc),
        std::move(longDesc)};
    }

    return PropertyDefinition{
      std::move(key),
      PropertyValueTypes::Integer{},
      std::move(shortDesc),
      std::move(longDesc)};
  };

  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseBooleanPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    if (hasAttribute(element, "value"))
    {
      if (auto boolDefaultValue = parseBoolean(element, "value"))
      {
        return PropertyDefinition{
          std::move(key),
          PropertyValueTypes::Boolean{std::move(boolDefaultValue)},
          std::move(shortDesc),
          std::move(longDesc)};
      }

      auto strDefaultValue = parseString(element, "value");
      warn(
        element,
        fmt::format(
          "Invalid default value '{}' for boolean property definition", strDefaultValue),
        status);
      return PropertyDefinition{
        std::move(key),
        PropertyValueTypes::Unknown{std::move(strDefaultValue)},
        std::move(shortDesc),
        std::move(longDesc)};
    }

    return PropertyDefinition{
      std::move(key),
      PropertyValueTypes::Integer{},
      std::move(shortDesc),
      std::move(longDesc)};
  };

  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseStringPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    auto defaultValue = hasAttribute(element, "value")
                          ? std::optional(parseString(element, "value"))
                          : std::nullopt;
    return PropertyDefinition{
      std::move(key),
      PropertyValueTypes::String{std::move(defaultValue)},
      std::move(shortDesc),
      std::move(longDesc)};
  };

  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseColorPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    auto defaultValue = hasAttribute(element, "value")
                          ? std::optional(parseString(element, "value"))
                          : std::nullopt;

    return PropertyDefinition{
      std::move(key),
      PropertyValueTypes::Color<Rgb>{std::move(defaultValue)},
      std::move(shortDesc),
      std::move(longDesc)};
  };

  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parseUnknownPropertyDefinition(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  auto factory = [&](std::string key, std::string shortDesc, std::string longDesc) {
    auto defaultValue = hasAttribute(element, "value")
                          ? std::optional(parseString(element, "value"))
                          : std::nullopt;
    return PropertyDefinition{
      std::move(key),
      PropertyValueTypes::Unknown{std::move(defaultValue)},
      std::move(shortDesc),
      std::move(longDesc)};
  };

  return parsePropertyDefinition(element, factory, status);
}

std::optional<PropertyDefinition> parsePropertyDefinition(
  const tinyxml2::XMLElement& element,
  const std::vector<PropertyDefinition>& propertyDeclarations,
  ParserStatus& status)
{
  if (getName(element) == "angle")
  {
    return parseUnknownPropertyDefinition(element, status);
  }
  if (getName(element) == "angles")
  {
    return parseUnknownPropertyDefinition(element, status);
  }
  if (getName(element) == "direction")
  {
    return parseUnknownPropertyDefinition(element, status);
  }
  if (getName(element) == "boolean")
  {
    return parseBooleanPropertyDefinition(element, status);
  }
  if (getName(element) == "integer")
  {
    return parseIntegerPropertyDefinition(element, status);
  }
  if (getName(element) == "real")
  {
    return parseRealPropertyDefinition(element, status);
  }
  if (getName(element) == "string")
  {
    return parseStringPropertyDefinition(element, status);
  }
  if (getName(element) == "target")
  {
    return parseTargetPropertyDefinition(element, status);
  }
  if (getName(element) == "targetname")
  {
    return parseTargetNamePropertyDefinition(element, status);
  }
  if (getName(element) == "texture")
  {
    return parseUnknownPropertyDefinition(element, status);
  }
  if (getName(element) == "sound")
  {
    return parseUnknownPropertyDefinition(element, status);
  }
  if (getName(element) == "model")
  {
    return parseUnknownPropertyDefinition(element, status);
  }
  if (getName(element) == "color")
  {
    return parseColorPropertyDefinition(element, status);
  }

  for (const auto& propertyDeclaration : propertyDeclarations)
  {
    if (getName(element) == propertyDeclaration.key)
    {
      return parseDeclaredPropertyDefinition(element, propertyDeclaration, status);
    }
  }

  return std::nullopt;
}

std::vector<PropertyDefinition> parsePropertyDefinitions(
  const tinyxml2::XMLElement& parent,
  const std::vector<PropertyDefinition>& propertyDeclarations,
  ParserStatus& status)
{
  auto result = std::vector<PropertyDefinition>{};

  for (const auto& element : childElements(parent))
  {
    if (
      auto propertyDefinition =
        parsePropertyDefinition(element, propertyDeclarations, status))
    {
      result.push_back(std::move(*propertyDefinition));
    }
  }

  return result;
}

std::optional<PropertyDefinition> parseSpawnflags(
  const tinyxml2::XMLElement& element, ParserStatus& status)
{
  if (element.FirstChildElement("flag"))
  {
    auto flags = std::vector<PropertyValueTypes::Flag>{};
    for (const auto& flagElement : childElements(element, "flag"))
    {
      const auto bit = parseSize(flagElement, "bit");
      if (!bit)
      {
        const auto strValue = parseString(flagElement, "bit");
        warn(
          flagElement,
          fmt::format("Invalid value '{}' for bit property definition", strValue),
          status);
      }
      else
      {
        const auto value = 1 << *bit;
        auto shortDesc = parseString(flagElement, "key");
        auto longDesc = parseString(flagElement, "name");
        flags.push_back(
          PropertyValueTypes::Flag{value, std::move(shortDesc), std::move(longDesc)});
      }
    }

    return PropertyDefinition{
      EntityPropertyKeys::Spawnflags,
      PropertyValueTypes::Flags{std::move(flags)},
      "",
      ""};
  }
  return std::nullopt;
}

void parsePropertyDefinitions(
  const tinyxml2::XMLElement& element,
  const std::vector<PropertyDefinition>& propertyDeclarations,
  EntityDefinitionClassInfo& classInfo,
  ParserStatus& status)
{
  if (auto spawnflags = parseSpawnflags(element, status))
  {
    addPropertyDefinition(classInfo.propertyDefinitions, std::move(*spawnflags));
  }

  for (auto propertyDefinition :
       parsePropertyDefinitions(element, propertyDeclarations, status))
  {
    if (!addPropertyDefinition(
          classInfo.propertyDefinitions, std::move(propertyDefinition)))
    {
      const auto line = static_cast<size_t>(element.GetLineNum());
      status.warn(FileLocation{line}, "Skipping duplicate entity property definition");
    }
  }
}

Result<el::ExpressionNode> parseModelExpression(
  const std::string& model, const size_t lineNum)
{
  auto asLiteralPath = [&]() {
    return el::ExpressionNode{
      el::LiteralExpression{el::Value{el::MapType{{
        {ModelSpecificationKeys::Path, el::Value{model}},
      }}}},
      FileLocation{lineNum}};
  };

  // Only attempt to parse the model string as an EL expression if it actually looks like
  // one (a map, switch or string literal). A raw path such as some/model would otherwise
  // parse as a division.
  if (kdl::str_trim(model).find_first_of("{'\"") == 0)
  {
    return el::parseExpression(el::ParseMode::Lenient, model)
           | kdl::transform_error([&](auto) { return asLiteralPath(); });
  }

  return Result<el::ExpressionNode>{asLiteralPath()};
}

ModelDefinition parseModel(const tinyxml2::XMLElement& element)
{
  if (!hasAttribute(element, "model"))
  {
    return ModelDefinition{};
  }

  const auto model = parseString(element, "model");
  const auto lineNum = static_cast<size_t>(element.GetLineNum());

  return parseModelExpression(model, lineNum) | kdl::and_then(optimizeModelExpression)
         | kdl::transform([](auto optimizedExpression) {
             return ModelDefinition{std::move(optimizedExpression)};
           })
         | kdl::if_error([](const auto& e) { throw ParserException{e.msg}; })
         | kdl::value();
}

EntityDefinitionClassInfo parsePointClassInfo(
  const tinyxml2::XMLElement& element,
  const std::vector<PropertyDefinition>& propertyDeclarations,
  ParserStatus& status)
{
  auto classInfo = EntityDefinitionClassInfo{};
  classInfo.type = EntityDefinitionClassType::PointClass;
  classInfo.location = FileLocation{static_cast<size_t>(element.GetLineNum())};
  classInfo.name = parseString(element, "name");
  classInfo.description = getText(element);
  classInfo.color = parseColor(element, "color");
  classInfo.size = parseBounds(element, "box", status);
  classInfo.modelDefinition = parseModel(element);
  parsePropertyDefinitions(element, propertyDeclarations, classInfo, status);

  return classInfo;
}

EntityDefinitionClassInfo parseBrushClassInfo(
  const tinyxml2::XMLElement& element,
  const std::vector<PropertyDefinition>& propertyDeclarations,
  ParserStatus& status)
{
  auto classInfo = EntityDefinitionClassInfo{};
  classInfo.type = EntityDefinitionClassType::BrushClass;
  classInfo.location = FileLocation{static_cast<size_t>(element.GetLineNum())};
  classInfo.name = parseString(element, "name");
  classInfo.description = getText(element);
  classInfo.color = parseColor(element, "color");
  parsePropertyDefinitions(element, propertyDeclarations, classInfo, status);

  return classInfo;
}

std::optional<EntityDefinitionClassInfo> parseClassInfo(
  const tinyxml2::XMLElement& element,
  const std::vector<PropertyDefinition>& propertyDeclarations,
  ParserStatus& status)
{
  if (getName(element) == "point")
  {
    return parsePointClassInfo(element, propertyDeclarations, status);
  }

  if (getName(element) == "group")
  {
    return parseBrushClassInfo(element, propertyDeclarations, status);
  }

  warn(element, "Unexpected XML element", status);
  return std::nullopt;
}

std::vector<EntityDefinitionClassInfo> parseClassInfosFromDocument(
  const tinyxml2::XMLDocument& document, ParserStatus& status)
{
  auto result = std::vector<EntityDefinitionClassInfo>{};
  auto propertyDeclarations = std::vector<PropertyDefinition>{};

  if (const auto* classesNode = document.FirstChildElement("classes"))
  {
    for (const auto& currentElement : childElements(*classesNode))
    {
      if (getName(currentElement) == "point" || getName(currentElement) == "group")
      {
        if (auto classInfo = parseClassInfo(currentElement, propertyDeclarations, status))
        {
          result.push_back(std::move(*classInfo));
        }
      }
      else
      {
        if (auto propertyDeclaration = parsePropertyDeclaration(currentElement, status))
        {
          if (!addPropertyDefinition(
                propertyDeclarations, std::move(*propertyDeclaration)))
          {
            const auto line = static_cast<size_t>(currentElement.GetLineNum());
            status.warn(
              FileLocation{line}, "Skipping duplicate entity property declaration");
          }
        }
      }
    }
  }
  return result;
}

} // namespace

EntParser::EntParser(std::string_view str, const Color& defaultEntityColor)
  : EntityDefinitionParser{defaultEntityColor}
  , m_str{str}
{
}

std::vector<EntityDefinitionClassInfo> EntParser::parseClassInfos(ParserStatus& status)
{
  auto doc = tinyxml2::XMLDocument{};
  doc.Parse(m_str.data(), m_str.length());

  if (doc.Error())
  {
    if (doc.ErrorID() == tinyxml2::XML_ERROR_EMPTY_DOCUMENT)
    {
      // we allow empty documents
      return {};
    }
    const auto line = static_cast<size_t>(doc.ErrorLineNum());
    throw ParserException{FileLocation{line}, doc.ErrorStr()};
  }

  return parseClassInfosFromDocument(doc, status);
}


} // namespace tb::mdl
