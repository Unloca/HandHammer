// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "SyntaxHighlighter.h"
#include "EmojiFont.h"

#include <QColor>
#include <QFileInfo>
#include <QFont>
#include <QSet>

namespace {

// Keyword tables for common languages (only high-frequency keywords, to keep highlighting cheap)
QStringList cppKeywords()
{
    return {QStringLiteral("alignas"),   QStringLiteral("alignof"),   QStringLiteral("asm"),
            QStringLiteral("auto"),      QStringLiteral("break"),     QStringLiteral("case"),
            QStringLiteral("catch"),     QStringLiteral("class"),     QStringLiteral("const"),
            QStringLiteral("constexpr"), QStringLiteral("continue"),  QStringLiteral("default"),
            QStringLiteral("delete"),    QStringLiteral("do"),        QStringLiteral("else"),
            QStringLiteral("enum"),      QStringLiteral("explicit"),  QStringLiteral("extern"),
            QStringLiteral("for"),       QStringLiteral("goto"),      QStringLiteral("if"),
            QStringLiteral("inline"),    QStringLiteral("namespace"), QStringLiteral("new"),
            QStringLiteral("operator"),  QStringLiteral("private"),   QStringLiteral("protected"),
            QStringLiteral("public"),    QStringLiteral("register"),  QStringLiteral("return"),
            QStringLiteral("sizeof"),    QStringLiteral("static"),    QStringLiteral("struct"),
            QStringLiteral("switch"),    QStringLiteral("template"),  QStringLiteral("this"),
            QStringLiteral("throw"),     QStringLiteral("try"),       QStringLiteral("typedef"),
            QStringLiteral("typename"),  QStringLiteral("union"),     QStringLiteral("using"),
            QStringLiteral("virtual"),   QStringLiteral("volatile"),  QStringLiteral("while"),
            QStringLiteral("nullptr"),   QStringLiteral("true"),      QStringLiteral("false")};
}

QStringList cppTypes()
{
    return {QStringLiteral("bool"),     QStringLiteral("char"),     QStringLiteral("double"),
            QStringLiteral("float"),    QStringLiteral("int"),      QStringLiteral("long"),
            QStringLiteral("short"),    QStringLiteral("signed"),   QStringLiteral("unsigned"),
            QStringLiteral("void"),     QStringLiteral("size_t"),   QStringLiteral("wchar_t"),
            QStringLiteral("uint8_t"),  QStringLiteral("uint16_t"), QStringLiteral("uint32_t"),
            QStringLiteral("uint64_t"), QStringLiteral("int8_t"),   QStringLiteral("int16_t"),
            QStringLiteral("int32_t"),  QStringLiteral("int64_t")};
}

QStringList javaKeywords()
{
    return {QStringLiteral("abstract"),   QStringLiteral("assert"),   QStringLiteral("boolean"),
            QStringLiteral("break"),      QStringLiteral("byte"),     QStringLiteral("case"),
            QStringLiteral("catch"),      QStringLiteral("char"),     QStringLiteral("class"),
            QStringLiteral("const"),      QStringLiteral("continue"), QStringLiteral("default"),
            QStringLiteral("do"),         QStringLiteral("double"),   QStringLiteral("else"),
            QStringLiteral("enum"),       QStringLiteral("extends"),  QStringLiteral("final"),
            QStringLiteral("finally"),    QStringLiteral("float"),    QStringLiteral("for"),
            QStringLiteral("if"),         QStringLiteral("implements"), QStringLiteral("import"),
            QStringLiteral("instanceof"), QStringLiteral("int"),      QStringLiteral("interface"),
            QStringLiteral("long"),       QStringLiteral("native"),   QStringLiteral("new"),
            QStringLiteral("package"),    QStringLiteral("private"),  QStringLiteral("protected"),
            QStringLiteral("public"),     QStringLiteral("return"),   QStringLiteral("short"),
            QStringLiteral("static"),     QStringLiteral("strictfp"), QStringLiteral("super"),
            QStringLiteral("switch"),     QStringLiteral("synchronized"), QStringLiteral("this"),
            QStringLiteral("throw"),      QStringLiteral("throws"),   QStringLiteral("transient"),
            QStringLiteral("try"),        QStringLiteral("void"),     QStringLiteral("volatile"),
            QStringLiteral("while"),      QStringLiteral("var"),      QStringLiteral("null"),
            QStringLiteral("true"),       QStringLiteral("false")};
}

QStringList kotlinKeywords()
{
    return {QStringLiteral("as"),       QStringLiteral("break"),    QStringLiteral("class"),
            QStringLiteral("continue"), QStringLiteral("do"),       QStringLiteral("else"),
            QStringLiteral("false"),    QStringLiteral("for"),      QStringLiteral("fun"),
            QStringLiteral("if"),       QStringLiteral("in"),       QStringLiteral("interface"),
            QStringLiteral("is"),       QStringLiteral("null"),     QStringLiteral("object"),
            QStringLiteral("package"),  QStringLiteral("return"),   QStringLiteral("super"),
            QStringLiteral("this"),     QStringLiteral("throw"),    QStringLiteral("true"),
            QStringLiteral("try"),      QStringLiteral("typealias"), QStringLiteral("val"),
            QStringLiteral("var"),      QStringLiteral("when"),     QStringLiteral("while"),
            QStringLiteral("by"),       QStringLiteral("catch"),    QStringLiteral("constructor"),
            QStringLiteral("delegate"), QStringLiteral("dynamic"),  QStringLiteral("field"),
            QStringLiteral("file"),     QStringLiteral("finally"),  QStringLiteral("get"),
            QStringLiteral("import"),   QStringLiteral("init"),     QStringLiteral("param"),
            QStringLiteral("property"), QStringLiteral("receiver"), QStringLiteral("set"),
            QStringLiteral("setparam"), QStringLiteral("where"),    QStringLiteral("abstract"),
            QStringLiteral("annotation"), QStringLiteral("companion"), QStringLiteral("const"),
            QStringLiteral("crossinline"), QStringLiteral("data"),  QStringLiteral("enum"),
            QStringLiteral("external"), QStringLiteral("final"),    QStringLiteral("infix"),
            QStringLiteral("inline"),   QStringLiteral("inner"),    QStringLiteral("internal"),
            QStringLiteral("lateinit"), QStringLiteral("noinline"), QStringLiteral("open"),
            QStringLiteral("operator"), QStringLiteral("out"),      QStringLiteral("override"),
            QStringLiteral("private"),  QStringLiteral("protected"), QStringLiteral("public"),
            QStringLiteral("reified"),  QStringLiteral("sealed"),   QStringLiteral("suspend"),
            QStringLiteral("tailrec"),  QStringLiteral("vararg")};
}

QStringList csharpKeywords()
{
    return {QStringLiteral("abstract"), QStringLiteral("as"),       QStringLiteral("base"),
            QStringLiteral("bool"),     QStringLiteral("break"),    QStringLiteral("byte"),
            QStringLiteral("case"),     QStringLiteral("catch"),    QStringLiteral("char"),
            QStringLiteral("checked"),  QStringLiteral("class"),    QStringLiteral("const"),
            QStringLiteral("continue"), QStringLiteral("decimal"),  QStringLiteral("default"),
            QStringLiteral("delegate"), QStringLiteral("do"),       QStringLiteral("double"),
            QStringLiteral("else"),     QStringLiteral("enum"),     QStringLiteral("event"),
            QStringLiteral("explicit"), QStringLiteral("extern"),   QStringLiteral("false"),
            QStringLiteral("finally"),  QStringLiteral("fixed"),    QStringLiteral("float"),
            QStringLiteral("for"),      QStringLiteral("foreach"),  QStringLiteral("goto"),
            QStringLiteral("if"),       QStringLiteral("implicit"), QStringLiteral("in"),
            QStringLiteral("int"),      QStringLiteral("interface"), QStringLiteral("internal"),
            QStringLiteral("is"),       QStringLiteral("lock"),     QStringLiteral("long"),
            QStringLiteral("namespace"), QStringLiteral("new"),     QStringLiteral("null"),
            QStringLiteral("object"),   QStringLiteral("operator"), QStringLiteral("out"),
            QStringLiteral("override"), QStringLiteral("params"),   QStringLiteral("private"),
            QStringLiteral("protected"), QStringLiteral("public"),  QStringLiteral("readonly"),
            QStringLiteral("ref"),      QStringLiteral("return"),   QStringLiteral("sbyte"),
            QStringLiteral("sealed"),   QStringLiteral("short"),    QStringLiteral("sizeof"),
            QStringLiteral("stackalloc"), QStringLiteral("static"), QStringLiteral("string"),
            QStringLiteral("struct"),   QStringLiteral("switch"),   QStringLiteral("this"),
            QStringLiteral("throw"),    QStringLiteral("true"),     QStringLiteral("try"),
            QStringLiteral("typeof"),   QStringLiteral("uint"),     QStringLiteral("ulong"),
            QStringLiteral("unchecked"), QStringLiteral("unsafe"),  QStringLiteral("ushort"),
            QStringLiteral("using"),    QStringLiteral("virtual"),  QStringLiteral("void"),
            QStringLiteral("volatile"), QStringLiteral("while"),    QStringLiteral("async"),
            QStringLiteral("await"),    QStringLiteral("var")};
}

QStringList jsKeywords()
{
    return {QStringLiteral("async"),      QStringLiteral("await"),     QStringLiteral("break"),
            QStringLiteral("case"),       QStringLiteral("catch"),     QStringLiteral("class"),
            QStringLiteral("const"),      QStringLiteral("continue"),  QStringLiteral("debugger"),
            QStringLiteral("default"),    QStringLiteral("delete"),    QStringLiteral("do"),
            QStringLiteral("else"),       QStringLiteral("export"),    QStringLiteral("extends"),
            QStringLiteral("finally"),    QStringLiteral("for"),       QStringLiteral("function"),
            QStringLiteral("if"),         QStringLiteral("import"),    QStringLiteral("in"),
            QStringLiteral("instanceof"), QStringLiteral("let"),       QStringLiteral("new"),
            QStringLiteral("return"),     QStringLiteral("super"),     QStringLiteral("switch"),
            QStringLiteral("this"),       QStringLiteral("throw"),     QStringLiteral("try"),
            QStringLiteral("typeof"),     QStringLiteral("var"),       QStringLiteral("void"),
            QStringLiteral("while"),      QStringLiteral("with"),      QStringLiteral("yield"),
            QStringLiteral("of"),         QStringLiteral("null"),      QStringLiteral("undefined"),
            QStringLiteral("true"),       QStringLiteral("false")};
}

QStringList goKeywords()
{
    return {QStringLiteral("break"),    QStringLiteral("case"),    QStringLiteral("chan"),
            QStringLiteral("const"),    QStringLiteral("continue"), QStringLiteral("default"),
            QStringLiteral("defer"),    QStringLiteral("else"),    QStringLiteral("fallthrough"),
            QStringLiteral("for"),      QStringLiteral("func"),    QStringLiteral("go"),
            QStringLiteral("goto"),     QStringLiteral("if"),      QStringLiteral("import"),
            QStringLiteral("interface"), QStringLiteral("map"),    QStringLiteral("package"),
            QStringLiteral("range"),    QStringLiteral("return"),  QStringLiteral("select"),
            QStringLiteral("struct"),   QStringLiteral("switch"),  QStringLiteral("type"),
            QStringLiteral("var"),      QStringLiteral("bool"),    QStringLiteral("byte"),
            QStringLiteral("error"),    QStringLiteral("float32"), QStringLiteral("float64"),
            QStringLiteral("int"),      QStringLiteral("int32"),   QStringLiteral("int64"),
            QStringLiteral("rune"),     QStringLiteral("string"),  QStringLiteral("uint"),
            QStringLiteral("nil"),      QStringLiteral("true"),    QStringLiteral("false")};
}

QStringList rustKeywords()
{
    return {QStringLiteral("as"),       QStringLiteral("async"),   QStringLiteral("await"),
            QStringLiteral("break"),    QStringLiteral("const"),   QStringLiteral("continue"),
            QStringLiteral("crate"),    QStringLiteral("dyn"),     QStringLiteral("else"),
            QStringLiteral("enum"),     QStringLiteral("extern"),  QStringLiteral("false"),
            QStringLiteral("fn"),       QStringLiteral("for"),     QStringLiteral("if"),
            QStringLiteral("impl"),     QStringLiteral("in"),      QStringLiteral("let"),
            QStringLiteral("loop"),     QStringLiteral("match"),   QStringLiteral("mod"),
            QStringLiteral("move"),     QStringLiteral("mut"),     QStringLiteral("pub"),
            QStringLiteral("ref"),      QStringLiteral("return"),  QStringLiteral("self"),
            QStringLiteral("Self"),     QStringLiteral("static"),  QStringLiteral("struct"),
            QStringLiteral("super"),    QStringLiteral("trait"),   QStringLiteral("true"),
            QStringLiteral("type"),     QStringLiteral("unsafe"),  QStringLiteral("use"),
            QStringLiteral("where"),    QStringLiteral("while"),   QStringLiteral("box"),
            QStringLiteral("i32"),      QStringLiteral("i64"),     QStringLiteral("u8"),
            QStringLiteral("u32"),      QStringLiteral("u64"),     QStringLiteral("usize"),
            QStringLiteral("str"),      QStringLiteral("String"),  QStringLiteral("Vec"),
            QStringLiteral("Option"),   QStringLiteral("Result")};
}

QStringList swiftKeywords()
{
    return {QStringLiteral("associatedtype"), QStringLiteral("class"), QStringLiteral("deinit"),
            QStringLiteral("enum"),     QStringLiteral("extension"), QStringLiteral("fileprivate"),
            QStringLiteral("func"),     QStringLiteral("import"),    QStringLiteral("init"),
            QStringLiteral("inout"),    QStringLiteral("internal"),  QStringLiteral("let"),
            QStringLiteral("open"),     QStringLiteral("operator"),  QStringLiteral("private"),
            QStringLiteral("protocol"), QStringLiteral("public"),    QStringLiteral("static"),
            QStringLiteral("struct"),   QStringLiteral("subscript"), QStringLiteral("typealias"),
            QStringLiteral("var"),      QStringLiteral("break"),     QStringLiteral("case"),
            QStringLiteral("continue"), QStringLiteral("default"),   QStringLiteral("defer"),
            QStringLiteral("do"),       QStringLiteral("else"),      QStringLiteral("fallthrough"),
            QStringLiteral("for"),      QStringLiteral("guard"),     QStringLiteral("if"),
            QStringLiteral("in"),       QStringLiteral("repeat"),    QStringLiteral("return"),
            QStringLiteral("switch"),   QStringLiteral("where"),     QStringLiteral("while"),
            QStringLiteral("as"),       QStringLiteral("catch"),     QStringLiteral("is"),
            QStringLiteral("nil"),      QStringLiteral("self"),      QStringLiteral("super"),
            QStringLiteral("throw"),    QStringLiteral("throws"),    QStringLiteral("try"),
            QStringLiteral("true"),     QStringLiteral("false")};
}

QStringList phpKeywords()
{
    return {QStringLiteral("abstract"),  QStringLiteral("and"),      QStringLiteral("array"),
            QStringLiteral("as"),        QStringLiteral("break"),    QStringLiteral("callable"),
            QStringLiteral("case"),      QStringLiteral("catch"),    QStringLiteral("class"),
            QStringLiteral("clone"),     QStringLiteral("const"),    QStringLiteral("continue"),
            QStringLiteral("declare"),   QStringLiteral("default"),  QStringLiteral("do"),
            QStringLiteral("echo"),      QStringLiteral("else"),     QStringLiteral("elseif"),
            QStringLiteral("empty"),     QStringLiteral("enddeclare"), QStringLiteral("endforeach"),
            QStringLiteral("endif"),     QStringLiteral("endswitch"), QStringLiteral("endwhile"),
            QStringLiteral("enum"),      QStringLiteral("extends"),  QStringLiteral("final"),
            QStringLiteral("finally"),   QStringLiteral("fn"),       QStringLiteral("for"),
            QStringLiteral("foreach"),   QStringLiteral("function"), QStringLiteral("global"),
            QStringLiteral("goto"),      QStringLiteral("if"),       QStringLiteral("implements"),
            QStringLiteral("include"),   QStringLiteral("include_once"), QStringLiteral("instanceof"),
            QStringLiteral("insteadof"), QStringLiteral("interface"), QStringLiteral("isset"),
            QStringLiteral("list"),      QStringLiteral("match"),    QStringLiteral("namespace"),
            QStringLiteral("new"),       QStringLiteral("or"),       QStringLiteral("print"),
            QStringLiteral("private"),   QStringLiteral("protected"), QStringLiteral("public"),
            QStringLiteral("readonly"),  QStringLiteral("require"),  QStringLiteral("return"),
            QStringLiteral("static"),    QStringLiteral("switch"),   QStringLiteral("throw"),
            QStringLiteral("trait"),     QStringLiteral("try"),      QStringLiteral("unset"),
            QStringLiteral("use"),       QStringLiteral("var"),      QStringLiteral("while"),
            QStringLiteral("yield"),     QStringLiteral("null"),     QStringLiteral("true"),
            QStringLiteral("false")};
}

QStringList rubyKeywords()
{
    return {QStringLiteral("BEGIN"),    QStringLiteral("END"),      QStringLiteral("alias"),
            QStringLiteral("and"),      QStringLiteral("begin"),    QStringLiteral("break"),
            QStringLiteral("case"),     QStringLiteral("class"),    QStringLiteral("def"),
            QStringLiteral("defined?"), QStringLiteral("do"),       QStringLiteral("else"),
            QStringLiteral("elsif"),    QStringLiteral("end"),      QStringLiteral("ensure"),
            QStringLiteral("false"),    QStringLiteral("for"),      QStringLiteral("if"),
            QStringLiteral("in"),       QStringLiteral("module"),   QStringLiteral("next"),
            QStringLiteral("nil"),      QStringLiteral("not"),      QStringLiteral("or"),
            QStringLiteral("redo"),     QStringLiteral("rescue"),   QStringLiteral("retry"),
            QStringLiteral("return"),   QStringLiteral("self"),     QStringLiteral("super"),
            QStringLiteral("then"),     QStringLiteral("true"),     QStringLiteral("undef"),
            QStringLiteral("unless"),   QStringLiteral("until"),    QStringLiteral("when"),
            QStringLiteral("while"),    QStringLiteral("yield"),    QStringLiteral("do"),
            QStringLiteral("require"),  QStringLiteral("attr_accessor")};
}

QStringList perlKeywords()
{
    return {QStringLiteral("my"),     QStringLiteral("our"),    QStringLiteral("local"),
            QStringLiteral("sub"),    QStringLiteral("use"),    QStringLiteral("package"),
            QStringLiteral("require"), QStringLiteral("if"),    QStringLiteral("else"),
            QStringLiteral("elsif"),  QStringLiteral("unless"), QStringLiteral("while"),
            QStringLiteral("until"),  QStringLiteral("for"),    QStringLiteral("foreach"),
            QStringLiteral("do"),     QStringLiteral("last"),   QStringLiteral("next"),
            QStringLiteral("redo"),   QStringLiteral("return"), QStringLiteral("print"),
            QStringLiteral("printf"), QStringLiteral("say"),    QStringLiteral("die"),
            QStringLiteral("warn"),   QStringLiteral("defined"), QStringLiteral("undef"),
            QStringLiteral("ref"),    QStringLiteral("scalar"), QStringLiteral("keys"),
            QStringLiteral("values"), QStringLiteral("push"),   QStringLiteral("pop"),
            QStringLiteral("shift"),  QStringLiteral("unshift")};
}

QStringList rKeywords()
{
    return {QStringLiteral("function"), QStringLiteral("if"),     QStringLiteral("else"),
            QStringLiteral("for"),      QStringLiteral("while"),  QStringLiteral("repeat"),
            QStringLiteral("break"),    QStringLiteral("next"),   QStringLiteral("return"),
            QStringLiteral("in"),       QStringLiteral("TRUE"),   QStringLiteral("FALSE"),
            QStringLiteral("NULL"),     QStringLiteral("Inf"),    QStringLiteral("NaN"),
            QStringLiteral("library"),  QStringLiteral("require"), QStringLiteral("source"),
            QStringLiteral("print"),    QStringLiteral("cat")};
}

QStringList pythonKeywords()
{
    return {QStringLiteral("and"),      QStringLiteral("as"),       QStringLiteral("assert"),
            QStringLiteral("async"),    QStringLiteral("await"),    QStringLiteral("break"),
            QStringLiteral("class"),    QStringLiteral("continue"), QStringLiteral("def"),
            QStringLiteral("del"),      QStringLiteral("elif"),     QStringLiteral("else"),
            QStringLiteral("except"),   QStringLiteral("finally"),  QStringLiteral("for"),
            QStringLiteral("from"),     QStringLiteral("global"),   QStringLiteral("if"),
            QStringLiteral("import"),   QStringLiteral("in"),       QStringLiteral("is"),
            QStringLiteral("lambda"),   QStringLiteral("nonlocal"), QStringLiteral("not"),
            QStringLiteral("or"),       QStringLiteral("pass"),     QStringLiteral("raise"),
            QStringLiteral("return"),   QStringLiteral("try"),      QStringLiteral("while"),
            QStringLiteral("with"),     QStringLiteral("yield"),    QStringLiteral("match"),
            QStringLiteral("case"),     QStringLiteral("self"),     QStringLiteral("None"),
            QStringLiteral("True"),     QStringLiteral("False")};
}

QStringList shellKeywords()
{
    return {QStringLiteral("if"),       QStringLiteral("then"),   QStringLiteral("else"),
            QStringLiteral("elif"),     QStringLiteral("fi"),     QStringLiteral("for"),
            QStringLiteral("while"),    QStringLiteral("until"),  QStringLiteral("do"),
            QStringLiteral("done"),     QStringLiteral("case"),   QStringLiteral("esac"),
            QStringLiteral("function"), QStringLiteral("select"), QStringLiteral("in"),
            QStringLiteral("return"),   QStringLiteral("exit"),   QStringLiteral("break"),
            QStringLiteral("continue"), QStringLiteral("export"), QStringLiteral("local"),
            QStringLiteral("readonly"), QStringLiteral("declare"), QStringLiteral("unset"),
            QStringLiteral("shift"),    QStringLiteral("source"), QStringLiteral("alias"),
            QStringLiteral("echo"),     QStringLiteral("printf"), QStringLiteral("read"),
            QStringLiteral("test"),     QStringLiteral("set")};
}

QStringList sqlKeywords()
{
    return {QStringLiteral("add"),      QStringLiteral("all"),      QStringLiteral("alter"),
            QStringLiteral("and"),      QStringLiteral("as"),       QStringLiteral("asc"),
            QStringLiteral("avg"),      QStringLiteral("between"),  QStringLiteral("by"),
            QStringLiteral("case"),     QStringLiteral("count"),    QStringLiteral("create"),
            QStringLiteral("delete"),   QStringLiteral("desc"),     QStringLiteral("distinct"),
            QStringLiteral("drop"),     QStringLiteral("exists"),   QStringLiteral("foreign"),
            QStringLiteral("from"),     QStringLiteral("group"),    QStringLiteral("having"),
            QStringLiteral("if"),       QStringLiteral("in"),       QStringLiteral("index"),
            QStringLiteral("inner"),    QStringLiteral("insert"),   QStringLiteral("into"),
            QStringLiteral("is"),       QStringLiteral("join"),     QStringLiteral("key"),
            QStringLiteral("left"),     QStringLiteral("like"),     QStringLiteral("limit"),
            QStringLiteral("max"),      QStringLiteral("min"),      QStringLiteral("not"),
            QStringLiteral("null"),     QStringLiteral("offset"),   QStringLiteral("on"),
            QStringLiteral("or"),       QStringLiteral("order"),    QStringLiteral("outer"),
            QStringLiteral("primary"),  QStringLiteral("references"), QStringLiteral("right"),
            QStringLiteral("select"),   QStringLiteral("set"),      QStringLiteral("sum"),
            QStringLiteral("table"),    QStringLiteral("then"),     QStringLiteral("union"),
            QStringLiteral("unique"),   QStringLiteral("update"),   QStringLiteral("values"),
            QStringLiteral("view"),     QStringLiteral("when"),     QStringLiteral("where")};
}

QStringList luaKeywords()
{
    return {QStringLiteral("and"),      QStringLiteral("break"),  QStringLiteral("do"),
            QStringLiteral("else"),     QStringLiteral("elseif"), QStringLiteral("end"),
            QStringLiteral("false"),    QStringLiteral("for"),    QStringLiteral("function"),
            QStringLiteral("goto"),     QStringLiteral("if"),     QStringLiteral("in"),
            QStringLiteral("local"),    QStringLiteral("nil"),    QStringLiteral("not"),
            QStringLiteral("or"),       QStringLiteral("repeat"), QStringLiteral("return"),
            QStringLiteral("then"),     QStringLiteral("true"),   QStringLiteral("until"),
            QStringLiteral("while"),    QStringLiteral("require"), QStringLiteral("self")};
}

QStringList cmakeKeywords()
{
    return {QStringLiteral("if"),         QStringLiteral("else"),        QStringLiteral("elseif"),
            QStringLiteral("endif"),      QStringLiteral("foreach"),     QStringLiteral("endforeach"),
            QStringLiteral("while"),      QStringLiteral("endwhile"),    QStringLiteral("function"),
            QStringLiteral("endfunction"), QStringLiteral("macro"),      QStringLiteral("endmacro"),
            QStringLiteral("set"),        QStringLiteral("unset"),       QStringLiteral("message"),
            QStringLiteral("project"),    QStringLiteral("add_executable"), QStringLiteral("add_library"),
            QStringLiteral("add_subdirectory"), QStringLiteral("target_link_libraries"),
            QStringLiteral("target_include_directories"), QStringLiteral("target_compile_options"),
            QStringLiteral("include"),    QStringLiteral("include_directories"), QStringLiteral("find_package"),
            QStringLiteral("find_library"), QStringLiteral("option"),     QStringLiteral("list"),
            QStringLiteral("string"),     QStringLiteral("file"),        QStringLiteral("return"),
            QStringLiteral("install"),    QStringLiteral("configure_file"), QStringLiteral("add_definitions")};
}

QStringList asmKeywords()
{
    return {QStringLiteral("mov"),   QStringLiteral("mvn"),    QStringLiteral("ldr"),
            QStringLiteral("str"),   QStringLiteral("ldrb"),   QStringLiteral("strb"),
            QStringLiteral("ldrh"),  QStringLiteral("strh"),   QStringLiteral("push"),
            QStringLiteral("pop"),   QStringLiteral("add"),    QStringLiteral("sub"),
            QStringLiteral("mul"),   QStringLiteral("div"),    QStringLiteral("and"),
            QStringLiteral("orr"),   QStringLiteral("eor"),    QStringLiteral("lsl"),
            QStringLiteral("lsr"),   QStringLiteral("asr"),    QStringLiteral("cmp"),
            QStringLiteral("tst"),   QStringLiteral("beq"),    QStringLiteral("bne"),
            QStringLiteral("bl"),    QStringLiteral("bx"),     QStringLiteral("b"),
            QStringLiteral("nop"),   QStringLiteral("ret"),    QStringLiteral("call"),
            QStringLiteral("jmp"),   QStringLiteral("lea"),    QStringLiteral("section"),
            QStringLiteral("global"), QStringLiteral("word"),  QStringLiteral("byte"),
            QStringLiteral("text"),  QStringLiteral("data")};
}

} // namespace

