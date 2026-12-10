// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "dnacalib/types/Aliases.h"

template<typename TContainer>
dnac::ConstArrayView<typename TContainer::ElementType> ViewOf(const TContainer& Source)
{
	return dnac::ConstArrayView<typename TContainer::ElementType>{Source.GetData(), static_cast<size_t>(Source.Num())};
}
