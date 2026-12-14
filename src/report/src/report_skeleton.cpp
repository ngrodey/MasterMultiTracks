// src/report lane skeleton (MM-T01). The Spot Report arrives in MM-T28.
// Invariant (AC-WF-014): reports/history never read licensing/quota — the CI
// purity guard enforces this import-graph rule.
namespace mm::report
{
    int reportSkeletonProbe() { return 0; }
} // namespace mm::report
