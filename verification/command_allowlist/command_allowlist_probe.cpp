// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0
//
// 命令行探针：命令白名单的匹配语义（整条命令 / git 只读子命令两级粒度）、
// 两级放行与过期淘汰。
// 不依赖 Widgets，配置文件写到 QStandardPaths 的测试目录（~/.qttest/...），
// 不会污染真实配置。
//
// 用法：./command_allowlist_probe

#include "CommandAllowList.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTextStream>

static int gFailures = 0;

static void check(bool ok, const QString &what)
{
    QTextStream out(stdout);
    out << (ok ? QStringLiteral("  PASS ") : QStringLiteral("  FAIL ")) << what << "\n";
    out.flush();
    if (!ok)
        ++gFailures;
}

// 分组标题单独走一个立即刷新的流：QTextStream 的 const char* 重载按 Latin-1 解释，
// 中文必须用 QString，否则会写出双重编码的乱码；同时避免标题被缓冲到结尾才出现。
static void section(const QString &title)
{
    QTextStream out(stdout);
    out << title << "\n";
    out.flush();
}

static QString makeProjectDir(const QString &name)
{
    const QString path = QDir::temp().filePath(QStringLiteral("handhammer-allowlist-probe/") + name);
    QDir().mkpath(path);
    return QFileInfo(path).canonicalFilePath();
}

