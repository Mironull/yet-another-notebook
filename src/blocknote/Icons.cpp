#include "blocknote/Icons.hpp"

#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QPainter>
#include <QSvgRenderer>
namespace blocknote {
void styleMenu(QMenu* menu) {
  menu->setWindowFlag(Qt::FramelessWindowHint);
  menu->setAttribute(Qt::WA_TranslucentBackground);
  menu->setAttribute(Qt::WA_StyledBackground);
}
QIcon lucide(QString name) {
  QFile file(":/icons/" + name + ".svg");
  if (!file.open(QIODevice::ReadOnly)) return {};
  auto svg = file.readAll();
  svg.replace("currentColor",
              qApp->property("dark").toBool() ? "#d6e4f8" : "#294867");
  QSvgRenderer renderer(svg);
  QPixmap image(48, 48);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  renderer.render(&painter);
  painter.end();
  return QIcon(image);
}
}  // namespace blocknote
