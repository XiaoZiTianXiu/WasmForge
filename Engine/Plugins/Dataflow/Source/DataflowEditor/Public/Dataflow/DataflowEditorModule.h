// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BaseCharacterFXEditorModule.h"

#define UE_API DATAFLOWEDITOR_API


class FDataflowSNodeFactory;

/**
 * The public interface to this module
 */
class FDataflowEditorModule : public FBaseCharacterFXEditorModule
{
public:

	static UE_API const FColor SurfaceColor;

	/** IModuleInterface implementation */
	UE_API virtual void StartupModule();
	UE_API virtual void ShutdownModule();

private:

	TSharedPtr<FDataflowSNodeFactory> DataflowSNodeFactory;
	FDelegateHandle AssetViewExtraStateGeneratorHandle;
	FDelegateHandle SkeletalMeshDataflowMenusHandle;

};

#undef UE_API
