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

#include "base/Logger.h"
#include "base/SimpleParserStatus.h"
#include "mdl/Brush.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/EntityProperties.h"
#include "mdl/SurfaceAttributes.h"
#include "mdl/UvAttributes.h"
#include "mdl/WorldNode.h"
#include "mdl/WorldReader.h"

#include "kd/result.h"
#include "kd/task_manager.h"

#include "vm/bbox.h"
#include "vm/mat_ext.h"
#include "vm/ray.h"
#include "vm/segment.h"
#include "vm/vec.h"

#include <fmt/format.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <malloc/malloc.h>
#elif defined(__GLIBC__)
#include <malloc.h>
#endif

/*
 * Measures the brush geometry operations on real maps and dumps their results, so that
 * two implementations of the geometry can be compared.
 *
 * Usage: TbMdlLibBenchmark [--repeat N] [--dump FILE] MAP...
 */

namespace tb::mdl
{
namespace
{

using Clock = std::chrono::steady_clock;

const auto WorldBounds = vm::bbox3d{65536.0};

size_t allocatedBytes()
{
#if defined(__APPLE__)
  auto stats = malloc_statistics_t{};
  malloc_zone_statistics(nullptr, &stats);
  return stats.size_in_use;
#elif defined(__GLIBC__)
  return mallinfo2().uordblks;
#else
  return 0;
#endif
}

class Dump
{
  std::FILE* m_file = nullptr;

public:
  explicit Dump(const std::optional<std::string>& path)
    : m_file{path ? std::fopen(path->c_str(), "w") : nullptr}
  {
  }

  ~Dump()
  {
    if (m_file)
    {
      std::fclose(m_file);
    }
  }

  Dump(const Dump&) = delete;
  Dump& operator=(const Dump&) = delete;

  bool enabled() const { return m_file != nullptr; }

  void map(const std::string& path)
  {
    if (m_file)
    {
      fmt::print(m_file, "map {}\n", path);
    }
  }

  void brush(const std::string& op, const size_t index, const Brush& brush)
  {
    if (m_file)
    {
      fmt::print(m_file, "brush {} {} ok\n", op, index);
      writeBrush(brush);
    }
  }

  void brushes(
    const std::string& op, const size_t index, const std::vector<Result<Brush>>& brushes)
  {
    if (m_file)
    {
      fmt::print(m_file, "brushes {} {} {}\n", op, index, brushes.size());
      for (const auto& result : brushes)
      {
        if (result)
        {
          fmt::print(m_file, "fragment ok\n");
          writeBrush(result.value());
        }
        else
        {
          fmt::print(m_file, "fragment error\n");
        }
      }
    }
  }

  void error(const std::string& op, const size_t index)
  {
    if (m_file)
    {
      fmt::print(m_file, "brush {} {} error\n", op, index);
    }
  }

  void value(const std::string& op, const size_t index, const std::string& value)
  {
    if (m_file)
    {
      fmt::print(m_file, "value {} {} {}\n", op, index, value);
    }
  }

private:
  void writeBrush(const Brush& brush)
  {
    auto vertices = brush.vertexPositions();
    std::ranges::sort(vertices);

    fmt::print(m_file, "v");
    for (const auto& v : vertices)
    {
      fmt::print(m_file, " {} {} {}", v.x(), v.y(), v.z());
    }
    fmt::print(m_file, "\n");

    for (const auto& face : brush.faces())
    {
      fmt::print(m_file, "f");
      for (const auto& p : face.points())
      {
        fmt::print(m_file, " {} {} {}", p.x(), p.y(), p.z());
      }
      fmt::print(m_file, " |");
      for (const auto& v : face.vertexPositions())
      {
        fmt::print(m_file, " {} {} {}", v.x(), v.y(), v.z());
      }
      fmt::print(m_file, "\n");
    }
  }
};

struct Measurement
{
  std::string name;
  double milliseconds = std::numeric_limits<double>::max();
  size_t succeeded = 0;
};

class Stopwatch
{
private:
  Clock::duration m_total = Clock::duration::zero();

  struct Stop
  {
    Clock::time_point start;
    Clock::duration& total;

