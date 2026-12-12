#ifndef MEMBERCOMPLETION_H
#define MEMBERCOMPLETION_H

#include "IndexBuilder.h"

#include <QStringList>

// Struct member completion: resolve the type from a variable declaration, then read the
// type definition body to extract member names. Uses only the project index and source
// text, no libclang parsing.
namespace MemberCompletion {

QStringList candidates(const QVector<KeywordRecord> &keywords, const QString &projectRoot,
                       const QString &objectName, const QString &prefix, int limit);

// Locate where an object member is defined: file is relative to projectRoot, line is
// 1-based. Used by "go to definition" to resolve a member declaration from the struct
// definition when the index has not covered fields yet.
bool locate(const QVector<KeywordRecord> &keywords, const QString &projectRoot,
            const QString &objectName, const QString &member, QString *file, int *line);

// Rvalue suggestions: after `obj.member = ` (objectName may be empty, as in the
// `.member = ` initializer form), collect constants (macro/enum constants) from the
// project sources that were assigned to this member or to other members of the same object.
QStringList valueCandidates(const QVector<KeywordRecord> &keywords, const QString &projectRoot,
                            const QStringList &files, const QString &objectName,
                            const QString &member, const QString &prefix, int limit);

} // namespace MemberCompletion

#endif // MEMBERCOMPLETION_H
