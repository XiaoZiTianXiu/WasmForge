// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Gsplat/UnrealCanvasGsplatTools.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeJsonHelpers.h"
#include "UnrealCanvasBridgeModule.h"

#include "Editor.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "Modules/ModuleManager.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetImportTask.h"
#include "IAssetTools.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/Guid.h"

#include "JsonDomBuilder.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ModelContextProtocolToolResults.h"

// Short alias for the shared JSON / editor-world helpers. Call sites in this
// file qualify with `MBP::` rather than bringing the names into the anonymous
// namespace via `using` — under the buildfarm's `-allmodules -nopch` unity
// build, Cutout/UnrealCanvasCutoutTools.cpp lands in the same TU and its own
// anonymous-namespace copies of these helpers would make unqualified lookups
// ambiguous. Cutout's TU-local symbols are out of scope here; MBP:: refers
// unambiguously to the shared inline versions in UnrealCanvasBridgeJsonHelpers.h.
namespace MBP = UE::UnrealCanvasBridge::Private;

namespace
{

	// ===========================================================================
	// Foundation GaussianSplat reflection bindings
	//
	// We bind to the foundation GaussianSplat plugin's classes (UGaussianSplat /
	// AGaussianSplatActor / UGaussianSplatComponent) at runtime via FindObject
	// rather than including their headers. Those headers live in the plugin's
	// Internal/ folder (not Public/), so a hard Build.cs dependency would have
	// to reach into Internal/ — reflection lets us avoid that coupling. The
	// foundation plugin is loaded at PostConfigInit (per its .uplugin), so by
	// the time any MCP tool fires the classes are already registered.
	//
	// If any lookup fails (plugin not loaded, name changed, etc.) we surface an
	// MCP error rather than crashing — same robustness shape as the cutout tools
	// when expected assets go missing.
	// ===========================================================================

	struct FGsplatBindings
	{
		UClass* AssetClass         = nullptr;   // UGaussianSplat (foundation plugin)
		UClass* ActorClass         = nullptr;   // AGaussianSplatActor (foundation plugin)
		UClass* ComponentClass     = nullptr;   // UGaussianSplatComponent (foundation plugin)
		FObjectProperty* AssetProp = nullptr;   // UGaussianSplatComponent::Asset
		FObjectProperty* CompProp  = nullptr;   // AGaussianSplatActor::GaussianSplatComponent
		bool bResolved             = false;
		FString LastError;
	};

