// Asgard OS shim: Android system properties (none on Linux: every property reads empty, as an unset one does)
#pragma once
#define PROP_VALUE_MAX 92
static inline int __system_property_get(const char *name, char *value) { (void)name; value[0] = 0; return 0; }
