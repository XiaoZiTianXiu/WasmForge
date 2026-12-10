// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorToolsetHelpers.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "BlueprintEditorLibrary.h"
#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Blueprint.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "InterchangeGenericAssetsPipeline.h"
#include "InterchangeGenericMaterialPipeline.h"
#include "InterchangeGenericTexturePipeline.h"
#include "InterchangeManager.h"
#include "InterchangeProjectSettings.h"
#include "InterchangeTranslatorBase.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "ScopedTransaction.h"
#include "SubobjectData.h"
#include "SubobjectDataBlueprintFunctionLibrary.h"
#include "SubobjectDataHandle.h"
#include "SubobjectDataSubsystem.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

namespace UE::EditorToolset
{
	namespace
	{
		// --- Local helpers for SetActorTransform/AddComponent/DiffActors.
		// These duplicate a few small pieces of UActorToolset for the same reason as above.

		ETeleportType ToTeleportType(bool bTeleport)
		{
			return bTeleport ? ETeleportType::TeleportPhysics : ETeleportType::None;
		}

		bool RequireBlueprintCompiles(UBlueprint* Blueprint)
		{
			if (UBlueprintEditorLibrary::CompileBlueprint(Blueprint))
			{
				return true;
			}
			UKismetSystemLibrary::RaiseScriptError(
				FString::Printf(TEXT("Blueprint '%s' failed to compile."), *Blueprint->GetName()));
			return false;
		}

		void GatherSubobjectHandles(AActor* Actor, TArray<FSubobjectDataHandle>& OutHandles)
		{
			OutHandles.Reset();
			if (USubobjectDataSubsystem* Subsystem = USubobjectDataSubsystem::Get())
			{
				Subsystem->GatherSubobjectData(Actor, OutHandles);
			}
		}

		UObject* GetDefaultObjectForBlueprint(UBlueprint* Blueprint)
		{
			return (Blueprint && Blueprint->GeneratedClass) ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
		}

		// Mirrors UActorToolset::GetRootComponent's blueprint-CDO fallback: a bare AActor's root
		// component pointer is set directly, but a Blueprint's CDO only has its root discoverable
		// via the SubobjectDataSubsystem.
		USceneComponent* ResolveRootComponent(AActor* Actor)
		{
			if (USceneComponent* Root = Actor->GetRootComponent())
			{
				return Root;
			}
			TArray<FSubobjectDataHandle> Handles;
			GatherSubobjectHandles(Actor, Handles);
			for (const FSubobjectDataHandle& Handle : Handles)
			{
				const FSubobjectData* Data = Handle.GetData();
				if (Data && Data->IsRootComponent())
				{
					return const_cast<USceneComponent*>(
						Cast<USceneComponent>(USubobjectDataBlueprintFunctionLibrary::GetAssociatedObject(*Data)));
				}
			}
			return nullptr;
		}
	}

