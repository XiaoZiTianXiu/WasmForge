// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "ActorToolset.h"
#include "AssetToolset.h"
#include "BlueprintUndoCaptureParticipant.h"
#include "CurveAtlasToolset.h"
#include "CurveTableToolset.h"
#include "DataAssetToolset.h"
#include "DataTableToolset.h"
#include "EditorAppToolset.h"
#include "LevelToolset.h"
#include "MaterialInstanceToolset.h"
#include "MaterialToolset.h"
#include "MaterialUndoCaptureParticipant.h"
#include "ObjectToolset.h"
#include "PrimitiveToolset.h"
#include "SkeletalMeshToolset.h"
#include "SoundWaveToolset.h"
#include "StaticMeshToolset.h"
#include "StringTableToolset.h"
#include "TextureToolset.h"
#include "UndoHistoryToolset.h"
#include "UserDefinedEnumToolset.h"
#include "UserDefinedStructToolset.h"

#define LOCTEXT_NAMESPACE "FEditorToolsetModule"

class FEditorToolsetModule : public IModuleInterface
{
	void StartupModule()
	{
		UToolsetRegistry::RegisterToolsetClass(UActorToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UAssetToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UCurveAtlasToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UCurveTableToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UDataAssetToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UDataTableToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UEditorAppToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(ULevelToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UMaterialInstanceToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UMaterialToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UObjectToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UPrimitiveToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(USkeletalMeshToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(USoundWaveToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UStaticMeshToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UStringTableToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UTextureToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UUndoHistoryToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UUserDefinedEnumToolset::StaticClass());
		UToolsetRegistry::RegisterToolsetClass(UUserDefinedStructToolset::StaticClass());

		IModularFeatures::Get().RegisterModularFeature(
			UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName,
			&MaterialUndoCaptureParticipant);
		IModularFeatures::Get().RegisterModularFeature(
			UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName,
			&BlueprintUndoCaptureParticipant);
	}

	void ShutdownModule()
	{
		IModularFeatures::Get().UnregisterModularFeature(
			UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName,
			&BlueprintUndoCaptureParticipant);
		IModularFeatures::Get().UnregisterModularFeature(
			UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName,
			&MaterialUndoCaptureParticipant);

		UToolsetRegistry::UnregisterToolsetClass(UUserDefinedStructToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UUserDefinedEnumToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UUndoHistoryToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UTextureToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UStringTableToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UStaticMeshToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(USoundWaveToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(USkeletalMeshToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UPrimitiveToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UObjectToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UMaterialToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UMaterialInstanceToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(ULevelToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UEditorAppToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UDataTableToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UDataAssetToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UCurveTableToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UCurveAtlasToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UAssetToolset::StaticClass());
		UToolsetRegistry::UnregisterToolsetClass(UActorToolset::StaticClass());
	}

	UE::EditorToolset::FMaterialUndoCaptureParticipant MaterialUndoCaptureParticipant;
	UE::EditorToolset::FBlueprintUndoCaptureParticipant BlueprintUndoCaptureParticipant;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FEditorToolsetModule, EditorToolset)
