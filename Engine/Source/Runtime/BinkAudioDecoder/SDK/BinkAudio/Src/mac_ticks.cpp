// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "ticks.h"
#include <unistd.h>

#ifdef __RADARM__

  static inline unsigned long long rdtsc()
  {
    unsigned long long tsc;
    asm volatile("mrs %0, cntvct_el0" : "=r" (tsc));
    return tsc;
  }

  #define get_rdtsc(x) x = rdtsc();

#elif defined(__RADX86__)

#define get_rdtsc(x) __asm__ volatile ("rdtsc" : "=A" (x))

#else

#error no 32 bit

#endif

U64 baue_ticks( void )
{
  U64 ticks;
  get_rdtsc( ticks );
  return ticks;
}
