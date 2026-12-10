// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperAssetService.h"

#include "AssetRegistry/AssetIdentifier.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetScriptingUtils.h"
#include "ContentBrowserModule.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "IContentBrowserSingleton.h"
#include "RigMapperDefinitionEditorToolkit.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperAuthoringSubsystem.h"
#include "RigMapperDefinition.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"


namespace UE::RigMapper::AssetService::Private
{
	static FRigMapperScriptAssetInfo Fail(const FString& InError)
	{
		FRigMapperScriptAssetInfo Result;
		Result.Status = InError;
		UKismetSystemLibrary::RaiseScriptError(InError);
		return Result;
	}

	static bool IsWritableRoot(const FString& InPackageName);
	static FRigMapperScriptAssetInfo MakeInfo(URigMapperDefinition* InDefinition, const FString& InStatus)
	{
		FRigMapperScriptAssetInfo Result;
		Result.bSucceeded = InDefinition != nullptr;
		Result.Status = InStatus;
		Result.Definition = InDefinition;
		if (InDefinition)
		{
			Result.AssetPath = InDefinition->GetPathName();
			Result.bEditorOpen = UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(InDefinition);
			Result.bPackageDirty = InDefinition->GetOutermost()->IsDirty();
			Result.Document = URigMapperDefinitionService::GetDocument(InDefinition);
		}
		return Result;
	}