SyntaxHighlighter::SyntaxHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document)
{
    m_keywordFormat.setForeground(QColor(0x00, 0x00, 0xff));
    m_keywordFormat.setFontWeight(QFont::Bold);

    m_typeFormat.setForeground(QColor(0x00, 0x00, 0x8b));
    m_typeFormat.setFontWeight(QFont::Bold);

    m_numberFormat.setForeground(QColor(0x09, 0x86, 0x58));

    m_stringFormat.setForeground(QColor(0xa3, 0x15, 0x15));

    m_commentFormat.setForeground(QColor(0x00, 0x80, 0x00));
    m_commentFormat.setFontItalic(true);

    m_preprocessorFormat.setForeground(QColor(0x80, 0x00, 0x80));

    m_tagFormat.setForeground(QColor(0x00, 0x00, 0xff));
    m_tagFormat.setFontWeight(QFont::Bold);

    m_attributeFormat.setForeground(QColor(0x7f, 0x00, 0x7f));
}

void SyntaxHighlighter::reset()
{
    m_rules.clear();
    m_blockStart.clear();
    m_blockEnd.clear();
}

void SyntaxHighlighter::addRule(const QString &pattern, const QTextCharFormat &format,
                                bool caseInsensitive)
{
    QRegularExpression re(pattern);
    if (caseInsensitive)
        re.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
    m_rules.append({re, format});
}

