// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::NNERuntimeRDG::Private
{

namespace AttrName
{
	static constexpr auto* Mode = TEXT("mode");
}

namespace AttrValue
{
	static constexpr auto* Nearest = TEXT("nearest");
	static constexpr auto* Linear = TEXT("linear");
}

} // UE::NNERuntimeRDG::Private