    ~Stop() { total += Clock::now() - start; }
  };

public:
  template <typename F>
  decltype(auto) measure(F&& f)
  {
    const auto start = Clock::now();
    const auto stop = Stop{start, m_total};

    return std::forward<F>(f)();
  }

  double milliseconds() const
  {
    return std::chrono::duration<double, std::milli>(m_total).count();
  }
};

std::optional<Brush> translatedCopy(const Brush& brush)
{
  const auto size = brush.bounds().size();
  const auto offset = vm::vec3d{size.x() / 2.0, size.y() / 3.0, size.z() / 4.0};

  auto result = brush;
  if (result.transform(WorldBounds, vm::translation_matrix(offset), false))
  {
    return result;
  }
  return std::nullopt;
}

vm::segment3d smallestEdge(const Brush& brush)
{
  auto result = std::optional<vm::segment3d>{};
  for (const auto& face : brush.faces())
  {
    const auto positions = face.vertexPositions();
    for (size_t i = 0; i < positions.size(); ++i)
    {
      const auto edge =
        vm::segment3d{positions[i], positions[(i + 1) % positions.size()]};
      if (!result || edge < *result)
      {
        result = edge;
      }
    }
  }
  return *result;
}

BrushFace clipFace(const Brush& brush, const MapFormat mapFormat)
{
  const auto center = brush.bounds().center();
  const auto normal = vm::normalize(vm::vec3d{1, 2, 3});
  const auto u = vm::normalize(vm::cross(normal, vm::vec3d{0, 0, 1}));
  const auto v = vm::cross(normal, u);
  return BrushFace::create(
           center,
           center + 64.0 * u,
           center + 64.0 * v,
           "clip",
           UvAttributes{},
           SurfaceAttributes{},
           mapFormat)
         | kdl::value();
}

std::vector<vm::ray3d> pickRays(const Brush& brush)
{
  const auto center = brush.bounds().center();
  const auto distance = vm::length(brush.bounds().size()) + 16.0;

  auto result = std::vector<vm::ray3d>{};
  for (const auto& direction : {
         vm::vec3d{1, 0, 0},
         vm::vec3d{-1, 0, 0},
         vm::vec3d{0, 1, 0},
         vm::vec3d{0, -1, 0},
         vm::vec3d{0, 0, 1},
         vm::vec3d{0, 0, -1},
         vm::normalize(vm::vec3d{1, 2, 3}),
         vm::normalize(vm::vec3d{-3, 1, -2}),
       })
  {
    result.emplace_back(center - distance * direction, direction);
  }
  return result;
}

std::vector<Measurement> measureMap(
  const std::vector<const Brush*>& brushes, const MapFormat mapFormat, Dump& dump)
{
  auto result = std::vector<Measurement>{};

  const auto measureOp = [&](const std::string& name, const auto& op) {
    auto stopwatch = Stopwatch{};
    auto succeeded = size_t(0);
    for (size_t i = 0; i < brushes.size(); ++i)
    {
      if (op(i, *brushes[i], stopwatch))
      {
        ++succeeded;
      }
    }
    result.push_back(Measurement{name, stopwatch.milliseconds(), succeeded});
  };

  measureOp("create", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    auto faces = brush.faces();
    auto created =
      stopwatch.measure([&]() { return Brush::create(WorldBounds, std::move(faces)); });
    if (created)
    {
      dump.brush("create", i, created.value());
      return true;
    }
    dump.error("create", i);
    return false;
  });

  measureOp("copy", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    auto copy = std::optional<Brush>{};
    stopwatch.measure([&]() { copy.emplace(brush); });
    dump.brush("copy", i, *copy);
    return true;
  });