void SyntaxHighlighter::addKeywords(const QStringList &keywords, const QTextCharFormat &format,
                                    bool caseInsensitive)
{
    for (const QString &keyword : keywords)
        addRule(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(keyword)), format,
                caseInsensitive);
}

void SyntaxHighlighter::addQuotedStrings()
{
    addRule(QStringLiteral("\"([^\"\\\\]|\\\\.)*\""), m_stringFormat);
    addRule(QStringLiteral("'([^'\\\\]|\\\\.)*'"), m_stringFormat);
}

void SyntaxHighlighter::addNumbers()
{
    addRule(QStringLiteral("\\b(0[xX][0-9a-fA-F]+|[0-9]+(\\.[0-9]+)?[uUlLfF]*)\\b"),
            m_numberFormat);
}

void SyntaxHighlighter::buildCpp()
{
    buildCLike(cppKeywords(), cppTypes());
    // Preprocessor directives and header files (C/C++ family only, so Ruby/Perl # comments are not misread)
    addRule(QStringLiteral("^\\s*#\\s*\\w+"), m_preprocessorFormat);
    addRule(QStringLiteral("<[A-Za-z0-9_./\\-]+>"), m_preprocessorFormat);
}

void SyntaxHighlighter::buildCLike(const QStringList &keywords, const QStringList &types)
{
    addKeywords(keywords, m_keywordFormat);
    addKeywords(types, m_typeFormat);
    addNumbers();
    addRule(QStringLiteral("\\$[A-Za-z_][A-Za-z0-9_]*"), m_attributeFormat);
    addQuotedStrings();
    addRule(QStringLiteral("//.*"), m_commentFormat);
    m_blockStart = QStringLiteral("/*");
    m_blockEnd = QStringLiteral("*/");
}