	static bool ParseWritableAssetPath(const FString& InAssetPath, FString& OutPackageName, FString& OutAssetName, FString& OutError)
	{
		FString Path = InAssetPath;
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));
		Path.TrimStartAndEndInline();
		if (Path.IsEmpty())
		{
			OutError = TEXT("Asset path is empty.");
			return false;
		}
		// A path copied from the content browser is a virtual one (e.g. "/All/Game/..."); the checks below
		// need the internal path. This also collapses "..", which could otherwise hide the real root from them.
		FString InternalPath;
		if (!AssetScriptingUtils::TryConvertToInternalPath(Path, InternalPath))
		{
			OutError = FString::Printf(TEXT("'%s' is not a valid package path."), *InAssetPath);
			return false;
		}
		Path = MoveTemp(InternalPath);
		if (!Path.StartsWith(TEXT("/")))
		{
			OutError = TEXT("Asset path must be a long package path, such as /Game/Folder/Name.");
			return false;
		}

		while (Path.EndsWith(TEXT("/")))
		{
			Path.LeftChopInline(1);
		}
		// An object suffix is allowed only when it repeats the package asset name
		// (/Game/Dir/Name.Name). Anything else would silently create a different object.
		int32 SlashIndex = INDEX_NONE;
		int32 DotIndex = INDEX_NONE;
		Path.FindLastChar(TEXT('/'), SlashIndex);
		if (Path.FindLastChar(TEXT('.'), DotIndex) && DotIndex > SlashIndex)
		{
			const FString ObjectName = Path.Mid(DotIndex + 1);
			Path.LeftInline(DotIndex);
			if (ObjectName != FPackageName::GetLongPackageAssetName(Path))
			{
				OutError = FString::Printf(
					TEXT("Object name '%s' does not match the package name in '%s'."), *ObjectName, *Path);
				return false;
			}
		}

		FText Reason;
		if (!FPackageName::IsValidLongPackageName(Path, true, &Reason))
		{
			OutError = FString::Printf(TEXT("'%s' is not a valid package path: %s"), *Path, *Reason.ToString());
			return false;
		}
		if (!IsWritableRoot(Path))
		{
			OutError = FString::Printf(
				TEXT("'%s' is not under a writable content root: engine and read-only roots cannot hold definitions."), *Path);
			return false;
		}

		OutPackageName = Path;
		OutAssetName = FPackageName::GetLongPackageAssetName(Path);
		if (OutAssetName.IsEmpty())
		{
			OutError = TEXT("Asset path has no asset name.");
			return false;
		}
		return UE::RigMapper::AssetAccess::CanCreateAsset(
			OutPackageName + TEXT(".") + OutAssetName, *URigMapperDefinition::StaticClass(), OutError);
	}

	/**
	 * Whether the package is under a content root a definition can be written to: /Temp, or a writable root whose
	 * content does not ship with the engine. That includes /Game, project plugins and the mount point UEFN gives a
	 * project's own content. Which folders inside such a root are writable is decided by the asset permission lists
	 * (UE::RigMapper::AssetAccess), not here.
	 */
	static bool IsWritableRoot(const FString& InPackageName)
	{
		// /Temp is registered as a read-only root, since its packages are normally never saved, but it is the
		// conventional place for scratch definitions.
		if (InPackageName.StartsWith(TEXT("/Temp/")) || InPackageName == TEXT("/Temp"))
		{
			return true;
		}
		// Excludes /Script, /Memory and the other read-only roots, whose packages are never saved to disk.
		if (!FPackageName::IsValidLongPackageName(InPackageName, /*bIncludeReadOnlyRoots*/ false))
		{
			return false;
		}
		// Engine content, engine plugin content included, is shared by every project, so a project never writes to it.
		FString Filename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(InPackageName, Filename))
		{
			return false;
		}
		return !FPaths::IsUnderDirectory(
			FPaths::ConvertRelativePathToFull(Filename), FPaths::ConvertRelativePathToFull(FPaths::EngineDir()));
	}

	// Create/duplicate validate the target path up front; save/delete act on an already-loaded
	// definition and must enforce the same writable-root policy on its package.
	static bool IsWritablePackage(const UPackage* InPackage)
	{
		return InPackage && IsWritableRoot(InPackage->GetName());
	}

	static bool PackageAlreadyExists(const FString& InPackageName, const FString& InAssetName, FString& OutError)
	{
		const FString ObjectPath = InPackageName + TEXT(".") + InAssetName;
		if (FindObject<UObject>(nullptr, *ObjectPath))
		{
			OutError = FString::Printf(TEXT("An object already exists at '%s'."), *ObjectPath);
			return true;
		}
		if (FindPackage(nullptr, *InPackageName) || FPackageName::DoesPackageExist(InPackageName))
		{
			OutError = FString::Printf(TEXT("A package already exists at '%s'."), *InPackageName);
			return true;
		}
		return false;
	}

	static UAssetEditorSubsystem* GetAssetEditors()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	}

	static bool OpenEditor(URigMapperDefinition* InDefinition, FString& OutError)
	{
		UAssetEditorSubsystem* AssetEditors = GetAssetEditors();
		if (!AssetEditors)
		{
			OutError = TEXT("No asset editor subsystem is available.");
			return false;
		}
		if (!AssetEditors->OpenEditorForAsset(InDefinition, EToolkitMode::Standalone, TSharedPtr<IToolkitHost>(), false))
		{
			OutError = FString::Printf(TEXT("Failed to open the definition editor for '%s'."), *InDefinition->GetPathName());
			return false;
		}
		return true;
	}

	static bool CloseEditor(URigMapperDefinition* InDefinition)
	{
		UAssetEditorSubsystem* AssetEditors = GetAssetEditors();
		if (!AssetEditors)
		{
			return false;
		}
		AssetEditors->CloseAllEditorsForAsset(InDefinition);
		return true;
	}

	static bool RefuseConflict(URigMapperDefinition* InDefinition, FString& OutError)
	{
		URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(InDefinition);
		if (Graph && Graph->HasSyncConflictWithDefinition())
		{
			OutError = TEXT("The definition changed outside the graph while the graph has unapplied edits. Resolve that conflict before saving or closing.");
			return true;
		}
		return false;
	}

	static void DiscardUnappliedGraph(URigMapperDefinition* InDefinition)
	{
		// Only a graph with something to discard is rebuilt: the rebuild marks every earlier graph snapshot as
		// predating it, so an unneeded one would make an ordinary later undo report a conflict.
		URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(InDefinition);
		if (Graph && (Graph->IsDefinitionOutOfSync() || Graph->HasSyncConflictWithDefinition()))
		{
			Graph->RebuildGraphKeepingDefinition();
		}
	}

	// A Pose Pairs session holds unsaved examples and poses outside the definition asset. Ending it is
	// destructive, so close/delete require the same explicit consent as the graph's unapplied edits.
	static bool HasDirtyAuthoringSession(URigMapperDefinition* InDefinition)
	{
		URigMapperAuthoringSubsystem* Authoring = GEditor
			? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
		if (!Authoring)
		{
			return false;
		}
		const FRigMapperScriptSessionInfo Session = Authoring->GetSession(InDefinition);
		return Session.bExists && Session.bDirty;
	}

	static void ShutdownAuthoringSession(URigMapperDefinition* InDefinition)
	{
		if (URigMapperAuthoringSubsystem* Authoring = GEditor
			? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr)
		{
			Authoring->ShutdownSession(InDefinition);
		}
	}

	static void CollectReferencerNames(URigMapperDefinition* InDefinition, TArray<FString>& OutNames)
	{
		const FName PackageName = InDefinition->GetOutermost()->GetFName();
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetIdentifier> Referencers;
		Registry.GetReferencers(FAssetIdentifier(PackageName), Referencers);
		for (const FAssetIdentifier& Referencer : Referencers)
		{
			if (Referencer.PackageName != PackageName)
			{
				OutNames.AddUnique(Referencer.PackageName.ToString());
			}
		}

		for (TObjectIterator<URigMapperLinkedDefinitions> It; It; ++It)
		{
			URigMapperLinkedDefinitions* Linked = *It;
			if (!Linked || Linked->HasAnyFlags(RF_ClassDefaultObject))
			{
				continue;
			}
			if (Linked->BakedDefinition == InDefinition || Linked->SourceDefinitions.Contains(InDefinition))
			{
				OutNames.AddUnique(Linked->GetPathName());
			}
		}

		for (TObjectIterator<URigMapperDefinitionUserData> It; It; ++It)
		{
			URigMapperDefinitionUserData* UserData = *It;
			if (!UserData || UserData->HasAnyFlags(RF_ClassDefaultObject))
			{
				continue;
			}
			if (UserData->Definitions.Contains(InDefinition))
			{
				const UObject* Owner = UserData->GetOuter();
				OutNames.AddUnique(Owner ? Owner->GetPathName() : UserData->GetPathName());
			}
		}

		// The asset registry only knows saved dependencies, so a reference added by an unsaved edit (for
		// example a RigMapper anim node in a modified Anim Blueprint) is found by scanning dirty packages.
		const UPackage* DefinitionPackage = InDefinition->GetOutermost();
		const FTopLevelAssetPath DefinitionAssetPath(InDefinition);
		for (TObjectIterator<UPackage> It; It; ++It)
		{
			UPackage* Package = *It;
			if (!Package || !Package->IsDirty() || Package == DefinitionPackage || Package == GetTransientPackage()
				|| Package->HasAnyPackageFlags(PKG_CompiledIn))
			{
				continue;
			}
			// The typed scans above already report these by object path.
			const FString ScannedPackageName = Package->GetName();
			const bool bAlreadyReported = OutNames.ContainsByPredicate([&ScannedPackageName](const FString& InName)
			{
				return InName == ScannedPackageName || InName.StartsWith(ScannedPackageName + TEXT("."));
			});
			if (bAlreadyReported)
			{
				continue;
			}
			bool bReferencesDefinition = false;
			// FReferenceFinder only collects strong references; soft references are serialized paths, so an
			// unsaved TSoftObjectPtr/FSoftObjectPath is found by visiting the object's soft paths instead.
			// The visitor only reads: it never resolves object pointers or writes the paths back.
			FSoftObjectPathFixupArchive SoftReferenceVisitor([&DefinitionAssetPath, &bReferencesDefinition](FSoftObjectPath& InPath)
			{
				bReferencesDefinition |= InPath.GetAssetPath() == DefinitionAssetPath;
			});
			// Gathered first: iterating a package locks the object hash tables, and a serializer may create objects
			// (a Control Rig Blueprint class creates a temporary VM), which is fatal while they are locked.
			TArray<UObject*> PackageObjects;
			GetObjectsWithPackage(Package, PackageObjects);
			for (UObject* Object : PackageObjects)
			{
				TArray<UObject*> ObjectReferences;
				FReferenceFinder Finder(ObjectReferences, nullptr, /*bInRequireDirectOuter=*/false, /*bInShouldIgnoreArchetype=*/true);
				Finder.FindReferences(Object);
				bReferencesDefinition = ObjectReferences.Contains(InDefinition);
				if (!bReferencesDefinition)
				{
					Object->Serialize(SoftReferenceVisitor);
				}
				if (bReferencesDefinition)
				{
					break;
				}
			}
			if (bReferencesDefinition)
			{
				OutNames.Add(ScannedPackageName);
			}
		}
	}
}

