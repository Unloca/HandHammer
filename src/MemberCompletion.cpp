#include "MemberCompletion.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace {

QString readLine(const QString &path, int lineNumber)
{
    if (lineNumber <= 0)
        return QString();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    int line = 1;
    while (!file.atEnd()) {
        const QByteArray data = file.readLine();
        if (line == lineNumber)
            return QString::fromUtf8(data).trimmed();
        if (line > lineNumber)
            break;
        ++line;
    }
    return QString();
}

QString readTextFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(file.readAll());
}

// Strip comments but keep newlines, so line numbers do not shift
QString stripComments(const QString &text)
{
    QString result;
    result.reserve(text.size());
    bool inLineComment = false;
    bool inBlockComment = false;
    bool inString = false;
    bool escaped = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
        if (inLineComment) {
            if (ch == QLatin1Char('\n')) {
                inLineComment = false;
                result.append(ch);
            } else {
                result.append(QLatin1Char(' '));
            }
            continue;
        }
        if (inBlockComment) {
            if (ch == QLatin1Char('*') && next == QLatin1Char('/')) {
                inBlockComment = false;
                result.append(QStringLiteral("  "));
                ++i;
            } else {
                result.append(ch == QLatin1Char('\n') ? ch : QLatin1Char(' '));
            }
            continue;
        }
        if (inString) {
            if (escaped)
                escaped = false;
            else if (ch == QLatin1Char('\\'))
                escaped = true;
            else if (ch == QLatin1Char('"'))
                inString = false;
            result.append(ch);
            continue;
        }
        if (ch == QLatin1Char('/') && next == QLatin1Char('/')) {
            inLineComment = true;
            result.append(QStringLiteral("  "));
            ++i;
            continue;
        }
        if (ch == QLatin1Char('/') && next == QLatin1Char('*')) {
            inBlockComment = true;
            result.append(QStringLiteral("  "));
            ++i;
            continue;
        }
        if (ch == QLatin1Char('"'))
            inString = true;
        result.append(ch);
    }
    return result;
}

// Names are sorted case-insensitively, matching IndexBuilder
QVector<KeywordRecord> recordsNamed(const QVector<KeywordRecord> &keywords, const QString &name)
{
    QVector<KeywordRecord> result;
    if (keywords.isEmpty() || name.isEmpty())
        return result;

    auto it = std::lower_bound(
        keywords.cbegin(), keywords.cend(), name,
        [](const KeywordRecord &record, const QString &value) {
            return QString::compare(record.name, value, Qt::CaseInsensitive) < 0;
        });
    for (; it != keywords.cend(); ++it) {
        if (QString::compare(it->name, name, Qt::CaseInsensitive) != 0)
            break;
        // C identifiers are case-sensitive; accept exact matches only
        if (it->name == name)
            result.append(*it);
    }
    return result;
}

// Extract the type name from a variable declaration line,
// e.g. "extern strSysParam g_sys_param;" -> strSysParam
QString typeOfDeclaration(const QString &line, const QString &objectName)
{
    const QString code = stripComments(line);
    const QRegularExpression nameRe(
        QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(objectName)));
    const QRegularExpressionMatch match = nameRe.match(code);
    if (!match.hasMatch())
        return QString();

    QString before = code.left(match.capturedStart(0));
    before.replace(QRegularExpression(QStringLiteral("[*&\\[\\]()]")), QStringLiteral(" "));

    static const QSet<QString> ignored = {
        QStringLiteral("extern"), QStringLiteral("static"), QStringLiteral("const"),
        QStringLiteral("volatile"), QStringLiteral("register"), QStringLiteral("auto"),
        QStringLiteral("inline"), QStringLiteral("typedef"), QStringLiteral("struct"),
        QStringLiteral("union"), QStringLiteral("enum"), QStringLiteral("class"),
        QStringLiteral("__IO"), QStringLiteral("__I"), QStringLiteral("__O"),
    };

    QString typeName;
    const QStringList tokens = before.split(QRegularExpression(QStringLiteral("\\s+")),
                                            Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        if (!ignored.contains(token))
            typeName = token;
    }
    return typeName;
}

int offsetOfLine(const QString &content, int lineNumber)
{
    if (lineNumber <= 1)
        return 0;
    int line = 1;
    for (int i = 0; i < content.size(); ++i) {
        if (content.at(i) == QLatin1Char('\n')) {
            ++line;
            if (line == lineNumber)
                return i + 1;
        }
    }
    return -1;
}