void SyntaxHighlighter::buildPython()
{
    addKeywords(pythonKeywords(), m_keywordFormat);
    addNumbers();
    addRule(QStringLiteral("\"([^\"\\\\]|\\\\.)*\""), m_stringFormat);
    addRule(QStringLiteral("'([^'\\\\]|\\\\.)*'"), m_stringFormat);
    addRule(QStringLiteral("#.*"), m_commentFormat);
}

void SyntaxHighlighter::buildShell()
{
    addKeywords(shellKeywords(), m_keywordFormat);
    addNumbers();
    addRule(QStringLiteral("\\$\\{[^}]*\\}|\\$[A-Za-z_][A-Za-z0-9_]*|\\$[0-9@*#?$!]"),
            m_attributeFormat);
    addQuotedStrings();
    addRule(QStringLiteral("#.*"), m_commentFormat);
}

void SyntaxHighlighter::buildConfig(const QString &lineMarker)
{
    addKeywords({QStringLiteral("true"), QStringLiteral("false"), QStringLiteral("null"),
                 QStringLiteral("yes"), QStringLiteral("no"), QStringLiteral("on"),
                 QStringLiteral("off")},
                m_keywordFormat, /*caseInsensitive=*/true);
    addRule(QStringLiteral("^\\s*[\\w.\\-]+(?=\\s*[:=])"), m_tagFormat);
    addNumbers();
    addQuotedStrings();
    addRule(QRegularExpression::escape(lineMarker) + QStringLiteral(".*"), m_commentFormat);
}

