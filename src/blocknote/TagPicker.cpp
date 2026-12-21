#include "blocknote/TagPicker.hpp"

#include "blocknote/Icons.hpp"

namespace blocknote {
namespace {
const int kShadowMargin = 12;
const int kPanelMargin = 12;
const int kGap = 6;
const int kFooterHeight = 38;
const int kMaxListHeight = 222;

void fitToScreen(QWidget* popup, const QRect& available, QPoint position) {
  popup->move(
      qBound(available.left(), position.x(),
             qMax(available.left(), available.right() + 1 - popup->width())),
      qBound(available.top(), position.y(),
             qMax(available.top(), available.bottom() + 1 - popup->height())));
}
}  // namespace

TagPicker::TagPicker(QWidget* parent)
    : QFrame(parent,
             Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
      mode_(Mode::Editor) {
  setAttribute(Qt::WA_TranslucentBackground);
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(kShadowMargin, kShadowMargin, kShadowMargin,
                            kShadowMargin);

  auto* panel = new QFrame(this);
  panel->setObjectName("tagPickerPanel");
  panel->setStyleSheet(
      "QFrame#tagPickerPanel{background:palette(base);"
      "border:1px solid palette(mid);border-radius:14px;}");
  auto* shadow = new QGraphicsDropShadowEffect(panel);
  shadow->setBlurRadius(16);
  shadow->setOffset(0, 3);
  shadow->setColor(QColor(0, 0, 0, 90));
  panel->setGraphicsEffect(shadow);
  outer->addWidget(panel);

  auto* layout = new QVBoxLayout(panel);
  layout->setContentsMargins(kPanelMargin, kPanelMargin, kPanelMargin,
                             kPanelMargin);
  layout->setSpacing(kGap);
  scroll_ = new QScrollArea(panel);
  scroll_->setObjectName("tagScroll");
  scroll_->setStyleSheet(
      "QScrollArea,QScrollArea>QWidget>QWidget{background:palette(base);border:"
      "0}");
  scroll_->setFrameShape(QFrame::NoFrame);
  scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll_->setWidgetResizable(true);
  body_ = new QWidget;
  auto* rows = new QVBoxLayout(body_);
  rows->setContentsMargins(0, 0, 0, 0);
  rows->setSpacing(kGap);
  rows->setAlignment(Qt::AlignTop);
  scroll_->setWidget(body_);
  layout->addWidget(scroll_);

  create_ =
      new QPushButton(lucide("plus"), QStringLiteral("Создать тег"), panel);
  create_->setObjectName("createTag");
  create_->setFixedHeight(kFooterHeight);
  layout->addWidget(create_);
  input_ = new QLineEdit(panel);
  input_->setObjectName("tagName");
  input_->setPlaceholderText(QStringLiteral("Название тега"));
  input_->setFixedHeight(kFooterHeight);
  input_->hide();
  layout->addWidget(input_);

  auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
  escape->setContext(Qt::WidgetWithChildrenShortcut);
  connect(escape, &QShortcut::activated, this, &QWidget::close);
  connect(create_, &QPushButton::clicked, this, [this] {
    create_->hide();
    input_->show();
    input_->setFocus();
  });
  auto submit = [this](const QString& text) {
    const auto name = text.trimmed();
    if (name.isEmpty()) return;
    input_->clear();
    input_->hide();
    create_->show();
    create_->setFocus();
    emit createRequested(name);
  };
  connect(input_, &QLineEdit::returnPressed, this,
          [this, submit] { submit(input_->text()); });
  connect(input_, &QLineEdit::textEdited, this,
          [this, submit](const QString& text) {
            const auto comma = text.indexOf(',');
            if (comma < 0) return;
            const auto name = text.left(comma);
            if (name.trimmed().isEmpty()) {
              input_->setText(text.mid(comma + 1));
              return;
            }
            submit(name);
          });
}

void TagPicker::showFor(QWidget* anchor, const QVector<Tag>& catalog,
                        const QSet<Id>& selected, Mode mode) {
  mode_ = mode;
  create_->setIcon(lucide("plus"));
  input_->clear();
  input_->hide();
  create_->show();

  const auto available = anchor->screen()->availableGeometry();
  setFixedWidth(qMin(360, available.width()));
  setMaximumHeight(available.height());
  refresh(catalog, selected);
  scroll_->verticalScrollBar()->setValue(0);

  adjustSize();
  auto position = anchor->mapToGlobal(QPoint(0, anchor->height()));
  position.rx() -= kShadowMargin;
  position.ry() -= kShadowMargin;
  if (position.y() + height() > available.bottom() + 1) {
    position.setY(anchor->mapToGlobal(QPoint()).y() - height() + kShadowMargin);
  }
  fitToScreen(this, available, position);
  show();
  create_->setFocus(Qt::PopupFocusReason);
}

void TagPicker::refresh(const QVector<Tag>& catalog, const QSet<Id>& selected) {
  auto* rows = static_cast<QVBoxLayout*>(body_->layout());
  auto* scrollbar = scroll_->verticalScrollBar();
  const int scrollPosition = scrollbar->value();
  while (auto* item = rows->takeAt(0)) {
    item->widget()->hide();
    item->widget()->setParent(nullptr);
    item->widget()->deleteLater();
    delete item;
  }

  // Оставляем в строке место для полосы прокрутки даже без неё.
  const int rowWidth =
      qMax(1, width() - 2 * (kShadowMargin + kPanelMargin) -
                  style()->pixelMetric(QStyle::PM_ScrollBarExtent));
  QHBoxLayout* row = nullptr;
  int used = 0;
  for (const auto& tag : catalog) {
    auto* badge = new QPushButton(body_);
    badge->setProperty("tagId", tag.id);
    badge->setStyleSheet(
        QString("QPushButton{%1;border:1px solid transparent;}"
                "QPushButton:focus{border-color:palette(link);}")
            .arg(tagStyle(tag.color)));
    const QString label =
        selected.contains(tag.id) ? QStringLiteral("✓ ") + tag.name : tag.name;
    badge->ensurePolished();
    badge->setText(QString(label).replace("&", "&&"));
    const int padding = badge->sizeHint().width() -
                        badge->fontMetrics().horizontalAdvance(label);
    const auto elided = badge->fontMetrics().elidedText(
        label, Qt::ElideRight, qMax(1, rowWidth - padding));
    badge->setText(QString(elided).replace("&", "&&"));
    badge->setAccessibleName(label);
    badge->setToolTip(tag.name);
    const int badgeWidth = qMin(rowWidth, badge->sizeHint().width());
    badge->setFixedWidth(badgeWidth);
    if (!row || used + kGap + badgeWidth > rowWidth) {
      auto* line = new QWidget(body_);
      row = new QHBoxLayout(line);
      row->setContentsMargins(0, 0, 0, 0);
      row->setSpacing(kGap);
      row->setAlignment(Qt::AlignLeft);
      rows->addWidget(line);
      line->show();
      used = 0;
    }
    row->addWidget(badge);
    badge->show();
    used += (used > 0 ? kGap : 0) + badgeWidth;
    connect(badge, &QPushButton::clicked, this,
            [this, id = tag.id] { emit picked(id); });
  }

  rows->activate();
  const int contentHeight = rows->sizeHint().height();
  const int heightLimit =
      qBound(0,
             maximumHeight() - 2 * (kShadowMargin + kPanelMargin) - kGap -
                 kFooterHeight,
             kMaxListHeight);
  scroll_->setFixedHeight(qMin(contentHeight, heightLimit));
  scroll_->setVisible(!catalog.isEmpty());
  body_->setMinimumHeight(contentHeight);
  if (isVisible()) {
    adjustSize();
    fitToScreen(this, screen()->availableGeometry(), pos());
  }
  scrollbar->setValue(scrollPosition);
}
}  // namespace blocknote
