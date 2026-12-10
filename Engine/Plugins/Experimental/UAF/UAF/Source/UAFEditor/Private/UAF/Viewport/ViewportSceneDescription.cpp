// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Viewport/ViewportSceneDescription.h"

#include "PropertyCustomizationHelpers.h"
#include "IWorkspaceEditor.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Component/AnimNextComponent.h"

void UUAFViewportSceneDescription::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = (PropertyChangedEvent.MemberProperty != nullptr) ? PropertyChangedEvent.MemberProperty->GetFName() : NAME_None;
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UUAFViewportSceneDescription, SkeletalMesh) || PropertyName == GET_MEMBER_NAME_CHECKED(UUAFViewportSceneDescription, AdditionalMeshes))
	{
		BroadcastOnConfigChanged();
	}
}