void SyntaxHighlighter::buildJson()
{
    addRule(QStringLiteral("\\b(true|false|null)\\b"), m_keywordFormat);
    addNumbers();
    addRule(QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\""), m_stringFormat);
    // Key rules come after strings so they override the color shown for keys
    addRule(QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\"\\s*:"), m_tagFormat);
}

void SyntaxHighlighter::buildMarkup()
{
    addRule(QStringLiteral("<\\?[^?]*\\?>"), m_preprocessorFormat);
    addRule(QStringLiteral("<!DOCTYPE[^>]*>"), m_preprocessorFormat);
    addRule(QStringLiteral("</?[A-Za-z_:][\\w:.-]*"), m_tagFormat);
    addRule(QStringLiteral("/?>"), m_tagFormat);
    addRule(QStringLiteral("\\b[A-Za-z_:][\\w:.-]*(?=\\s*=)"), m_attributeFormat);
    addRule(QStringLiteral("\"[^\"]*\"|'[^']*'"), m_stringFormat);
    addRule(QStringLiteral("&\\w+;|&#\\d+;"), m_preprocessorFormat);
    m_blockStart = QStringLiteral("<!--");
    m_blockEnd = QStringLiteral("-->");
}

void SyntaxHighlighter::buildMarkdown()
{
    addRule(QStringLiteral("^#{1,6}\\s.*$"), m_tagFormat);          // heading
    addRule(QStringLiteral("\\*\\*[^*\\n]+\\*\\*"), m_typeFormat);   // bold
    addRule(QStringLiteral("`[^`\\n]+`"), m_stringFormat);           // inline code
    addRule(QStringLiteral("\\[[^\\]\\n]*\\]\\([^)\\n]*\\)"), m_attributeFormat); // link
    addRule(QStringLiteral("^\\s*>\\s?.*$"), m_commentFormat);       // quote
    m_blockStart = QStringLiteral("```");                            // fenced code block
    m_blockEnd = QStringLiteral("```");
}