FRigMapperScriptAssetInfo URigMapperAssetService::CreateDefinition(const FString& AssetPath, bool bOpenEditor, bool bOpenPosePairs)
{
	bOpenEditor |= bOpenPosePairs;
	using namespace UE::RigMapper::AssetService::Private;
	FString PackageName;
	FString AssetName;
	FString Error;
	if (!ParseWritableAssetPath(AssetPath, PackageName, AssetName, Error))
	{
		return Fail(Error);
	}
	if (PackageAlreadyExists(PackageName, AssetName, Error))
	{
		return Fail(Error);
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return Fail(FString::Printf(TEXT("Could not create package '%s'."), *PackageName));
	}
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Definition)
	{
		return Fail(FString::Printf(TEXT("Could not create a RigMapper definition at '%s'."), *PackageName));
	}
	FAssetRegistryModule::AssetCreated(Definition);
	Package->MarkPackageDirty();

	if (bOpenEditor)
	{
		if (!OpenEditor(Definition, Error))
		{
			// The asset already exists; reporting failure would strand it as an orphan the caller
			// cannot see. Delete it so the result and the workspace agree.
			TArray<UObject*> ToDelete;
			ToDelete.Add(Definition);
			ObjectTools::ForceDeleteObjects(ToDelete, false);
			return Fail(Error);
		}
		if (bOpenPosePairs)
		{
			if (FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::EditorGraph::FindDefinitionToolkit(Definition))
			{
				Toolkit->InvokePosePairsTab();
			}
		}
	}
	return MakeInfo(Definition, TEXT("Created a new RigMapper definition. It is unsaved until SaveDefinition."));
}

