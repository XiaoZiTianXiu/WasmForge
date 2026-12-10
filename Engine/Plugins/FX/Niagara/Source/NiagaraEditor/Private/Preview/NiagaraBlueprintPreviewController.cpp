// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Preview/NiagaraBlueprintPreviewController.h"

#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemEditorData.h"

#include "StructUtils/PropertyBag.h"

#include "AdvancedPreviewScene.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Misc/CoreDelegates.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "NiagaraBlueprintPreviewController"

namespace UE::Niagara::BlueprintPreview
{
	static TAutoConsoleVariable<bool> CVarEnabled(
		TEXT("Niagara.BlueprintPreview.Enabled"),
		true,
		TEXT("If false, the Niagara editor refuses to spawn the BP preview. Use to recover from a hung BP."));

	static int32 InjectSystemReferences(AActor* Target, UNiagaraSystem* InSystem)
	{
		if (!Target || !InSystem)
		{
			return 0;
		}

		int32 NumPatched = 0;
		for (TFieldIterator<FObjectProperty> It(Target->GetClass()); It; ++It)
		{
			FObjectProperty* ObjProp = *It;
			if (!ObjProp || !ObjProp->PropertyClass)
			{
				continue;
			}
			if (!ObjProp->PropertyClass->IsChildOf(UNiagaraSystem::StaticClass()))
			{
				continue;
			}
			const bool bEditable = ObjProp->HasAnyPropertyFlags(CPF_Edit);
			const bool bExposeOnSpawn = ObjProp->HasMetaData(TEXT("ExposeOnSpawn"));
			if (!bEditable && !bExposeOnSpawn)
			{
				continue;
			}
			ObjProp->SetObjectPropertyValue_InContainer(Target, InSystem);
			++NumPatched;
		}
		return NumPatched;
	}

	static void CollectNiagaraComponentsRecursive(USceneComponent* Node, TSet<UNiagaraComponent*>& Out)
	{
		if (!Node)
		{
			return;
		}

		if (UNiagaraComponent* NC = Cast<UNiagaraComponent>(Node))
		{
			Out.Add(NC);
		}

		TArray<USceneComponent*> Children;
		Node->GetChildrenComponents(/*bIncludeAllDescendants=*/ true, Children);
		for (USceneComponent* Child : Children)
		{
			if (UNiagaraComponent* NC = Cast<UNiagaraComponent>(Child))
			{
				Out.Add(NC);
			}
		}
	}

	static int32 InjectComponentAssets(AActor* Target, UNiagaraSystem* InSystem)
	{
		if (!Target || !InSystem)
		{
			return 0;
		}

		TSet<UNiagaraComponent*> NiagaraComponents;
		{
			TArray<UNiagaraComponent*> Owned;
			Target->GetComponents<UNiagaraComponent>(Owned);
			NiagaraComponents.Append(Owned);
		}

		CollectNiagaraComponentsRecursive(Target->GetRootComponent(), NiagaraComponents);

		int32 NumPatched = 0;
		for (UNiagaraComponent* Comp : NiagaraComponents)
		{
			if (Comp)
			{
				Comp->SetAsset(InSystem, /*bResetExistingOverrideParameters=*/ false);
				++NumPatched;
			}
		}
		return NumPatched;
	}

	static void ShowToast(const FText& Text, SNotificationItem::ECompletionState State)
	{
		FNotificationInfo Info(Text);
		Info.ExpireDuration = 4.0f;
		Info.bUseLargeFont = false;
		TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			Item->SetCompletionState(State);
		}
	}

	static int32 ReplayUserOverrides(AActor* Target, const FInstancedPropertyBag& Bag)
	{
		if (!Target || !Bag.IsValid())
		{
			return 0;
		}

		const UPropertyBag* BagStruct = Bag.GetPropertyBagStruct();
		if (!BagStruct)
		{
			return 0;
		}

		const uint8* SourceMemory = Bag.GetValue().GetMemory();
		if (!SourceMemory)
		{
			return 0;
		}

		UClass* TargetClass = Target->GetClass();
		int32 NumApplied = 0;

		for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
		{
			if (!Desc.CachedProperty)
			{
				continue;
			}

			FProperty* DestProperty = TargetClass->FindPropertyByName(Desc.Name);
			if (!DestProperty || !DestProperty->SameType(Desc.CachedProperty))
			{
				continue;
			}

			const void* SourceAddress = Desc.CachedProperty->ContainerPtrToValuePtr<void>(SourceMemory);
			void* DestAddress = DestProperty->ContainerPtrToValuePtr<void>(Target);
			DestProperty->CopyCompleteValue(DestAddress, SourceAddress);
			++NumApplied;
		}

		return NumApplied;
	}
}