void SyntaxHighlighter::buildSql()
{
    addKeywords(sqlKeywords(), m_keywordFormat, /*caseInsensitive=*/true);
    addNumbers();
    addRule(QStringLiteral("'([^']|'')*'"), m_stringFormat);
    addRule(QStringLiteral("\"[^\"]*\""), m_attributeFormat);
    addRule(QStringLiteral("--.*"), m_commentFormat);
    m_blockStart = QStringLiteral("/*");
    m_blockEnd = QStringLiteral("*/");
}

void SyntaxHighlighter::buildLua()
{
    addKeywords(luaKeywords(), m_keywordFormat);
    addNumbers();
    addQuotedStrings();
    addRule(QStringLiteral("--(?!\\[\\[).*"), m_commentFormat);
    m_blockStart = QStringLiteral("--[[");
    m_blockEnd = QStringLiteral("]]");
}

void SyntaxHighlighter::buildMake()
{
    addRule(QStringLiteral("^[\\w./%$()\\-]+\\s*:(?!=)"), m_tagFormat); // target
    addRule(QStringLiteral("\\$\\([^)]*\\)|\\$\\{[^}]*\\}|\\$[A-Za-z_]"), m_attributeFormat);
    addQuotedStrings();
    addRule(QStringLiteral("#.*"), m_commentFormat);
}

