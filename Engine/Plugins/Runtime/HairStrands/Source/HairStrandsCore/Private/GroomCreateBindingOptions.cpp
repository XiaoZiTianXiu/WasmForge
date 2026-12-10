// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GroomCreateBindingOptions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GroomCreateBindingOptions)

UGroomCreateBindingOptions::UGroomCreateBindingOptions(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
{
	GroomBindingType = EGroomBindingMeshType::SkeletalMesh;
	SourceSkeletalMesh = nullptr;
	TargetSkeletalMesh = nullptr;
	SourceGeometryCache = nullptr;
	TargetGeometryCache = nullptr;
	NumInterpolationPoints = 100;
	MatchingSection = 0;
	TargetBindingAttribute = NAME_None;
}