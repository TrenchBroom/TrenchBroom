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

#include <QByteArray>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QString>
#include <QSvgRenderer>
#include <QTextStream>

#include <algorithm>
#include <array>

namespace tb
{
namespace
{

QImage renderImage(QSvgRenderer& renderer, const int size)
{
  auto image = QImage{size, size, QImage::Format_ARGB32_Premultiplied};
  image.fill(Qt::transparent);

  {
    auto painter = QPainter{&image};
    renderer.render(&painter);
  }

  return image;
}

/**
 * Writes the images that iconutil expects for creating an icns file.
 */
bool writeIconset(QSvgRenderer& renderer, const QString& path)
{
  constexpr auto Sizes = std::array{16, 32, 128, 256, 512};

  const auto dir = QDir{path};
  return dir.mkpath(".") && std::ranges::all_of(Sizes, [&](const auto size) {
           const auto baseName = QString{"icon_%1x%1"}.arg(size);
           return renderImage(renderer, size).save(dir.filePath(baseName + ".png"))
                  && renderImage(renderer, 2 * size)
                       .save(dir.filePath(baseName + "@2x.png"));
         });
}

/**
 * Returns the image in the format used by ico files: a bitmap without a file header,
 * followed by a transparency mask.
 */
QByteArray createIcoImage(const QImage& image)
{
  constexpr auto HeaderSize = quint32(40);

  const auto width = image.width();
  const auto height = image.height();

  auto result = QByteArray{};
  auto stream = QDataStream{&result, QIODevice::WriteOnly};
  stream.setByteOrder(QDataStream::LittleEndian);

  // The height includes the mask
  stream << HeaderSize << qint32(width) << qint32(2 * height);
  // Color planes, bits per pixel
  stream << quint16(1) << quint16(32);
  // Compression, image size, horizontal and vertical resolution, palette size, number of
  // important colors
  stream << quint32(0) << quint32(0) << qint32(0) << qint32(0) << quint32(0)
         << quint32(0);

  // Rows are stored from bottom to top
  for (int y = height - 1; y >= 0; --y)
  {
    for (int x = 0; x < width; ++x)
    {
      stream << quint32(image.pixel(x, y));
    }
  }

  // The mask has one bit per pixel, and its rows are aligned to 32 bits. It can remain
  // empty because the image has an alpha channel.
  const auto maskRowSize = (width + 31) / 32 * 4;
  result.append(maskRowSize * height, '\0');

  return result;
}

bool writeIco(QSvgRenderer& renderer, const QString& path)
{
  // Includes the sizes that Windows uses for small and large icons if the display is
  // scaled to 125% or 150%
  constexpr auto Sizes = std::array{16, 20, 24, 32, 40, 48, 64, 128, 256};
  constexpr auto HeaderSize = 6;
  constexpr auto EntrySize = 16;

  auto header = QByteArray{};
  auto stream = QDataStream{&header, QIODevice::WriteOnly};
  stream.setByteOrder(QDataStream::LittleEndian);

  // Reserved, type (1 = icon), number of images
  stream << quint16(0) << quint16(1) << quint16(Sizes.size());

  auto images = QByteArray{};
  for (const auto size : Sizes)
  {
    const auto image = createIcoImage(renderImage(renderer, size));
    const auto offset = HeaderSize + EntrySize * qsizetype(Sizes.size()) + images.size();

    // Width and height, where 0 means 256
    stream << quint8(size % 256) << quint8(size % 256);
    // Palette size, reserved, color planes, bits per pixel
    stream << quint8(0) << quint8(0) << quint16(1) << quint16(32);
    stream << quint32(image.size()) << quint32(offset);

    images.append(image);
  }

  auto file = QFile{path};
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
         && file.write(header) == header.size() && file.write(images) == images.size()
         && file.flush();
}

} // namespace
} // namespace tb

int main(int argc, char* argv[])
{
  using namespace tb;

  const auto app = QCoreApplication{argc, argv};
  auto err = QTextStream{stderr};

  const auto arguments = app.arguments();
  if (arguments.size() != 3)
  {
    err << "Usage: GenerateIcon <input.svg> <output.ico|output.iconset>" << Qt::endl;
    return 1;
  }

  const auto& inputPath = arguments[1];
  const auto& outputPath = arguments[2];

  auto renderer = QSvgRenderer{inputPath};
  if (!renderer.isValid())
  {
    err << "Failed to load " << inputPath << Qt::endl;
    return 1;
  }

  const auto success = outputPath.endsWith(".iconset")
                         ? writeIconset(renderer, outputPath)
                         : writeIco(renderer, outputPath);
  if (!success)
  {
    err << "Failed to write " << outputPath << Qt::endl;
    return 1;
  }

  return 0;
}