	/** Resolve and cache pointers to the foundation GaussianSplat plugin's
	 *  reflected types. Called once on first MCP-tool invocation; subsequent
	 *  calls reuse the cache. UE addresses script classes via
	 *  `/Script/<ModuleName>.<TypeName>` paths. */
	const FGsplatBindings& GetBindings()
	{
		static FGsplatBindings Cache;
		if (Cache.bResolved && !Cache.LastError.IsEmpty())
		{
			// Previous attempt failed; retry once per call so a plugin loaded
			// post-startup still resolves cleanly.
			Cache.LastError.Reset();
		}
		if (Cache.AssetClass && Cache.ActorClass && Cache.ComponentClass && Cache.AssetProp && Cache.CompProp)
		{
			Cache.bResolved = true;
			return Cache;
		}

		// Retargeted to the foundation `GaussianSplat` plugin classes (asset +
		// component + actor) rather than the `NiagaraGaussianSplat` wrapper. The
		// wrapper plugin doesn't actually define UNiagaraGaussianSplat /
		// UNiagaraGaussianSplatComponent — those names never existed in this
		// branch. The asset type IS UGaussianSplat from the foundation plugin;
		// the NiagaraGaussianSplat plugin only adds an alternative renderer actor
		// (ANiagaraGaussianSplatActor, which holds a UGaussianSplatComponent
		// internally). Using the foundation AGaussianSplatActor directly means we
		// don't depend on the Niagara plugin loading at spawn time — the runtime
		// module `GaussianSplat` is the only must-load.
		FModuleManager::Get().LoadModule(TEXT("GaussianSplat"));
		// GaussianSplatEditor hosts the .ply -> UGaussianSplat import factory used
		// by ImportPlyAsSplatAsset below. Best-effort load: if it fails the spawn
		// still works for already-imported assets, but the import-from-disk flow
		// will fall over and we surface that error there.
		FModuleManager::Get().LoadModule(TEXT("GaussianSplatEditor"));

		Cache.AssetClass     = FindObject<UClass>(nullptr, TEXT("/Script/GaussianSplat.GaussianSplat"));
		Cache.ActorClass     = FindObject<UClass>(nullptr, TEXT("/Script/GaussianSplat.GaussianSplatActor"));
		Cache.ComponentClass = FindObject<UClass>(nullptr, TEXT("/Script/GaussianSplat.GaussianSplatComponent"));

		if (!Cache.AssetClass)
		{
			Cache.LastError = TEXT("UGaussianSplat class not found — is the GaussianSplat plugin enabled in this project's .uproject?");
		}
		else if (!Cache.ActorClass)
		{
			Cache.LastError = TEXT("AGaussianSplatActor class not found — is the GaussianSplat plugin enabled?");
		}
		else if (!Cache.ComponentClass)
		{
			Cache.LastError = TEXT("UGaussianSplatComponent class not found — is the GaussianSplat plugin enabled?");
		}
		else
		{
			// Foundation component's splat-asset reference is `Asset`; foundation
			// actor's component slot is `GaussianSplatComponent` (vs the Niagara
			// actor's `NiagaraGaussianSplatComponent` slot of the same underlying
			// type). Names from
			// Engine/Plugins/GaussianSplat/Source/GaussianSplat/Internal/{GaussianSplatActor,GaussianSplatComponent}.h.
			Cache.AssetProp = CastField<FObjectProperty>(Cache.ComponentClass->FindPropertyByName(TEXT("Asset")));
			Cache.CompProp  = CastField<FObjectProperty>(Cache.ActorClass->FindPropertyByName(TEXT("GaussianSplatComponent")));
			if (!Cache.AssetProp)
			{
				Cache.LastError = TEXT("UGaussianSplatComponent::Asset property not found — plugin layout changed?");
			}
			else if (!Cache.CompProp)
			{
				Cache.LastError = TEXT("AGaussianSplatActor::GaussianSplatComponent property not found — plugin layout changed?");
			}
		}

		Cache.bResolved = true;
		return Cache;
	}

	// ===========================================================================
	// Splat asset persistence
	// ===========================================================================

	static const FString GeneratedSplatFolder = FString(UE::UnrealCanvas::ExternalNames::GeneratedContentRoot) / TEXT("Splats/Generated");

	/** Import a .ply file from disk into a UGaussianSplat asset (foundation
	 *  plugin) under GeneratedSplatFolder. Routes through UE's
	 *  standard asset-import pipeline (IAssetTools::ImportAssetTasks), which
	 *  dispatches to the UGaussianSplatFactory (in the foundation plugin's
	 *  GaussianSplatEditor module) based on the .ply extension.
	 *  Returns nullptr on failure with a description in OutError.
	 *
	 *  Why the standard import pipeline (vs hand-rolled .ply decode): the
	 *  foundation plugin owns the asset's internal layout (compressed gaussian
	 *  buffers, runtime tuning). Going through its factory keeps us forward-
	 *  compatible with format changes; a manual decoder would have to track
	 *  the binary layout across engine versions. */
	UObject* ImportPlyAsSplatAsset(const FString& PlyDiskPath,
	                               const FString& DestinationFolder,
	                               const FString& AssetName,
	                               FString& OutError)
	{
		if (!FPaths::FileExists(PlyDiskPath))
		{
			OutError = FString::Printf(TEXT("PLY file not found on disk: %s"), *PlyDiskPath);
			return nullptr;
		}

		// Materialize the on-disk folder before SavePackage tries to write into
		// it — same recipe used by the cutout PNG persistence helper.
		IAssetRegistry& AssetRegistry =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		if (!AssetRegistry.PathExists(DestinationFolder))
		{
			const FString FolderDiskPath = FPaths::ConvertRelativePathToFull(
				FPackageName::LongPackageNameToFilename(DestinationFolder + TEXT("/")));
			if (!FolderDiskPath.IsEmpty() && !IFileManager::Get().DirectoryExists(*FolderDiskPath))
			{
				IFileManager::Get().MakeDirectory(*FolderDiskPath, /*Tree=*/true);
			}
			AssetRegistry.AddPath(DestinationFolder);
		}

		FAssetToolsModule& AssetToolsModule =
			FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");

		TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
		Task->Filename        = PlyDiskPath;
		Task->DestinationPath = DestinationFolder;
		Task->DestinationName = AssetName;
		Task->bAutomated       = true;
		Task->bReplaceExisting = true;
		Task->bSave            = true;

		TArray<UAssetImportTask*> Tasks;
		Tasks.Add(Task.Get());
		AssetToolsModule.Get().ImportAssetTasks(Tasks);

		const FGsplatBindings& Bindings = GetBindings();
		UObject* SplatAsset = nullptr;
		for (UObject* Obj : Task->GetObjects())
		{
			if (Obj && Bindings.AssetClass && Obj->IsA(Bindings.AssetClass))
			{
				SplatAsset = Obj;
				break;
			}
		}
		if (!SplatAsset)
		{
			// ImportAssetTasks sometimes reports an existing asset on replace
			// instead of re-emitting it in GetObjects(). Fall back to a registry
			// lookup at the expected path.
			const FString ObjectPath = FString::Printf(TEXT("%s/%s.%s"),
				*DestinationFolder, *AssetName, *AssetName);
			FAssetData Data = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
			if (Data.IsValid())
			{
				SplatAsset = Data.GetAsset();
			}
		}
		if (!SplatAsset)
		{
			OutError = FString::Printf(
				TEXT("UGaussianSplatFactory did not produce an asset for %s. "
				     "Check the editor Output Log for factory-side errors."), *PlyDiskPath);
			return nullptr;
		}
		return SplatAsset;
	}