  measureOp("moveVertex", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    const auto vertices = brush.vertexPositions();
    const auto vertex = *std::ranges::min_element(vertices);
    const auto transform =
      vm::translation_matrix((brush.bounds().center() - vertex) * 0.25);

    auto copy = brush;
    if (stopwatch.measure(
          [&]() { return copy.transformVertices(WorldBounds, {vertex}, transform); }))
    {
      dump.brush("moveVertex", i, copy);
      return true;
    }
    dump.error("moveVertex", i);
    return false;
  });

  measureOp("moveEdge", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    const auto edge = smallestEdge(brush);
    const auto transform =
      vm::translation_matrix((edge.center() - brush.bounds().center()) * 0.25);

    auto copy = brush;
    if (stopwatch.measure(
          [&]() { return copy.transformEdges(WorldBounds, {edge}, transform); }))
    {
      dump.brush("moveEdge", i, copy);
      return true;
    }
    dump.error("moveEdge", i);
    return false;
  });

  measureOp("moveFace", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    const auto& face = brush.face(0);
    const auto polygon = face.polygon();
    const auto transform = vm::translation_matrix(face.normal() * 8.0);

    auto copy = brush;
    if (stopwatch.measure(
          [&]() { return copy.transformFaces(WorldBounds, {polygon}, transform); }))
    {
      dump.brush("moveFace", i, copy);
      return true;
    }
    dump.error("moveFace", i);
    return false;
  });

  measureOp("clip", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    auto face = clipFace(brush, mapFormat);
    auto copy = brush;
    if (stopwatch.measure([&]() { return copy.clip(WorldBounds, std::move(face)); }))
    {
      dump.brush("clip", i, copy);
      return true;
    }
    dump.error("clip", i);
    return false;
  });

  measureOp("subtract", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    if (const auto subtrahend = translatedCopy(brush))
    {
      const auto fragments = stopwatch.measure([&]() {
        return brush.subtract(mapFormat, WorldBounds, "subtract", *subtrahend);
      });
      dump.brushes("subtract", i, fragments);
      return true;
    }
    return false;
  });

  measureOp("intersect", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    if (const auto other = translatedCopy(brush))
    {
      auto copy = brush;
      if (stopwatch.measure([&]() { return copy.intersect(WorldBounds, *other); }))
      {
        dump.brush("intersect", i, copy);
        return true;
      }
      dump.error("intersect", i);
    }
    return false;
  });

  measureOp("queries", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    if (const auto other = translatedCopy(brush))
    {
      const auto [intersects, contains, containsPoint] = stopwatch.measure([&]() {
        return std::tuple{
          brush.intersects(*other),
          other->contains(brush),
          brush.containsPoint(other->bounds().min)};
      });
      dump.value(
        "queries", i, fmt::format("{} {} {}", intersects, contains, containsPoint));
      return true;
    }
    return false;
  });

  measureOp("pick", [&](const size_t i, const Brush& brush, Stopwatch& stopwatch) {
    const auto rays = pickRays(brush);
    const auto distances = stopwatch.measure([&]() {
      auto hits = std::vector<std::optional<double>>{};
      for (const auto& ray : rays)
      {
        auto closest = std::optional<double>{};
        for (const auto& face : brush.faces())
        {
          if (const auto distance = face.intersectWithRay(ray))
          {
            closest = closest ? std::min(*closest, *distance) : *distance;
          }
        }
        hits.push_back(closest);
      }
      return hits;
    });

    if (dump.enabled())
    {
      auto str = std::string{};
      for (const auto& distance : distances)
      {
        str += distance ? fmt::format("{} ", *distance) : "- ";
      }
      dump.value("pick", i, str);
    }
    return true;
  });

  return result;
}

size_t measureGeometryMemory(const std::vector<const Brush*>& brushes)
{
  auto faces = std::vector<std::vector<BrushFace>>{};
  faces.reserve(brushes.size());
  for (const auto* brush : brushes)
  {
    faces.push_back(brush->faces());
  }

  auto created = std::vector<Brush>{};
  created.reserve(brushes.size());

  const auto before = allocatedBytes();
  for (auto& brushFaces : faces)
  {
    if (auto brush = Brush::create(WorldBounds, std::move(brushFaces)))
    {
      created.push_back(std::move(brush).value());
    }
  }
  return allocatedBytes() - before;
}

void collectBrushes(const Node& node, std::vector<const Brush*>& result)
{
  if (const auto* brushNode = dynamic_cast<const BrushNode*>(&node))
  {
    result.push_back(&brushNode->brush());
  }
  for (const auto* child : node.children())
  {
    collectBrushes(*child, result);
  }
}

std::optional<std::string> readFile(const std::string& path)
{
  auto stream = std::ifstream{path, std::ios::binary};
  if (!stream)
  {
    return std::nullopt;
  }
  auto buffer = std::stringstream{};
  buffer << stream.rdbuf();
  return buffer.str();
}

