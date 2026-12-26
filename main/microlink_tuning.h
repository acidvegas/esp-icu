// ESP-ICU - Developed by acidvegas in C (https://github.com/acidvegas)
// microlink_tuning.h
//
// Included ahead of every MicroLink source (see CMakeLists.txt). Its relay queue holds 16 packets and drops
// the oldest when full, but one video stream can send about 27 at once (a 32 KB TCP send buffer), and each
// drop froze the live view for over a second.

#pragma once

#include "config.h" // TS_PORT
#include "microlink_internal.h"

#undef ML_DERP_TX_QUEUE_DEPTH
#define ML_DERP_TX_QUEUE_DEPTH 128
