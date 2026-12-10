// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FractureSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FractureSettings)

#if WITH_EDITOR

UFractureSettings::UFractureSettings(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
	, ExplodeAmount(0.0)
	, FractureLevel(-1)
	, bHideUnselected(false)
	, SelectionDisplayMode(EFractureSelectionDisplayMode::Highlight)
{}

#endif



