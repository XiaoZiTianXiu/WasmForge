// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// IWYU pragma: begin_exports

#include "CoreTypes.h"
#include "Misc/Build.h"
#include <type_traits>

// Formatters
class FBinaryArchiveFormatter;
class FStructuredArchiveFormatter;

// Archives
class FStructuredArchive;
class FStructuredArchiveChildReader;

// Slots
class FStructuredArchiveSlot;
class FStructuredArchiveRecord;
class FStructuredArchiveArray;
class FStructuredArchiveStream;
class FStructuredArchiveMap;

/** Typedef for which formatter type to support */
/** Written using std::conditional_t to work around IncludeTool complaints about #if blocks in Fwd.h files */
using FArchiveFormatterType = std::conditional_t<WITH_TEXT_ARCHIVE_SUPPORT, FStructuredArchiveFormatter, FBinaryArchiveFormatter>;

// IWYU pragma: end_exports
