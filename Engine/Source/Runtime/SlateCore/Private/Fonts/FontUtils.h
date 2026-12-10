// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE
{
	namespace Slate
	{
		class FontUtils
		{
		public:
			static bool IsAscentDescentOverrideEnabled(const TObjectPtr<UObject const> FontObject);
		};
	}
}