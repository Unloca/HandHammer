// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "ContextPolicy.h"

#include <QLoggingCategory>
#include <QStringList>

Q_LOGGING_CATEGORY(lcContext, "handhammer.context")

ContextPlan planContext(const ContextPolicyInput &input)
{
    ContextPlan plan;
    QStringList reasons;

    // The checkbox is downgraded from "decide the default behavior" to "force override":
    // checked means inline, regardless of size
    if (input.forceSelection && input.hasSelection) {
        plan.inlineSelection = true;
        reasons << QStringLiteral("forced_selection");
    }
    if (input.forceFile && input.hasActiveFile) {
        plan.inlineFile = true;
        reasons << QStringLiteral("forced_file");
    }

    // Automatic decision has exactly one hard rule: prefetch small selections, give only
    // pointers for everything else
    if (!plan.inlineSelection && !plan.inlineFile) {
        if (!input.hasSelection) {
            reasons << QStringLiteral("no_selection");
        } else if (!input.hasActiveFile) {
            reasons << QStringLiteral("no_active_file");
        } else if (input.selectionChars > kAutoSelectionChars) {
            reasons << QStringLiteral("selection_too_large");
        } else {
            plan.inlineSelection = true;
            reasons << QStringLiteral("auto_small_selection");
        }
    }

    plan.reason = reasons.join(QLatin1Char(','));
    qCInfo(lcContext,
           "event=plan has_selection=%d selection_chars=%d inline_selection=%d inline_file=%d "
           "reason=%s",
           input.hasSelection ? 1 : 0, input.selectionChars, plan.inlineSelection ? 1 : 0,
           plan.inlineFile ? 1 : 0, qPrintable(plan.reason));
    return plan;
}
