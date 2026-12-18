#pragma once
#include "blocknote/Repository.hpp"
namespace blocknote {
// Возвращает число новых конспектов или -1 при ошибке записи.
int addSamples(SQLiteNoteRepository& db);
}  // namespace blocknote
