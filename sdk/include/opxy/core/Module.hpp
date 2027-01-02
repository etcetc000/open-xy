/// @file
/// @brief Namespaces for immutable, independently compiled machine modules.
#pragma once

// Each consuming translation unit receives the same content-specific name.
/// Open a module namespace and expose its short name to this machine.
/// @see mmens and mmsin for shared oscillator tables.
#define OPXY_MODULE_NAMESPACE_BEGIN(name)                                                          \
    namespace OPXY_MODULE_##name                                                                   \
    {}                                                                                             \
    namespace name = OPXY_MODULE_##name;                                                           \
    namespace OPXY_MODULE_##name                                                                   \
    {

/// Close the module namespace.
#define OPXY_MODULE_NAMESPACE_END }
