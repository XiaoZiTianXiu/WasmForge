// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// This project has been optimized by hand and uses several tricks to improve performance.
// Unfortunately this generates a lot of false positives in static code analysis that we disable here for sanity.

//-V::547,523,594

#if defined(_MSC_VER)
#pragma warning(disable : 6385) // the readable size is 'x' bytes, but 'y' bytes may be read
#pragma warning(disable : 6297) // Arithmetic overflow:  32-bit value is shifted, then cast to 64-bit value.  Results might not be an expected value.
#endif
