// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sensitivity/Data/Salt.h"

namespace UE::AssetProvenance::Sensitivity
{
/** What every stored record carries besides its value. */
struct FSensitiveRecordBase
{
	/** Hashed together with the value into the manifest. Stored next to the value so it can be validated later. */
	FSalt Salt;
};
}
