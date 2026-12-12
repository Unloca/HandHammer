// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "MarkdownRenderer.h"

#include <QByteArray>

extern "C" {
#include "md4c-html.h"
}

namespace {

void appendOutput(const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    static_cast<QByteArray *>(userdata)->append(text, static_cast<int>(size));
}

} // namespace

QString MarkdownRenderer::toHtml(const QString &markdown)
{
    const QByteArray input = markdown.toUtf8();
    QByteArray output;
    output.reserve(input.size() + 256);
    // AI output often contains multi-line text without Markdown hard breaks; treat every
    // soft break as a hard break so each line shows up on its own line in the output pane
    // instead of being collapsed into one paragraph by HTML.
    const int parserFlags = MD_DIALECT_GITHUB | MD_FLAG_HARD_SOFT_BREAKS;
    md_html(input.constData(), static_cast<MD_SIZE>(input.size()), appendOutput, &output,
            parserFlags, MD_HTML_FLAG_SKIP_UTF8_BOM);
    return QString::fromUtf8(output);
}

QString MarkdownRenderer::styleSheet()
{
    // Qt rich text supports only a subset of CSS, so use only properties it knows
    return QStringLiteral("h1 { font-size: 15pt; }"
                          "h2 { font-size: 13pt; }"
                          "h3 { font-size: 12pt; }"
                          "h4, h5, h6 { font-size: 11pt; }"
                          "pre { background-color: #f2f3f5; }"
                          "code { background-color: #f2f3f5; }"
                          "blockquote { color: #1f2328; background-color: #f6f8fa; }"
                          "th { background-color: #f2f3f5; }");
}
