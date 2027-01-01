// Pinyin spellings of Chinese names, as Arke's core/src/pinyin.rs (#217) has them: `baogao` or `bg` finds 报告.docx and
// 報告.docx. Each Han character (U+4E00-U+9FFF) is replaced by its reading (full pinyin) or the reading's first letter
// (initials), everything else kept; a character read more than one way gives a few more spellings (银行: yinxing,
// yinhang). At most 8 spellings, none twice: full pinyin then initials for each way of reading the name
// (pinyin.rs:221 `choices`). The readings are read from the resources (data/pinyin*.txt) the first time a name with
// Han characters is spelled
#pragma once

#include <QString>
#include <QStringList>

namespace erabu::pinyin {

inline constexpr int maxSpellings = 8; // pinyin.rs:39 MAX_SPELLINGS

// whether `name` has a character the table covers (pinyin.rs:145); an ASCII name costs one check
bool hasHan(const QString &name);
// the spellings of `name`, none when it has no Han character (pinyin.rs:162 `spellings`)
QStringList spellings(const QString &name);
// the first letter of `c`'s most likely reading, uppercase; a null QChar for anything but a Han character (pinyin.rs:129)
QChar initial(QChar c);

} // namespace erabu::pinyin