void SyntaxHighlighter::buildAssembly()
{
    addRule(QStringLiteral("^\\s*[A-Za-z_.$][\\w.$]*:"), m_tagFormat); // label
    addKeywords(asmKeywords(), m_keywordFormat, /*caseInsensitive=*/true);
    addNumbers();
    addQuotedStrings();
    addRule(QStringLiteral("[#;@].*"), m_commentFormat);
}

void SyntaxHighlighter::buildCmake()
{
    addKeywords(cmakeKeywords(), m_keywordFormat, /*caseInsensitive=*/true);
    addRule(QStringLiteral("\\$\\{[^}]*\\}"), m_attributeFormat);
    addNumbers();
    addQuotedStrings();
    addRule(QStringLiteral("#.*"), m_commentFormat);
}

void SyntaxHighlighter::setLanguageForFile(const QString &fileName)
{
    reset();

    const QFileInfo info(fileName);
    // A Makefile without a suffix is highlighted with Makefile syntax
    if (info.fileName().compare(QLatin1String("Makefile"), Qt::CaseInsensitive) == 0) {
        buildMake();
        rehighlight();
        return;
    }
    // CMakeLists.txt carries a txt suffix, so the file name is needed to pick the CMake rules
    if (info.fileName().compare(QLatin1String("CMakeLists.txt"), Qt::CaseInsensitive) == 0) {
        buildCmake();
        rehighlight();
        return;
    }

    const QString suffix = info.suffix().toLower();
    if (suffix.isEmpty()) {
        rehighlight();
        return;
    }

    const auto in = [&suffix](const QStringList &list) { return list.contains(suffix); };

    if (in({QStringLiteral("c"), QStringLiteral("h"), QStringLiteral("cc"),
            QStringLiteral("cpp"), QStringLiteral("cxx"), QStringLiteral("hpp"),
            QStringLiteral("hh"), QStringLiteral("hxx"), QStringLiteral("inl"),
            QStringLiteral("ipp"), QStringLiteral("m"), QStringLiteral("mm")})) {
        buildCpp();
    } else if (suffix == QLatin1String("java")) {
        buildCLike(javaKeywords());
    } else if (in({QStringLiteral("kt"), QStringLiteral("kts")})) {
        buildCLike(kotlinKeywords());
    } else if (suffix == QLatin1String("cs")) {
        buildCLike(csharpKeywords());
    } else if (suffix == QLatin1String("go")) {
        buildCLike(goKeywords());
    } else if (suffix == QLatin1String("rs")) {
        buildCLike(rustKeywords());
    } else if (suffix == QLatin1String("swift")) {
        buildCLike(swiftKeywords());
    } else if (suffix == QLatin1String("php")) {
        buildCLike(phpKeywords());
    } else if (suffix == QLatin1String("rb")) {
        buildCLike(rubyKeywords());
    } else if (in({QStringLiteral("pl"), QStringLiteral("pm")})) {
        buildCLike(perlKeywords());
    } else if (suffix == QLatin1String("r")) {
        buildCLike(rKeywords());
    } else if (in({QStringLiteral("js"), QStringLiteral("jsx"), QStringLiteral("ts"),
                   QStringLiteral("tsx"), QStringLiteral("mjs"), QStringLiteral("cjs"),
                   QStringLiteral("vue")})) {
        buildCLike(jsKeywords());
    } else if (in({QStringLiteral("py"), QStringLiteral("pyw")})) {
        buildPython();
    } else if (in({QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("zsh"),
                   QStringLiteral("ksh"), QStringLiteral("bashrc")})) {
        buildShell();
    } else if (suffix == QLatin1String("sql")) {
        buildSql();
    } else if (suffix == QLatin1String("lua")) {
        buildLua();
    } else if (suffix == QLatin1String("json")) {
        buildJson();
    } else if (in({QStringLiteral("xml"), QStringLiteral("html"), QStringLiteral("htm"),
                   QStringLiteral("xhtml"), QStringLiteral("svg"), QStringLiteral("ui"),
                   QStringLiteral("plist"), QStringLiteral("xaml"), QStringLiteral("qrc"),
                   QStringLiteral("dtd"), QStringLiteral("xsl")})) {
        buildMarkup();
    } else if (in({QStringLiteral("md"), QStringLiteral("markdown"), QStringLiteral("rst")})) {
        buildMarkdown();
    } else if (in({QStringLiteral("cmake")})) {
        buildCmake();
    } else if (in({QStringLiteral("mk"), QStringLiteral("mak")})) {
        buildMake();
    } else if (in({QStringLiteral("s"), QStringLiteral("asm")})) {
        buildAssembly();
    } else if (in({QStringLiteral("yaml"), QStringLiteral("yml"), QStringLiteral("toml"),
                   QStringLiteral("properties")})) {
        buildConfig(QStringLiteral("#"));
    } else if (in({QStringLiteral("ini"), QStringLiteral("cfg"), QStringLiteral("conf")})) {
        buildConfig(QStringLiteral("#"));
    } else if (in({QStringLiteral("gradle"), QStringLiteral("groovy"), QStringLiteral("scala")})) {
        buildCLike(javaKeywords());
    } else if (in({QStringLiteral("css"), QStringLiteral("scss"), QStringLiteral("less")})) {
        addRule(QStringLiteral("/\\*.*\\*/"), m_commentFormat);
        addRule(QStringLiteral("[.#][A-Za-z_][\\w-]*"), m_tagFormat);
        addRule(QStringLiteral("\\b[a-z-]+(?=\\s*:)"), m_attributeFormat);
        addRule(QStringLiteral("#[0-9a-fA-F]{3,8}\\b"), m_numberFormat);
        addQuotedStrings();
        m_blockStart = QStringLiteral("/*");
        m_blockEnd = QStringLiteral("*/");
    }

    rehighlight();
}