QString memberNameOf(QString declaration)
{
    declaration = declaration.trimmed();
    if (declaration.isEmpty() || declaration.startsWith(QLatin1Char('#')))
        return QString();

    // Drop bit fields: only handle colons outside parentheses
    int parenDepth = 0;
    for (int i = 0; i < declaration.size(); ++i) {
        const QChar ch = declaration.at(i);
        if (ch == QLatin1Char('('))
            ++parenDepth;
        else if (ch == QLatin1Char(')'))
            --parenDepth;
        else if (ch == QLatin1Char(':') && parenDepth == 0) {
            declaration = declaration.left(i);
            break;
        }
    }

    static const QRegularExpression funcPtr(
        QStringLiteral("\\(\\s*\\*\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*\\)"));
    const QRegularExpressionMatch fp = funcPtr.match(declaration);
    if (fp.hasMatch())
        return fp.captured(1);

    declaration.remove(QRegularExpression(QStringLiteral("\\[[^\\]]*\\]")));
    static const QRegularExpression ident(QStringLiteral("([A-Za-z_][A-Za-z0-9_]*)\\s*$"));
    const QRegularExpressionMatch match = ident.match(declaration);
    return match.hasMatch() ? match.captured(1) : QString();
}

// One member declaration: name and line (1-based, relative to the whole file)
struct MemberDecl {
    QString name;
    int line = 0;
};

int lineAtOffset(const QString &content, int offset)
{
    int line = 1;
    for (int i = 0; i < offset && i < content.size(); ++i) {
        if (content.at(i) == QLatin1Char('\n'))
            ++line;
    }
    return line;
}

QVector<MemberDecl> memberDeclsFromBody(const QString &content, int openBrace)
{
    QVector<MemberDecl> result;
    int depth = 0;
    int close = -1;
    for (int i = openBrace; i < content.size(); ++i) {
        const QChar ch = content.at(i);
        if (ch == QLatin1Char('{'))
            ++depth;
        else if (ch == QLatin1Char('}')) {
            --depth;
            if (depth == 0) {
                close = i;
                break;
            }
        }
    }
    if (close < 0)
        return result;

    const int bodyStart = openBrace + 1;
    // stripComments replaces characters one for one, so offsets still match the original
    const QString body = stripComments(content.mid(bodyStart, close - bodyStart));

    QString current;
    int currentStart = -1;
    int innerDepth = 0;
    for (int i = 0; i < body.size(); ++i) {
        const QChar ch = body.at(i);
        if (ch == QLatin1Char('{')) {
            ++innerDepth;
        } else if (ch == QLatin1Char('}')) {
            --innerDepth;
        }
        if (ch == QLatin1Char(';') && innerDepth == 0) {
            MemberDecl decl;
            decl.name = memberNameOf(current);
            if (!decl.name.isEmpty())
                decl.line = lineAtOffset(content, bodyStart + qMax(0, currentStart));
            result.append(decl);
            current.clear();
            currentStart = -1;
        } else {
            if (currentStart < 0 && !ch.isSpace())
                currentStart = i;
            current.append(ch);
        }
    }
    return result;
}

QStringList membersFromBody(const QString &content, int openBrace, const QString &prefix, int limit)
{
    QStringList members;
    QSet<QString> seen;
    const QVector<MemberDecl> declarations = memberDeclsFromBody(content, openBrace);
    for (const MemberDecl &declaration : declarations) {
        if (seen.contains(declaration.name))
            continue;
        if (!prefix.isEmpty() && !declaration.name.startsWith(prefix, Qt::CaseInsensitive))
            continue;
        seen.insert(declaration.name);
        members.append(declaration.name);
        if (members.size() >= limit)
            break;
    }
    return members;
}

bool isStructKind(const QString &kind)
{
    return kind == QStringLiteral("StructDecl") || kind == QStringLiteral("UnionDecl")
           || kind == QStringLiteral("ClassDecl");
}

} // namespace

