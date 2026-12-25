#pragma once

#include <Python.h>

// pyconfig.h defines COMPILER, which collides with an enum member in
// v8-unwinder.h. V8 headers are included after this header.
#ifdef COMPILER
#undef COMPILER
#endif
