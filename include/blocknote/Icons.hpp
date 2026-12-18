#pragma once
#include <QIcon>
class QMenu;
namespace blocknote {
// Убирает системную рамку вокруг скруглённого меню.
void styleMenu(QMenu* menu);
// Цвет локальных SVG зависит от палитры приложения.
QString tagStyle(int color);
QIcon lucide(QString name);
}  // namespace blocknote
