// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"
#include "Templates/SharedPointer.h"

/** Casted View Model that has both the Base View Model & the Casted Instance */
template<typename T UE_REQUIRES(TIsValidAvaType<T>::Value)>
struct TAvaTransitionCastedViewModel
{
	TSharedRef<class FAvaTransitionViewModel> Base;
	TSharedRef<T> Casted;
};