namespace MemberCompletion {

namespace {

// Location of a type definition body: file (relative to projectRoot), full text, offset of the opening brace
struct StructLocation {
    QString file;
    QString content;
    int openBrace = -1;
};

bool bodyAt(const QDir &root, const QString &file, int line, bool viaTypedef,
            StructLocation *out)
{
    const QString content = readTextFile(root.filePath(file));
    if (content.isEmpty())
        return false;
    const int start = offsetOfLine(content, line);
    if (start < 0)
        return false;

    int openBrace = -1;
    if (viaTypedef) {
        // A typedef record lands on the closing line, so search backwards for its matching opening brace
        const int close = content.indexOf(QLatin1Char('}'), start);
        if (close < 0)
            return false;
        int depth = 0;
        for (int i = close; i >= 0; --i) {
            if (content.at(i) == QLatin1Char('}')) {
                ++depth;
            } else if (content.at(i) == QLatin1Char('{')) {
                --depth;
                if (depth == 0) {
                    openBrace = i;
                    break;
                }
            }
        }
    } else {
        openBrace = content.indexOf(QLatin1Char('{'), start);
    }
    if (openBrace < 0)
        return false;

    out->file = file;
    out->content = content;
    out->openBrace = openBrace;
    return true;
}

// Resolve the type definition body from an object name: first get the type name from the
// variable declaration line, then prefer the struct definition, falling back to a typedef
StructLocation resolveStruct(const QVector<KeywordRecord> &keywords, const QDir &root,
                             const QString &objectName)
{
    StructLocation location;
    if (objectName.isEmpty())
        return location;

    QString typeName;
    const QVector<KeywordRecord> variables = recordsNamed(keywords, objectName);
    for (const KeywordRecord &record : variables) {
        if (!record.kind.startsWith(QStringLiteral("VarDecl"))
            && record.kind != QStringLiteral("ParmDecl")) {
            continue;
        }
        const QString line = readLine(root.filePath(record.file), record.line);
        typeName = typeOfDeclaration(line, objectName);
        if (!typeName.isEmpty())
            break;
    }
    if (typeName.isEmpty())
        return location;

    QVector<KeywordRecord> definitions = recordsNamed(keywords, typeName);
    const QVector<KeywordRecord> taggedDefinitions =
        recordsNamed(keywords, QLatin1Char('_') + typeName);

    QString structFile;
    int structLine = 0;
    QString typedefFile;
    int typedefLine = 0;

    for (const KeywordRecord &record : definitions) {
        if (isStructKind(record.kind) && structLine == 0) {
            structFile = record.file;
            structLine = record.line;
        } else if (record.kind == QStringLiteral("TypedefDecl") && typedefLine == 0) {
            typedefFile = record.file;
            typedefLine = record.line;
        }
    }
    if (structLine == 0) {
        for (const KeywordRecord &record : taggedDefinitions) {
            if (isStructKind(record.kind)) {
                structFile = record.file;
                structLine = record.line;
                break;
            }
        }
    }

    if (structLine > 0) {
        StructLocation candidate;
        if (bodyAt(root, structFile, structLine, false, &candidate)
            && !memberDeclsFromBody(candidate.content, candidate.openBrace).isEmpty()) {
            return candidate;
        }
    }
    if (typedefLine > 0) {
        StructLocation candidate;
        if (bodyAt(root, typedefFile, typedefLine, true, &candidate))
            return candidate;
    }
    return location;
}

} // namespace

QStringList candidates(const QVector<KeywordRecord> &keywords, const QString &projectRoot,
                       const QString &objectName, const QString &prefix, int limit)
{
    if (objectName.isEmpty() || limit <= 0 || projectRoot.isEmpty())
        return QStringList();

    const StructLocation location = resolveStruct(keywords, QDir(projectRoot), objectName);
    if (location.openBrace < 0)
        return QStringList();
    return membersFromBody(location.content, location.openBrace, prefix, limit);
}

bool locate(const QVector<KeywordRecord> &keywords, const QString &projectRoot,
            const QString &objectName, const QString &member, QString *file, int *line)
{
    if (objectName.isEmpty() || member.isEmpty() || projectRoot.isEmpty())
        return false;

    const StructLocation location = resolveStruct(keywords, QDir(projectRoot), objectName);
    if (location.openBrace < 0)
        return false;

    const QVector<MemberDecl> declarations =
        memberDeclsFromBody(location.content, location.openBrace);
    for (const MemberDecl &declaration : declarations) {
        if (declaration.name != member)
            continue;
        if (file)
            *file = location.file;
        if (line)
            *line = declaration.line;
        return true;
    }
    return false;
}

namespace {

// Keep only macros and enum constants, so plain variables and parameters are not offered as values
bool isConstantKind(const QString &kind)
{
    return kind.contains(QStringLiteral("macro"), Qt::CaseInsensitive)
           || kind.compare(QStringLiteral("EnumConstantDecl"), Qt::CaseInsensitive) == 0;
}

// Split a name on underscores and camel case (lowercased), to compare field-name semantic similarity
QStringList nameTokens(const QString &name)
{
    QStringList tokens;
    QString current;
    for (int i = 0; i < name.size(); ++i) {
        const QChar ch = name.at(i);
        if (ch == QLatin1Char('_')) {
            if (!current.isEmpty())
                tokens.append(current.toLower());
            current.clear();
            continue;
        }
        if (ch.isUpper() && !current.isEmpty() && !current.at(current.size() - 1).isUpper()) {
            tokens.append(current.toLower());
            current.clear();
        }
        current.append(ch);
    }
    if (!current.isEmpty())
        tokens.append(current.toLower());
    return tokens;
}

int tokenOverlap(const QString &left, const QString &right)
{
    const QStringList leftTokens = nameTokens(left);
    const QStringList rightTokens = nameTokens(right);
    int score = 0;
    for (const QString &token : leftTokens) {
        if (token.size() >= 3 && rightTokens.contains(token))
            ++score;
    }
    return score;
}

} // namespace

QStringList valueCandidates(const QVector<KeywordRecord> &keywords, const QString &projectRoot,
                            const QStringList &files, const QString &objectName,
                            const QString &member, const QString &prefix, int limit)
{
    if (member.isEmpty() || limit <= 0 || projectRoot.isEmpty() || files.isEmpty())
        return QStringList();

    QSet<QString> constants;
    for (const KeywordRecord &record : keywords) {
        if (isConstantKind(record.kind))
            constants.insert(record.name);
    }
    if (constants.isEmpty())
        return QStringList();

    // Values assigned to this member itself weigh most; values assigned/compared on other
    // members of the same object weigh less
    const QRegularExpression exact(
        QStringLiteral("(?:\\.|->)\\s*%1\\s*=(?!=)\\s*([A-Za-z_][A-Za-z0-9_]*)")
            .arg(QRegularExpression::escape(member)));
    QRegularExpression sibling;
    if (!objectName.isEmpty()) {
        sibling = QRegularExpression(
            QStringLiteral("%1\\s*(?:\\.|->)\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*"
                           "(?:==|!=|=)\\s*([A-Za-z_][A-Za-z0-9_]*)")
                .arg(QRegularExpression::escape(objectName)));
    }

    QHash<QString, int> scores;
    const QDir root(projectRoot);
    for (const QString &relative : files) {
        QFile file(root.filePath(relative));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        if (file.size() > 8 * 1024 * 1024)
            continue;
        const QString content = QString::fromUtf8(file.readAll());
        if (!content.contains(member))
            continue;

        QRegularExpressionMatchIterator exactIt = exact.globalMatch(content);
        while (exactIt.hasNext()) {
            const QString name = exactIt.next().captured(1);
            if (!constants.contains(name) || name == member)
                continue;
            scores[name] = qMax(scores.value(name), 100);
        }

        if (objectName.isEmpty() || !content.contains(objectName))
            continue;
        QRegularExpressionMatchIterator siblingIt = sibling.globalMatch(content);
        while (siblingIt.hasNext()) {
            const QRegularExpressionMatch match = siblingIt.next();
            const QString field = match.captured(1);
            const QString name = match.captured(2);
            if (field == member || name == member || name == objectName)
                continue;
            if (!constants.contains(name))
                continue;
            const int score = 40 + 10 * tokenOverlap(field, member);
            scores[name] = qMax(scores.value(name), score);
        }
    }

    QVector<QPair<int, QString>> ranked;
    ranked.reserve(scores.size());
    for (auto it = scores.constBegin(); it != scores.constEnd(); ++it) {
        if (!prefix.isEmpty() && !it.key().startsWith(prefix, Qt::CaseInsensitive))
            continue;
        ranked.append(qMakePair(it.value(), it.key()));
    }
    std::sort(ranked.begin(), ranked.end(),
              [](const QPair<int, QString> &a, const QPair<int, QString> &b) {
                  if (a.first != b.first)
                      return a.first > b.first;
                  return QString::compare(a.second, b.second, Qt::CaseInsensitive) < 0;
              });

    QStringList result;
    const int count = qMin(limit, ranked.size());
    for (int i = 0; i < count; ++i)
        result.append(ranked.at(i).second);
    return result;
}

} // namespace MemberCompletion

