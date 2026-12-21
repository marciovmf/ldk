/* Standalone tools provide their own STDX implementations. */
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define X_IMPL_HPOOL
#define X_IMPL_INI
#define X_IMPL_MATH
#define X_IMPL_STRBUILDER
#define X_IMPL_STRING
#define X_IMPL_TML
#include <stdx/stdx_hpool.h>
#include <stdx/stdx_ini.h>
#include <stdx/stdx_math.h>
#include <stdx/stdx_strbuilder.h>
#include <stdx/stdx_string.h>
#include <stdx/stdx_tml.h>
