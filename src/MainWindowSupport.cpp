// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "MainWindowSupport.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStandardPaths>

QVariant KeywordModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || role != Qt::DisplayRole)
        return {};
    if (index.row() < 0 || index.row() >= m_records->size())
        return {};

    const KeywordRecord &record = m_records->at(index.row());
    switch (index.column()) {
    case 0:
        return record.name;
    case 1:
        return record.kind;
    case 2:
        return record.file;
    case 3:
        return record.line;
    default:
        return {};
    }
}

QVariant KeywordModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal)
        return {};
    switch (section) {
    case 0:
        return QCoreApplication::translate("MainWindow","Name");
    case 1:
        return QCoreApplication::translate("MainWindow","Type");
    case 2:
        return QCoreApplication::translate("MainWindow","Files");
    case 3:
        return QCoreApplication::translate("MainWindow","Line");
    default:
        return {};
    }
}

DetectedStyle detectCodeStyle(const QString &text)
{
    DetectedStyle style;

    int minIndent = 0; // Smallest meaningful indent width (astyle --indent accepts only 2~20)
    bool sawIndent = false;
    int standaloneBrace = 0; // Brace on its own line (Allman)
    int trailingBrace = 0;   // Brace at end of a code line (K&R)

    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line =
            raw.endsWith(QLatin1Char('\r')) ? raw.left(raw.size() - 1) : raw;
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;

        int spaces = 0;
        int i = 0;
        for (; i < line.size(); ++i) {
            if (line.at(i) == QLatin1Char(' ')) {
                ++spaces;
            } else if (line.at(i) == QLatin1Char('\t')) {
                style.useTabs = true;
                break;
            } else {
                break;
            }
        }
        if (i > 0) {
            sawIndent = true;
            // Only count indents of >= 2 spaces: a single space is usually alignment, not one indent
            // unit, and would yield --indent=spaces=1, which astyle rejects
            if (!style.useTabs && spaces >= 2 && (minIndent == 0 || spaces < minIndent))
                minIndent = spaces;
        }

        if (trimmed == QLatin1String("{"))
            ++standaloneBrace;
        else if (trimmed.endsWith(QLatin1Char('{')))
            ++trailingBrace;
    }

    // Neither indentation nor braces: the style cannot be detected, let the user supply arguments
    if (!sawIndent && standaloneBrace == 0 && trailingBrace == 0)
        return style;

    if (!style.useTabs && minIndent > 0)
        style.indentWidth = minIndent;
    style.allmanBraces = standaloneBrace >= trailingBrace;
    style.ok = true;
    return style;
}

namespace {

// Clamp the indent width to astyle's 2~20 so no invalid argument makes astyle bail out
int clampIndentWidth(int width)
{
    return qBound(2, width, 20);
}

} // namespace

QStringList astyleArgsForStyle(const DetectedStyle &style)
{
    QStringList args;
    args << (style.allmanBraces ? QStringLiteral("--style=allman")
                                : QStringLiteral("--style=kr"));
    args << (style.useTabs
                 ? QStringLiteral("--indent=tab")
                 : QStringLiteral("--indent=spaces=%1").arg(clampIndentWidth(style.indentWidth)));
    args << QStringLiteral("--suffix=none"); // Do not create .orig backups
    return args;
}

QStringList askAstyleArgs(QWidget *parent, const QString &prompt, const QString &defaultText)
{
    bool accepted = false;
    const QString input = QInputDialog::getText(
        parent, QCoreApplication::translate("MainWindow","Format Code"), prompt, QLineEdit::Normal,
        defaultText, &accepted);
    if (!accepted || input.trimmed().isEmpty())
        return {};
    return input.trimmed().split(QRegularExpression(QStringLiteral("\\s+")),
                                 Qt::SkipEmptyParts);
}

SaveChoice askSaveChanges(QWidget *parent, const QString &title, const QString &text,
                          bool allowDiscard, const QString &saveText)
{
    // Qt ships no Simplified Chinese translations for standard buttons, which default to English;
    // replace each one with text in the current language
    QMessageBox::StandardButtons buttons = QMessageBox::Save | QMessageBox::Cancel;
    if (allowDiscard)
        buttons |= QMessageBox::Discard;
    QMessageBox box(QMessageBox::Question, title, text, buttons, parent);
    box.button(QMessageBox::Save)
        ->setText(saveText.isEmpty() ? QCoreApplication::translate("MainWindow","Save")
                                     : saveText);
    if (allowDiscard)
        box.button(QMessageBox::Discard)
            ->setText(QCoreApplication::translate("MainWindow","Don't Save"));
    box.button(QMessageBox::Cancel)->setText(QCoreApplication::translate("MainWindow","Cancel"));
    box.setDefaultButton(QMessageBox::Save);
    box.setEscapeButton(QMessageBox::Cancel);

    switch (box.exec()) {
    case QMessageBox::Save:
        return SaveChoice::Save;
    case QMessageBox::Discard:
        return SaveChoice::Discard;
    default:
        return SaveChoice::Cancel;
    }
}