FRigMapperScriptAssetInfo URigMapperAssetService::OpenPosePairs(URigMapperDefinition* Definition)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}
	FString Error;
	if (!UE::RigMapper::AssetAccess::CanReadAsset(*Definition, Error) || !OpenEditor(Definition, Error))
	{
		return Fail(Error);
	}
	FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::EditorGraph::FindDefinitionToolkit(Definition);
	if (!Toolkit)
	{
		return Fail(TEXT("The definition editor opened but is not a RigMapper definition editor."));
	}
	Toolkit->InvokePosePairsTab();
	return MakeInfo(Definition, TEXT("Opened the Pose Pairs tab. Its session is shared with RigMapperAuthoringSubsystem."));
}

TArray<FRigMapperScriptSelectedAsset> URigMapperAssetService::GetContentBrowserSelection()
{
	TArray<FRigMapperScriptSelectedAsset> Selected;
	FContentBrowserModule* ContentBrowser = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser"));
	if (!ContentBrowser)
	{
		return Selected;
	}
	TArray<FAssetData> Assets;
	ContentBrowser->Get().GetSelectedAssets(Assets);
	Selected.Reserve(Assets.Num());
	for (const FAssetData& Asset : Assets)
	{
		FRigMapperScriptSelectedAsset& Entry = Selected.AddDefaulted_GetRef();
		Entry.AssetPath = Asset.GetObjectPathString();
		Entry.ClassName = Asset.AssetClassPath.GetAssetName().ToString();
		// Class checks by registry data only: an AI poll must not load the user's selection.
		Entry.bIsSkeletalMesh = Asset.IsInstanceOf(USkeletalMesh::StaticClass());
		Entry.bIsRigMapperDefinition = Asset.IsInstanceOf(URigMapperDefinition::StaticClass());
	}
	return Selected;
}

