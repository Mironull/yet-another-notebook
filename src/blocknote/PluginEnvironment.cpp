#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>

#include "blocknote/MainWindow.hpp"

namespace blocknote {
void PluginManagerView::prepareEnvironment(const PluginInfo& info) {
  const QString title = "Окружение плагина";
  const auto answer = QMessageBox::question(
      this, title,
      QString("Подготовить отдельное окружение Python для «%1»? "
              "Зависимости могут скачиваться из интернета. Продолжайте, "
              "если доверяете автору плагина.")
          .arg(info.name),
      QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
  if (answer != QMessageBox::Yes) return;

  QString python = "/opt/homebrew/bin/python3.12";
  if (!QFileInfo(python).isExecutable())
    python = QStandardPaths::findExecutable("python3.12");
  if (python.isEmpty()) {
    python = QFileDialog::getOpenFileName(
        this, "Выберите исполняемый Python 3.12", "/opt/homebrew/bin");
  }
  if (python.isEmpty()) return;
  if (!QFileInfo(python).isFile() || !QFileInfo(python).isExecutable()) {
    QMessageBox::warning(this, title, "Выбранный файл нельзя запустить.");
    return;
  }

  const QString data = manager.dataDir(info.id);
  const QString venv = QDir(data).filePath("venv");
  const QString marker = QDir(venv).filePath(".ready");
  if (!QDir().mkpath(data) ||
      (QFileInfo::exists(marker) && !QFile::remove(marker))) {
    QMessageBox::warning(this, title,
                         "Не удалось подготовить каталог окружения.");
    refresh();
    return;
  }

  auto* progress =
      new QProgressDialog("Создание окружения Python…", "Отмена", 0, 0, this);
  progress->setWindowTitle(title);
  progress->setWindowModality(Qt::WindowModal);
  progress->setMinimumDuration(0);
  auto* process = new QProcess(progress);
  process->setProcessChannelMode(QProcess::MergedChannels);
  auto environment = QProcessEnvironment::systemEnvironment();
  environment.insert("PIP_DISABLE_PIP_VERSION_CHECK", "1");
  environment.insert("PIP_NO_INPUT", "1");
  environment.insert("PATH", "/opt/homebrew/bin:" + environment.value("PATH"));
  environment.insert("CMAKE_ARGS", "-DGGML_METAL=OFF -DGGML_NATIVE=OFF");
  environment.insert("CMAKE_BUILD_PARALLEL_LEVEL", "6");
  process->setProcessEnvironment(environment);

  const auto finish = [this, progress, process, marker, title](QString error) {
    progress->hide();
    if (progress->wasCanceled() || !error.isEmpty()) QFile::remove(marker);
    refresh();
    if (!progress->wasCanceled() && !error.isEmpty()) {
      QMessageBox message(QMessageBox::Warning, title, error, QMessageBox::Ok,
                          this);
      const auto log = QString::fromLocal8Bit(process->readAllStandardOutput());
      if (!log.isEmpty()) message.setDetailedText(log);
      message.exec();
    }
    progress->deleteLater();
  };
  connect(progress, &QProgressDialog::canceled, process, &QProcess::kill);
  connect(process, &QProcess::errorOccurred, progress,
          [process, finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
              finish(QString("Не удалось запустить Python. %1")
                         .arg(process->errorString()));
            }
          });
  const QString requirements = QDir(info.folder).filePath("requirements.txt");
  connect(
      process, &QProcess::finished, progress,
      [progress, process, finish, marker, requirements, venv](
          int code, QProcess::ExitStatus status) {
        if (progress->wasCanceled()) {
          finish({});
        } else if (status != QProcess::NormalExit || code != 0) {
          finish(QString("Подготовка окружения прервана (код %1).").arg(code));
        } else if (process->arguments().value(1) == "venv" &&
                   QFileInfo::exists(requirements)) {
          progress->setLabelText("Установка зависимостей…");
          process->readAllStandardOutput();
          process->start(QDir(venv).filePath("bin/python"),
                         {"-m", "pip", "install", "-r", requirements});
        } else {
          QSaveFile ready(marker);
          if (ready.open(QIODevice::WriteOnly) && ready.commit())
            finish({});
          else
            finish("Не удалось сохранить отметку готовности окружения.");
        }
      });
  progress->show();
  process->start(python, {"-m", "venv", venv});
}
}  // namespace blocknote