int run(int argc, char** argv)
{
  auto repeat = size_t(1);
  auto dumpPath = std::optional<std::string>{};
  auto mapPaths = std::vector<std::string>{};

  for (int i = 1; i < argc; ++i)
  {
    const auto arg = std::string{argv[i]};
    if (arg == "--repeat" && i + 1 < argc)
    {
      repeat = std::stoul(argv[++i]);
    }
    else if (arg == "--dump" && i + 1 < argc)
    {
      dumpPath = argv[++i];
    }
    else
    {
      mapPaths.push_back(arg);
    }
  }

  if (mapPaths.empty())
  {
    fmt::print(stderr, "Usage: {} [--repeat N] [--dump FILE] MAP...\n", argv[0]);
    return 1;
  }

  auto dump = Dump{dumpPath};
  auto noDump = Dump{std::nullopt};
  auto logger = NullLogger{};
  auto taskManager = kdl::task_manager{};

  const auto formats = std::vector<MapFormat>{
    MapFormat::Valve,
    MapFormat::Standard,
    MapFormat::Quake2_Valve,
    MapFormat::Quake2,
    MapFormat::Quake3_Valve,
    MapFormat::Quake3,
    MapFormat::Quake3_Legacy,
    MapFormat::Hexen2,
    MapFormat::Daikatana,
  };

  auto totals = std::vector<Measurement>{};
  auto totalBrushes = size_t(0);
  auto totalMemory = size_t(0);

  for (const auto& mapPath : mapPaths)
  {
    const auto content = readFile(mapPath);
    if (!content)
    {
      fmt::print(stderr, "{}: cannot read file\n", mapPath);
      continue;
    }

    auto status = SimpleParserStatus{logger};
    const auto loadStart = Clock::now();
    auto worldResult = WorldReader::tryRead(
      *content, formats, WorldBounds, EntityPropertyConfig{}, status, taskManager);
    const auto loadTime =
      std::chrono::duration<double, std::milli>(Clock::now() - loadStart).count();

    if (!worldResult)
    {
      fmt::print(stderr, "{}: cannot parse file\n", mapPath);
      continue;
    }

    const auto& world = *worldResult.value();
    auto brushes = std::vector<const Brush*>{};
    collectBrushes(world, brushes);

    dump.map(mapPath);
    auto measurements = measureMap(brushes, world.mapFormat(), dump);
    for (size_t r = 1; r < repeat; ++r)
    {
      const auto repeated = measureMap(brushes, world.mapFormat(), noDump);
      for (size_t m = 0; m < measurements.size(); ++m)
      {
        measurements[m].milliseconds =
          std::min(measurements[m].milliseconds, repeated[m].milliseconds);
      }
    }

    const auto memory = measureGeometryMemory(brushes);

    fmt::print(
      "{}\n  brushes {}, load {:.1f} ms, geometry memory {} bytes ({:.0f} per brush)\n",
      mapPath,
      brushes.size(),
      loadTime,
      memory,
      brushes.empty() ? 0.0 : double(memory) / double(brushes.size()));
    for (const auto& measurement : measurements)
    {
      fmt::print(
        "  {:<12} {:>10.2f} ms  ({} succeeded)\n",
        measurement.name,
        measurement.milliseconds,
        measurement.succeeded);
    }

    if (totals.empty())
    {
      totals = measurements;
    }
    else
    {
      for (size_t m = 0; m < measurements.size(); ++m)
      {
        totals[m].milliseconds += measurements[m].milliseconds;
        totals[m].succeeded += measurements[m].succeeded;
      }
    }
    totalBrushes += brushes.size();
    totalMemory += memory;
  }

  fmt::print(
    "total\n  brushes {}, geometry memory {} bytes ({:.0f} per brush)\n",
    totalBrushes,
    totalMemory,
    totalBrushes == 0 ? 0.0 : double(totalMemory) / double(totalBrushes));
  for (const auto& measurement : totals)
  {
    fmt::print(
      "  {:<12} {:>10.2f} ms  ({} succeeded)\n",
      measurement.name,
      measurement.milliseconds,
      measurement.succeeded);
  }

  return 0;
}

} // namespace
} // namespace tb::mdl

int main(int argc, char** argv)
{
  return tb::mdl::run(argc, argv);
}