FRigMapperScriptAssetInfo URigMapperAssetService::OpenDefinition(URigMapperDefinition* Definition)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}
	FString Error;
	if (!UE::RigMapper::AssetAccess::CanReadAsset(*Definition, Error) || !OpenEditor(Definition, Error))
	{
		return Fail(Error);
	}
	return MakeInfo(Definition, TEXT("Opened the definition editor."));
}

FRigMapperScriptAssetInfo URigMapperAssetService::OpenDefinitionAtPath(const FString& AssetPath)
{
	using namespace UE::RigMapper::AssetService::Private;
	FString Path = AssetPath;
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));
	Path.TrimStartAndEndInline();
	if (Path.IsEmpty())
	{
		return Fail(TEXT("Asset path is empty."));
	}

	// Loaded only if the user can see it. A hidden definition is reported exactly as a missing one is, and both
	// quietly: the status returned says what a load warning would. A content browser virtual path is accepted.
	URigMapperDefinition* Definition = nullptr;
	FString InternalPath;
	if (AssetScriptingUtils::TryConvertToInternalPath(Path, InternalPath))
	{
		FString PackageName = InternalPath;
		int32 DotIndex = INDEX_NONE;
		if (PackageName.FindChar(TEXT('.'), DotIndex))
		{
			PackageName.LeftInline(DotIndex);
		}
		// The object as given, then the main asset of its package.
		const FString MainAssetPath = PackageName + TEXT(".") + FPackageName::GetLongPackageAssetName(PackageName);
		for (const FString& ObjectPath : { InternalPath, MainAssetPath })
		{
			if (!Definition && FPackageName::IsValidObjectPath(ObjectPath))
			{
				Definition = UE::RigMapper::AssetAccess::LoadVisibleAsset<URigMapperDefinition>(
					FSoftObjectPath(ObjectPath), static_cast<ELoadFlags>(LOAD_NoWarn | LOAD_Quiet));
			}
		}
	}
	if (!Definition)
	{
		return Fail(FString::Printf(TEXT("No RigMapper definition was found at '%s'."), *AssetPath));
	}
	return OpenDefinition(Definition);
}

FRigMapperScriptAssetInfo URigMapperAssetService::CloseDefinition(URigMapperDefinition* Definition, bool bDiscardUnapplied)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}
	FString Error;
	if (!UE::RigMapper::AssetAccess::CanReadAsset(*Definition, Error))
	{
		return Fail(Error);
	}
	if (!UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition))
	{
		FRigMapperScriptAssetInfo Result = MakeInfo(Definition, TEXT("No definition editor was open."));
		Result.bSucceeded = true;
		return Result;
	}

	if (bDiscardUnapplied)
	{
		DiscardUnappliedGraph(Definition);
	}
	else if (RefuseConflict(Definition, Error))
	{
		return Fail(Error);
	}
	if (HasDirtyAuthoringSession(Definition) && !bDiscardUnapplied)
	{
		return Fail(TEXT("A Pose Pairs session holds unsaved examples; closing the editor would discard them. Pass bDiscardUnapplied=true, or SaveSession first."));
	}

	CloseEditor(Definition);
	// Toolkit OnClose also shuts the session down; call it here so a consented discard is
	// explicit even if CloseAllEditorsForAsset skipped OnClose for some reason.
	ShutdownAuthoringSession(Definition);
	return MakeInfo(Definition, bDiscardUnapplied
		? TEXT("Closed the definition editor, discarding unapplied graph edits and the Pose Pairs session.")
		: TEXT("Closed the definition editor. Unapplied graph edits were applied in memory; call SaveDefinition to persist."));
}

