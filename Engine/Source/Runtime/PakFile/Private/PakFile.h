// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPlatformFilePak.h"

#if ENABLE_PAKFILE_USE_DIRECTORY_TREE
#if !UE_BUILD_SHIPPING
extern bool GPak_ValidateDirectoryTreeSearchConsistency;
#endif // UE_BUILD_SHIPPING
extern bool GPak_UseDirectoryTreeForPakSearch;
#endif // ENABLE_PAKFILE_USE_DIRECTORY_TREE