static CommandAllowList makeList(const QString &root)
{
    CommandAllowList list;
    list.setProjectRoot(root);
    return list;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("HandHammer"));
    app.setApplicationName(QStringLiteral("handhammer_command_allowlist_probe"));
    // 配置文件写到测试目录，避免探针改写真实的白名单
    QStandardPaths::setTestModeEnabled(true);
    // 「放行所有命令」开关存 QSettings：切到测试目录下的 INI，同样不碰真实配置
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                       QDir::temp().filePath(QStringLiteral("handhammer-allowlist-probe/config")));

    const QString storePath = CommandAllowList::storagePath();
    QDir().mkpath(QFileInfo(storePath).absolutePath());
    QFile::remove(storePath);

    const QString rootA = makeProjectDir(QStringLiteral("projectA"));
    const QString rootB = makeProjectDir(QStringLiteral("projectB"));

    section(QStringLiteral("== 匹配键 =="));
    check(CommandAllowList::makeKey(QStringLiteral("git"), QStringList{QStringLiteral("a b")}, rootA)
              != CommandAllowList::makeKey(QStringLiteral("git"),
                                           QStringList{QStringLiteral("a"), QStringLiteral("b")},
                                           rootA),
          QStringLiteral("含空格的单个参数不会被拆成两个后混为一谈"));
    check(CommandAllowList::makeKey(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA)
              != CommandAllowList::makeKey(QStringLiteral("git"),
                                           QStringList{QStringLiteral("status"), QString()}, rootA),
          QStringLiteral("空参数与缺参数是不同的键"));
    check(CommandAllowList::makeKey(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA)
              == CommandAllowList::makeKey(QStringLiteral("git"),
                                           QStringList{QStringLiteral("status")}, rootA),
          QStringLiteral("完全相同的命令得到同一个键"));

    section(QStringLiteral("== 放行粒度判定 =="));
    check(CommandAllowList::matchKind(QStringLiteral("git"), QStringList{QStringLiteral("status")})
              == CommandMatch::Subcommand,
          QStringLiteral("git status 是只读子命令，可按子命令粒度放行"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("log"), QStringLiteral("--oneline"),
                                                  QStringLiteral("-n"), QStringLiteral("20")})
              == CommandMatch::Subcommand,
          QStringLiteral("子命令之后的普通参数不影响粒度"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("commit"), QStringLiteral("-m"),
                                                  QStringLiteral("x")})
              == CommandMatch::Exact,
          QStringLiteral("写操作子命令仍要求整条命令完全一致"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("clean"), QStringLiteral("-fdx")})
              == CommandMatch::Exact,
          QStringLiteral("git clean 这类破坏性命令不被放宽"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("--no-pager"),
                                                  QStringLiteral("status")})
              == CommandMatch::Exact,
          QStringLiteral("子命令前带全局选项时不放宽（可换仓库或注入配置）"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("log"),
                                                  QStringLiteral("--exec-path=/tmp/evil")})
              == CommandMatch::Exact,
          QStringLiteral("--exec-path 让 git 执行外部程序，拒绝放宽"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("log"),
                                                  QStringLiteral("--git-dir=/tmp/other/.git")})
              == CommandMatch::Exact,
          QStringLiteral("--git-dir 换仓库，拒绝放宽"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("diff"), QStringLiteral("--output"),
                                                  QStringLiteral("/tmp/patch.diff")})
              == CommandMatch::Exact,
          QStringLiteral("--output 会写文件，拒绝放宽"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("log"),
                                                  QStringLiteral("--show-signature")})
              == CommandMatch::Exact,
          QStringLiteral("--show-signature 会执行 gpg，拒绝放宽"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("diff"),
                                                  QStringLiteral("--no-index")})
              == CommandMatch::Exact,
          QStringLiteral("--no-index 能读工程外的任意文件，拒绝放宽"));
    check(CommandAllowList::matchKind(QStringLiteral("git"),
                                      QStringList{QStringLiteral("log"), QStringLiteral("-p")})
              == CommandMatch::Subcommand,
          QStringLiteral("子命令后的 -p 是补丁输出，不误判为 --paginate"));
    check(CommandAllowList::matchKind(QStringLiteral("adb"),
                                      QStringList{QStringLiteral("devices")})
              == CommandMatch::Exact,
          QStringLiteral("非 git 程序不参与子命令放行"));

    section(QStringLiteral("== 会话级放行 =="));
    CommandAllowList list = makeList(rootA);
    check(!list.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA),
          QStringLiteral("未放行时任何命令都不命中"));
    list.remember(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA,
                  QStringLiteral("git status"), QStringLiteral("/usr/bin/git"),
                  CommandAllowScope::Session);
    check(list.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA),
          QStringLiteral("会话级放行后同一命令命中"));
    check(list.isAllowed(QStringLiteral("git"),
                         QStringList{QStringLiteral("status"), QStringLiteral("--short")}, rootA),
          QStringLiteral("git 只读子命令换参数仍命中（不再逐条弹窗）"));
    check(!list.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootB),
          QStringLiteral("工作目录不在当前工程内不命中"));
    check(list.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")},
                         rootA + QStringLiteral("/sub")),
          QStringLiteral("工程内子目录共享同一条放行（git 查询与目录无关）"));
    check(!list.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")},
                          QDir::temp().absolutePath()),
          QStringLiteral("工程根目录之外（上级目录）不继承放行"));
    check(!list.isAllowed(QStringLiteral("adb"), QStringList{QStringLiteral("status")}, rootA),
          QStringLiteral("程序名不同不命中"));

    list.touch(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA);
    check(list.entries().size() == 1 && list.entries().first().useCount == 2,
          QStringLiteral("命中后累计使用次数（实际：%1）")
              .arg(list.entries().isEmpty() ? -1 : list.entries().first().useCount));

    section(QStringLiteral("== git 子命令放行范围 =="));
    {
        CommandAllowList gitList = makeList(rootA);
        gitList.remember(QStringLiteral("git"),
                         QStringList{QStringLiteral("log"), QStringLiteral("--oneline")}, rootA,
                         QStringLiteral("git log --oneline"), QStringLiteral("/usr/bin/git"),
                         CommandAllowScope::Session);
        check(gitList.isAllowed(QStringLiteral("git"),
                                QStringList{QStringLiteral("log"), QStringLiteral("-n"),
                                            QStringLiteral("20")},
                                rootA),
              QStringLiteral("同一子命令换参数命中：git log -n 20"));
        check(gitList.isAllowed(QStringLiteral("git"),
                                QStringList{QStringLiteral("log"), QStringLiteral("--stat")},
                                rootA + QStringLiteral("/src")),
              QStringLiteral("同一子命令在工程内子目录命中"));
        check(!gitList.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("diff")}, rootA),
              QStringLiteral("换成另一个子命令不命中"));
        check(!gitList.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("push")}, rootA),
              QStringLiteral("写操作子命令不命中"));
        check(!gitList.isAllowed(QStringLiteral("git"),
                                 QStringList{QStringLiteral("log"),
                                             QStringLiteral("--output=/tmp/out.txt")},
                                 rootA),
              QStringLiteral("同一子命令但带 --output 不命中（退回逐条确认）"));
        check(!gitList.isAllowed(QStringLiteral("git"),
                                 QStringList{QStringLiteral("--no-pager"), QStringLiteral("log")},
                                 rootA),
              QStringLiteral("子命令前插全局选项不命中"));

        // 同一子命令只保留一条记录：换一组参数再确认，不应越堆越多
        gitList.remember(QStringLiteral("git"),
                         QStringList{QStringLiteral("log"), QStringLiteral("--stat")}, rootA,
                         QStringLiteral("git log --stat"), QStringLiteral("/usr/bin/git"),
                         CommandAllowScope::Session);
        check(gitList.sessionCount() == 1,
              QStringLiteral("同一子命令只保留一条记录（实际：%1）").arg(gitList.sessionCount()));
        check(gitList.entries().first().match == CommandMatch::Subcommand,
              QStringLiteral("条目记录了「按子命令放行」粒度"));
        check(gitList.entries().first().commandLine == QStringLiteral("git log --stat"),
              QStringLiteral("记录里保留最近一次确认的原始命令行"));
    }

    section(QStringLiteral("== 非 git 程序仍要求整条命令一致 =="));
    {
        CommandAllowList adbList = makeList(rootA);
        adbList.remember(QStringLiteral("adb"), QStringList{QStringLiteral("devices")}, rootA,
                         QStringLiteral("adb devices"), QStringLiteral("/usr/bin/adb"),
                         CommandAllowScope::Session);
        check(adbList.isAllowed(QStringLiteral("adb"), QStringList{QStringLiteral("devices")}, rootA),
              QStringLiteral("相同命令命中"));
        check(!adbList.isAllowed(QStringLiteral("adb"),
                                 QStringList{QStringLiteral("devices"), QStringLiteral("-l")},
                                 rootA),
              QStringLiteral("多一个参数就不命中（不做前缀匹配）"));
        check(!adbList.isAllowed(QStringLiteral("adb"), QStringList{QStringLiteral("devices")},
                                 rootA + QStringLiteral("/sub")),
              QStringLiteral("子目录不继承父目录的放行"));
    }

    list.clearSession();
    check(!list.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA),
          QStringLiteral("clearSession 后会话级放行立即失效"));

    section(QStringLiteral("== 永久条目 =="));
    CommandAllowList persistent;
    persistent.setProjectRoot(rootA);
    persistent.remember(QStringLiteral("adb"), QStringList{QStringLiteral("devices")}, rootA,
                       QStringLiteral("adb devices"), QStringLiteral("/usr/bin/adb"),
                       CommandAllowScope::Persistent);

    CommandAllowList reloaded;
    reloaded.setProjectRoot(rootA);
    check(reloaded.isAllowed(QStringLiteral("adb"), QStringList{QStringLiteral("devices")}, rootA),
          QStringLiteral("永久条目写盘后可被新实例载入"));

    CommandAllowList otherProject;
    otherProject.setProjectRoot(rootB);
    check(!otherProject.isAllowed(QStringLiteral("adb"), QStringList{QStringLiteral("devices")}, rootA),
          QStringLiteral("另一个工程看不到这条永久条目"));

    otherProject.remember(QStringLiteral("go"), QStringList{QStringLiteral("build")}, rootB,
                         QStringLiteral("go build"), QStringLiteral("/usr/bin/go"),
                         CommandAllowScope::Persistent);
    CommandAllowList checkA;
    checkA.setProjectRoot(rootA);
    check(checkA.isAllowed(QStringLiteral("adb"), QStringList{QStringLiteral("devices")}, rootA),
          QStringLiteral("写另一个工程不会丢掉已有工程的条目（读改写而非整体覆盖）"));

    section(QStringLiteral("== 永久条目的粒度落盘 =="));
    {
        CommandAllowList gitPersistent;
        gitPersistent.setProjectRoot(rootA);
        gitPersistent.remember(QStringLiteral("git"), QStringList{QStringLiteral("status")}, rootA,
                              QStringLiteral("git status"), QStringLiteral("/usr/bin/git"),
                              CommandAllowScope::Persistent);
        CommandAllowList gitReloaded;
        gitReloaded.setProjectRoot(rootA);
        check(gitReloaded.isAllowed(QStringLiteral("git"),
                                    QStringList{QStringLiteral("status"),
                                                QStringLiteral("--short")},
                                    rootA),
              QStringLiteral("子命令粒度随永久条目一起落盘"));
        check(!gitReloaded.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("push")},
                                     rootA),
              QStringLiteral("重新载入后写操作子命令仍不命中"));
        gitReloaded.clearAll();
    }

    section(QStringLiteral("== 移除与清空 =="));
    const int before = checkA.entries().size();
    checkA.removeAt(0);
    check(checkA.entries().size() == before - 1, QStringLiteral("removeAt 移除一条"));
    CommandAllowList reloadedAfterRemove;
    reloadedAfterRemove.setProjectRoot(rootA);
    check(reloadedAfterRemove.entries().size() == before - 1,
          QStringLiteral("移除后的永久条目同步落盘"));

    section(QStringLiteral("== 程序分级 =="));
    check(CommandAllowList::isScriptHostingProgram(QStringLiteral("make"))
              && CommandAllowList::isScriptHostingProgram(QStringLiteral("gradlew"))
              && CommandAllowList::isScriptHostingProgram(QStringLiteral("npm")),
          QStringLiteral("构建类程序会执行工程内脚本，归为一类"));
    check(!CommandAllowList::isScriptHostingProgram(QStringLiteral("git"))
              && !CommandAllowList::isScriptHostingProgram(QStringLiteral("adb")),
          QStringLiteral("查询类程序不在此列，可直接永久放行"));

    section(QStringLiteral("== 命令风险分级 =="));
    {
        const auto risk = [](const QString &program, const QStringList &args) {
            return CommandAllowList::assessRisk(program, args).level;
        };

        check(risk(QStringLiteral("git"), {QStringLiteral("status")}) == CommandRisk::Low,
              QStringLiteral("git status 只读，低风险"));
        check(risk(QStringLiteral("git"),
                   {QStringLiteral("log"), QStringLiteral("--oneline"), QStringLiteral("-n"),
                    QStringLiteral("20")})
                  == CommandRisk::Low,
              QStringLiteral("git log 只读，低风险"));
        check(risk(QStringLiteral("git"),
                   {QStringLiteral("--no-pager"), QStringLiteral("log")})
                  == CommandRisk::Low,
              QStringLiteral("--no-pager 不影响只读判定"));
        check(risk(QStringLiteral("git"), {QStringLiteral("branch"), QStringLiteral("--list")})
                  == CommandRisk::Low,
              QStringLiteral("git branch --list 只读，低风险"));
        check(risk(QStringLiteral("git"),
                   {QStringLiteral("config"), QStringLiteral("--get"),
                    QStringLiteral("user.name")})
                  == CommandRisk::Low,
              QStringLiteral("git config --get 只读，低风险"));
        check(risk(QStringLiteral("git"),
                   {QStringLiteral("diff"), QStringLiteral("--output=/tmp/x.patch")})
                  == CommandRisk::Medium,
              QStringLiteral("只读子命令带 --output 写文件，升为中风险"));

        check(risk(QStringLiteral("git"), {QStringLiteral("add"), QStringLiteral("-A")})
                  == CommandRisk::Medium,
              QStringLiteral("git add 会改索引，中风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("commit"), QStringLiteral("-m"),
                                           QStringLiteral("x")})
                  == CommandRisk::Medium,
              QStringLiteral("git commit 会改仓库，中风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("push")}) == CommandRisk::High,
              QStringLiteral("git push 会联网，高风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("reset"), QStringLiteral("--hard")})
                  == CommandRisk::High,
              QStringLiteral("git reset --hard 会丢改动，高风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("clean"), QStringLiteral("-fd")})
                  == CommandRisk::High,
              QStringLiteral("git clean -fd 会删文件，高风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("branch"), QStringLiteral("-D"),
                                           QStringLiteral("old")})
                  == CommandRisk::High,
              QStringLiteral("git branch -D 会删分支，高风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("config"), QStringLiteral("--global"),
                                           QStringLiteral("user.name"), QStringLiteral("x")})
                  == CommandRisk::High,
              QStringLiteral("git config --global 会改本机配置，高风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("checkout"), QStringLiteral(".")})
                  == CommandRisk::High,
              QStringLiteral("git checkout . 会覆盖工作区，高风险"));
        check(risk(QStringLiteral("git"), {QStringLiteral("-c"), QStringLiteral("alias.x=!sh"),
                                           QStringLiteral("status")})
                  == CommandRisk::High,
              QStringLiteral("子命令前注入别名可执行任意命令，高风险"));

        check(risk(QStringLiteral("python3"), {QStringLiteral("-V")}) == CommandRisk::Low,
              QStringLiteral("python3 -V 只读，低风险"));
        check(risk(QStringLiteral("python3"), {QStringLiteral("script.py")})
                  == CommandRisk::Medium,
              QStringLiteral("python3 脚本会执行工程代码，中风险"));
        check(risk(QStringLiteral("python3"), {QStringLiteral("-m"), QStringLiteral("pytest")})
                  == CommandRisk::Medium,
              QStringLiteral("python3 -m pytest 跑测试，中风险"));
        check(risk(QStringLiteral("python3"), {QStringLiteral("-c"), QStringLiteral("print(1)")})
                  == CommandRisk::High,
              QStringLiteral("python3 -c 执行任意代码，高风险"));
        check(risk(QStringLiteral("python3"), {QStringLiteral("-m"), QStringLiteral("pip"),
                                               QStringLiteral("install"), QStringLiteral("x")})
                  == CommandRisk::High,
              QStringLiteral("python3 -m pip 会联网安装，高风险"));
        check(risk(QStringLiteral("python3"), {}) == CommandRisk::High,
              QStringLiteral("无参数进入交互式解释器，高风险"));

        check(risk(QStringLiteral("cmake"), {QStringLiteral("--build"), QStringLiteral("build")})
                  == CommandRisk::Medium,
              QStringLiteral("cmake --build 会构建工程，中风险"));
        check(risk(QStringLiteral("cmake"), {QStringLiteral("-P"), QStringLiteral("x.cmake")})
                  == CommandRisk::High,
              QStringLiteral("cmake -P 执行脚本，高风险"));
        check(risk(QStringLiteral("ctest"), {QStringLiteral("-N")}) == CommandRisk::Low,
              QStringLiteral("ctest -N 只列用例，低风险"));
        check(risk(QStringLiteral("make"), {QStringLiteral("install")}) == CommandRisk::High,
              QStringLiteral("make install 写系统目录，高风险"));

        check(risk(QStringLiteral("adb"), {QStringLiteral("devices")}) == CommandRisk::Low,
              QStringLiteral("adb devices 只读，低风险"));
        check(risk(QStringLiteral("adb"), {QStringLiteral("shell")}) == CommandRisk::High,
              QStringLiteral("adb shell 可执行设备端命令，高风险"));
    }

    section(QStringLiteral("== 破坏性命令识别（放行所有命令时仍需确认） =="));
    {
        const auto danger = [](const QString &program, const QStringList &args) {
            return CommandAllowList::isDangerousCommand(program, args);
        };

        check(danger(QStringLiteral("rm"), {QStringLiteral("-rf"), QStringLiteral("build")}),
              QStringLiteral("rm -rf 是破坏性命令"));
        check(danger(QStringLiteral("rm"), {QStringLiteral("-fr"), QStringLiteral("x")}),
              QStringLiteral("rm -fr 是破坏性命令"));
        check(danger(QStringLiteral("/bin/rm"), {QStringLiteral("x")}),
              QStringLiteral("按 basename 识别路径形式的 rm"));
        check(danger(QStringLiteral("mkfs.ext4"), {QStringLiteral("/dev/sda1")}),
              QStringLiteral("mkfs 系列会销毁设备"));
        check(danger(QStringLiteral("dd"), {QStringLiteral("if=/dev/zero")}),
              QStringLiteral("dd 是破坏性命令"));
        check(danger(QStringLiteral("sudo"), {QStringLiteral("make")}),
              QStringLiteral("提权命令需要确认"));
        check(danger(QStringLiteral("chmod"), {QStringLiteral("-R"), QStringLiteral("777"),
                                              QStringLiteral(".")}),
              QStringLiteral("递归改权限需要确认"));
        check(!danger(QStringLiteral("chmod"), {QStringLiteral("+x"), QStringLiteral("a.sh")}),
              QStringLiteral("单文件改权限不在此列"));
        check(danger(QStringLiteral("git"), {QStringLiteral("reset"), QStringLiteral("--hard")}),
              QStringLiteral("git reset --hard 会丢改动"));
        check(danger(QStringLiteral("git"), {QStringLiteral("clean"), QStringLiteral("-fdx")}),
              QStringLiteral("git clean -fdx 会删文件"));
        check(!danger(QStringLiteral("git"), {QStringLiteral("clean"), QStringLiteral("-n")}),
              QStringLiteral("git clean -n 只是演练，不拦"));
        check(!danger(QStringLiteral("git"), {QStringLiteral("push")}),
              QStringLiteral("普通 git push 不算破坏性"));
        check(danger(QStringLiteral("git"), {QStringLiteral("push"), QStringLiteral("--force")}),
              QStringLiteral("Force push rewrites the remote history"));
        check(danger(QStringLiteral("find"), {QStringLiteral("."), QStringLiteral("-delete")}),
              QStringLiteral("find -delete 会删文件"));
        check(!danger(QStringLiteral("find"), {QStringLiteral("."), QStringLiteral("-name"),
                                               QStringLiteral("x")}),
              QStringLiteral("普通 find 查询不拦"));

        // 构建/测试类命令必须放行，否则「放行所有命令」对日常开发没有意义
        check(!danger(QStringLiteral("ninja"), {QStringLiteral("-C"), QStringLiteral("build")}),
              QStringLiteral("ninja 构建不拦"));
        check(!danger(QStringLiteral("cmake"), {QStringLiteral("--build"),
                                                QStringLiteral("build")}),
              QStringLiteral("cmake --build 不拦"));
        check(!danger(QStringLiteral("ctest"), {QStringLiteral("--output-on-failure")}),
              QStringLiteral("ctest 不拦"));
        check(!danger(QStringLiteral("git"), {QStringLiteral("status")}),
              QStringLiteral("git status 不拦"));
    }

    section(QStringLiteral("== 放行所有命令开关 =="));
    {
        CommandAllowList toggled = makeList(rootA);
        toggled.setAllowAllCommands(true);
        CommandAllowList reloaded = makeList(rootA);
        check(reloaded.allowAllCommands(),
              QStringLiteral("开关写入后新实例读到开启状态"));
        toggled.setAllowAllCommands(false);
        check(!reloaded.allowAllCommands(),
              QStringLiteral("关闭后新实例读到关闭状态"));
    }

    section(QStringLiteral("== 未打开工程 =="));
    CommandAllowList noProject;
    noProject.remember(QStringLiteral("git"), QStringList{QStringLiteral("status")},
                       QStringLiteral("/tmp"), QStringLiteral("git status"), QString(),
                       CommandAllowScope::Session);
    check(!noProject.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")},
                               QStringLiteral("/tmp")),
          QStringLiteral("没有打开工程时不记录任何放行"));
    check(!CommandAllowList::storagePath().startsWith(rootA),
          QStringLiteral("白名单不写在工程目录里（避免仓库自带的清单给自己授权）"));

    section(QStringLiteral("== 过期淘汰 =="));
    {
        const QString rootC = makeProjectDir(QStringLiteral("projectC"));
        const QDateTime old = QDateTime::currentDateTime().addDays(
            -(CommandAllowList::kExpireDays + 10));
        // 老版本写下的条目没有 match 字段：必须按「整条命令」解释
        QJsonObject expired;
        expired.insert(QStringLiteral("program"), QStringLiteral("git"));
        expired.insert(QStringLiteral("args"), QJsonArray{QStringLiteral("status")});
        expired.insert(QStringLiteral("workdir"), rootC);
        expired.insert(QStringLiteral("command"), QStringLiteral("git status"));
        expired.insert(QStringLiteral("added_at"), old.toString(Qt::ISODate));
        expired.insert(QStringLiteral("last_used_at"), old.toString(Qt::ISODate));
        expired.insert(QStringLiteral("use_count"), 12);

        QJsonObject project;
        project.insert(QStringLiteral("root"), rootC);
        project.insert(QStringLiteral("entries"), QJsonArray{expired});
        QJsonObject store;
        store.insert(QStringLiteral("version"), 1);
        store.insert(QStringLiteral("projects"), QJsonObject{{rootC, project}});

        QFile file(storePath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(QJsonDocument(store).toJson(QJsonDocument::Indented));
            file.close();
        }

        CommandAllowList expiredList;
        expiredList.setProjectRoot(rootC);
        check(expiredList.persistentCount() == 0,
              QStringLiteral("超过 %1 天未使用的永久条目在载入时被丢弃")
                  .arg(CommandAllowList::kExpireDays));
        check(!expiredList.isAllowed(QStringLiteral("git"), QStringList{QStringLiteral("status")},
                                     rootC),
              QStringLiteral("过期条目不再自动放行"));
    }

    section(QStringLiteral("== 老条目升级后不被放大 =="));
    {
        // 没有 match 字段的旧条目（例如 git log --oneline）按整条命令解释：
        // 升级到本版本后不能因为「git 只读子命令」而突然覆盖别的参数
        const QString rootD = makeProjectDir(QStringLiteral("projectD"));
        QJsonObject legacy;
        legacy.insert(QStringLiteral("program"), QStringLiteral("git"));
        legacy.insert(QStringLiteral("args"),
                      QJsonArray{QStringLiteral("log"), QStringLiteral("--oneline")});
        legacy.insert(QStringLiteral("workdir"), rootD);
        legacy.insert(QStringLiteral("command"), QStringLiteral("git log --oneline"));
        legacy.insert(QStringLiteral("added_at"), QDateTime::currentDateTime().toString(Qt::ISODate));
        legacy.insert(QStringLiteral("last_used_at"),
                      QDateTime::currentDateTime().toString(Qt::ISODate));
        legacy.insert(QStringLiteral("use_count"), 3);

        QJsonObject project;
        project.insert(QStringLiteral("root"), rootD);
        project.insert(QStringLiteral("entries"), QJsonArray{legacy});
        QJsonObject store;
        store.insert(QStringLiteral("version"), 1);
        store.insert(QStringLiteral("projects"), QJsonObject{{rootD, project}});

        QFile file(storePath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(QJsonDocument(store).toJson(QJsonDocument::Indented));
            file.close();
        }

        CommandAllowList legacyList;
        legacyList.setProjectRoot(rootD);
        check(legacyList.persistentCount() == 1,
              QStringLiteral("旧条目照常载入（未过期）"));
        check(legacyList.isAllowed(QStringLiteral("git"),
                                   QStringList{QStringLiteral("log"), QStringLiteral("--oneline")},
                                   rootD),
              QStringLiteral("旧条目对自己那条命令仍然生效"));
        check(!legacyList.isAllowed(QStringLiteral("git"),
                                    QStringList{QStringLiteral("log"), QStringLiteral("-n"),
                                                QStringLiteral("20")},
                                    rootD),
              QStringLiteral("旧条目不会因为新规则而扩大到别的参数"));
        legacyList.clearAll();
    }

    QFile::remove(storePath);

    QTextStream out(stdout);
    out << (gFailures == 0 ? QStringLiteral("ALL PASSED") : QStringLiteral("FAILURES: %1").arg(gFailures))
        << "\n";
    out.flush();
    return gFailures == 0 ? 0 : 1;
}