FRigMapperScriptAssetInfo URigMapperAssetService::SaveDefinition(URigMapperDefinition* Definition)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}

	UPackage* Package = Definition->GetOutermost();
	if (!Package || Package == GetTransientPackage())
	{
		return Fail(TEXT("This definition is transient and cannot be saved. CreateDefinition with an asset path first."));
	}
	if (!IsWritablePackage(Package))
	{
		return Fail(FString::Printf(TEXT("'%s' is not under a writable content root, so it cannot be saved."), *Package->GetName()));
	}

	FString Error;
	if (!UE::RigMapper::AssetAccess::CanEditAsset(*Definition, Error))
	{
		return Fail(Error);
	}
	if (RefuseConflict(Definition, Error))
	{
		return Fail(Error);
	}

	bool bAppliedGraph = false;
	if (URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		if (Graph->IsDefinitionOutOfSync())
		{
			Graph->ApplyToDefinition();
			Definition->InvalidateCache();
			bAppliedGraph = true;
		}
	}
	// Applying the graph rewrites the content without clearing an earlier validated state, so applied
	// content is always validated again; otherwise invalid content could be saved as validated.
	if (bAppliedGraph || !Definition->WasDefinitionValidated())
	{
		// As the editor's save does, so an edit that cleared the validated state (ResolveSyncConflict,
		// a details edit) is not persisted unvalidated, which would rebuild anim nodes every update. The
		// context only keeps the messages out of the log: ValidateDefinition reports them.
		FRigMapperValidationContext Context;
		Definition->Validate(&Context);
	}

	const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Definition, *Filename, SaveArgs))
	{
		return Fail(FString::Printf(TEXT("Failed to save '%s'."), *Package->GetName()));
	}
	return MakeInfo(Definition, TEXT("Saved the definition package."));
}

FRigMapperScriptAssetInfo URigMapperAssetService::ResolveSyncConflict(URigMapperDefinition* Definition,
	ERigMapperScriptConflictResolution Resolution, int64 ExpectedConflictStamp)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}
	// Script can pass any underlying value, and anything but KeepGraph would otherwise discard the graph's edits.
	if (Resolution != ERigMapperScriptConflictResolution::KeepGraph && Resolution != ERigMapperScriptConflictResolution::KeepDefinition)
	{
		return Fail(FString::Printf(TEXT("Unknown conflict resolution %d."), static_cast<int32>(Resolution)));
	}
	FString AccessError;
	if (!UE::RigMapper::AssetAccess::CanEditAsset(*Definition, AccessError))
	{
		return Fail(AccessError);
	}
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!Graph || !Graph->HasSyncConflictWithDefinition())
	{
		return Fail(TEXT("There is no sync conflict to resolve: the graph and the definition have not both changed."));
	}
	if (ExpectedConflictStamp != INDEX_NONE && ExpectedConflictStamp != Graph->ComputeSyncConflictStamp())
	{
		return Fail(TEXT("The graph or the definition changed since ConflictStamp was read. Call GetDocument and decide again."));
	}

	// Not transacted, like applying on save and discarding on close: the graph's sync baseline is kept out
	// of undo, so undoing a resolution would restore both sides but report them as in sync, and the next
	// save or sync would then silently drop one of them. Graph node removal calls Modify, which an enclosing
	// transaction would otherwise record.
	TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);
	const bool bKeepGraph = Resolution == ERigMapperScriptConflictResolution::KeepGraph;
	if (bKeepGraph)
	{
		Graph->ApplyToDefinitionKeepingGraph();
		// Clears the validated state, not only the shared cache: anim nodes holding this definition rebuild
		// their compiled mapping only when the pointer changes or the definition is unvalidated, so they
		// would otherwise keep evaluating the pre-resolution content. SaveDefinition validates again.
		Definition->BroadcastDefinitionModified();
		Definition->MarkPackageDirty();
	}
	else
	{
		Graph->RebuildGraphKeepingDefinition();
		// The graph is saved in the definition's package, and a rebuild that only adds nodes dirties nothing.
		Definition->MarkPackageDirty();
		// The definition is now authoritative, but script may have edited it without clearing anything. As for
		// KeepGraph, clearing the validated state makes anim nodes rebuild from it and SaveDefinition validate it.
		Definition->BroadcastDefinitionModified();
	}
	return MakeInfo(Definition, bKeepGraph
		? TEXT("Kept the graph: its edits replaced the external definition change. Call SaveDefinition to persist.")
		: TEXT("Kept the definition: the graph was rebuilt from it and its unapplied edits were discarded."));
}