int replaceAllInText(QString &text, const QString &find, const QString &replace,
                     bool caseSensitive, bool wholeWord)
{
    if (find.isEmpty())
        return 0;

    QString pattern = QRegularExpression::escape(find);
    // Whole-word match: add a word boundary only when the first/last char is an identifier char, so
    // finds starting or ending with a symbol still match
    if (wholeWord) {
        const QChar first = find.at(0);
        const QChar last = find.at(find.size() - 1);
        if (first.isLetterOrNumber() || first == QLatin1Char('_'))
            pattern.prepend(QStringLiteral("\\b"));
        if (last.isLetterOrNumber() || last == QLatin1Char('_'))
            pattern.append(QStringLiteral("\\b"));
    }

    QRegularExpression re(pattern, caseSensitive ? QRegularExpression::NoPatternOption
                                                 : QRegularExpression::CaseInsensitiveOption);
    if (!re.isValid())
        return 0;

    int count = 0;
    QString result;
    result.reserve(text.size());
    int last = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        result += text.mid(last, match.capturedStart() - last);
        result += replace;
        last = match.capturedEnd();
        ++count;
    }
    if (count == 0)
        return 0;

    result += text.mid(last);
    text = result;
    return count;
}

bool isAstyleSupportedFile(const QString &path)
{
    static const QSet<QString> supported = {
        QStringLiteral("c"),    QStringLiteral("h"),    QStringLiteral("cc"),
        QStringLiteral("cpp"),  QStringLiteral("cxx"),  QStringLiteral("hpp"),
        QStringLiteral("hh"),   QStringLiteral("hxx"),  QStringLiteral("inl"),
        QStringLiteral("ipp"),  QStringLiteral("m"),    QStringLiteral("mm"),
        QStringLiteral("cu"),   QStringLiteral("cuh"),  QStringLiteral("java"),
        QStringLiteral("cs"),
    };
    const QString suffix = QFileInfo(path).suffix().toLower();
    return !suffix.isEmpty() && supported.contains(suffix);
}

bool isSourceCodeFile(const QString &path)
{
    const QFileInfo info(path);
    const QString name = info.fileName();
    if (name.compare(QLatin1String("Makefile"), Qt::CaseInsensitive) == 0
        || name.compare(QLatin1String("CMakeLists.txt"), Qt::CaseInsensitive) == 0)
        return true;

    static const QSet<QString> supported = {
        // C/C++, Objective-C, CUDA
        QStringLiteral("c"),    QStringLiteral("h"),    QStringLiteral("cc"),
        QStringLiteral("cpp"),  QStringLiteral("cxx"),  QStringLiteral("hpp"),
        QStringLiteral("hh"),   QStringLiteral("hxx"),  QStringLiteral("inl"),
        QStringLiteral("ipp"),  QStringLiteral("m"),    QStringLiteral("mm"),
        QStringLiteral("cu"),   QStringLiteral("cuh"),
        // JVM / .NET
        QStringLiteral("java"), QStringLiteral("kt"),   QStringLiteral("kts"),
        QStringLiteral("cs"),
        // Other mainstream languages
        QStringLiteral("go"),   QStringLiteral("rs"),   QStringLiteral("swift"),
        QStringLiteral("php"),  QStringLiteral("rb"),   QStringLiteral("pl"),
        QStringLiteral("pm"),   QStringLiteral("r"),    QStringLiteral("js"),
        QStringLiteral("jsx"),  QStringLiteral("ts"),   QStringLiteral("tsx"),
        QStringLiteral("mjs"),  QStringLiteral("cjs"),  QStringLiteral("vue"),
        QStringLiteral("py"),   QStringLiteral("pyw"),  QStringLiteral("sh"),
        QStringLiteral("bash"), QStringLiteral("zsh"),  QStringLiteral("ksh"),
        QStringLiteral("sql"),  QStringLiteral("lua"),
        // Build scripts
        QStringLiteral("mk"),   QStringLiteral("mak"),  QStringLiteral("cmake"),
    };
    const QString suffix = info.suffix().toLower();
    return !suffix.isEmpty() && supported.contains(suffix);
}

bool looksBinary(const QByteArray &data)
{
    if (data.isEmpty())
        return false;
    if (data.contains('\0'))
        return true;

    const int sample = qMin(data.size(), 8192);
    int control = 0;
    for (int i = 0; i < sample; ++i) {
        const unsigned char c = static_cast<unsigned char>(data.at(i));
        // Allow \t \n \v \f \r
        if (c < 0x09 || (c > 0x0d && c < 0x20))
            ++control;
    }
    return control * 100 > sample * 5;
}

bool isImageFile(const QString &path)
{
    static const QSet<QString> suffixes = {
        QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
        QStringLiteral("bmp"),  QStringLiteral("gif"),  QStringLiteral("webp"),
        QStringLiteral("ico"),  QStringLiteral("tif"),  QStringLiteral("tiff"),
        QStringLiteral("psd"),  QStringLiteral("heic"), QStringLiteral("heif"),
        QStringLiteral("avif"),
    };
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

bool isExternalDocumentFile(const QString &path)
{
    static const QSet<QString> suffixes = {
        QStringLiteral("doc"),  QStringLiteral("docx"), QStringLiteral("xls"),
        QStringLiteral("xlsx"), QStringLiteral("ppt"),  QStringLiteral("pptx"),
        QStringLiteral("odt"),  QStringLiteral("ods"),  QStringLiteral("odp"),
        QStringLiteral("rtf"),  QStringLiteral("pdf"),
    };
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

bool isHtmlFile(const QString &path)
{
    static const QSet<QString> suffixes = {
        QStringLiteral("html"), QStringLiteral("htm"), QStringLiteral("xhtml")};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QString detectExternalBrowser()
{
    static const QStringList candidates = {
        QStringLiteral("firefox"),
        QStringLiteral("google-chrome"),
        QStringLiteral("google-chrome-stable"),
        QStringLiteral("chromium"),
        QStringLiteral("chromium-browser"),
    };
    for (const QString &name : candidates) {
        const QString found = QStandardPaths::findExecutable(name);
        if (!found.isEmpty())
            return found;
    }
    return QString();
}
