// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TEXT_FILE_CODEC_H
#define TEXT_FILE_CODEC_H

#include <QByteArray>
#include <QString>

// Encoding and line-ending style of a text file. The codec only records what the file
// looked like on disk when read, and writes it back the same way, so GBK files are not
// converted wholesale to UTF-8 and CRLF is not squashed to LF.
enum class TextFileEncoding
{
    Utf8,    // no BOM or UTF-8 BOM
    Gb18030, // GBK/GB18030: Qt's GB18030 codec covers GBK losslessly
};

enum class TextFileEol
{
    Lf,
    CrLf,
    Mixed, // both styles present; write back using the first one seen
    None,  // single line or no line ending
};

struct DecodedTextFile
{
    QString text;                              // Unicode text, normalized to \n
    TextFileEncoding encoding = TextFileEncoding::Utf8;
    bool hasBom = false;
    TextFileEol eol = TextFileEol::Lf;
    bool endsWithNewline = false;
};

// BOM -> UTF-8 validity -> GB18030 fallback. Without a BOM, invalid UTF-8 is decoded as
// GB18030. Undecodable bytes fall back to QTextCodec::fromUnicode replacement; the main
// encodings used in this project all round-trip.
DecodedTextFile decodeTextFile(const QByteArray &raw);

// Rebuild the bytes from meta's encoding/BOM/EOL/final newline. Callers should pass the
// result of decodeTextFile.
QByteArray encodeTextFile(const QString &text, const DecodedTextFile &meta);

#endif // TEXT_FILE_CODEC_H