#pragma once
#include <QtWidgets>

#include "blocknote/NotesEditor.hpp"
#include "blocknote/PluginManager.hpp"
#include "blocknote/Services.hpp"
namespace blocknote {
// Сходство лучшего фрагмента с запросом в процентах.
QString similarityPercent(float value);
class PluginManagerView : public QWidget {
  PluginManager& manager;
  QString folder;
  QVBoxLayout* rows;
  QLabel* count;

 public:
  PluginManagerView(PluginManager&, QString, QWidget*);
  void refresh();
  void render();
  void setEnabledForPlugin(QString, bool);
};
struct NoteController {
  NoteService& service;
  AutosaveCoordinator& autosave;
  PluginManager& plugins;
  QUndoStack history;
  NoteController(NoteService& s, AutosaveCoordinator& a, PluginManager& p)
      : service(s), autosave(a), plugins(p) {}
  bool open(Id id);
  void apply(QUndoCommand*);
  ActionResult runAction(QString key, Id id);
};
class MainWindow : public QMainWindow {
  enum class ThemeMode { System, Light, Dark };
  ThemeMode theme = ThemeMode::System;
  void applyTheme(ThemeMode mode);
  QMenu* themeMenu;
  QHash<Id, QLabel*> counts;
  void refreshLineCount(Id id);
  QString path;
  SQLiteNoteRepository repo;
  NoteService service{repo, nullptr};
  KeywordSearch keyword{repo};
  SearchService search{keyword};
  AutosaveCoordinator autosave{service};
  PluginManager plugins;
  NoteController controller{service, autosave, plugins};
  QStackedWidget* pages;
  QWidget *library, *canvas, *toolbarHost;
  PluginManagerView* manager;
  QPushButton* semantic;
  QTimer debounce;
  QFutureWatcher<RankResult> ranking;
  QVector<Hit> passages;
  QString searchMessage;
  quint64 revision = 0, runningRevision = 0;
  void startRanking();
  void finishRanking();
  void cancelRanking(bool wait);
  void updateProvider();
  QLineEdit *query, *title, *tags;
  QLabel *status, *total;
  QGridLayout* grid;
  QVBoxLayout *cells, *outline;
  QScrollArea *scroll, *cards;
  QHash<Id, NotesEditor*> editors;
  QVector<Hit> hits;
  Id filter = 0;
  QTabBar* tabs;
  QVector<Tag> catalog;
  QHBoxLayout* chips;
  QWidget* tagRow;
  void setupTags();
  void refreshTags();
  void commitTags();
  void editTag(Tag tag, QWidget* anchor);
  void refreshTabs();
  void saveTabs();
  void setupTabs(QHBoxLayout* layout);
  void cardTags(QHBoxLayout* layout, QString names);
  int columns = 0;
  bool listMode = false;
  bool pinnedToolbar = false;
  QPointer<NotesEditor> toolbarEditor;
  void positionToolbar();
  QMenu* settingsMenu;
  QLineEdit* findText;
  QWidget* findBar;
  QLabel* found;
  int matchIndex = -1;
  QVector<Id> order;
  QHash<Id, QWidget*> rows;

  void showSettings();
  void configureFonts();
  void setEditorFont(NotesEditor* editor);
  void showTrash();
  void showBacklinks();
  void exportCurrent();
  void findInNote(int step);
  void slash(Id id);
  void enableMove(QWidget* row, QBoxLayout* layout, Id id);
  bool eventFilter(QObject*, QEvent*) override;
  QPoint dragStart;
  bool flush();
  void changed();
  void renderLibrary();
  void drawCards();
  void buildCells(Id focus = 0);
  void append(CompositeBlock&, int);
  void add(Id, int, Kind);
  void menu(Id, QWidget*);
  void link(NotesEditor*);
  void jump(Id);
  void error(QString message);
  void closeEvent(QCloseEvent*) override;
  void resizeEvent(QResizeEvent*) override;

 public:
  explicit MainWindow(QString directory);
  ~MainWindow() override;
  void showLibrary();
  void showNote(Id id, Id focus = 0);
  void showPlugins();
};
}  // namespace blocknote