	bool RequireEditable(UObject* Object)
	{
		AActor* Actor = Cast<AActor>(Object);
		if (!Actor)
		{
			if (const UActorComponent* Component = Cast<UActorComponent>(Object))
			{
				Actor = Cast<AActor>(Component->GetOuter());
			}
		}
		if (!Actor)
		{
			return true;
		}

		UWorld* World = Actor->GetWorld();
		if (!World)
		{
			return true;
		}

		ULevelInstanceSubsystem* LevelInstanceSubsystem = World->GetSubsystem<ULevelInstanceSubsystem>();
		if (!LevelInstanceSubsystem)
		{
			return true;
		}

		ILevelInstanceInterface* OwningLevelInstance = LevelInstanceSubsystem->GetOwningLevelInstance(Actor->GetLevel());
		if (!OwningLevelInstance || LevelInstanceSubsystem->IsEditingLevelInstance(OwningLevelInstance))
		{
			return true;
		}

		const AActor* LevelInstanceActor = CastChecked<AActor>(OwningLevelInstance);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("'%s' is inside level instance '%s' which is not in edit mode. Edit the level instance before modifying it."),
			*Actor->GetActorLabel(), *LevelInstanceActor->GetActorLabel()));
		return false;
	}

	namespace
	{
		bool IsRegisteredActor(const AActor* Actor)
		{
			const USceneComponent* Root = Actor->GetRootComponent();
			return !Root || Root->IsRegistered();
		}

		// Recomputes Component's world transform from its stored relative transform, after those of its
		// unregistered attach ancestors, skipping any already in Updated. Within one call it is always
		// recomputed rather than conditionally: an unregistered parent has no AttachChildren to push its
		// own changes down to this one, so a flag set by an earlier call may be stale.
		void UpdateUnregisteredWorldTransform(USceneComponent* Component, TSet<USceneComponent*>& Updated)
		{
			TArray<USceneComponent*, TInlineAllocator<8>> Chain;
			for (USceneComponent* Current = Component;
				Current && !Current->IsRegistered() && !Updated.Contains(Current);
				Current = Current->GetAttachParent())
			{
				Chain.Add(Current);
			}
			for (int32 Index = Chain.Num() - 1; Index >= 0; --Index)
			{
				Chain[Index]->UpdateComponentToWorld();
				Updated.Add(Chain[Index]);
			}
		}
	}

	// The engine only computes a component's world transform and bounds when it registers, so until then
	// they read as identity and world-space writes are computed against identity. That is the state of an
	// actor loaded without its level being opened. UpdateComponentToWorld computes them from the stored
	// relative transforms; on an unregistered component it creates or updates no render, physics or
	// navigation state, and only the editor's component-transform-changed event fires. A socket on an
	// unregistered skinned mesh resolves relative to the world origin, because bone poses only exist once
	// the mesh registers.
	void ReconcileWorldTransform(UObject* Object)
	{
		UActorComponent* Component = Cast<UActorComponent>(Object);
		AActor* Actor = Component ? Component->GetOwner() : Cast<AActor>(Object);
		if (!Actor || Actor->IsTemplate())
		{
			return;
		}
		TSet<USceneComponent*> Updated;
		if (!IsRegisteredActor(Actor))
		{
			Actor->ForEachComponent<USceneComponent>(false, [&Updated](USceneComponent* SceneComponent)
			{
				UpdateUnregisteredWorldTransform(SceneComponent, Updated);
			});
		}
		else if (USceneComponent* SceneComponent = Cast<USceneComponent>(Component))
		{
			UpdateUnregisteredWorldTransform(SceneComponent, Updated);
		}
	}

	FBox GetActorBounds(AActor* Actor)
	{
		FVector Origin;
		FVector Extent;
		if (IsRegisteredActor(Actor))
		{
			// Virtual: some actors (e.g. groups) report bounds that are not their components'.
			Actor->GetActorBounds(false, Origin, Extent);
			return FBox(Origin - Extent, Origin + Extent);
		}
		ReconcileWorldTransform(Actor);
		// AActor::GetComponentsBoundingBox counts registered components only; count the ones that opening
		// the level would register. Components that registration itself creates (e.g. an empty actor's
		// editor sprite) and GetActorBounds overrides are not seen.
		FBox Box(ForceInit);
		Actor->ForEachComponent<UPrimitiveComponent>(false, [&Box](const UPrimitiveComponent* Primitive)
		{
			if (Primitive->bAutoRegister)
			{
				Box += Primitive->Bounds.GetBox();
			}
		});
		// The same shape as AActor::GetActorBounds, which reports no components as a point at the origin.
		Box.GetCenterAndExtents(Origin, Extent);
		return FBox(Origin - Extent, Origin + Extent);
	}

	void SetActorTransform(AActor* Actor, const FTransform& Xform, bool bWorldSpace)
	{
		if (!Actor)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
			return;
		}
		if (!RequireEditable(Actor))
		{
			return;
		}
		if (bWorldSpace)
		{
			ReconcileWorldTransform(Actor);
		}
		UBlueprint* Blueprint = UBlueprintEditorLibrary::GetBlueprintAsset(Actor->GetOuter());
		if (Blueprint)
		{
			USceneComponent* Root = ResolveRootComponent(Actor);
			if (!Root)
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("Cannot set transform on blueprint actor \"%s\" because it has no root component. ")
					TEXT("Add a SceneComponent first."), *Actor->GetActorLabel()));
				return;
			}
			Root->Modify();
			Root->SetRelativeTransform(Xform, false, nullptr, ToTeleportType(true));
			RequireBlueprintCompiles(Blueprint);
			return;
		}
		if (USceneComponent* Root = Actor->GetRootComponent())
		{
			Root->Modify();
		}
		if (bWorldSpace)
		{
			Actor->SetActorTransform(Xform, false, nullptr, ToTeleportType(true));
		}
		else
		{
			Actor->SetActorRelativeTransform(Xform, false, nullptr, ToTeleportType(true));
		}
	}

	FString DiffActors(AActor* OldActor, AActor* NewActor)
	{
		if (!OldActor || !NewActor)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("OldActor and NewActor must not be null."));
			return FString();
		}
		return UE::ToolsetRegistry::DiffCanonicalJson(
			MakeShared<FJsonValueObject>(UE::ToolsetRegistry::CanonicalActorStateJson(OldActor)),
			MakeShared<FJsonValueObject>(UE::ToolsetRegistry::CanonicalActorStateJson(NewActor)));
	}

	UActorComponent* AddComponentSubobject(
		const FSubobjectDataHandle& BaseHandle, UClass* ComponentType, const FString& Name, UBlueprint* Blueprint)
	{
		USubobjectDataSubsystem* Subsystem = USubobjectDataSubsystem::Get();
		FAddNewSubobjectParams Params;
		Params.ParentHandle = BaseHandle;
		Params.NewClass = ComponentType;
		Params.BlueprintContext = Blueprint;
		FText FailReason;
		const FSubobjectDataHandle NewHandle = Subsystem->AddNewSubobject(Params, FailReason);
		if (!FailReason.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FailReason.ToString());
			return nullptr;
		}
		Subsystem->RenameSubobject(NewHandle, FText::FromString(Name));

		// The caller (AddComponent) compiles the Blueprint once at the end of the call.
		FSubobjectData* NewData = NewHandle.GetData();
		return NewData ? const_cast<UActorComponent*>(
			Cast<UActorComponent>(USubobjectDataBlueprintFunctionLibrary::GetAssociatedObject(*NewData))) : nullptr;
	}

	UActorComponent* AddComponent(
		UObject* Owner, UClass* ComponentType, const FString& Name, const FText& UndoDescription)
	{
		if (!Owner)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Owner must not be null."));
			return nullptr;
		}
		if (!ComponentType || !ComponentType->IsChildOf(UActorComponent::StaticClass()))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%s is not an ActorComponent."), ComponentType ? *ComponentType->GetName() : TEXT("null")));
			return nullptr;
		}
		// USubobjectDataSubsystem refuses these, but only after the parent has been modified.
		if (ComponentType->ClassWithin && ComponentType->ClassWithin != UObject::StaticClass())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%s cannot be added because it has \"Within\" markup."), *ComponentType->GetName()));
			return nullptr;
		}
		if (!RequireEditable(Owner))
		{
			return nullptr;
		}

		// Extract the actor, blueprint, and component objects from the passed in owner, which could
		// be an Actor, Blueprint, or SceneComponent. If Blueprint is null it means we are dealing with
		// a scene instance.
		AActor* Actor = nullptr;
		UBlueprint* Blueprint = nullptr;
		USceneComponent* ParentComponent = nullptr;
		if (USceneComponent* OwnerComponent = Cast<USceneComponent>(Owner))
		{
			Blueprint = UBlueprintEditorLibrary::GetBlueprintAsset(OwnerComponent->GetOuter());
			// A blueprint component template's immediate outer is the generated class (or similar),
			// not an Actor - resolve the actor context from the Blueprint's CDO instead, matching
			// what USubobjectDataSubsystem::K2_GatherSubobjectDataForBlueprint does internally.
			Actor = Blueprint ? Cast<AActor>(GetDefaultObjectForBlueprint(Blueprint)) : Cast<AActor>(OwnerComponent->GetOuter());
			if (!Actor)
			{
				UKismetSystemLibrary::RaiseScriptError(
					FString::Printf(TEXT("%s is not an Actor instance."), *OwnerComponent->GetName()));
				return nullptr;
			}
			ParentComponent = OwnerComponent;
		}
		else if (AActor* OwnerActor = Cast<AActor>(Owner))
		{
			Blueprint = UBlueprintEditorLibrary::GetBlueprintAsset(OwnerActor->GetOuter());
			Actor = OwnerActor;
		}
		else if (UBlueprint* OwnerBlueprint = Cast<UBlueprint>(Owner))
		{
			Blueprint = OwnerBlueprint;
			Actor = Cast<AActor>(GetDefaultObjectForBlueprint(Blueprint));
			if (!Actor)
			{
				UKismetSystemLibrary::RaiseScriptError(
					FString::Printf(TEXT("%s is not an Actor Blueprint."), *Blueprint->GetName()));
				return nullptr;
			}
		}
		else
		{
			UKismetSystemLibrary::RaiseScriptError(
				FString::Printf(TEXT("%s is not an Actor, Blueprint, or SceneComponent."), *Owner->GetName()));
			return nullptr;
		}

		// The arguments are good, so the edits start here.
		TOptional<FScopedTransaction> Transaction;
		if (!UndoDescription.IsEmpty())
		{
			Transaction.Emplace(UndoDescription);
		}

		// Get SubobjectDataHandles to the actor and the component we will attach to.
		FSubobjectDataHandle ActorHandle;
		FSubobjectDataHandle ParentHandle;
		TArray<FSubobjectDataHandle> Handles;
		GatherSubobjectHandles(Actor, Handles);
		for (const FSubobjectDataHandle& Handle : Handles)
		{
			FSubobjectData* Data = Handle.GetData();
			if (!Data)
			{
				continue;
			}
			if (ParentComponent && USubobjectDataBlueprintFunctionLibrary::GetAssociatedObject(*Data) == ParentComponent)
			{
				ParentHandle = Handle;
			}
			else if (!ParentComponent && Data->IsRootComponent())
			{
				ParentHandle = Handle;
			}
			else if (Data->IsActor())
			{
				ActorHandle = Handle;
			}
			if (ParentHandle.IsValid() && ActorHandle.IsValid())
			{
				break;
			}
		}

		// Determine if we are attaching to an actor or a component.
		FSubobjectDataHandle BaseHandle;
		USubobjectDataSubsystem* Subsystem = USubobjectDataSubsystem::Get();
		if (ComponentType->IsChildOf(USceneComponent::StaticClass()))
		{
			// If adding a SceneComponent, we have to attach to a pre-existing SceneComponent, so we
			// add a root component if need be.
			if (!ParentHandle.IsValid())
			{
				FAddNewSubobjectParams RootParams;
				RootParams.ParentHandle = ActorHandle;
				RootParams.NewClass = USceneComponent::StaticClass();
				RootParams.BlueprintContext = Blueprint;
				FText FailReason;
				ParentHandle = Subsystem->AddNewSubobject(RootParams, FailReason);
				if (!FailReason.IsEmpty())
				{
					UKismetSystemLibrary::RaiseScriptError(FailReason.ToString());
					return nullptr;
				}
				Subsystem->RenameSubobject(ParentHandle, FText::FromString(TEXT("DefaultSceneRoot")));
			}
			BaseHandle = ParentHandle;
		}
		else
		{
			BaseHandle = ActorHandle;
		}

		// Attaching a new scene component to an instance adds it to the parent's children without recording the
		// parent, so undo would leave the removed component listed there.
		if (!Blueprint)
		{
			if (const FSubobjectData* BaseData = BaseHandle.GetData())
			{
				if (USceneComponent* BaseComponent = const_cast<USceneComponent*>(Cast<USceneComponent>(
					USubobjectDataBlueprintFunctionLibrary::GetAssociatedObject(*BaseData))))
				{
					BaseComponent->Modify();
				}
			}
		}

		// Now, create the new component sub-object, which will be attached either to the actor or a
		// component in the actor, and will either modify the scene instance or the blueprint.
		UActorComponent* NewComponent = AddComponentSubobject(BaseHandle, ComponentType, Name, Blueprint);
		if (!NewComponent)
		{
			return nullptr;
		}

		if (Blueprint)
		{
			RequireBlueprintCompiles(Blueprint);
		}
		return NewComponent;
	}

	UAsyncImportResult* ImportMeshFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		bool bImportMaterials, bool bImportTextures, bool bReplaceExisting, bool bSave, UClass* MeshClass,
		TFunctionRef<void(UInterchangeGenericAssetsPipeline& Pipeline)> Configure)
	{
		using namespace UE::AsyncFunctionResult;

		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		UInterchangePipelineStackOverride* PipelineOverride = nullptr;
		bool bCheckDestination = true;
		ExceptionHandler.CaptureErrorsIn([&SourceFile, bImportMaterials, bImportTextures, &Configure, &PipelineOverride, &bCheckDestination]()
		{
			if (!UE::ToolsetRegistry::RequireInterchangeSupports(SourceFile, EInterchangeTranslatorAssetType::Meshes, TEXT("meshes")))
			{
				return;
			}

			// Copies of the project's pipelines, so adjusting them leaves the project's own untouched.
			const TArray<UInterchangePipelineBase*> Pipelines = UInterchangeProjectSettingsScript::GetPipelineStackFromSourceData(
				/*bIsSceneImport=*/false, UInterchangeManager::CreateSourceData(SourceFile));
			UInterchangeGenericAssetsPipeline* AssetsPipeline = nullptr;
			for (UInterchangePipelineBase* Pipeline : Pipelines)
			{
				AssetsPipeline = Cast<UInterchangeGenericAssetsPipeline>(Pipeline);
				if (AssetsPipeline)
				{
					break;
				}
			}
			if (!AssetsPipeline)
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("The project's Interchange pipeline stack for \"%s\" has no generic assets pipeline to apply the import options to."),
					*SourceFile));
				return;
			}

			if (UInterchangeGenericMaterialPipeline* MaterialPipeline = AssetsPipeline->MaterialPipeline)
			{
				MaterialPipeline->bImportMaterials = bImportMaterials;
				if (MaterialPipeline->TexturePipeline)
				{
					MaterialPipeline->TexturePipeline->bImportTextures = bImportMaterials && bImportTextures;
				}
			}
			Configure(*AssetsPipeline);

			PipelineOverride = NewObject<UInterchangePipelineStackOverride>();
			for (UInterchangePipelineBase* Pipeline : Pipelines)
			{
				PipelineOverride->AddPipeline(Pipeline);
			}
			bCheckDestination = !AssetsPipeline->bSceneNameSubFolder && !AssetsPipeline->bAssetTypeSubFolders;
		});
		if (!PipelineOverride)
		{
			return MakeErrorResult<UAsyncImportResult>(ExceptionHandler.GetException());
		}

		return UE::ToolsetRegistry::ImportAsset(FolderPath, AssetName, SourceFile, /*Factory=*/nullptr, PipelineOverride,
			bReplaceExisting, bSave, MeshClass, bCheckDestination);
	}
}
