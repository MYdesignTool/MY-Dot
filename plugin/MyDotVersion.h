// Shared by C++ registration and the PiPL resource preprocessor.
// 13.27 keeps the effect loadable by pre-23.4 versions of AE 2023.
#define MYDOT_SPEC_MAJOR 13
#define MYDOT_SPEC_MINOR 27
#ifdef MYDOT_QA
#define MYDOT_NAME "MY Dot QA"
#else
#define MYDOT_NAME "MY Dot"
#endif
#define MYDOT_CATEGORY "MY"
#define MYDOT_BUILD 7
#define MYDOT_VERSION 32775
#define MYDOT_FLAGS 0x06008040
#ifdef MYDOT_CUDA
#define MYDOT_FLAGS2 0x0a001408
#else
#define MYDOT_FLAGS2 0x08001408
#endif
