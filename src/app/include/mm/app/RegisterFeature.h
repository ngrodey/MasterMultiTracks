#pragma once
// Static registrar macro for feature lanes (PLAN §2 extension points).
// Usage inside a feature target's own .cpp:
//
//   static void mmRegisterMyFeature() { /* PanelSlotRegistry / CommandRegistry */ }
//   MM_REGISTER_FEATURE(mmRegisterMyFeature)
//
// Force-link contract: shell targets (mm-app, mm-e2e-harness) link every lane
// library via mm_link_feature() (root CMakeLists), which adds /WHOLEARCHIVE on
// MSVC so these static initialisers survive the link.
#define MM_CONCAT_IMPL(a, b) a##b
#define MM_CONCAT(a, b) MM_CONCAT_IMPL(a, b)

#define MM_REGISTER_FEATURE(fn)                                                  \
    namespace                                                                    \
    {                                                                            \
        struct MM_CONCAT(MmStaticRegistrar_, __LINE__)                            \
        {                                                                        \
            MM_CONCAT(MmStaticRegistrar_, __LINE__)() { fn(); }                  \
        };                                                                       \
        const MM_CONCAT(MmStaticRegistrar_, __LINE__)                             \
            MM_CONCAT(mmStaticRegistrarInstance_, __LINE__);                     \
    }
