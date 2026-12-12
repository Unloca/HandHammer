// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef SYNTAXHIGHLIGHTER_H
#define SYNTAXHIGHLIGHTER_H

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVector>

// Lightweight multi-language syntax highlighter: picks keyword, comment, and string
// rules by file extension. Covers C/C++, Java, Kotlin, C#, Python, JavaScript/TypeScript,
// Go, Rust, Swift, PHP, Ruby, Perl, R, Shell, SQL, Lua, CMake, Makefile, assembly,
// plus markup and config formats such as JSON, XML/HTML, Markdown, and YAML/INI/TOML.
class SyntaxHighlighter : public QSyntaxHighlighter
{
public:
    explicit SyntaxHighlighter(QTextDocument *document);

    // Selects rules by file extension; unknown extensions get no highlighting
    void setLanguageForFile(const QString &fileName);

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Rule
    {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    // Rule assembly
    void reset();
    void addRule(const QString &pattern, const QTextCharFormat &format,
                 bool caseInsensitive = false);
    void addKeywords(const QStringList &keywords, const QTextCharFormat &format,
                     bool caseInsensitive = false);
    void addQuotedStrings();
    void addNumbers();

    // Applies the color emoji font explicitly to emoji ranges: when the monospace font
    // ships monochrome symbol glyphs, Qt's font fallback never reaches the color emoji
    // font, so the family has to be set per character.
    void highlightEmoji(const QString &text);

    // Rules, block comments, and emoji can overlap on the same line, and which range
    // QSyntaxHighlighter wins is an implementation detail. So record the formats already
    // applied to this line, letting later emoji passes swap only the font family on top
    // without clobbering foreground/background colors.
    struct AppliedFormat
    {
        int start;
        int length;
        QTextCharFormat format;
    };
    QVector<AppliedFormat> m_appliedFormats;

    void applyFormat(int start, int length, const QTextCharFormat &format);
    void highlightBlockComment(const QString &text);
    QTextCharFormat coveringFormat(int index) const;

    // Per-language rule sets
    void buildCpp(); // C/C++ family: CLike rules plus preprocessor directives
    void buildCLike(const QStringList &keywords, const QStringList &types = QStringList());
    void buildPython();
    void buildShell();
    void buildConfig(const QString &lineMarker);
    void buildJson();
    void buildMarkup();
    void buildMarkdown();
    void buildSql();
    void buildLua();
    void buildMake();
    void buildAssembly();
    void buildCmake();

    QVector<Rule> m_rules;

    QTextCharFormat m_keywordFormat;
    QTextCharFormat m_typeFormat;
    QTextCharFormat m_numberFormat;
    QTextCharFormat m_stringFormat;
    QTextCharFormat m_commentFormat;
    QTextCharFormat m_preprocessorFormat;
    QTextCharFormat m_tagFormat;
    QTextCharFormat m_attributeFormat;

    QString m_blockStart; // Block comment opener; empty means the language has none
    QString m_blockEnd;   // Block comment closer
};

#endif // SYNTAXHIGHLIGHTER_H
