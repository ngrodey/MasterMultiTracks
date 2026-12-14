#pragma once
// MM-T01 demo stub (scaffold placeholder — the UI lane replaces/deletes this
// file with real shell views in T11+). It exists to prove the extension
// point end-to-end: a panel + command registered from a FEATURE TARGET shows
// up in the shell without any edit to src/app (card done-criterion).
namespace mm::ui::shell
{
    // Invocation counter for the "app-demo-ping" command (harness assertion).
    int stubDemoPingCount();
} // namespace mm::ui::shell
