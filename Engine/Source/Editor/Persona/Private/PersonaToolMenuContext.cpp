// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PersonaToolMenuContext.h"
#include "IPersonaToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PersonaToolMenuContext)

USkeleton* UPersonaToolMenuContext::GetSkeleton() const
{
	if (HasValidToolkit())
	{
		return WeakToolkit.Pin()->GetSkeleton();
	}

	return nullptr;
}

UDebugSkelMeshComponent* UPersonaToolMenuContext::GetPreviewMeshComponent() const
{
	if (HasValidToolkit())
	{
		return WeakToolkit.Pin()->GetPreviewMeshComponent();
	}

	return nullptr;
}

USkeletalMesh* UPersonaToolMenuContext::GetMesh() const
{
	if (HasValidToolkit())
	{
		return WeakToolkit.Pin()->GetMesh();
	}

	return nullptr;
}

UAnimBlueprint* UPersonaToolMenuContext::GetAnimBlueprint() const
{
	if (HasValidToolkit())
	{
		return WeakToolkit.Pin()->GetAnimBlueprint();
	}

	return nullptr;
}

UAnimationAsset* UPersonaToolMenuContext::GetAnimationAsset() const
{
	if (HasValidToolkit())
	{
		return WeakToolkit.Pin()->GetAnimationAsset();
	}

	return nullptr;
}

void UPersonaToolMenuContext::SetToolkit(TSharedRef<IPersonaToolkit> InToolkit)
{
	WeakToolkit = InToolkit;
}

bool UPersonaToolMenuContext::HasValidToolkit() const
{
	return WeakToolkit.IsValid();
}

