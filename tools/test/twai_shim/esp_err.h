#pragma once
#include "../shim/esp_err.h"
static inline const char *esp_err_to_name(esp_err_t err) { (void)err; return "mock"; }
