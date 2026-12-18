#pragma once

#include "notestore.h"
#include <QMainWindow>
#include <QHash>
#include <QTextEdit>

class QGridLayout;
class QLineEdit;
class QScrollArea;
class QStackedWidget;
class QTimer;
class QLabel;
class QFrame;
class QVBoxLayout;

class NotesEditor : public QTextEdit {
    Q_OBJECT
public:
    explicit NotesEditor(QWidget *parent = nullptr);
signals:
    void internalLinkActivated(qint64 id);
    void styleRequested(const QString &style);
    void addCellRequested();
    void linkRequested();
protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
private:
    void showFormatMenu(const QPoint &globalPosition);
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
private slots:
    void searchChanged(const QString &text);
    void createNote();
    void openNote(qint64 id);
    void returnToLibrary();
    void addCell(qint64 afterId = 0);
    void saveCell(qint64 id, NotesEditor *editor);
    void saveNoteMetadata();
    void navigateToBlock(qint64 id);
    void insertInternalLink(NotesEditor *editor);
    void deleteCurrentNote();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void rebuildLibrary(const QString &filter = {});
    void buildNoteCells();
    void appendCell(const NoteBlock &block, int depth = 0, int position = -1);
    void applyStyle(NotesEditor *editor, const QString &style);
    QVector<NoteBlock> descendants(qint64 parentId) const;

    NoteStore store_;
    QVector<NoteBlock> blocks_;
    QStackedWidget *pages_ = nullptr;
    QWidget *libraryPage_ = nullptr;
    QWidget *notePage_ = nullptr;
    QGridLayout *tileGrid_ = nullptr;
    QLineEdit *search_ = nullptr;
    QLineEdit *noteTitle_ = nullptr;
    QLineEdit *noteTags_ = nullptr;
    QVBoxLayout *cellsLayout_ = nullptr;
    QLabel *saveStatus_ = nullptr;
    QScrollArea *cellsScroll_ = nullptr;
    QHash<qint64, NotesEditor *> editors_;
    QHash<qint64, QTimer *> saveTimers_;
    QHash<qint64, QWidget *> cellRows_;
    qint64 currentNoteId_ = 0;
    bool loading_ = false;
};
