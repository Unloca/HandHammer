// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef TRACEEXPORT_H
#define TRACEEXPORT_H

#include <QJsonObject>
#include <QString>

struct AiSession;

// P2-7 observability export: aggregates one AI session's execution trace (role=="trace"
// messages) into JSON / Markdown, for reviewing per-round tokens and cost, tool durations and
// the slowest tools Top-N.
// Depends on QtCore only, no QObject, so it can be linked straight into offscreen probes.
namespace TraceExport {

// Aggregates one session's observability data:
// {
//   session:{id,title,created,updated,draft:false},
//   usage:{prompt_tokens,completion_tokens,total_tokens,cost,cost_known},
//   stats:{messages,user_messages,assistant_messages,trace_messages,invalid_traces,
//          tool_calls,failed_calls,cached_calls,total_tool_ms,rounds},
//   rounds:[{round,tool_calls,failed_calls,elapsed_ms}],   // ascending by round
//   tools:[{name,count,failed,cached,total_ms,max_ms,p50_ms}], // descending by total_ms, max 20
//   events:[<raw toolEvent JSON object>]                    // in session order
// }
// Bad JSON only counts toward invalid_traces and never enters events / tool_calls.
QJsonObject buildSessionTrace(const AiSession &session);

// JSON serialization of buildSessionTrace; pretty=false emits a compact single line.
QString toJson(const AiSession &session, bool pretty = true);

// Human-readable summary: basic info, usage, tool stats, per-round totals and each trace entry.
QString toMarkdown(const AiSession &session);

} // namespace TraceExport

#endif // TRACEEXPORT_H
