// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

namespace UE::SceneState::Metadata
{
#if WITH_EDITOR
	const FLazyName IsRefToArray(TEXT("IsRefToArray"));
	const FLazyName CanRefToArray(TEXT("CanRefToArray"));
	const FLazyName RefType(TEXT("RefType"));
#endif
}
