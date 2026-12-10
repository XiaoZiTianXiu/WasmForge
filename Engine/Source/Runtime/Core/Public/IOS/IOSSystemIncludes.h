// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// Set up compiler pragmas, etc
#include "CoreTypes.h"
#include "IOS/IOSPlatformCompilerSetup.h"

#pragma push_macro("FVector")
#define FVector FVectorWorkaround
#ifdef __OBJC__
#import <UIKit/UIKit.h>
#import <CoreData/CoreData.h>
#include <CoreFoundation/CoreFoundation.h>
#else //@todo - zombie - iOS should always have Obj-C to function. This definition guard may be unnecessary. -astarkey
#error "Objective C is undefined."
#endif

#pragma push_macro("check")
#pragma push_macro("verify")
#undef check
#undef verify
#undef FVector

#undef TYPE_BOOL

#include <string.h>
#include <alloca.h>
#include <stdlib.h>
#include <stdio.h>
#include <float.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <sys/time.h>
#include <math.h>
#include <mach/mach_time.h>
#include <wchar.h>
#include <wctype.h>
#include <errno.h>
#include <unistd.h>
#include <pthread.h>
#include <libkern/OSAtomic.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <pwd.h>
#include <fcntl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <copyfile.h>
#include <utime.h>
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <execinfo.h>
#include <signal.h>
#include <sys/sysctl.h>
#include <malloc/malloc.h>

// SIMD intrinsics
#if PLATFORM_CPU_ARM_FAMILY
#include <arm_neon.h>
#else
#include <xmmintrin.h>
#endif

#include "Apple/AppleTagRect.h"

/*----------------------------------------------------------------------------
 Memory. On Mac OS X malloc allocates memory aligned to 16 bytes.
 ----------------------------------------------------------------------------*/
#define _aligned_malloc(Size,Align) malloc(Size)
#define _aligned_realloc(Ptr,Size,Align) realloc(Ptr,Size)
#define _aligned_free(Ptr) free(Ptr)
#define _aligned_msize(Ptr,Align,Offset) malloc_size(Ptr)

#pragma pop_macro("check")
#pragma pop_macro("verify")
#pragma pop_macro("FVector")

