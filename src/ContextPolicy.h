// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef CONTEXTPOLICY_H
#define CONTEXTPOLICY_H

#include <QString>

// Context prefetch decision made before sending: which bodies are put into the request up front
// and which stay as pointers.
// Pointers (open file, selection line range) are always sent; this decision only covers whether
// bodies are inlined.
struct ContextPlan
{
    bool inlineSelection = false;
    bool inlineFile = false;
    QString reason; // internal decision id (not user-facing), for logs and regression tests
};

struct ContextPolicyInput
{
    bool forceSelection = false; // user checked 「附带选中代码」: overrides the automatic decision
    bool forceFile = false;      // user checked 「附带当前文件」: overrides the automatic decision
    bool hasSelection = false;
    bool hasActiveFile = false;
    int selectionChars = 0;      // selection length in characters (raw, only used for size checks)
};

// Auto-prefetch cap for small selections: beyond this only a pointer is sent and the model calls read_selection.
constexpr int kAutoSelectionChars = 8 * 1024;

// Pure function: given the current edit state and the user's checkboxes, produce the prefetch plan.
ContextPlan planContext(const ContextPolicyInput &input);

#endif // CONTEXTPOLICY_H
