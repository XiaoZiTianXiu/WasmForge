// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/WorldFactory.h"
#include "CoreGlobals.h"
#include "Modules/ModuleManager.h"
#include "Editor.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "ThumbnailRendering/WorldThumbnailInfo.h"
#include "WorldPartition/WorldPartitionSettings.h"
#include "EditorClassUtils.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldFactory)

#define LOCTEXT_NAMESPACE "WorldFactory"

UWorldFactory::UWorldFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateNew = true;
	SupportedClass = UWorld::StaticClass();
	WorldType = EWorldType::Inactive;
	bInformEngineOfWorld = false;
	bCreateWorldPartition = UWorldPartitionSettings::Get()->GetNewMapsEnableWorldPartition();
	bEnableWorldPartitionStreaming = UWorldPartitionSettings::Get()->GetNewMapsEnableWorldPartitionStreaming();
	FeatureLevel = ERHIFeatureLevel::Num;
}

bool UWorldFactory::ConfigureProperties()
{
	return true;
}

UObject* UWorldFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	// Keep the creation out of any open transaction (a script's, for instance). Undo can't remove the new world, it would only
	// revert what got recorded while creating it, leaving a persistent level without its world settings.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);

	// Create a new world.
	const bool bAddToRoot = false;

	// Those are the init values taken from the default in UWorld::CreateWorld + CreateWorldPartition.
	UWorld::InitializationValues InitValues = UWorld::InitializationValues()
		.ShouldSimulatePhysics(false)
		.EnableTraceCollision(true)
		.CreateNavigation(WorldType == EWorldType::Editor)
		.CreateAISystem(WorldType == EWorldType::Editor)
		.CreateWorldPartition(bCreateWorldPartition)
		.EnableWorldPartitionStreaming(bEnableWorldPartitionStreaming);

	UWorld* NewWorld = UWorld::CreateWorld(WorldType, bInformEngineOfWorld, Name, Cast<UPackage>(InParent), bAddToRoot, FeatureLevel, &InitValues);
	GEditor->InitBuilderBrush(NewWorld);
	NewWorld->SetFlags(Flags);
	NewWorld->ThumbnailInfo = NewObject<UWorldThumbnailInfo>(NewWorld, NAME_None, RF_Transactional);

	return NewWorld;
}

FText UWorldFactory::GetToolTip() const
{
	return ULevel::StaticClass()->GetToolTipText();
}

FString UWorldFactory::GetToolTipDocumentationPage() const
{
	return FEditorClassUtils::GetDocumentationPage(ULevel::StaticClass());
}

FString UWorldFactory::GetToolTipDocumentationExcerpt() const
{
	return FEditorClassUtils::GetDocumentationExcerpt(ULevel::StaticClass());
}

#undef LOCTEXT_NAMESPACE
