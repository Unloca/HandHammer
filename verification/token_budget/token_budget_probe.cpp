// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

// P2-4 专项探针：
//   1. ASCII / 中文 / 其它 Unicode 的分权估算权重；
//   2. 从上下文窗口推算输入预算（含安全边际与溢出恢复）；
//   3. 预算误差计算（estimated 相对服务端 actual）；
//   4. 可选 tokenizer 的 schema 预留与持久化往返。

#include "AiModelStore.h"
#include "TokenBudget.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSettings>
#include <QTemporaryDir>

#include <cmath>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const QString &what)
{
    if (condition) {
        ++g_passed;
        return;
    }
    ++g_failed;
    qCritical().noquote() << "FAIL:" << what;
}

bool nearly(double left, double right, double epsilon = 1e-6)
{
    return std::fabs(left - right) <= epsilon;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    TokenEstimator estimator;

    // 1. 纯 ASCII：4 字符 / token
    {
        const TokenBreakdown breakdown = estimator.analyze(QString(4000, QLatin1Char('a')));
        check(breakdown.asciiChars == 4000, QStringLiteral("ASCII 字符计数"));
        check(breakdown.cjkChars == 0 && breakdown.otherChars == 0,
              QStringLiteral("纯 ASCII 不应计入 CJK/其它"));
        check(breakdown.tokens == 1000, QStringLiteral("ASCII 4000 字符应为 1000 token"));
    }

    // 2. 纯中文：1 字符 / token
    {
        const QString chinese(1000, QChar(0x4E2D)); // 中
        const TokenBreakdown breakdown = estimator.analyze(chinese);
        check(breakdown.cjkChars == 1000, QStringLiteral("中文标点/汉字计数"));
        check(breakdown.tokens == 1000, QStringLiteral("中文 1000 字符应为 1000 token"));
    }

    // 3. 其它 Unicode：2 字符 / token
    {
        const QString latin(1000, QChar(0x00E9)); // é
        const TokenBreakdown breakdown = estimator.analyze(latin);
        check(breakdown.otherChars == 1000, QStringLiteral("非 ASCII/非 CJK 字符计数"));
        check(breakdown.tokens == 500, QStringLiteral("其它 Unicode 1000 字符应为 500 token"));
    }

    // 4. 混合语料：三档权重相加
    {
        const QString mixed = QString(2000, QLatin1Char('x')) + QString(300, QChar(0x4E2D))
                              + QString(100, QChar(0x00E9));
        const TokenBreakdown breakdown = estimator.analyze(mixed);
        check(breakdown.asciiChars == 2000 && breakdown.cjkChars == 300
                  && breakdown.otherChars == 100,
              QStringLiteral("混合语料字符分类"));
        check(breakdown.tokens == 500 + 300 + 50,
              QStringLiteral("混合语料应为 850 token，实际 %1").arg(breakdown.tokens));
    }

    // 5. 补充平面字符（surrogate pair）按一个码点计入其它字符
    {
        QString emojis;
        for (int i = 0; i < 100; ++i)
            emojis.append(QString::fromUcs4(U"\U0001F600"));
        const TokenBreakdown breakdown = estimator.analyze(emojis);
        check(breakdown.otherChars == 100 && breakdown.tokens == 50,
              QStringLiteral("补充平面字符应按码点而非 UTF-16 单元计数"));
    }

    // 6. 预算公式：128K 窗口
    {
        check(usableInputTokens(128000, false) == 95200,
              QStringLiteral("128K 窗口常规预算应为 95200 token，实际 %1")
                  .arg(usableInputTokens(128000, false)));
        check(usableInputTokens(128000, true) == 28000,
              QStringLiteral("128K 窗口激进预算应为 28000 token，实际 %1")
                  .arg(usableInputTokens(128000, true)));
        check(usableInputTokens(8192, false) == 5222,
              QStringLiteral("8K 窗口常规预算应为 5222 token，实际 %1")
                  .arg(usableInputTokens(8192, false)));
    }

    // 7. 误差计算：正数表示高估
    {
        check(nearly(tokenErrorPercent(1000, 800), 25.0),
              QStringLiteral("预估 1000 / 实际 800 应为 +25%"));
        check(nearly(tokenErrorPercent(800, 1000), -20.0),
              QStringLiteral("预估 800 / 实际 1000 应为 -20%"));
        check(nearly(tokenErrorPercent(1000, 0), 0.0),
              QStringLiteral("缺少 actual 时误差应为 0"));
    }

    // 8. tokenizer schema：空/未知值的行为
    {
        check(tokenizerSpecFromName(QString()).isHeuristic(),
              QStringLiteral("空 tokenizer 名应回退 heuristic"));
        check(tokenizerSpecFromName(QStringLiteral(" heuristic ")).isHeuristic(),
              QStringLiteral("带空白的 heuristic 应被识别"));
        TokenizerSpec unknown = tokenizerSpecFromName(QStringLiteral("cl100k_base"));
        check(!unknown.isHeuristic() && unknown.name == QLatin1String("cl100k_base"),
              QStringLiteral("未知 tokenizer 名应原样保留在 schema 中"));
        estimator.setSpec(unknown);
        check(estimator.estimate(QString(4000, QLatin1Char('a'))) == 1000,
              QStringLiteral("未知 tokenizer 不应改变估算结果（当前回退 heuristic）"));
        estimator.setSpec(tokenizerSpecFromName(QString()));
    }

    // 9. 模型配置里的 tokenizer 字段可持久化（schema 预留）
    {
        QTemporaryDir settingsDir;
        check(settingsDir.isValid(), QStringLiteral("创建临时配置目录"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
        QCoreApplication::setOrganizationName(QStringLiteral("HandHammerProbe"));
        QCoreApplication::setApplicationName(QStringLiteral("TokenBudgetProbe"));

        {
            AiModelStore store;
            AiModelProfile profile;
            profile.name = QStringLiteral("probe");
            profile.baseUrl = QStringLiteral("https://example.com/v1");
            profile.model = QStringLiteral("probe-model");
            profile.tokenizer = QStringLiteral("exact");
            store.setProfiles({profile}, 0);
            check(store.save(), QStringLiteral("保存含 tokenizer 的模型配置"));
        }
        {
            AiModelStore store;
            store.load();
            check(store.profiles().size() == 1,
                  QStringLiteral("重新加载后模型配置条数不变"));
            check(store.profiles().value(0).tokenizer == QLatin1String("exact"),
                  QStringLiteral("tokenizer schema 往返后保持不变"));
        }
        QSettings().clear();
    }

    qInfo().noquote() << QStringLiteral("token_budget_probe: %1/%2 checks passed")
                             .arg(g_passed)
                             .arg(g_passed + g_failed);
    return g_failed == 0 ? 0 : 1;
}
