// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Sensitivity/Data/SensitiveRecordBase.h"

namespace UE::AssetProvenance::Sensitivity
{
/** A sensitive value stored as text: a prompt. */
struct FSensitiveRecord_String : FSensitiveRecordBase
{
	/** Must come back exactly as stored; any change fails validation. */
	FString String;
};
}
