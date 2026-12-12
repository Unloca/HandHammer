// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef MARKDOWNRENDERER_H
#define MARKDOWNRENDERER_H

#include <QString>

// Convert Markdown text to an HTML fragment renderable as Qt rich text, using md4c
// (GitHub dialect)
class MarkdownRenderer
{
public:
    static QString toHtml(const QString &markdown);
    static QString styleSheet(); // default QTextDocument style sheet
};

#endif // MARKDOWNRENDERER_H