void SyntaxHighlighter::applyFormat(int start, int length, const QTextCharFormat &format)
{
    if (start < 0 || length <= 0)
        return;
    m_appliedFormats.append(AppliedFormat{start, length, format});
    setFormat(start, length, format);
}

// Format from the last application over index. The last match is used, consistent with Qt's
// last-writer-wins overlap semantics, so an emoji inherits the higher-priority format (e.g. block comment).
QTextCharFormat SyntaxHighlighter::coveringFormat(int index) const
{
    for (int i = m_appliedFormats.size() - 1; i >= 0; --i) {
        const AppliedFormat &applied = m_appliedFormats.at(i);
        if (index >= applied.start && index < applied.start + applied.length)
            return applied.format;
    }
    return QTextCharFormat();
}

void SyntaxHighlighter::highlightBlock(const QString &text)
{
    // clear() keeps the capacity, so only the first block allocates
    m_appliedFormats.clear();

    for (const Rule &rule : m_rules) {
        QRegularExpressionMatchIterator it = rule.pattern.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            applyFormat(match.capturedStart(), match.capturedLength(), rule.format);
        }
    }

    // Block comments must be applied before emoji: emoji inherit the comment foreground
    if (!m_blockStart.isEmpty())
        highlightBlockComment(text);

    // Emoji are language-independent: one pass for every file type (a single scan when there are none)
    highlightEmoji(text);
}

void SyntaxHighlighter::highlightBlockComment(const QString &text)
{
    // Block comments: cross-line state travels via previousBlockState
    setCurrentBlockState(0);

    // An unclosed block comment on the previous line continues here, so column 0 is already inside it
    bool inComment = (previousBlockState() == 1);
    int searchPos = 0;

    while (true) {
        int startIndex = searchPos;
        if (!inComment) {
            startIndex = text.indexOf(m_blockStart, searchPos);
            if (startIndex < 0)
                break;
            // Skip the terminator itself, so "/*/" is not read as already closed
            searchPos = startIndex + m_blockStart.size();
        }

        const int endIndex = text.indexOf(m_blockEnd, searchPos);
        if (endIndex < 0) {
            // Unclosed: the rest of the line is a comment and the state carries to the next line
            setCurrentBlockState(1);
            applyFormat(startIndex, text.length() - startIndex, m_commentFormat);
            break;
        }

        applyFormat(startIndex, endIndex + m_blockEnd.size() - startIndex, m_commentFormat);
        searchPos = endIndex + m_blockEnd.size();
        inComment = false;
    }
}

void SyntaxHighlighter::highlightEmoji(const QString &text)
{
    const QString family = EmojiFont::colorEmojiFamily();
    if (family.isEmpty() || text.isEmpty())
        return;

    // Only the font family is replaced on the formats already covering this range: the string/comment
    // foreground and background are kept.
    // Overwriting with a font-family-only format would drop one side's color on overlapping ranges.
    EmojiFont::forEachRun(text, [this, &family](int start, int length) {
        QTextCharFormat format = coveringFormat(start);
        format.setFontFamilies(QStringList{family});
        applyFormat(start, length, format);
    });
}
