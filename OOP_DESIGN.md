> Ранний вариант модели до добавления плагинов. Актуальный проект приведён в [SDD](SDD.md) и на [новой схеме](design/plugin-architecture.svg).

# ООП-дизайн Blocknote

Этот документ описывает целевую архитектуру курсовой. Она богаче текущей компактной реализации: диаграмма не утверждает, что все эти классы уже есть в коде. Файл приложения сейчас содержит `MainWindow`, `NotesEditor`, `NoteStore` и `NoteBlock`; дальнейший рефакторинг можно выполнять небольшими шагами.

## Границы ответственности

| Область | Основные типы | Ответственность |
|---|---|---|
| Представление | `MainWindow`, `NoteLibraryView`, `NoteCanvasView`, `BlockEditorWidget`, `FloatingStyleMenu` | Рисует библиотеку и заметку, передаёт действия контроллеру |
| Прикладная логика | `NoteController`, `NoteService`, `SearchService`, `AutosaveCoordinator`, `CommandHistory` | Выполняет сценарии, координирует операции и сохраняет изменения |
| Домен | `Note`, `Block`, `CompositeBlock`, конкретные блоки, `BlockFactory`, `BlockVisitor` | Модель предметной области и операции над ней |
| Инфраструктура | `INoteRepository`, `SQLiteNoteRepository`, `IKeywordIndex`, `SQLiteFtsIndex` | Хранение заметок и полнотекстовый индекс |
| Будущее расширение | `SemanticSearchStrategy`, `HybridSearchStrategy`, `IEmbeddingProvider`, `ExternalAIEmbeddingAdapter`, `IVectorIndex` | Семантический/гибридный поиск; серый пунктир на схемах |

## Паттерны и почему они подходят

### Composite — вложенная блочная модель

`Block` — общий абстрактный тип. `CompositeBlock` хранит дочерние `Block`; листовые типы вроде `ParagraphBlock`, `HeadingBlock`, `CodeBlock` и `InternalLinkBlock` не содержат детей. `Note` выступает корнем агрегата.

Клиентские операции могут обходить дерево единообразно, а вложенность не требует отдельной логики для каждого уровня. Важно оставить порядок и `parentId` ответственностью доменной модели, чтобы UI не менял дерево напрямую.

### Repository — граница между доменом и SQLite

`INoteRepository` задаёт операции загрузки и сохранения агрегата. `SQLiteNoteRepository` реализует их поверх SQLite. `NoteService` зависит от интерфейса, а не от Qt SQL.

Это позволяет менять формат хранения, тестировать правила приложения с подменой репозитория и не пропускать SQL в виджеты. Репозиторий сохраняет `Note` целиком или в рамках транзакции, чтобы вложенные блоки не расходились.

### Strategy — заменяемый алгоритм поиска

`SearchService` принимает `ISearchStrategy`. `KeywordSearchStrategy` работает по FTS5 и тегам. Позже можно добавить `SemanticSearchStrategy` и `HybridSearchStrategy`, не меняя интерфейс виджета и контроллера.

В MVP должен быть подключён только лексический алгоритм. Переключатель семантики и вызовы AI в приложение сейчас не входят.

### Command + Qt Undo Framework — операции редактора

`IEditorCommand` описывает `execute()` и `undo()`. `InsertBlockCommand`, `DeleteBlockCommand`, `MoveBlockCommand` и `ChangeBlockStyleCommand` инкапсулируют действие вместе с данными, нужными для отката. `CommandHistory` хранит историю через `QUndoStack`.

Паттерн уместен для редактора: пользователь ожидает отмену форматирования, перемещения и удаления. Для обычного набора текста остаётся встроенная undo-история `QTextDocument`; не нужно превращать каждый символ в отдельную доменную команду.

### Observer — автосохранение без связи редактора с БД

`BlockEditorWidget` публикует сигнал `contentChanged(blockId)`. `AutosaveCoordinator` получает уведомление, перезапускает таймер debounce и просит `NoteService` сохранить изменённый блок. Qt signals/slots уже дают механизм наблюдателя, поэтому собственную шину событий вводить не нужно.

### Visitor — Markdown-экспорт и извлечение поискового текста

`BlockVisitor` задаёт обработчики типов блоков. `MarkdownExporter` сериализует доменное дерево в Markdown, а `SearchTextExtractor` получает нормализованный текст для индекса. Новый формат операции добавляется отдельным посетителем без разрастания `if/switch` по типам блоков.

### Factory — создание полиморфных блоков при импорте

`BlockFactory` преобразует `BlockKind`/запись хранилища в конкретный класс блока. Это полезно при чтении старых данных, импорте Markdown и миграции схемы. Для обычной кнопки «добавить абзац» отдельная фабрика не обязательна; её ценность появляется при восстановлении типов из сохранённых данных.

### Adapter — подключение провайдера эмбеддингов в будущем

`IEmbeddingProvider` изолирует приложение от конкретного API. `ExternalAIEmbeddingAdapter` преобразует доменный запрос к формату внешнего сервиса; локальная модель может реализовать тот же интерфейс. Этот адаптер не реализуется в текущем MVP и показан пунктиром.

## Основные сценарии взаимодействия

1. **Редактирование:** `BlockEditorWidget` → сигнал `contentChanged` → `AutosaveCoordinator` → `NoteService` → `INoteRepository` → SQLite.
2. **Вставка блока:** `FloatingStyleMenu` → `NoteController` → `CommandHistory.push(InsertBlockCommand)` → `NoteService` → `Note`/`CompositeBlock` → репозиторий.
3. **Поиск:** `NoteLibraryView` → `NoteController` → `SearchService` → `KeywordSearchStrategy` → `IKeywordIndex` и `INoteRepository` → список `SearchResult`.
4. **Экспорт:** `NoteService` загружает `Note`, затем `MarkdownExporter` посещает каждый тип `Block` и формирует документ.
5. **Семантика позже:** `SearchService` → `SemanticSearchStrategy` → `IEmbeddingProvider` + `IVectorIndex`. Внешний API — отдельный адаптер; передачу текста заметок необходимо включать только отдельным явным выбором.

## Порядок перехода от текущего кода

1. Вынести `NoteStore` за интерфейс `INoteRepository`, оставить SQLite реализацией.
2. Разделить `MainWindow` на библиотеку, холст заметки и редактор блока; перенести сценарии в `NoteController`/`NoteService`.
3. Ввести полиморфные `Block` и `CompositeBlock`, мигрировать текущие строки `blocks` в доменную модель.
4. Добавить командную историю для структурных операций и стилей.
5. Добавить visitor-операции для экспорта и поисковой индексации.
6. Подключить `KeywordSearchStrategy`; AI-адаптеры оставить последующим необязательным этапом.

## Диаграммы

### Диаграмма классов

![Целевая ООП-модель классов Blocknote](design/class-diagram.png)

### Архитектура и потоки взаимодействия

![Целевая многослойная архитектура Blocknote](design/architecture-diagram.png)

Векторные исходники схем: [`class-diagram.svg`](design/class-diagram.svg), [`architecture-diagram.svg`](design/architecture-diagram.svg). Редактируемые Mermaid-описания: [`class-diagram.mmd`](design/class-diagram.mmd), [`architecture-diagram.mmd`](design/architecture-diagram.mmd).
