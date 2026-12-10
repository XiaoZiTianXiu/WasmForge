// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PropertyBindingPath.h"
#include "StructUtils/InstancedStruct.h"
#include "WorkspaceNavigation.generated.h"

#define UE_API WORKSPACEEDITOR_API

// Base payload for a workspace navigation; document handlers extend it with their own focus context.
USTRUCT()
struct FWorkspaceNavigationRequest
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<UObject> NavigationObject;

	// Optional details path to focus, matched against the tail of each row's path.
	UPROPERTY()
	FPropertyBindingPath DetailsPropertyPath;

	// InPropertyPath is a '.'-separated property-name chain, e.g. "Struct.SubProp" or "SampleData[3].SampleValue".
	UE_API void SetDetailsPropertyPath(const FString& InPropertyPath);

	// Selects the target and focuses the given property path in its details panel; the shared default for binding sites.
	static TInstancedStruct<FWorkspaceNavigationRequest> MakeForDetails(const UObject* InTarget, const FString& InPropertyPath)
	{
		FWorkspaceNavigationRequest Request;
		Request.NavigationObject = const_cast<UObject*>(InTarget);
		Request.SetDetailsPropertyPath(InPropertyPath);
		return TInstancedStruct<FWorkspaceNavigationRequest>::Make(Request);
	}
};

#undef UE_API
