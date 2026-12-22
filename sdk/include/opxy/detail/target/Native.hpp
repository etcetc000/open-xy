/// @file

#pragma once
#if defined(__bfin__)
#define OPXY_NATIVE(device, reference) (static_cast<OPXY_NATIVE_POINTER(device, reference)>(device))
#else
/// Select native target bindings.
#define OPXY_NATIVE(device, reference)                                                             \
    (static_cast<OPXY_NATIVE_POINTER(device, reference)>(reference))
#endif