FRigMapperScriptAssetInfo URigMapperAssetService::DuplicateDefinition(URigMapperDefinition* Definition, const FString& NewAssetPath)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}
	FString PackageName;
	FString AssetName;
	FString Error;
	if (!UE::RigMapper::AssetAccess::CanReadAsset(*Definition, Error))
	{
		return Fail(Error);
	}
	if (!ParseWritableAssetPath(NewAssetPath, PackageName, AssetName, Error))
	{
		return Fail(Error);
	}
	if (PackageAlreadyExists(PackageName, AssetName, Error))
	{
		return Fail(Error);
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return Fail(FString::Printf(TEXT("Could not create package '%s'."), *PackageName));
	}
	URigMapperDefinition* Copy = Cast<URigMapperDefinition>(StaticDuplicateObject(Definition, Package, *AssetName));
	if (!Copy)
	{
		return Fail(TEXT("Duplicating the definition failed."));
	}
	Copy->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
	// The duplicated graph's back-pointer is runtime state (Initialize sets it; duplication does not),
	// and the out-of-sync flag does not travel. Initialize the copy's graph so the copy's unapplied
	// graph edits stay unapplied instead of being rebuilt away at the first sync.
	if (URigMapperDefinitionEditorGraph* CopyGraph = Cast<URigMapperDefinitionEditorGraph>(Copy->EditorGraph))
	{
		URigMapperDefinitionEditorGraph* SourceGraph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
		if (SourceGraph && SourceGraph->IsDefinitionOutOfSync())
		{
			CopyGraph->MarkDefinitionOutOfSync();
		}
		UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Copy);
	}
	FAssetRegistryModule::AssetCreated(Copy);
	Package->MarkPackageDirty();
	return MakeInfo(Copy, TEXT("Duplicated the definition. The copy is unsaved until SaveDefinition."));
}

FRigMapperScriptAssetInfo URigMapperAssetService::DeleteDefinition(URigMapperDefinition* Definition, bool bForce, bool bDiscardUnapplied)
{
	using namespace UE::RigMapper::AssetService::Private;
	if (!Definition)
	{
		return Fail(TEXT("No RigMapper definition was given."));
	}

	const FString AssetPath = Definition->GetPathName();
	if (!IsWritablePackage(Definition->GetOutermost()))
	{
		return Fail(FString::Printf(TEXT("'%s' is not under a writable content root, so it cannot be deleted."), *AssetPath));
	}
	FString AccessError;
	if (!UE::RigMapper::AssetAccess::CanEditAsset(*Definition, AccessError))
	{
		return Fail(AccessError);
	}
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (Graph && Graph->IsDefinitionOutOfSync() && !bDiscardUnapplied)
	{
		return Fail(TEXT("The editor graph holds unapplied edits. Pass bDiscardUnapplied=true, or save, before deleting."));
	}
	if (HasDirtyAuthoringSession(Definition) && !bDiscardUnapplied)
	{
		return Fail(TEXT("A Pose Pairs session holds unsaved examples. Pass bDiscardUnapplied=true to delete anyway, or SaveSession first."));
	}

	TArray<FString> Referencers;
	CollectReferencerNames(Definition, Referencers);
	if (Referencers.Num() > 0 && !bForce)
	{
		return Fail(FString::Printf(
			TEXT("The definition is referenced by %s. Pass bForce=true to delete anyway; this does not retarget those references."),
			*FString::Join(Referencers, TEXT(", "))));
	}

	if (UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition))
	{
		FString Error;
		if (bDiscardUnapplied)
		{
			DiscardUnappliedGraph(Definition);
		}
		else if (RefuseConflict(Definition, Error))
		{
			return Fail(Error);
		}
		CloseEditor(Definition);
	}

	ShutdownAuthoringSession(Definition);
	TArray<UObject*> ToDelete;
	ToDelete.Add(Definition);
	const int32 Deleted = ObjectTools::ForceDeleteObjects(ToDelete, false);
	if (Deleted <= 0)
	{
		// The editor and session teardown above is not undone, so say so.
		return Fail(FString::Printf(TEXT("Failed to delete '%s'. Any open definition editor was closed and any Pose Pairs session ended."),
			*AssetPath));
	}

	FRigMapperScriptAssetInfo Result;
	Result.bSucceeded = true;
	Result.Status = TEXT("Deleted the definition.");
	Result.AssetPath = AssetPath;
	return Result;
}
