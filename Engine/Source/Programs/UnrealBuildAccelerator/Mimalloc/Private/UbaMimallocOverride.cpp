// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Compile this file to override new and delete
// To override malloc/free, include mimalloc-override.h

#if UBA_USE_MIMALLOC
// mimalloc-new-delete.h should be included in only one source file!
#include <mimalloc-new-delete.h>
#endif
