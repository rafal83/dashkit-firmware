#pragma once
#include "sdkconfig.h"

#if defined(CONFIG_DASHKIT_CAN_LISTEN_ONLY) || defined(CONFIG_DASHKIT_LISTEN_ONLY)
#define DASHKIT_LISTEN_ONLY 1
#else
#define DASHKIT_LISTEN_ONLY 0
#endif
