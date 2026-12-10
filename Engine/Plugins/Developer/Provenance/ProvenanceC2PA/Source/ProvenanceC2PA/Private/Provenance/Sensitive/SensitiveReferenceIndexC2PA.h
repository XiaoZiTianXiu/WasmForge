// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/CoreMiscDefines.h"
#include "Templates/TypeHash.h"

namespace UE::ProvenanceC2PA
{
/** Indexes FSensitiveDataPlanC2PA::References, and is that reference's instance number in the manifest. */
struct FSensitiveReferenceIndexC2PA
{
	int32 Value = INDEX_NONE;

	bool IsValid() const { return Value != INDEX_NONE; }

	friend bool operator==(FSensitiveReferenceIndexC2PA, FSensitiveReferenceIndexC2PA) = default;
	friend uint32 GetTypeHash(FSensitiveReferenceIndexC2PA InIndex) { return GetTypeHash(InIndex.Value); }
};
}