FNiagaraBlueprintPreviewController::FNiagaraBlueprintPreviewController(UNiagaraSystem* InSystem)
	: SystemWeak(InSystem)
{
	PreviewScene = MakeShared<FAdvancedPreviewScene>(FPreviewScene::ConstructionValues());

	if (UWorld* World = PreviewScene.IsValid() ? PreviewScene->GetWorld() : nullptr)
	{
		if (AWorldSettings* Settings = World->GetWorldSettings())
		{
			Settings->SetIsTemporarilyHiddenInEditor(false);
		}
	}

#if WITH_EDITOR
	if (GEditor)
	{
		BPCompiledHandle = GEditor->OnBlueprintCompiled().AddRaw(this, &FNiagaraBlueprintPreviewController::HandleBlueprintCompiled);
	}
#endif
	ObjectsReplacedHandle = FCoreUObjectDelegates::OnObjectsReplaced.AddRaw(this, &FNiagaraBlueprintPreviewController::HandleObjectsReplaced);

	SpawnActorInternal();
}

FNiagaraBlueprintPreviewController::~FNiagaraBlueprintPreviewController()
{
#if WITH_EDITOR
	if (GEditor && BPCompiledHandle.IsValid())
	{
		GEditor->OnBlueprintCompiled().Remove(BPCompiledHandle);
	}
#endif
	if (ObjectsReplacedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectsReplaced.Remove(ObjectsReplacedHandle);
	}
	if (DeferredResetHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DeferredResetHandle);
		DeferredResetHandle.Reset();
	}

	DestroyActorInternal();
	PreviewScene.Reset();
}

UClass* FNiagaraBlueprintPreviewController::GetPreviewClass() const
{
	UNiagaraSystem* System = SystemWeak.Get();
	if (!System)
	{
		return nullptr;
	}
	UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData());
	if (!EditorData)
	{
		return nullptr;
	}
	UClass* Resolved = EditorData->GetBlueprintPreviewSettings().PreviewBlueprintClass.LoadSynchronous();
	if (Resolved && Resolved->IsChildOf(AActor::StaticClass()) && !Resolved->HasAnyClassFlags(CLASS_Abstract))
	{
		return Resolved;
	}
	return nullptr;
}

void FNiagaraBlueprintPreviewController::SetPreviewClass(UClass* NewClass)
{
	if (NewClass && !NewClass->IsChildOf(AActor::StaticClass()))
	{
		UE::Niagara::BlueprintPreview::ShowToast(LOCTEXT("NotActorClass", "BP Preview: chosen class is not an Actor."), SNotificationItem::CS_Fail);
		return;
	}

	UNiagaraSystem* System = SystemWeak.Get();
	if (!System)
	{
		return;
	}
	UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData());
	if (!EditorData)
	{
		return;
	}

	EditorData->Modify();
	EditorData->GetMutableBlueprintPreviewSettings().PreviewBlueprintClass = NewClass;

	DestroyActorInternal();
	SpawnActorInternal();
}

void FNiagaraBlueprintPreviewController::Reset()
{
	DestroyActorInternal();
	SpawnActorInternal();
}

void FNiagaraBlueprintPreviewController::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(SpawnedActor);
}

