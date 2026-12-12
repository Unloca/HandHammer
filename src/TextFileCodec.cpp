// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "TextFileCodec.h"

#include <QTextCodec>
#include <QVector>

namespace {

bool isValidUtf8(const QByteArray &bytes)
{
    int i = 0;
    while (i < bytes.size()) {
        const unsigned char c = static_cast<unsigned char>(bytes.at(i));
        if (c < 0x80) {
            ++i;
            continue;
        }
        int continuation = 0;
        unsigned int codePoint = 0;
        if ((c & 0xE0) == 0xC0) {
            continuation = 1;
            codePoint = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            continuation = 2;
            codePoint = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            continuation = 3;
            codePoint = c & 0x07;
        } else {
            return false;
        }
        if (i + continuation >= bytes.size())
            return false;
        for (int j = 1; j <= continuation; ++j) {
            const unsigned char next = static_cast<unsigned char>(bytes.at(i + j));
            if ((next & 0xC0) != 0x80)
                return false;
            codePoint = (codePoint << 6) | (next & 0x3F);
        }
        if ((continuation == 1 && codePoint < 0x80)
            || (continuation == 2 && codePoint < 0x800)
            || (continuation == 3 && codePoint < 0x10000))
            return false;
        if (codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF))
            return false;
        i += continuation + 1;
    }
    return true;
}

QTextCodec *gb18030Codec()
{
    return QTextCodec::codecForName("GB18030");
}

} // namespace

DecodedTextFile decodeTextFile(const QByteArray &raw)
{
    DecodedTextFile result;
    QByteArray payload = raw;

    result.hasBom = payload.startsWith("\xEF\xBB\xBF");
    if (result.hasBom)
        payload.remove(0, 3);

    if (result.hasBom || isValidUtf8(payload)) {
        result.encoding = TextFileEncoding::Utf8;
        result.text = QString::fromUtf8(payload);
    } else if (QTextCodec *codec = gb18030Codec()) {
        result.encoding = TextFileEncoding::Gb18030;
        result.text = codec->toUnicode(payload);
    } else {
        result.encoding = TextFileEncoding::Utf8;
        result.text = QString::fromUtf8(payload);
    }

    int crlf = 0;
    int lf = 0;
    for (int i = 0; i < payload.size(); ++i) {
        if (payload.at(i) == '\n') {
            if (i > 0 && payload.at(i - 1) == '\r')
                ++crlf;
            else
                ++lf;
        }
    }
    if (crlf > 0 && lf == 0)
        result.eol = TextFileEol::CrLf;
    else if (lf > 0 && crlf == 0)
        result.eol = TextFileEol::Lf;
    else if (crlf > 0 && lf > 0)
        result.eol = TextFileEol::Mixed;
    else
        result.eol = TextFileEol::None;

    result.endsWithNewline = payload.endsWith('\n');

    // Normalize to \n: CRLF keeps only \n, a lone \r also counts as a line break
    result.text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    result.text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return result;
}

QByteArray encodeTextFile(const QString &text, const DecodedTextFile &meta)
{
    QString normalized = text;
    if (meta.eol == TextFileEol::CrLf || meta.eol == TextFileEol::Mixed)
        normalized.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
    else
        normalized.replace(QLatin1String("\r\n"), QLatin1String("\n"));

    if (meta.endsWithNewline && !normalized.endsWith(QLatin1Char('\n'))) {
        if (meta.eol == TextFileEol::CrLf || meta.eol == TextFileEol::Mixed)
            normalized += QLatin1String("\r\n");
        else
            normalized += QLatin1Char('\n');
    }

    QByteArray bytes;
    if (meta.encoding == TextFileEncoding::Gb18030) {
        if (QTextCodec *codec = gb18030Codec())
            bytes = codec->fromUnicode(normalized);
        else
            bytes = normalized.toUtf8();
    } else {
        bytes = normalized.toUtf8();
    }

    if (meta.hasBom) {
        QByteArray withBom("\xEF\xBB\xBF", 3);
        withBom += bytes;
        return withBom;
    }
    return bytes;
}