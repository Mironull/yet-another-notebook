#include "blocknote/Icons.hpp"
#include "blocknote/MainWindow.hpp"
namespace blocknote {
void MainWindow::applyTheme(ThemeMode mode) {
  theme = mode;
  bool dark = mode == ThemeMode::Dark ||
              (mode == ThemeMode::System &&
               qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark);
  qApp->setProperty("dark", dark);
  QSettings(path + "/ui.ini", QSettings::IniFormat)
      .setValue("theme", int(mode));
  auto color = [dark](const char* light, const char* night) {
    return QColor(dark ? night : light);
  };
  QPalette p;
  auto surface = color("#ffffff", "#222831");
  auto text = color("#19293d", "#edf3fc");
  for (auto role : {QPalette::Base, QPalette::Button, QPalette::ToolTipBase})
    p.setColor(role, surface);
  for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText,
                    QPalette::ToolTipText}) {
    p.setColor(role, text);
    p.setColor(QPalette::Disabled, role, color("#748191", "#929dab"));
  }
  p.setColor(QPalette::Window, color("#f5f8fc", "#171c23"));
  p.setColor(QPalette::AlternateBase, color("#edf3fa", "#2c3541"));
  p.setColor(QPalette::Mid, color("#cedbe9", "#485464"));
  p.setColor(QPalette::PlaceholderText, color("#617185", "#abb9ca"));
  p.setColor(QPalette::Link, color("#1858ab", "#9cc7ff"));
  p.setColor(QPalette::Highlight, color("#dceaff", "#344e72"));
  p.setColor(QPalette::HighlightedText, text);
  qApp->setPalette(p);
  qApp->setStyleSheet(QString(R"(
 QWidget{font-size:15px}
 QMainWindow,QWidget#base,QDialog,QMessageBox,QScrollArea,QScrollArea>QWidget>QWidget{background:palette(window)}
 QFrame#bar,QFrame#paper,QWidget#sheet,QFrame#card,QPushButton#tile,QFrame#blocknoteStyles,QMenu,QToolTip,QAbstractItemView,QLineEdit{background:palette(base);color:palette(text);border:1px solid palette(mid);border-radius:9px}
 QFrame#paper,QWidget#sheet{border:0}
 QFrame#bar{border:0;border-bottom:1px solid palette(mid);border-radius:0}
 QFrame#card,QPushButton#tile{border-radius:17px}
 QPushButton#tile:hover{border-color:palette(link)}
 QLabel{background:transparent}
 QLabel#heading,QLineEdit#title{font-size:31px;font-weight:700}
 QLabel#strong{font-size:19px;font-weight:600}
 QLabel#muted{color:%1;font-size:14px}
 QLabel#ok{color:%2;font-size:14px}
 QLabel#tag{color:palette(link);background:palette(alternate-base);padding:6px;border-radius:8px;font-size:13px}
 QPushButton,QToolButton{border:0;background:transparent;padding:4px 12px;border-radius:10px;color:palette(text)}
 QPushButton#icon,QToolButton{padding:6px;border-radius:8px}
 QToolButton::menu-indicator,QPushButton::menu-indicator{image:none;width:0}
 QPushButton:hover,QPushButton#soft,QPushButton:checked,QToolButton:hover,QToolButton:checked{background:palette(highlight);color:palette(link)}
 QPushButton#primary{background:#225fb4;color:white;font-weight:600;padding:6px 18px;border-radius:16px}
 QPushButton#primary:hover{background:#194e99}
 QPushButton:disabled{color:%1}
 QLineEdit{padding:10px 15px;border-radius:17px}
 QLineEdit#title,QLineEdit#tags{background:transparent;border:none;padding:3px}
 QLineEdit#tags{color:palette(link)}
 QPushButton#language{padding:4px 30px 4px 10px;border-radius:9px;font-weight:600}
 QPushButton#language:hover,QPushButton#language:pressed{background:palette(highlight)}
 QPushButton#language::menu-indicator{image:url(:/icons/arrow-%3.svg);subcontrol-origin:border;subcontrol-position:center right;right:8px;width:16px;height:16px}
 QMenu#languages{padding:6px;border-radius:12px}
 QMenu#languages::item{padding:9px 20px 9px 16px;border-radius:7px}
 QMenu#languages::item:checked{color:palette(link);font-weight:600}
 QMenu#languages::item:selected{background:palette(highlight)}
 QMenu#languages::indicator{width:17px;height:17px;left:8px}
 QMenu#languages::indicator:checked{image:url(:/icons/check-%3.svg)}
 QMenu#languages::indicator:unchecked{image:none}
 QToolTip{padding:6px}
 QMenu{padding:6px;border-radius:12px}
 QMenu::item{padding:8px 20px 8px 12px;border-radius:7px;font-size:14px}
 QMenu::item:disabled{color:%1}
 QMenu::separator{height:1px;background:palette(mid);margin:5px 9px}
 QMenu::indicator{width:16px;height:16px;left:5px}
 QMenu::indicator:checked{image:url(:/icons/check-%3.svg)}
 QMenu::indicator:unchecked{image:none}
 QTabBar::tab{color:palette(text);padding:8px 14px;background:transparent;border-radius:12px;margin-right:4px}
 QTabBar::tab:selected,QTabBar::tab:hover{background:palette(highlight);color:palette(link)}
 QScrollArea#tagScroll,QScrollArea#tagScroll>QWidget>QWidget{background:palette(base)}
 QMenu::item:selected,QAbstractItemView::item:selected{background:palette(highlight);color:palette(highlighted-text)}
 QFrame#row[code="true"]{background:palette(alternate-base);border-radius:14px}
 QFrame#row[active="true"]{border-left:3px solid palette(link)}
 QScrollBar:vertical{background:transparent;width:9px;margin:0}
 QScrollBar::handle:vertical{background:palette(mid);min-height:32px;border-radius:4px}
 QScrollBar::handle:vertical:hover{background:palette(link)}
 QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0}
 QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}
 )")
                          .arg(color("#54677d", "#b4c4d6").name(),
                               color("#176953", "#7cdbbe").name(),
                               dark ? "night" : "day"));
  for (auto* b : findChildren<QAbstractButton*>()) {
    auto name = b->property("lucide").toString();
    if (!name.isEmpty()) b->setIcon(lucide(name));
  }
  for (auto* a : themeMenu->actions()) {
    a->setChecked(a->data().toInt() == int(mode));
    a->setIcon(lucide(a->property("lucide").toString()));
  }
  if (service.note) refreshTags();
  if (pages->currentWidget() == library) {
    refreshFilters();
    drawCards();
  }
  for (auto* h : findChildren<QSyntaxHighlighter*>()) h->rehighlight();
  for (auto* a : settingsMenu->actions()) {
    auto name = a->property("lucide").toString();
    if (!name.isEmpty()) a->setIcon(lucide(name));
  }
}
}  // namespace blocknote