void FNiagaraBlueprintPreviewController::SpawnActorInternal()
{
	if (bSpawning)
	{
		return;
	}
	TGuardValue<bool> Guard(bSpawning, true);

	if (!UE::Niagara::BlueprintPreview::CVarEnabled.GetValueOnGameThread())
	{
		return;
	}

	UClass* PreviewClass = GetPreviewClass();
	if (!PreviewClass)
	{
		return;
	}

	UWorld* World = PreviewScene.IsValid() ? PreviewScene->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	UNiagaraSystem* System = SystemWeak.Get();

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.bDeferConstruction = true;
	Params.ObjectFlags = RF_Transient;

	AActor* NewActor = World->SpawnActor<AActor>(PreviewClass, FTransform::Identity, Params);
	if (!NewActor)
	{
		UE::Niagara::BlueprintPreview::ShowToast(LOCTEXT("SpawnFailed", "BP Preview: failed to spawn actor."), SNotificationItem::CS_Fail);
		return;
	}

	bool bAutoInject = true;
	bool bOverrideSysRefs = true;
	bool bOverrideCompAssets = true;
	if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
	{
		const FNiagaraSystemBlueprintPreviewSettings& Settings = EditorData->GetBlueprintPreviewSettings();
		bAutoInject = Settings.bAutoInjectSystem;
		bOverrideSysRefs = Settings.bOverrideNiagaraSystemReferences;
		bOverrideCompAssets = Settings.bOverrideNiagaraComponentAssets;
	}

	if (bAutoInject && bOverrideSysRefs)
	{
		UE::Niagara::BlueprintPreview::InjectSystemReferences(NewActor, System);
	}

	// Replay before FinishSpawning so the Construction Script reads the user-edited values.
	if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
	{
		UE::Niagara::BlueprintPreview::ReplayUserOverrides(NewActor, EditorData->GetBlueprintPreviewSettings().UserOverrides);
	}

	NewActor->FinishSpawning(FTransform::Identity, /*bIsDefaultTransform=*/ true);

	if (bAutoInject && bOverrideCompAssets)
	{
		UE::Niagara::BlueprintPreview::InjectComponentAssets(NewActor, System);
	}

	SpawnedActor = NewActor;
	SpawnedActorChangedDelegate.Broadcast();
}

void FNiagaraBlueprintPreviewController::DestroyActorInternal()
{
	if (SpawnedActor)
	{
		if (UWorld* World = SpawnedActor->GetWorld())
		{
			World->DestroyActor(SpawnedActor);
		}
		SpawnedActor = nullptr;
		SpawnedActorChangedDelegate.Broadcast();
	}
}

void FNiagaraBlueprintPreviewController::RequestDeferredReset()
{
	if (bResetPending)
	{
		return;
	}
	bResetPending = true;

	DeferredResetHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float) -> bool
	{
		DeferredResetHandle.Reset();
		bResetPending = false;
		Reset();
		return false; // one-shot
	}));
}

void FNiagaraBlueprintPreviewController::HandleBlueprintCompiled()
{
	if (!SpawnedActor)
	{
		return;
	}
	UClass* SpawnedClass = SpawnedActor->GetClass();
	UClass* PreviewClass = GetPreviewClass();
	if (!SpawnedClass || !PreviewClass)
	{
		RequestDeferredReset();
		return;
	}
	if (SpawnedClass == PreviewClass || SpawnedClass->IsChildOf(PreviewClass) || PreviewClass->IsChildOf(SpawnedClass))
	{
		RequestDeferredReset();
	}
}

void FNiagaraBlueprintPreviewController::HandleObjectsReplaced(const TMap<UObject*, UObject*>& Map)
{
	if (!SpawnedActor)
	{
		return;
	}
	if (Map.Contains(SpawnedActor))
	{
		RequestDeferredReset();
		return;
	}
	for (const TPair<UObject*, UObject*>& Pair : Map)
	{
		if (Pair.Key && SpawnedActor && Pair.Key->GetClass() == SpawnedActor->GetClass())
		{
			RequestDeferredReset();
			return;
		}
	}
}

#undef LOCTEXT_NAMESPACE
