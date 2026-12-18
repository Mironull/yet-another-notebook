#include "blocknote/MainWindow.hpp"
#include "blocknote/SampleNotes.hpp"
namespace {
bool sample(QString path) {
  blocknote::SQLiteNoteRepository db;
  return db.open(path + "/notes.sqlite") && blocknote::addSamples(db) >= 0;
}
}  // namespace
int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("Blocknote");
  app.setOrganizationName("Course Project");
  app.setStyle("Fusion");
  app.setFont(QFont("Helvetica Neue", 14));
  QString path =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  // Сохраняем путь к библиотеке первых версий.
  app.setApplicationName("Yet Another Notebook");
  app.setApplicationDisplayName("Yet Another Notebook");
  QTemporaryDir demo;

  if (app.arguments().contains("--demo")) {
    if (!demo.isValid() || !sample(demo.path())) return 1;
    path = demo.path();
  }
  try {
    blocknote::MainWindow window(path);
    if (app.arguments().contains("--demo"))
      window.setWindowTitle("Yet Another Notebook — демо, данные временные");
    window.show();
    return app.exec();
  } catch (const std::exception&) {
    return 1;
  }
}
