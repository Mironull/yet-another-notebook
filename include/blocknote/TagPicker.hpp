#pragma once
#include <QtWidgets>

#include "blocknote/Note.hpp"
namespace blocknote {
// Общая панель тегов для редактора, фильтров и вкладок.
class TagPicker : public QFrame {
  Q_OBJECT
 public:
  enum class Mode { Editor, Filter, Tab };
  Mode mode() const {
    return mode_;
  }
  explicit TagPicker(QWidget* parent);
  void showFor(QWidget* anchor, const QVector<Tag>& catalog,
               const QSet<Id>& selected, Mode mode);
  void refresh(const QVector<Tag>& catalog, const QSet<Id>& selected);
 signals:
  void picked(qint64 id);
  void createRequested(QString name);

 private:
  Mode mode_;
  QWidget* body_;
  QScrollArea* scroll_;
  QLineEdit* input_;
  QPushButton* create_;
};
}  // namespace blocknote
