// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreGlobals.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"

namespace UE::AssetAccessRestrictions
{
	/** Is path allowed to reference Epic Internal assets */
	extern COREUOBJECT_API TDelegate<bool(FStringView)> IsPathAllowedToReferenceEpicInternalAssets;
}