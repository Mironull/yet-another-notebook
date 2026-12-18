#pragma once
#include <QTextEdit>

#include "blocknote/Note.hpp"
namespace blocknote {
class NotesEditor : public QTextEdit {
  Q_OBJECT
 public:
  explicit NotesEditor(const Block&, QWidget* parent = nullptr,
                       QString folder = {});
  void insertLink(Id target, QString label);
  void setToolbarHost(QWidget* host) {
    toolbarHost_ = host;
  }
  void setLanguage(QString language);
  void highlightMatches(QString query);
  void toggleChecklist();
  void insertAttachment(const QMimeData* data = nullptr);
  QString contentMarkdown() const;
 signals:
  void slashRequested();

  void edited(qint64 id, QString content);
  void follow(qint64 id);
  void linkRequested();
  void insertBelow();
  void activated();
  void toolbarRequested(bool visible);

 protected:
  void paintEvent(QPaintEvent*) override;
  void insertFromMimeData(const QMimeData*) override;
  bool canInsertFromMimeData(const QMimeData*) const override;
  void mouseReleaseEvent(QMouseEvent*) override;
  void keyPressEvent(QKeyEvent*) override;
  void contextMenuEvent(QContextMenuEvent*) override;
  void focusInEvent(QFocusEvent*) override;

 private:
  QWidget* toolbarHost_ = nullptr;
  QString attachmentFolder_;
  void setupAttachments(QString markdown);
  bool clickAttachment(QPoint point);
  Id id_;
  bool code_;
  void showStyles();
  void format(QString style);
  void fit();
};
}  // namespace blocknote
