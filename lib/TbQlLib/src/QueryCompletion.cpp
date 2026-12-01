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

#include "ql/QueryCompletion.h"

#include "base/FileLocation.h"
#include "base/ParserException.h"
#include "base/Result.h"
#include "el/Expression.h"
#include "el/ExpressionNode.h"
#include "el/ParseExpression.h"
#include "el/ParseMode.h"
#include "el/Parser.h"
#include "ql/EntityNodeLazyMap.h"
#include "ql/Query.h"
#include "ql/QueryDomainInference.h"

#include "kd/contracts.h"
#include "kd/flat_map.h"
#include "kd/overload.h"
#include "kd/ranges/concat_view.h"
#include "kd/ranges/generate_view.h"
#include "kd/ranges/to.h"
#include "kd/reflection_impl.h"
#include "kd/string_compare.h"
#include "kd/string_compare_natural.h"
#include "kd/string_utils.h"
#include "kd/unpack.h"
#include "kd/vector_utils.h"

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace tb::ql
{
namespace
{

// the range of the name that contains or touches `position`, or an empty range at
// `position` if there is no such name
std::tuple<size_t, size_t> nameRangeAt(const std::string_view text, const size_t position)
{
  const auto nameCharsBefore = std::ranges::distance(
    text.substr(0, position) | std::views::reverse
    | std::views::take_while(el::isNameChar));
  const auto nameCharsAfter =
    std::ranges::distance(text.substr(position) | std::views::take_while(el::isNameChar));

  return {position - size_t(nameCharsBefore), position + size_t(nameCharsAfter)};
}

struct CompletionToken
{
  el::ElToken::Type type;
  std::string data;
  FileLocation location;
};

/**
 * Returns the tokens of `text` if a name appended to it would be a token of its own.
 *
 * Returns nothing otherwise, such as if `text` ends within a string or a comment, or if
 * `text` can't be tokenized.
 */
std::optional<std::vector<CompletionToken>> tokenizeBeforeName(
  const std::string_view text)
{
  const auto textWithName = fmt::format("{}x", text);

  const auto nextToken = [tokenizer = el::Tokenizer{textWithName, 1, 1}]() mutable {
    return tokenizer.nextToken();
  };

  const auto isNotEof = [&](const auto& token) {
    return !token.hasType(el::ElToken::Eof);
  };

  try
  {
    auto tokens = std::vector<CompletionToken>{};
    for (auto token : kdl::views::generate(nextToken) | std::views::take_while(isNotEof))
    {
      if (token.position() == text.size())
      {
        return tokens;
      }
      tokens.push_back({token.type(), token.data(), token.location()});
    }
  }
  catch (const ParserException&)
  {
  }

  return std::nullopt;
}

bool endsWithDot(const std::vector<CompletionToken>& tokens)
{
  return !tokens.empty() && tokens.back().type == el::ElToken::Dot;
}

/**
 * Returns the delimiters that close the parentheses, brackets, braces and double braces
 * left open by the given tokens, innermost first and separated by spaces, or nothing if
 * a closing delimiter doesn't match.
 */
std::optional<std::string> closingDelimiters(const std::vector<CompletionToken>& tokens)
{
  auto closers = std::vector<std::string>{};
  for (const auto& token : tokens)
  {
    switch (token.type)
    {
    case el::ElToken::OParen:
      closers.emplace_back(")");
      break;
    case el::ElToken::OBracket:
      closers.emplace_back("]");
      break;
    case el::ElToken::OBrace:
      closers.emplace_back("}");
      break;
    case el::ElToken::DoubleOBrace:
      closers.emplace_back("}}");
      break;
    case el::ElToken::CParen:
    case el::ElToken::CBracket:
    case el::ElToken::CBrace:
    case el::ElToken::DoubleCBrace:
      if (closers.empty() || closers.back() != token.data)
      {
        return std::nullopt;
      }
      closers.pop_back();
      break;
    default:
      break;
    }
  }

  return fmt::format("{}", fmt::join(closers | std::views::reverse, " "));
}

/**
 * Returns the operand of the dot access in the given expression whose dot is at the given
 * location, such as `vec(0, 0, 0)` in `vec(0, 0, 0).x`, or nothing if there is no such
 * dot access.
 */
std::optional<el::ExpressionNode> dotAccessOperand(
  const el::ExpressionNode& expression, const FileLocation& dotLocation)
{
  const auto inAny = [&](const auto& expressions) -> std::optional<el::ExpressionNode> {
    for (const auto& subExpression : expressions)
    {
      if (auto operand = dotAccessOperand(subExpression, dotLocation))
      {
        return operand;
      }
    }
    return std::nullopt;
  };

  return expression.accept(kdl::overload(
    [](const el::LiteralExpression&) -> std::optional<el::ExpressionNode> {
      return std::nullopt;
    },
    [](const el::VariableExpression&) -> std::optional<el::ExpressionNode> {
      return std::nullopt;
    },
    [&](const el::ArrayExpression& a) { return inAny(a.elements); },
    [&](const el::MapExpression& m) { return inAny(m.elements | std::views::values); },
    [&](const el::UnaryExpression& u) {
      return dotAccessOperand(u.operand, dotLocation);
    },
    [&](const el::BinaryExpression& b) {
      return inAny(std::array{b.leftOperand, b.rightOperand});
    },
    [&](const el::SubscriptExpression& s) {
      return inAny(std::array{s.leftOperand, s.rightOperand});
    },
    [&](const el::DotExpression& d) {
      return expression.location() == dotLocation
               ? std::optional{d.operand}
               : dotAccessOperand(d.operand, dotLocation);
    },
    [&](const el::CallExpression& c) { return inAny(c.arguments); },
    [&](const el::SwitchExpression& s) { return inAny(s.cases); }));
}

using KeyTypes = kdl::flat_map<std::string, el::ValueType>;

// only names can follow a dot, and the values of entity properties are strings
KeyTypes propertyKeyTypes(const std::vector<std::string>& propertyKeys)
{
  return propertyKeys | std::views::filter(el::isName)
         | std::views::transform(
           [](const auto& key) { return std::pair{key, el::ValueType::String}; })
         | kdl::ranges::to<kdl::flat_map>();
}

/**
 * Returns the keys of a value of the given type that is stored under the given name, and
 * the types of their values. The keys of a lazy map depend on what it represents, so they
 * are looked up by its name.
 */
KeyTypes keyTypes(
  const std::string& name,
  const el::ValueType type,
  const std::vector<std::string>& propertyKeys)
{
  switch (type)
  {
  case el::ValueType::Vec3:
    return KeyTypes{
      {"x", el::ValueType::Number},
      {"y", el::ValueType::Number},
      {"z", el::ValueType::Number},
    };
  case el::ValueType::BBox:
    return KeyTypes{
      {"min", el::ValueType::Vec3},
      {"max", el::ValueType::Vec3},
    };
  case el::ValueType::LazyMap:
    if (name == "entity")
    {
      return entityFieldTypes();
    }
    if (name == "properties")
    {
      return propertyKeyTypes(propertyKeys);
    }
    return KeyTypes{};
  default:
    return KeyTypes{};
  }
}

// the fields and the types of their values
KeyTypes fieldTypes()
{
  return queryFields()
         | std::views::transform(
           kdl::unpack([](const auto& fieldName, const auto& field) {
             return std::pair{fieldName, field.valueType};
           }))
         | kdl::ranges::to<kdl::flat_map>();
}

/**
 * Returns the keys of the value of the given expression and the types of their values.
 * They are known if the expression is a field, a key of a value whose keys are known, or
 * a call of a built-in function, also in parentheses, and unknown otherwise.
 */
KeyTypes keyTypes(
  const el::ExpressionNode& expression, const std::vector<std::string>& propertyKeys)
{
  // the keys of the value that is stored under `key` in a value with `outerKeyTypes`
  const auto keyTypesAt = [&](const KeyTypes& outerKeyTypes, const std::string& key) {
    const auto iKey = outerKeyTypes.find(key);
    return iKey != outerKeyTypes.end() ? keyTypes(key, iKey->second, propertyKeys)
                                       : KeyTypes{};
  };

  return expression.accept(kdl::overload(
    // a field is like a key of the object that the query is evaluated against
    [&](const el::VariableExpression& v) {
      return keyTypesAt(fieldTypes(), v.variableName);
    },
    [&](const el::UnaryExpression& u) {
      return u.operation == el::UnaryOperation::Group ? keyTypes(u.operand, propertyKeys)
                                                      : KeyTypes{};
    },
    [&](const el::DotExpression& d) {
      return keyTypesAt(keyTypes(d.operand, propertyKeys), d.fieldName);
    },
    [&](const el::CallExpression& c) {
      // the result of a call isn't stored under a name
      return c.cachedFunction ? keyTypes("", c.cachedFunction->resultType, propertyKeys)
                              : KeyTypes{};
    },
    [](const auto&) { return KeyTypes{}; }));
}

/**
 * Parses `text` followed by `word` and `closers`, which close the delimiters left open in
 * `text`. If `word` completes a term, this succeeds exactly if `text` followed by `word`
 * is the beginning of a valid expression, since a delimiter is the only construct that is
 * still open after a complete term.
 */
Result<el::ExpressionNode> parseWithWord(
  const std::string_view text,
  const std::string_view word,
  const std::string_view closers)
{
  return el::parseExpression(
    el::ParseMode::Strict, fmt::format("{}{} {}", text, word, closers));
}

// see parseQuery's doc comment for where type names don't need quotes
bool isTypeNamePosition(const std::string_view text, const std::string_view closers)
{
  // a type name is quoted if the query is the same as with a string in its place
  const auto withTypeName =
    parseWithWord(text, "brush", closers) | kdl::transform(quoteTypeNames);
  const auto withString =
    parseWithWord(text, R"("brush")", closers) | kdl::transform(quoteTypeNames);
  return withTypeName.is_success() && withString.is_success()
         && withTypeName.value() == withString.value();
}

// the names of the built-in functions that are usually called with the given notation
auto builtinFunctionNames(const el::FunctionNotation notation)
{
  return el::builtinFunctions()
         | std::views::filter(kdl::unpack([notation](const auto&, const auto& function) {
             return function.notation == notation;
           }))
         | std::views::keys;
}

// see completeQuery's doc comment for which words are offered where; `text` is the text
// before the name at the cursor, and `tokens` are its tokens
std::vector<std::string> completionWords(
  const std::string_view text,
  const std::vector<CompletionToken>& tokens,
  const std::vector<std::string>& propertyKeys)
{
  const auto closers = closingDelimiters(tokens);
  if (!closers)
  {
    // a closing delimiter doesn't match an open one, so the text isn't the beginning of a
    // valid query
    return {};
  }

  if (endsWithDot(tokens))
  {
    // nothing but a name can follow a dot, so no other words are offered, and while any
    // name is valid, which keys are useful depends on the value
    return parseWithWord(text, "x", *closers)
           | kdl::transform([&](const auto& expression) {
               // the parser reads nothing but a dot access from a dot
               const auto operand = dotAccessOperand(expression, tokens.back().location);
               contract_assert(operand != std::nullopt);
               return keyTypes(*operand, propertyKeys).keys();
             })
           | kdl::value_or(std::vector<std::string>{});
  }

  if (isTypeNamePosition(text, *closers))
  {
    // other words would be valid here, but the value of `type` is always an object type
    // name, so nothing else is useful to compare it with
    return fullDomain() | std::views::transform([](const auto type) {
             return kdl::str_to_string(type);
           })
           | kdl::ranges::to<std::vector>();
  }

  auto words = std::vector<std::string>{};

  // unlike a name, which can also follow a dot or be the key of a map, a call can only
  // begin a term
  if (parseWithWord(text, "x()", *closers).is_success())
  {
    words = kdl::views::concat(
              queryFields() | std::views::keys,
              el::keywords(),
              builtinFunctionNames(el::FunctionNotation::Prefix))
            | kdl::ranges::to<std::vector>();
  }

  // `is` stands for any infix function
  if (parseWithWord(text, "is x", *closers).is_success())
  {
    kdl::vec_append(words, builtinFunctionNames(el::FunctionNotation::Infix));
  }

  return words;
}

} // namespace

kdl_reflect_impl(QueryCompletion);

QueryCompletion completeQuery(
  const std::string_view inputText,
  const size_t cursorPosition,
  const std::vector<std::string>& propertyKeys)
{
  contract_pre(cursorPosition <= inputText.size());

  const auto [start, end] = nameRangeAt(inputText, cursorPosition);

  // a name can't begin with a digit
  if (start < end && !el::isNameStartChar(inputText[start]))
  {
    return {start, end, {}};
  }

  const auto textBeforeName = inputText.substr(0, start);
  const auto tokens = tokenizeBeforeName(textBeforeName);
  if (!tokens)
  {
    // a word within a string or a comment is part of it rather than a name, and text
    // that can't be tokenized isn't the beginning of a valid query
    return {start, end, {}};
  }

  const auto prefix = inputText.substr(start, cursorPosition - start);
  const auto isPrefix = [&](const auto& word) {
    return kdl::ci::str_is_prefix(word, prefix);
  };

  auto words = completionWords(textBeforeName, *tokens, propertyKeys)
               | std::views::filter(isPrefix) | kdl::ranges::to<std::vector>();
  std::ranges::sort(words, kdl::ci::string_less_natural{});

  return {start, end, std::move(words), endsWithDot(*tokens)};
}

} // namespace tb::ql