	// ===========================================================================
	// Tagged-actor lifecycle helpers
	// ===========================================================================

	/** Find the first AGaussianSplatActor in World carrying TagName. */
	AActor* FindGsplatActorByTag(UWorld* World, const FName& TagName)
	{
		const FGsplatBindings& Bindings = GetBindings();
		if (!World || !Bindings.ActorClass || TagName.IsNone())
		{
			return nullptr;
		}
		for (TActorIterator<AActor> It(World, Bindings.ActorClass); It; ++It)
		{
			if (It->ActorHasTag(TagName))
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Find an actor (any class derived from AGaussianSplatActor) by the
	 *  GsplatID tag that SpawnGsplatFromPLY stamps on every spawn. */
	AActor* FindGsplatActorByID(UWorld* World, const FGuid& Id)
	{
		const FGsplatBindings& Bindings = GetBindings();
		if (!World || !Bindings.ActorClass || !Id.IsValid())
		{
			return nullptr;
		}
		const FName IdTag(*FString::Printf(TEXT("GsplatID:%s"),
			*Id.ToString(EGuidFormats::DigitsWithHyphens)));
		for (TActorIterator<AActor> It(World, Bindings.ActorClass); It; ++It)
		{
			if (It->ActorHasTag(IdTag))
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Extract the splat-asset reference from an actor via reflection. Returns
	 *  null when the actor's component has no asset bound. */
	UObject* GetSplatAsset(AActor* Actor)
	{
		const FGsplatBindings& Bindings = GetBindings();
		if (!Actor || !Bindings.CompProp || !Bindings.AssetProp)
		{
			return nullptr;
		}
		UObject* Component = Bindings.CompProp->GetObjectPropertyValue_InContainer(Actor);
		if (!Component)
		{
			return nullptr;
		}
		return Bindings.AssetProp->GetObjectPropertyValue_InContainer(Component);
	}
}


// ===========================================================================
// FUnrealCanvasSpawnGsplatFromPLYTool
// ===========================================================================

FString FUnrealCanvasSpawnGsplatFromPLYTool::GetDescription() const
{
	return FString::Printf(TEXT("Import a 3D Gaussian Splat .ply file from a disk path into a "
	            "UGaussianSplat asset under %s/, "
	            "then spawn an AGaussianSplatActor at the requested transform "
	            "wired to it. Default ActorTag is \"UnrealCanvasSplat\" so re-runs "
	            "replace the previous actor in place; pass a unique tag to keep "
	            "multiple splats in one level. Each call generates a fresh "
	            "asset name (SPLAT_<short-guid>) so a regenerated .ply at the "
	            "same disk path produces a new asset rather than overwriting "
	            "the prior one — useful for A/B comparison across training "
	            "runs. Returns the gsplatId, actor path, and asset path."), *GeneratedSplatFolder);
}

TSharedPtr<FJsonObject> FUnrealCanvasSpawnGsplatFromPLYTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject PlyPathProp;
	PlyPathProp.Set(TEXT("type"), TEXT("string"));
	PlyPathProp.Set(TEXT("description"), TEXT("Absolute path to a Gaussian Splat .ply file on disk."));

	FJsonDomBuilder::FObject LocationProp = MBP::MakeNumArray3Prop(
		TEXT("Optional world-space location [x, y, z] in Unreal units. Defaults to (0, 0, 0)."));
	FJsonDomBuilder::FObject RotationProp = MBP::MakeNumArray3Prop(
		TEXT("Optional rotation [pitch, yaw, roll] in degrees. Defaults to (0, 0, 0)."));

	FJsonDomBuilder::FObject ActorTagProp;
	ActorTagProp.Set(TEXT("type"), TEXT("string"));
	ActorTagProp.Set(TEXT("description"), TEXT("Tag identifying the splat actor in the level. "
		"Existing actors with this tag are updated in place rather than duplicated. Default: \"UnrealCanvasSplat\"."));

	FJsonDomBuilder::FObject LabelProp;
	LabelProp.Set(TEXT("type"), TEXT("string"));
	LabelProp.Set(TEXT("description"), TEXT("Optional display label applied to the actor (visible in the "
		"World Outliner). Defaults to a sanitized form of the .ply filename."));

	FJsonDomBuilder::FObject ReplaceProp;
	ReplaceProp.Set(TEXT("type"), TEXT("boolean"));
	ReplaceProp.Set(TEXT("description"), TEXT("When true (default), an existing actor with the same "
		"ActorTag is updated in place. When false, a new actor is spawned alongside the existing one."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("ply_path"),         PlyPathProp);
	Properties.Set(TEXT("location"),         LocationProp);
	Properties.Set(TEXT("rotation"),         RotationProp);
	Properties.Set(TEXT("actor_tag"),        ActorTagProp);
	Properties.Set(TEXT("label"),            LabelProp);
	Properties.Set(TEXT("replace_existing"), ReplaceProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("ply_path"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSpawnGsplatFromPLYTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString PlyPath;
	if (!Params->TryGetStringField(TEXT("ply_path"), PlyPath) || PlyPath.IsEmpty())
	{
		return MakeErrorResult(TEXT("'ply_path' is required."));
	}

	FVector Location = FVector::ZeroVector;
	MBP::TryGetVector3Field(Params, TEXT("location"), Location);

	FRotator Rotation = FRotator::ZeroRotator;
	FVector RotVec;
	if (MBP::TryGetVector3Field(Params, TEXT("rotation"), RotVec))
	{
		Rotation = FRotator(RotVec.X, RotVec.Y, RotVec.Z);
	}

	FString ActorTag = TEXT("UnrealCanvasSplat");
	Params->TryGetStringField(TEXT("actor_tag"), ActorTag);

	FString Label;
	Params->TryGetStringField(TEXT("label"), Label);

	bool bReplaceExisting = true;
	Params->TryGetBoolField(TEXT("replace_existing"), bReplaceExisting);

	UWorld* World = MBP::GetEditorWorld();
	if (!World)
	{
		return MakeErrorResult(TEXT("No editor world available."));
	}

	const FGsplatBindings& Bindings = GetBindings();
	if (!Bindings.LastError.IsEmpty())
	{
		return MakeErrorResult(Bindings.LastError);
	}

	// One unique asset per spawn — the splat plugin's import factory deduplicates
	// by name within a folder, but we want fresh PLYs at the same disk path to
	// produce fresh assets so the user can A/B between training runs in-editor
	// without overwriting prior work.
	const FString AssetName = FString::Printf(TEXT("SPLAT_%s"),
		*FGuid::NewGuid().ToString(EGuidFormats::Short));

	FString ImportError;
	UObject* SplatAsset = ImportPlyAsSplatAsset(PlyPath, GeneratedSplatFolder, AssetName, ImportError);
	if (!SplatAsset)
	{
		return MakeErrorResult(ImportError);
	}

	const FTransform Transform(Rotation, Location, FVector::OneVector);

	const FName TagName = ActorTag.IsEmpty() ? NAME_None : FName(*ActorTag);

	AActor* Actor = nullptr;
	if (bReplaceExisting && !TagName.IsNone())
	{
		Actor = FindGsplatActorByTag(World, TagName);
	}

	if (Actor)
	{
		Actor->SetActorTransform(Transform);
	}
	else
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Actor = World->SpawnActor<AActor>(Bindings.ActorClass, Transform, SpawnParams);
		if (!Actor)
		{
			return MakeErrorResult(TEXT("Failed to spawn AGaussianSplatActor."));
		}
		if (!TagName.IsNone())
		{
			Actor->Tags.AddUnique(TagName);
		}
	}

	// Stamp a unique GsplatID tag so ListGsplats / RemoveGsplat can address the
	// actor without relying on the human-supplied ActorTag (which may collide).
	const FGuid GsplatID = FGuid::NewGuid();
	const FString GsplatIDStr = GsplatID.ToString(EGuidFormats::DigitsWithHyphens);
	const FName GsplatIDTag(*FString::Printf(TEXT("GsplatID:%s"), *GsplatIDStr));
	// Strip any pre-existing GsplatID tag carried over from a re-used actor so
	// there's exactly one GsplatID per live actor.
	Actor->Tags.RemoveAll([](const FName& Tag) {
		return Tag.ToString().StartsWith(TEXT("GsplatID:"));
	});
	Actor->Tags.Add(GsplatIDTag);

	// Wire the imported asset into the actor's splat component via reflection.
	UObject* Component = Bindings.CompProp->GetObjectPropertyValue_InContainer(Actor);
	if (!Component)
	{
		return MakeErrorResult(TEXT("Spawned actor is missing its GaussianSplatComponent."));
	}
	Bindings.AssetProp->SetObjectPropertyValue_InContainer(Component, SplatAsset);

	// Rebind the component's renderer to the now-set Asset. UGaussianSplatComponent
	// chooses + binds its IGaussianSplatRenderer in OnRegister(), which has
	// already run as part of SpawnActor — at which point Asset was still null and
	// no renderer was bound. The factory path (drag-drop from the content browser)
	// gets a free rebind because the editor invokes PostEditChangeProperty when
	// the Asset property is edited via the Details panel. Setting Asset via
	// FObjectProperty::SetObjectPropertyValue_InContainer bypasses that, so we
	// force the rebind here by re-registering the component. ReregisterComponent
	// runs OnUnregister → OnRegister, and OnRegister now sees a non-null Asset.
	if (UActorComponent* SplatComp = Cast<UActorComponent>(Component))
	{
		SplatComp->ReregisterComponent();
	}

	// Friendly label — defaults to the PLY filename if the caller didn't pick one.
	if (Label.IsEmpty())
	{
		Label = FString::Printf(TEXT("UnrealCanvasSplat_%s"), *FPaths::GetBaseFilename(PlyPath));
	}
	Actor->SetActorLabel(Label);

	// Mark the level dirty so the spawn + asset reference get captured on the
	// next save. Same Bughawk-caught defect as the cutout tools — SpawnActor
	// alone doesn't reliably flip the level package's dirty flag, so a
	// save+close would silently drop the splat actor without this.
	Actor->MarkPackageDirty();

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("gsplat_id"),   GsplatIDStr);
	Result.Set(TEXT("actor_path"),  Actor->GetPathName());
	Result.Set(TEXT("asset_path"),  SplatAsset->GetPathName());
	Result.Set(TEXT("actor_tag"),   ActorTag);
	Result.Set(TEXT("label"),       Label);
	return MakeTextResult(MBP::SerializeJson(Result));
}


// ===========================================================================
// FUnrealCanvasListGsplatsTool
// ===========================================================================

FString FUnrealCanvasListGsplatsTool::GetDescription() const
{
	return TEXT("List every AGaussianSplatActor in the open editor world "
	            "carrying a GsplatID tag (stamped by SpawnGsplatFromPLY) with its "
	            "gsplatId, actor path, transform, actor label, and the splat "
	            "asset's path. Actors created outside UnrealCanvasBridge are skipped "
	            "since they have no GsplatID.");
}

TSharedPtr<FJsonObject> FUnrealCanvasListGsplatsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	FJsonDomBuilder::FObject Properties;
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasListGsplatsTool::Run(const TSharedPtr<FJsonObject>& /*Params*/)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	UWorld* World = MBP::GetEditorWorld();
	if (!World)
	{
		return MakeErrorResult(TEXT("No editor world available."));
	}

	const FGsplatBindings& Bindings = GetBindings();
	if (!Bindings.LastError.IsEmpty())
	{
		return MakeErrorResult(Bindings.LastError);
	}

	FJsonDomBuilder::FArray Splats;
	for (TActorIterator<AActor> It(World, Bindings.ActorClass); It; ++It)
	{
		AActor* A = *It;
		if (!A)
		{
			continue;
		}

		// Extract the GsplatID tag if present; skip UnrealCanvasBridge-naive actors.
		FString GsplatIDStr;
		for (const FName& Tag : A->Tags)
		{
			const FString TagStr = Tag.ToString();
			if (TagStr.StartsWith(TEXT("GsplatID:")))
			{
				GsplatIDStr = TagStr.RightChop(9); // strip "GsplatID:"
				break;
			}
		}
		if (GsplatIDStr.IsEmpty())
		{
			continue;
		}

		const FVector  Loc = A->GetActorLocation();
		const FRotator Rot = A->GetActorRotation();

		FJsonDomBuilder::FArray LocArr;
		LocArr.Add(Loc.X); LocArr.Add(Loc.Y); LocArr.Add(Loc.Z);

		FJsonDomBuilder::FArray RotArr;
		RotArr.Add(Rot.Pitch); RotArr.Add(Rot.Yaw); RotArr.Add(Rot.Roll);

		FJsonDomBuilder::FObject Entry;
		Entry.Set(TEXT("gsplat_id"),  GsplatIDStr);
		Entry.Set(TEXT("actor_path"), A->GetPathName());
		Entry.Set(TEXT("label"),      A->GetActorLabel());
		Entry.Set(TEXT("location"),   LocArr);
		Entry.Set(TEXT("rotation"),   RotArr);

		if (UObject* Asset = GetSplatAsset(A))
		{
			Entry.Set(TEXT("asset_path"), Asset->GetPathName());
		}
		Splats.Add(Entry);
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("gsplats"), Splats);
	return MakeTextResult(MBP::SerializeJson(Result));
}


// ===========================================================================
// FUnrealCanvasRemoveGsplatTool
// ===========================================================================

FString FUnrealCanvasRemoveGsplatTool::GetDescription() const
{
	return FString::Printf(TEXT("Destroy a gsplat actor by gsplatId. The underlying .uasset stays "
	            "on disk under %s/ — same orphan-asset "
	            "policy as the cutout tools, manual cleanup via the content "
	            "browser for now."), *GeneratedSplatFolder);
}

TSharedPtr<FJsonObject> FUnrealCanvasRemoveGsplatTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("gsplat_id GUID returned by SpawnGsplatFromPLY."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("gsplat_id"), IdProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("gsplat_id"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasRemoveGsplatTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString IdStr;
	if (!Params->TryGetStringField(TEXT("gsplat_id"), IdStr))
	{
		return MakeErrorResult(TEXT("'gsplat_id' is required."));
	}
	FGuid Id;
	if (!FGuid::Parse(IdStr, Id))
	{
		return MakeErrorResult(FString::Printf(TEXT("'gsplat_id' is not a valid GUID: %s"), *IdStr));
	}

	UWorld* World = MBP::GetEditorWorld();
	if (!World)
	{
		return MakeErrorResult(TEXT("No editor world available."));
	}

	const FGsplatBindings& Bindings = GetBindings();
	if (!Bindings.LastError.IsEmpty())
	{
		return MakeErrorResult(Bindings.LastError);
	}

	AActor* Actor = FindGsplatActorByID(World, Id);
	if (!Actor)
	{
		return MakeErrorResult(FString::Printf(TEXT("No gsplat actor with gsplat_id %s."), *IdStr));
	}

	const FString ActorPath = Actor->GetPathName();
	// Capture the level package BEFORE Destroy() — once the actor is destroyed
	// GetTypedOuter / GetPackage may return null and we'd miss the dirty flag.
	UPackage* LevelPkg = Actor->GetPackage();
	Actor->Destroy();
	// Mark the level dirty so the destruction is captured on the next save.
	// Same defect class as the spawn paths: Destroy() alone doesn't flip the
	// level package's dirty flag, so a save+close could persist the now-stale
	// actor and the splat reappears on level reload.
	if (LevelPkg)
	{
		LevelPkg->MarkPackageDirty();
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("success"),    true);
	Result.Set(TEXT("actor_path"), ActorPath);
	return MakeTextResult(MBP::SerializeJson(Result));
}

namespace UE::UnrealCanvasBridge
{
	void AddGsplatTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.LevelTools.Append({
			MakeShared<FUnrealCanvasSpawnGsplatFromPLYTool>(),
			MakeShared<FUnrealCanvasListGsplatsTool>(),
			MakeShared<FUnrealCanvasRemoveGsplatTool>(),
		});
	}
}
