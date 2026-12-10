// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/RigMapperCrossRigPairFinder.h"
#include "CrossRig/RigMapperCrossRigTypes.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "CrossRig/RigMapperPreviewScene.h"
#include "CrossRig/RigMapperPreviewViewModel.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperAssetService.h"
#include "RigMapperAuthoringSubsystem.h"
#include "RigMapperDefinition.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperEditorSubsystem.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperGraphEditService.h"
#include "RigMapperGraphScriptTypes.h"
#include "RigMapperGraphService.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/WeakObjectPtrTemplates.h"

/**
 * The asset permissions a project such as UEFN sets, applied to the RigMapper scripting tools. Each test installs a
 * real permission (a folder or class permission list, an object path delegate, an asset reference filter), because
 * without one every check passes and proves nothing.
 */
namespace UE::RigMapper::EditorGraph::Tests::AssetAccess
{
	static const TCHAR* TestFolderPrefix = TEXT("__RigMapperAssetAccessTests_");
	static const TCHAR* HiddenText = TEXT("is not available to the current user");
	static const TCHAR* ReadOnlyText = TEXT("is read-only for the current user");
	static const TCHAR* PathRefusedText = TEXT("is not an allowed asset path");
	static const TCHAR* ReferenceRefusedText = TEXT("cannot be referenced from this asset");
	static const TCHAR* TestRefusalReason = TEXT("Refused by the RigMapper asset access test.");
	static const TCHAR* SkeletalCubePath = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");
	static const TCHAR* TutorialMeshPath = TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP");

	/** Routes the tools' transactions into a private buffer so that a test leaves the editor's undo history untouched. */
	class FScopedPrivateUndo
	{
	public:
		UE_NONCOPYABLE(FScopedPrivateUndo);

		FScopedPrivateUndo()
		{
			// Not while a transaction is open or being applied: it would be left split between the two buffers.
			if (GEditor && GEditor->Trans && !GEditor->IsTransactionActive() && !GIsTransacting)
			{
				// GEditor no longer references the displaced buffer; keep it alive until it is restored.
				Displaced.Reset(GEditor->Trans);
				UTransBuffer* Buffer = NewObject<UTransBuffer>();
				Buffer->Initialize(1024 * 1024);
				Private.Reset(Buffer);
				GEditor->Trans = Buffer;
			}
		}

		~FScopedPrivateUndo()
		{
			Restore();
		}

		/** False if the editor's own buffer is still in place, in which case a test must not run the tools. */
		bool IsPrivate() const
		{
			return Private.IsValid();
		}

		int32 GetQueueLength() const
		{
			return Private.IsValid() ? Private->GetQueueLength() : 0;
		}

		/** Before test assets are released: the private buffer references them. */
		void Restore()
		{
			if (!Private.IsValid())
			{
				return;
			}
			if (GEditor && GEditor->Trans == Private.Get())
			{
				GEditor->Trans = Displaced.Get();
			}
			Private->Reset(NSLOCTEXT("RigMapperAssetAccessTests", "DiscardScopedPrivateUndo", "Discard test undo history"));
			Private.Reset();
			Displaced.Reset();
		}

	private:
		TStrongObjectPtr<UTransactor> Displaced;
		TStrongObjectPtr<UTransBuffer> Private;
	};

	/** Permissions under an owner of this test's own, so that lifting them leaves every other owner's in place. */
	class FScopedPermissions
	{
	public:
		UE_NONCOPYABLE(FScopedPermissions);

		FScopedPermissions() = default;

		~FScopedPermissions()
		{
			Lift();
		}

		void HideFolder(const FString& InFolder)
		{
			IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, FStringView(InFolder));
		}

		void MakeFolderReadOnly(const FString& InFolder)
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Owner, FStringView(InFolder));
		}

		/** An allow list, as UEFN sets: every folder but InFolder is hidden, /Temp among them. */
		void ShowOnlyFolder(const FString& InFolder)
		{
			IAssetTools::Get().GetFolderPermissionList()->AddAllowListItem(Owner, FStringView(InFolder));
		}

		void MakeOnlyFolderWritable(const FString& InFolder)
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->AddAllowListItem(Owner, FStringView(InFolder));
		}

		void HideClass(const UClass& InClass)
		{
			IAssetTools::Get().GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset)->AddDenyListItem(
				Owner, FStringView(InClass.GetClassPathName().ToString()));
		}

		/** Refuses every object path that starts with InPathPrefix, through an IAssetTools object path delegate. */
		void RefuseObjectPaths(const FString& InPathPrefix)
		{
			ObjectPathRule->RefusedPrefixes.Add(InPathPrefix);
			IAssetTools::Get().RegisterIsObjectPathAllowedDelegate(Owner, FIsObjectPathAllowed::CreateLambda(
				[Rule = ObjectPathRule](const FString& ObjectPath, FText* OutErrorMessage)
				{
					const bool bRefused = Rule->RefusedPrefixes.ContainsByPredicate([&ObjectPath](const FString& Prefix)
					{
						return ObjectPath.StartsWith(Prefix);
					});
					if (!bRefused)
					{
						return true;
					}
					// A project's delegate may write its reason without checking, which crashes on a null pointer.
					// This one records the null instead, so that the test fails rather than the editor.
					if (OutErrorMessage)
					{
						*OutErrorMessage = FText::FromString(TestRefusalReason);
					}
					else
					{
						Rule->bRefusedWithoutReason = true;
					}
					return false;
				}));
		}

		bool WasObjectPathRefusedWithoutReason() const
		{
			return ObjectPathRule->bRefusedWithoutReason;
		}

		void Lift()
		{
			IAssetTools& AssetTools = IAssetTools::Get();
			AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset)->UnregisterOwner(Owner);
			AssetTools.UnregisterIsObjectPathAllowedDelegate(Owner);
			ObjectPathRule->RefusedPrefixes.Reset();
		}

	private:
		struct FObjectPathRule
		{
			TArray<FString> RefusedPrefixes;
			bool bRefusedWithoutReason = false;
		};

		const FName Owner = TEXT("RigMapperAssetAccessTests");
		// Shared with the delegate, which AssetTools copies.
		TSharedRef<FObjectPathRule> ObjectPathRule = MakeShared<FObjectPathRule>();
	};

	/** Refuses every reference to one package, as a project's reference rules would. */
	class FRefusePackageReferenceFilter : public IAssetReferenceFilter
	{
	public:
		explicit FRefusePackageReferenceFilter(FName InRefusedPackage)
			: RefusedPackage(InRefusedPackage)
		{
		}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (AssetData.PackageName != RefusedPackage)
			{
				return true;
			}
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TestRefusalReason);
			}
			return false;
		}

	private:
		FName RefusedPackage;
	};

	/** A folder under /Game: unlike /Temp, a content browser folder, so folder permissions apply to it. */
	static FString MakeTestFolder()
	{
		return FString(TEXT("/Game/")) + TestFolderPrefix + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}

	static FString MakeTempAssetPath(const FString& InPrefix)
	{
		return TEXT("/Temp/RigMapperAssetAccess/") + InPrefix + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}

	/**
	 * Whether a test can run here: its undo buffer is private, and nothing but the permissions it installs itself
	 * restricts its folders. Otherwise there is no allowed baseline to compare a refusal against, and the test is
	 * skipped with a warning rather than failed for a reason that is not the code's.
	 */
	static bool CanRunTest(FAutomationTestBase& InTest, const TArray<FString>& InFolders, const FScopedPrivateUndo* InUndo = nullptr)
	{
		if (InUndo && !InUndo->IsPrivate())
		{
			InTest.AddWarning(TEXT("Skipped: an editor transaction is open, so the test cannot use an undo buffer of its own."));
			return false;
		}
		IAssetTools& AssetTools = IAssetTools::Get();
		const FString ClassPath = URigMapperDefinition::StaticClass()->GetClassPathName().ToString();
		const bool bClassAllowed = AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset)->PassesFilter(FStringView(ClassPath))
			&& AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->PassesFilter(FStringView(ClassPath));
		for (const FString& Folder : InFolders)
		{
			FText UnusedReason;
			if (!bClassAllowed
				|| !AssetTools.GetFolderPermissionList()->PassesStartsWithFilter(FStringView(Folder))
				|| !AssetTools.GetWritableFolderPermissionList()->PassesStartsWithFilter(FStringView(Folder))
				|| !AssetTools.IsObjectPathAllowed(Folder / TEXT("RM_Probe.RM_Probe"), &UnusedReason))
			{
				InTest.AddWarning(FString::Printf(
					TEXT("Skipped: this project's own asset permissions already restrict RigMapper definitions in '%s'."), *Folder));
				return false;
			}
		}
		return true;
	}

	/** A definition that is in memory only, known to the asset registry as a newly created asset is. */
	static URigMapperDefinition* MakeUnsavedDefinition(const FString& InPackageName)
	{
		UPackage* Package = CreatePackage(*InPackageName);
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(
			Package,
			*FPackageName::GetLongPackageAssetName(InPackageName),
			RF_Public | RF_Standalone | RF_Transactional);
		Definition->Inputs.Add(TEXT("SourceA"));
		IAssetRegistry::GetChecked().AssetCreated(Definition);
		return Definition;
	}

	/**
	 * A skeletal mesh that is in memory only and holds nothing but the default animating rig that discovery reads.
	 * InDefaultRig is only ever compared, never loaded, so it need not exist.
	 */
	static USkeletalMesh* MakeUnsavedMesh(const FString& InPackageName, const FSoftObjectPath& InDefaultRig)
	{
		UPackage* Package = CreatePackage(*InPackageName);
		USkeletalMesh* Mesh = NewObject<USkeletalMesh>(
			Package,
			*FPackageName::GetLongPackageAssetName(InPackageName),
			RF_Public | RF_Standalone);
		Mesh->SetDefaultAnimatingRig(TSoftObjectPtr<UObject>(InDefaultRig));
		return Mesh;
	}

	/** A redirector that is in memory only, left at InPackageName as a rename leaves one. */
	static UObjectRedirector* MakeUnsavedRedirector(const FString& InPackageName, UObject* InDestination)
	{
		UPackage* Package = CreatePackage(*InPackageName);
		UObjectRedirector* Redirector = NewObject<UObjectRedirector>(
			Package,
			*FPackageName::GetLongPackageAssetName(InPackageName),
			RF_Public | RF_Standalone);
		Redirector->DestinationObject = InDestination;
		return Redirector;
	}

	/**
	 * Saves a test asset to disk and has the asset registry read the file, as for an asset that was there at startup.
	 * The save alone does not tell the registry what the file holds.
	 */
	static bool SaveTestAsset(UObject* InAsset)
	{
		UPackage* Package = InAsset->GetPackage();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		if (!UPackage::SavePackage(Package, InAsset, *Filename, SaveArgs))
		{
			return false;
		}
		IAssetRegistry::GetChecked().ScanFilesSynchronous({ Filename }, /*bForceRescan=*/true);
		return true;
	}

	/**
	 * Lets the next garbage collection reclaim a test package, and leaves nothing for the editor to offer to save.
	 * @param bKeepRegistryEntry For a package that was saved: the registry goes on listing it from its file, until
	 * ForgetDeletedTestPackage. Telling the registry the asset was deleted instead would have it warn when the
	 * directory watcher then reports the file the save wrote.
	 */
	static void ReleaseTestPackage(const FString& InPackageName, bool bKeepRegistryEntry = false)
	{
		UPackage* Package = FindPackage(nullptr, *InPackageName);
		if (!Package)
		{
			return;
		}
		// Collected first: deletion subscribers may create or destroy objects, which the iteration forbids.
		TArray<UObject*> Objects;
		GetObjectsWithPackage(Package, Objects, EGetObjectsFlags::None);
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		for (UObject* Object : Objects)
		{
			if (!bKeepRegistryEntry && Object->IsAsset() && AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(Object)).IsValid())
			{
				AssetRegistry.AssetDeleted(Object);
			}
			Object->ClearFlags(RF_Standalone);
		}
		Package->SetDirtyFlag(false);
		Package->ClearFlags(RF_Standalone);
		Package->MarkAsGarbage();
	}

	/**
	 * Deletes what a test saved, and what a save that should have been refused wrote. InFolder is one MakeTestFolder
	 * made, so the directory holds nothing but that test's files.
	 */
	static void DeleteTestFolderFromDisk(const FString& InFolder)
	{
		// A recursive delete, so only ever of a directory that carries this file's own prefix.
		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(InFolder, Directory)
			&& FPaths::GetCleanFilename(Directory).StartsWith(TestFolderPrefix))
		{
			IFileManager::Get().DeleteDirectory(*Directory, /*bRequireExists=*/false, /*bTree=*/true);
		}
	}

	/** After its file is deleted: without a directory watcher (a commandlet) the registry would go on listing a saved test package. */
	static void ForgetDeletedTestPackage(const FString& InPackageName)
	{
		UPackage* Package = CreatePackage(*InPackageName);
		IAssetRegistry::GetChecked().PackageDeleted(Package);
		Package->MarkAsGarbage();
	}

	static FRigMapperGraphPatchBatch MakeAddNodeBatch(const FString& InNodeName)
	{
		FRigMapperGraphPatch Patch;
		Patch.Op = ERigMapperGraphPatchOp::AddNode;
		Patch.NodeName = InNodeName;
		Patch.NodeType = ERigMapperFeatureType::WeightedSum;
		Patch.InputWeights.Add(TEXT("SourceA"), 1.0);

		FRigMapperGraphPatchBatch Batch;
		Batch.Patches.Add(Patch);
		return Batch;
	}

	static FRigMapperScriptNodeSpec MakeNodeSpec(const FString& InNodeName)
	{
		FRigMapperScriptNodeSpec Spec;
		Spec.NodeType = ERigMapperFeatureType::WeightedSum;
		Spec.Name = InNodeName;
		return Spec;
	}

	static bool HasErrorContaining(const FRigMapperGraphPatchBatchResult& InResult, const TCHAR* InText)
	{
		return InResult.Validation.Messages.ContainsByPredicate([InText](const FRigMapperValidationMessage& Message)
		{
			return Message.Severity == ERigMapperValidationSeverity::Error && Message.Message.Contains(InText);
		});
	}

	/** Expects the warning SetPreviewMeshes logs for a refusal InCount times, each with InReasonText as its reason. */
	static void ExpectPreviewMeshesRefused(FAutomationTestBase& InTest, const TCHAR* InReasonText, int32 InCount)
	{
		InTest.AddExpectedMessage(
			FString::Printf(TEXT("Preview meshes were not set: .*%s"), InReasonText),
			ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, InCount);
	}

	/**
	 * Every write tool refuses InDefinition with InRefusalText, and the definition is left exactly as it was.
	 * False if the definition did not survive, in which case the caller must not use it again.
	 */
	[[nodiscard]] static bool CheckWritesRefused(
		FAutomationTestBase& InTest, URigMapperDefinition* InDefinition, const FScopedPrivateUndo& InUndo, const TCHAR* InRefusalText)
	{
		// A delete that is not refused destroys the definition; the weak pointer is how that is seen without touching it.
		const TWeakObjectPtr<URigMapperDefinition> WeakDefinition(InDefinition);
		const FString PackageName = InDefinition->GetPackage()->GetName();
		const uint32 HashBefore = InDefinition->ComputeContentHash();
		const int32 UndoCountBefore = InUndo.GetQueueLength();
		const UEdGraph* GraphBefore = InDefinition->EditorGraph;
		const bool bDirtyBefore = InDefinition->GetPackage()->IsDirty();

		const FRigMapperGraphPatchBatchResult Patched = URigMapperGraphService::ApplyPatchBatch(InDefinition, MakeAddNodeBatch(TEXT("RefusedPatch")));
		InTest.TestFalse(TEXT("A graph patch is refused"), Patched.bSucceeded);
		InTest.TestTrue(TEXT("The patch refusal gives the permission as its reason"), HasErrorContaining(Patched, InRefusalText));

		const FRigMapperScriptGraphEditResult Added = URigMapperGraphService::AddNode(InDefinition, MakeNodeSpec(TEXT("RefusedNode")));
		InTest.TestFalse(TEXT("A graph edit is refused"), Added.bSucceeded);
		InTest.TestTrue(*FString::Printf(TEXT("The edit refusal gives the permission as its reason: %s"), *Added.Status), Added.Status.Contains(InRefusalText));

		const FRigMapperScriptAssetInfo Saved = URigMapperAssetService::SaveDefinition(InDefinition);
		InTest.TestFalse(TEXT("A save is refused"), Saved.bSucceeded);
		InTest.TestTrue(*FString::Printf(TEXT("The save refusal gives the permission as its reason: %s"), *Saved.Status), Saved.Status.Contains(InRefusalText));
		InTest.TestFalse(TEXT("The refused save wrote no package file"), FPackageName::DoesPackageExist(PackageName));

		const FRigMapperScriptAssetInfo Deleted = URigMapperAssetService::DeleteDefinition(InDefinition, true, true);
		InTest.TestFalse(TEXT("A delete is refused"), Deleted.bSucceeded);
		InTest.TestTrue(*FString::Printf(TEXT("The delete refusal gives the permission as its reason: %s"), *Deleted.Status), Deleted.Status.Contains(InRefusalText));
		if (!InTest.TestTrue(TEXT("The definition survives the refused delete"), WeakDefinition.IsValid()))
		{
			return false;
		}

		InTest.TestEqual(TEXT("The refused writes left the definition's content unchanged"), InDefinition->ComputeContentHash(), HashBefore);
		InTest.TestEqual(TEXT("The refused writes created no undo units"), InUndo.GetQueueLength(), UndoCountBefore);
		InTest.TestTrue(TEXT("The refused writes created no editor graph"), InDefinition->EditorGraph == GraphBefore);
		InTest.TestEqual(TEXT("The refused writes did not dirty the package"), InDefinition->GetPackage()->IsDirty(), bDirtyBefore);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessHiddenFolderTest,
	"RigMapper.AssetAccess.HiddenFolder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessHiddenFolderTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FString Folder = MakeTestFolder();
	const FString PackageName = Folder / TEXT("RM_Hidden");
	const FString CopyPath = MakeTempAssetPath(TEXT("RM_HiddenCopy"));

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		Undo.Restore();
		ReleaseTestPackage(PackageName);
		ReleaseTestPackage(CopyPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
	};
	if (!CanRunTest(*this, { Folder }, &Undo))
	{
		return true;
	}

	URigMapperDefinition* Definition = MakeUnsavedDefinition(PackageName);
	const FSoftObjectPath DefinitionPath(Definition);

	// A refusal below means something only if the same call succeeds while the folder is visible.
	TestEqual(TEXT("A visible definition is listed"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);
	TestTrue(TEXT("A visible definition is returned by path"), UE::RigMapper::AssetAccess::LoadVisibleAsset(DefinitionPath) == Definition);
	TestTrue(TEXT("A visible definition can be patched"),
		URigMapperGraphService::ApplyPatchBatch(Definition, MakeAddNodeBatch(TEXT("BeforeHide"))).bSucceeded);

	Permissions.HideFolder(Folder);

	TestEqual(TEXT("A hidden definition is not listed"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 0);
	TestNull(TEXT("A hidden definition is not returned by path, although it is in memory"),
		UE::RigMapper::AssetAccess::LoadVisibleAsset(DefinitionPath));

	const FRigMapperScriptAssetInfo Opened = URigMapperAssetService::OpenDefinitionAtPath(PackageName);
	const FRigMapperScriptAssetInfo Missing = URigMapperAssetService::OpenDefinitionAtPath(Folder / TEXT("RM_NoSuchAsset"));
	TestFalse(TEXT("A hidden definition is not opened by path"), Opened.bSucceeded);
	TestNull(TEXT("The refusal does not hand back the hidden definition"), Opened.Definition.Get());
	TestEqual(TEXT("A hidden definition is reported exactly as a missing one is"),
		Opened.Status.Replace(TEXT("RM_Hidden"), TEXT("RM_X")), Missing.Status.Replace(TEXT("RM_NoSuchAsset"), TEXT("RM_X")));

	const FRigMapperScriptAssetInfo Copied = URigMapperAssetService::DuplicateDefinition(Definition, CopyPath);
	TestFalse(TEXT("A hidden definition is not duplicated"), Copied.bSucceeded);
	TestNull(TEXT("The refused duplicate created no package"), FindPackage(nullptr, *CopyPath));

	// A reference is a path, so any hidden asset serves as the mesh here. The reference filter is not involved:
	// the asset is refused because the user cannot see it.
	const TStrongObjectPtr<URigMapperDefinition> Referencer(
		NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));
	ExpectPreviewMeshesRefused(*this, HiddenText, 1);
	TestFalse(TEXT("A hidden asset is not stored as a preview mesh"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Referencer.Get(), DefinitionPath, FSoftObjectPath()));
	TestTrue(TEXT("The hidden asset's path was not stored"), Referencer->SourceSkeletalMesh.IsNull());
	{
		URigMapperDefinitionEditorGraph* ReferencerGraph = NewObject<URigMapperDefinitionEditorGraph>(Referencer.Get());
		ReferencerGraph->Initialize(Referencer.Get());
		FRigMapperPoseAuthoringViewModel Session(ReferencerGraph);
		Session.SetActive(false);
		TestFalse(TEXT("A Pose Pairs draft does not take a hidden asset as its mesh"), Session.SetDraftMesh(true, DefinitionPath));
		TestTrue(TEXT("The refused mesh was not left in the draft"), Session.GetDraft(true).Mesh.IsNull());
		TestTrue(*FString::Printf(TEXT("The draft refusal gives the permission as its reason: %s"), *Session.GetStatus()),
			Session.GetStatus().Contains(HiddenText));
	}

	// After the checks above: a delete that is not refused takes the definition with it.
	if (!CheckWritesRefused(*this, Definition, Undo, HiddenText))
	{
		return false;
	}

	Permissions.Lift();

	TestEqual(TEXT("The definition is listed again once the folder is visible"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);
	TestTrue(TEXT("The definition can be patched again once the folder is visible"),
		URigMapperGraphService::ApplyPatchBatch(Definition, MakeAddNodeBatch(TEXT("AfterLift"))).bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessReadOnlyFolderTest,
	"RigMapper.AssetAccess.ReadOnlyFolder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessReadOnlyFolderTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FString Folder = MakeTestFolder();
	const FString PackageName = Folder / TEXT("RM_ReadOnly");
	const FString NewPath = Folder / TEXT("RM_New");
	const FString CopyBackPath = Folder / TEXT("RM_CopyBack");
	const FString CopyPath = MakeTempAssetPath(TEXT("RM_ReadOnlyCopy"));

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		Undo.Restore();
		ReleaseTestPackage(PackageName);
		ReleaseTestPackage(NewPath);
		ReleaseTestPackage(CopyBackPath);
		ReleaseTestPackage(CopyPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
	};
	if (!CanRunTest(*this, { Folder }, &Undo))
	{
		return true;
	}

	URigMapperDefinition* Definition = MakeUnsavedDefinition(PackageName);
	// A graph that is behind its definition, as after a change made while no editor was open. Looking the graph up
	// brings it up to date, which a refused edit must not do.
	const URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	Definition->Inputs.Add(TEXT("SourceB"));
	const int32 NodeCountBefore = Graph->Nodes.Num();

	Permissions.MakeFolderReadOnly(Folder);

	// The edit service itself: the scripting tool goes on to read the document for its result, which a read-only
	// definition allows and which brings the graph up to date as any read does.
	const FRigMapperGraphEditService::FResult Removed = FRigMapperGraphEditService::RemoveComment(Definition, FGuid::NewGuid());
	TestFalse(TEXT("A comment edit is refused"), Removed.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The comment refusal gives the permission as its reason: %s"), *Removed.Error), Removed.Error.Contains(ReadOnlyText));
	TestEqual(TEXT("The refused comment edit did not bring the graph up to date"), Graph->Nodes.Num(), NodeCountBefore);

	TestEqual(TEXT("A read-only definition is still listed"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);
	TestTrue(TEXT("A read-only definition is still returned by path"),
		UE::RigMapper::AssetAccess::LoadVisibleAsset(FSoftObjectPath(Definition)) == Definition);

	// The reason is part of what is expected: the call would also fail if the project's reference filter refused the mesh.
	ExpectPreviewMeshesRefused(*this, ReadOnlyText, 1);
	TestFalse(TEXT("Preview meshes are not set on a read-only definition"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition, FSoftObjectPath(SkeletalCubePath), FSoftObjectPath()));
	TestTrue(TEXT("The refused preview mesh was not stored"), Definition->SourceSkeletalMesh.IsNull());

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(NewPath, false);
	TestFalse(TEXT("A definition is not created in a read-only folder"), Created.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The create refusal gives the permission as its reason: %s"), *Created.Status), Created.Status.Contains(ReadOnlyText));
	TestNull(TEXT("The refused create made no package"), FindPackage(nullptr, *NewPath));

	// As in the content browser: what can be seen can be copied to somewhere writable, but not back.
	const FRigMapperScriptAssetInfo Copied = URigMapperAssetService::DuplicateDefinition(Definition, CopyPath);
	TestTrue(*FString::Printf(TEXT("A read-only definition is duplicated to a writable path: %s"), *Copied.Status), Copied.bSucceeded);
	if (Copied.Definition)
	{
		const FRigMapperScriptAssetInfo CopiedBack = URigMapperAssetService::DuplicateDefinition(Copied.Definition, CopyBackPath);
		TestFalse(TEXT("A definition is not duplicated into a read-only folder"), CopiedBack.bSucceeded);
		TestNull(TEXT("The refused duplicate created no package"), FindPackage(nullptr, *CopyBackPath));
	}

	// Last: a delete that is not refused takes the definition with it.
	return CheckWritesRefused(*this, Definition, Undo, ReadOnlyText);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessAllowListTest,
	"RigMapper.AssetAccess.AllowList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessAllowListTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FString Folder = MakeTestFolder();
	const FString WritableFolder = Folder / TEXT("Writable");
	const FString InsidePath = WritableFolder / TEXT("RM_Inside");
	const FString TempPath = MakeTempAssetPath(TEXT("RM_Temp"));

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		Undo.Restore();
		ReleaseTestPackage(WritableFolder);
		ReleaseTestPackage(InsidePath);
		ReleaseTestPackage(TempPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
	};
	if (!CanRunTest(*this, { Folder }, &Undo))
	{
		return true;
	}

	// Neither list names /Temp. It is in memory only and no content browser folder, so they do not apply to it.
	Permissions.ShowOnlyFolder(Folder);
	Permissions.MakeOnlyFolderWritable(WritableFolder);

	const FRigMapperScriptAssetInfo Temp = URigMapperAssetService::CreateDefinition(TempPath, false);
	TestTrue(*FString::Printf(TEXT("A definition is created in /Temp: %s"), *Temp.Status), Temp.bSucceeded);
	if (Temp.Definition)
	{
		Temp.Definition->Inputs.Add(TEXT("SourceA"));
		const FString TempObjectPath = Temp.Definition->GetPathName();
		const FRigMapperScriptAssetList Listed = URigMapperDefinitionService::ListDefinitions(TEXT("/Temp/RigMapperAssetAccess"));
		TestTrue(TEXT("A /Temp definition is listed"), Listed.Assets.ContainsByPredicate([&TempObjectPath](const FRigMapperScriptAssetInfo& Info)
		{
			return Info.AssetPath == TempObjectPath;
		}));
		TestTrue(TEXT("A /Temp definition is returned by path"),
			UE::RigMapper::AssetAccess::LoadVisibleAsset(FSoftObjectPath(Temp.Definition)) == Temp.Definition);
		TestTrue(TEXT("A /Temp definition can be patched"),
			URigMapperGraphService::ApplyPatchBatch(Temp.Definition, MakeAddNodeBatch(TEXT("InTemp"))).bSucceeded);
	}

	// The package would be named exactly as the writable folder is, but the folder it is in is not writable.
	const FRigMapperScriptAssetInfo Beside = URigMapperAssetService::CreateDefinition(WritableFolder, false);
	TestFalse(TEXT("A definition named as the writable folder is, in a folder that is not writable, is not created"), Beside.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The create refusal gives the permission as its reason: %s"), *Beside.Status), Beside.Status.Contains(ReadOnlyText));
	TestNull(TEXT("The refused create made no package"), FindPackage(nullptr, *WritableFolder));

	const FRigMapperScriptAssetInfo Inside = URigMapperAssetService::CreateDefinition(InsidePath, false);
	TestTrue(*FString::Printf(TEXT("A definition is created inside the writable folder: %s"), *Inside.Status), Inside.bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessClassPermissionTest,
	"RigMapper.AssetAccess.ClassPermission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessClassPermissionTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FString Folder = MakeTestFolder();
	const FString PackageName = Folder / TEXT("RM_Existing");
	const FString NewPath = Folder / TEXT("RM_New");
	const FString TempPath = MakeTempAssetPath(TEXT("RM_HiddenClass"));
	static const TCHAR* ClassRefusedText = TEXT("cannot be created by the current user");

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		Undo.Restore();
		ReleaseTestPackage(PackageName);
		ReleaseTestPackage(NewPath);
		ReleaseTestPackage(TempPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
	};
	if (!CanRunTest(*this, { Folder }, &Undo))
	{
		return true;
	}

	URigMapperDefinition* Definition = MakeUnsavedDefinition(PackageName);
	TestEqual(TEXT("A definition is listed while its class is visible"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);
	// A graph that is behind its definition, as after a change made while no editor was open. Reading the
	// definition's document brings it up to date.
	const URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	Definition->Inputs.Add(TEXT("SourceB"));
	const int32 NodeCountBefore = Graph->Nodes.Num();

	Permissions.HideClass(*URigMapperDefinition::StaticClass());

	const FRigMapperScriptGraphEditResult Removed = URigMapperGraphService::RemoveComment(Definition, FGuid::NewGuid());
	TestFalse(TEXT("A comment edit on a hidden definition is refused"), Removed.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The comment refusal gives the permission as its reason: %s"), *Removed.Status), Removed.Status.Contains(HiddenText));
	TestEqual(TEXT("The refused edit did not read the hidden definition's document, which would bring its graph up to date"),
		Graph->Nodes.Num(), NodeCountBefore);

	TestEqual(TEXT("A definition is not listed once its class is hidden"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 0);

	// Its folder allows it, but what was created could then be neither edited nor saved.
	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(NewPath, false);
	TestFalse(TEXT("A definition is not created while its class is hidden"), Created.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The create refusal gives the class as its reason: %s"), *Created.Status), Created.Status.Contains(ClassRefusedText));
	TestNull(TEXT("The refused create made no package"), FindPackage(nullptr, *NewPath));

	// A class permission is not a folder permission, so /Temp is no exception to it.
	const FRigMapperScriptAssetInfo CreatedInTemp = URigMapperAssetService::CreateDefinition(TempPath, false);
	TestFalse(TEXT("A definition is not created in /Temp either while its class is hidden"), CreatedInTemp.bSucceeded);
	TestNull(TEXT("The refused create made no package in /Temp"), FindPackage(nullptr, *TempPath));

	if (!CheckWritesRefused(*this, Definition, Undo, HiddenText))
	{
		return false;
	}

	Permissions.Lift();

	TestEqual(TEXT("The definition is listed again once its class is visible"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessObjectPathTest,
	"RigMapper.AssetAccess.ObjectPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessObjectPathTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FString Folder = MakeTestFolder();
	const FString PackageName = Folder / TEXT("RM_Refused");
	const FString TempPath = MakeTempAssetPath(TEXT("RM_RefusedPath"));

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		Undo.Restore();
		ReleaseTestPackage(PackageName);
		ReleaseTestPackage(TempPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
	};
	if (!CanRunTest(*this, { Folder }, &Undo))
	{
		return true;
	}

	URigMapperDefinition* Definition = MakeUnsavedDefinition(PackageName);
	const FSoftObjectPath DefinitionPath(Definition);
	TestEqual(TEXT("A definition is listed while its path is allowed"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);

	// Its class and folder stay visible: only the path is refused.
	Permissions.RefuseObjectPaths(PackageName);
	Permissions.RefuseObjectPaths(TempPath);

	TestEqual(TEXT("A definition whose path is refused is not listed"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 0);
	TestNull(TEXT("A definition whose path is refused is not returned by path"), UE::RigMapper::AssetAccess::LoadVisibleAsset(DefinitionPath));

	const FRigMapperGraphPatchBatchResult Patched = URigMapperGraphService::ApplyPatchBatch(Definition, MakeAddNodeBatch(TEXT("RefusedPath")));
	TestTrue(TEXT("The refusal passes on the reason the delegate gave"), HasErrorContaining(Patched, TestRefusalReason));

	// A path delegate is not a folder permission, so /Temp is no exception to it.
	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(TempPath, false);
	TestFalse(TEXT("A definition is not created at a refused path in /Temp"), Created.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The create refusal gives the path as its reason: %s"), *Created.Status), Created.Status.Contains(PathRefusedText));
	TestNull(TEXT("The refused create made no package"), FindPackage(nullptr, *TempPath));

	if (!CheckWritesRefused(*this, Definition, Undo, PathRefusedText))
	{
		return false;
	}
	TestFalse(TEXT("Every check gave the delegate somewhere to write its reason"), Permissions.WasObjectPathRefusedWithoutReason());

	Permissions.Lift();

	TestEqual(TEXT("The definition is listed again once its path is allowed"), URigMapperDefinitionService::ListDefinitions(Folder).Assets.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessUnloadedAssetTest,
	"RigMapper.AssetAccess.UnloadedAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessUnloadedAssetTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	// On disk and not in memory, the one state in which a load can be seen to have happened. A redirector in a
	// folder that stays visible leads to the hidden definition.
	const FString HiddenFolder = MakeTestFolder();
	const FString VisibleFolder = MakeTestFolder();
	const FString DefinitionPackageName = HiddenFolder / TEXT("RM_OnDisk");
	const FString RedirectorPackageName = VisibleFolder / TEXT("RM_Redirector");
	const FSoftObjectPath DefinitionPath(DefinitionPackageName + TEXT(".RM_OnDisk"));
	const FSoftObjectPath RedirectorPath(RedirectorPackageName + TEXT(".RM_Redirector"));

	FScopedPermissions Permissions;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		ReleaseTestPackage(RedirectorPackageName, /*bKeepRegistryEntry=*/true);
		ReleaseTestPackage(DefinitionPackageName, /*bKeepRegistryEntry=*/true);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(VisibleFolder);
		DeleteTestFolderFromDisk(HiddenFolder);
		ForgetDeletedTestPackage(RedirectorPackageName);
		ForgetDeletedTestPackage(DefinitionPackageName);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	};
	if (!CanRunTest(*this, { HiddenFolder, VisibleFolder }))
	{
		return true;
	}

	{
		URigMapperDefinition* Definition = MakeUnsavedDefinition(DefinitionPackageName);
		UObjectRedirector* Redirector = MakeUnsavedRedirector(RedirectorPackageName, Definition);
		if (!TestTrue(TEXT("The definition and the redirector to it are saved"), SaveTestAsset(Definition) && SaveTestAsset(Redirector)))
		{
			return false;
		}
	}
	ReleaseTestPackage(RedirectorPackageName, /*bKeepRegistryEntry=*/true);
	ReleaseTestPackage(DefinitionPackageName, /*bKeepRegistryEntry=*/true);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	const auto IsDefinitionLoaded = [&DefinitionPackageName]()
	{
		return FindPackage(nullptr, *DefinitionPackageName) != nullptr;
	};
	if (!TestFalse(TEXT("The saved definition is no longer in memory"), IsDefinitionLoaded())
		|| !TestTrue(TEXT("The asset registry knows the saved definition"), AssetRegistry.GetAssetByObjectPath(DefinitionPath, /*bIncludeOnlyOnDiskAssets=*/true).IsValid())
		|| !TestTrue(TEXT("The asset registry follows the saved redirector"), AssetRegistry.GetRedirectedObjectPath(RedirectorPath) == DefinitionPath))
	{
		return false;
	}

	Permissions.HideFolder(HiddenFolder);

	TestNull(TEXT("A hidden definition on disk is not returned by path"), UE::RigMapper::AssetAccess::LoadVisibleAsset(DefinitionPath));
	TestFalse(TEXT("A hidden definition on disk is not opened by path"), URigMapperAssetService::OpenDefinitionAtPath(DefinitionPackageName).bSucceeded);
	TestFalse(TEXT("A hidden definition on disk is not loaded to find out that it is hidden"), IsDefinitionLoaded());

	TestNull(TEXT("A visible redirector does not return the hidden definition it leads to"), UE::RigMapper::AssetAccess::LoadVisibleAsset(RedirectorPath));
	TestFalse(TEXT("A visible redirector does not load the hidden definition it leads to"), IsDefinitionLoaded());

	// A reference is a path, so the redirector serves as the mesh here.
	const TStrongObjectPtr<URigMapperDefinition> Referencer(
		NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));
	ExpectPreviewMeshesRefused(*this, HiddenText, 1);
	TestFalse(TEXT("A visible redirector to a hidden asset is not stored as a preview mesh"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Referencer.Get(), RedirectorPath, FSoftObjectPath()));
	TestTrue(TEXT("The redirector's path was not stored"), Referencer->SourceSkeletalMesh.IsNull());
	TestFalse(TEXT("Checking the reference did not load the hidden definition"), IsDefinitionLoaded());

	Permissions.Lift();

	// The refusals above were the permission's: the same path loads once the folder is visible.
	const UObject* Loaded = UE::RigMapper::AssetAccess::LoadVisibleAsset(RedirectorPath);
	TestTrue(TEXT("The redirector leads to the definition once its folder is visible"),
		Loaded && FSoftObjectPath(Loaded) == DefinitionPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessHiddenMeshTest,
	"RigMapper.AssetAccess.HiddenMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessHiddenMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;
	using namespace UE::RigMapper::PoseAuthoring;

	// What the Pose Pairs setup and the preview do with a mesh that was visible when they took it and is hidden since.
	const FString HiddenFolder = MakeTestFolder();
	const FString VisibleFolder = MakeTestFolder();
	const FString HiddenMeshPackageName = HiddenFolder / TEXT("SK_Hidden");
	const FString VisibleMeshPackageName = VisibleFolder / TEXT("SK_Visible");
	const FSoftObjectPath HiddenMeshRig(TEXT("/Game/RigMapperAssetAccess/CR_Hidden.CR_Hidden"));
	const FSoftObjectPath VisibleMeshRig(TEXT("/Game/RigMapperAssetAccess/CR_Visible.CR_Visible"));
	const FSoftObjectPath EngineMeshPath(SkeletalCubePath);
	const FSoftObjectPath OtherEngineMeshPath(TutorialMeshPath);
	const FString EngineMeshFolder = FPackageName::GetLongPackagePath(EngineMeshPath.GetLongPackageName());

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	FSoftObjectPath HiddenMeshPath;
	FSoftObjectPath VisibleMeshPath;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		Undo.Restore();
		InvalidateMeshDefaults(HiddenMeshPath);
		InvalidateMeshDefaults(VisibleMeshPath);
		ReleaseTestPackage(HiddenMeshPackageName);
		ReleaseTestPackage(VisibleMeshPackageName);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(HiddenFolder);
		DeleteTestFolderFromDisk(VisibleFolder);
	};
	if (!CanRunTest(*this, { HiddenFolder, VisibleFolder, EngineMeshFolder }, &Undo))
	{
		return true;
	}

	HiddenMeshPath = FSoftObjectPath(MakeUnsavedMesh(HiddenMeshPackageName, HiddenMeshRig));
	VisibleMeshPath = FSoftObjectPath(MakeUnsavedMesh(VisibleMeshPackageName, VisibleMeshRig));
	USkeletalMesh* EngineMesh = UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(EngineMeshPath);
	if (!TestNotNull(TEXT("The engine test mesh loads while its folder is visible"), EngineMesh))
	{
		return false;
	}

	// Everything is set up while the meshes are visible, as a refusal below means something only against that.
	TestTrue(TEXT("A visible mesh offers its default rig"), DiscoverMeshDefaults(HiddenMeshPath).ControlRig == HiddenMeshRig);
	FRigMapperAuthoringRigSettings Settings;
	Settings.Provider = ERigMapperAuthoringProvider::ControlCurves;
	Settings.Mesh = HiddenMeshPath;
	Settings.ControlRig = HiddenMeshRig;

	const TSharedRef<FRigMapperPreviewScene> PreviewScene = MakeShared<FRigMapperPreviewScene>(FPreviewScene::ConstructionValues());
	const TSharedRef<FRigMapperPreviewViewModel> Preview = MakeShared<FRigMapperPreviewViewModel>();
	Preview->Initialize(PreviewScene);
	Preview->SetSourceMeshPath(EngineMeshPath);
	TestTrue(TEXT("A visible mesh is shown in the preview"), Preview->GetSourceMesh() == EngineMesh);

	const TStrongObjectPtr<URigMapperDefinition> Definition(
		NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));
	Definition->SourceSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(EngineMeshPath);
	Definition->TargetSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(OtherEngineMeshPath);
	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>(Definition.Get());
	Graph->Initialize(Definition.Get());
	FRigMapperPoseAuthoringViewModel Session(Graph);
	Session.SetActive(false);
	Session.SetDraftProvider(true, ERigMapperAuthoringProvider::RawCurves);
	Session.SetDraftProvider(false, ERigMapperAuthoringProvider::RawCurves);
	TestTrue(*FString::Printf(TEXT("Drafts with two visible meshes have no setup error: %s"), *Session.GetDraftSetupError()),
		Session.GetDraftSetupError().IsEmpty());

	Permissions.HideFolder(HiddenFolder);
	Permissions.HideFolder(EngineMeshFolder);

	// Not invalidated first: what was discovered while the mesh was visible is still cached.
	TestTrue(TEXT("A mesh that has become hidden no longer offers the default rig discovered while it was visible"),
		DiscoverMeshDefaults(HiddenMeshPath).ControlRig.IsNull());

	// Its defaults are still what tells the rig it filled in from one the user chose.
	InvalidateMeshDefaults(HiddenMeshPath);
	Settings.Mesh = VisibleMeshPath;
	RefreshInheritedAssets(Settings, HiddenMeshPath);
	TestTrue(*FString::Printf(TEXT("The rig inherited from a mesh that has become hidden is replaced by the new mesh's: %s"), *Settings.ControlRig.ToString()),
		Settings.ControlRig == VisibleMeshRig);

	Preview->SetSourceMeshPath(EngineMeshPath);
	TestNull(TEXT("A shown mesh that has become hidden is cleared when its path is applied again"), Preview->GetSourceMesh());
	TestEqual(TEXT("The preview keeps the path of the mesh it cleared"), Preview->GetSourceMeshPath(), EngineMeshPath.ToString());

	// A draft edit, so that the setup error is worked out again.
	Session.SetDraftProvider(true, ERigMapperAuthoringProvider::RawCurves);
	const FString SetupError = Session.GetDraftSetupError();
	TestTrue(*FString::Printf(TEXT("A draft mesh that has become hidden is a setup error: %s"), *SetupError),
		SetupError.Contains(TEXT("Source: Choose a skeletal mesh")));
	TestFalse(TEXT("The other draft mesh, still visible, is not"), SetupError.Contains(TEXT("Target:")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessReferenceFilterTest,
	"RigMapper.AssetAccess.ReferenceFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessReferenceFilterTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FSoftObjectPath RefusedMesh(SkeletalCubePath);
	const FSoftObjectPath AllowedMesh(TutorialMeshPath);
	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	// The registry gathers assets in the background, and may not have reached these folders yet.
	AssetRegistry.ScanPathsSynchronous({
		FPackageName::GetLongPackagePath(RefusedMesh.GetLongPackageName()),
		FPackageName::GetLongPackagePath(AllowedMesh.GetLongPackageName()) });
	if (!TestTrue(TEXT("Both engine test meshes are known to the asset registry"),
		AssetRegistry.GetAssetByObjectPath(RefusedMesh).IsValid() && AssetRegistry.GetAssetByObjectPath(AllowedMesh).IsValid())
		|| !TestNotNull(TEXT("The editor is available"), GEditor))
	{
		return false;
	}

	FScopedPrivateUndo Undo;
	const TStrongObjectPtr<URigMapperDefinition> Definition(
		NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));

	const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = GEditor->OnMakeAssetReferenceFilter();
	ON_SCOPE_EXIT
	{
		GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
		Undo.Restore();
	};
	if (!CanRunTest(*this, {}, &Undo))
	{
		return true;
	}
	const auto RefuseSkeletalCube = []()
	{
		GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FRefusePackageReferenceFilter>(FName(TEXT("/Engine/EngineMeshes/SkeletalCube")));
		});
	};

	ExpectPreviewMeshesRefused(*this, ReferenceRefusedText, 3);

	RefuseSkeletalCube();
	TestFalse(TEXT("A mesh the reference filter refuses is not set as the source"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition.Get(), RefusedMesh, FSoftObjectPath()));
	TestTrue(TEXT("The refused source mesh was not stored"), Definition->SourceSkeletalMesh.IsNull());

	// A sub-object counts as the asset it belongs to, whether or not it exists or is in memory.
	TestFalse(TEXT("A sub-object of a mesh the reference filter refuses is not set"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(
			Definition.Get(), FSoftObjectPath(FString(SkeletalCubePath) + TEXT(":NoSuchSubObject")), FSoftObjectPath()));
	TestTrue(TEXT("The refused sub-object path was not stored"), Definition->SourceSkeletalMesh.IsNull());

	TestTrue(TEXT("A mesh the reference filter allows is set"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition.Get(), AllowedMesh, FSoftObjectPath()));
	TestTrue(TEXT("The allowed source mesh was stored"), Definition->SourceSkeletalMesh.ToSoftObjectPath() == AllowedMesh);

	TestFalse(TEXT("A mesh the reference filter refuses is not set as the target"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition.Get(), AllowedMesh, RefusedMesh));
	TestTrue(TEXT("The refused target mesh was not stored"), Definition->TargetSkeletalMesh.IsNull());

	// A reference made before the rule existed is not this call's to refuse.
	GEditor->OnMakeAssetReferenceFilter().Unbind();
	TestTrue(TEXT("Without a reference filter the mesh is set"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition.Get(), RefusedMesh, FSoftObjectPath()));
	RefuseSkeletalCube();
	TestTrue(TEXT("A definition that already references a refused mesh can still have its other mesh set"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition.Get(), RefusedMesh, AllowedMesh));
	TestTrue(TEXT("The other mesh was stored"), Definition->TargetSkeletalMesh.ToSoftObjectPath() == AllowedMesh);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessPathNormalizationTest,
	"RigMapper.AssetAccess.PathNormalization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessPathNormalizationTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	const FString Folder = MakeTestFolder();
	const FString VirtualPackageName = Folder / TEXT("RM_Virtual");
	ON_SCOPE_EXIT
	{
		ReleaseTestPackage(VirtualPackageName);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
	};
	if (!CanRunTest(*this, { Folder }))
	{
		return true;
	}

	const FRigMapperScriptAssetInfo Escaped = URigMapperAssetService::CreateDefinition(
		TEXT("/Temp/RigMapperAssetAccess/../../Engine/RM_Escape"), false);
	TestFalse(TEXT("A path that climbs out of /Temp with '..' is refused"), Escaped.bSucceeded);
	TestNull(TEXT("The refused path created no package under /Engine"), FindPackage(nullptr, TEXT("/Engine/RM_Escape")));

	// The form the content browser shows and copies.
	const FRigMapperScriptAssetInfo Virtual = URigMapperAssetService::CreateDefinition(TEXT("/All") + VirtualPackageName, false);
	TestTrue(*FString::Printf(TEXT("A content browser virtual path is accepted: %s"), *Virtual.Status), Virtual.bSucceeded);
	if (Virtual.Definition)
	{
		TestEqual(TEXT("The virtual path names the internal package"), Virtual.Definition->GetPackage()->GetName(), VirtualPackageName);
	}
	return true;
}

namespace UE::RigMapper::EditorGraph::Tests::AssetAccess
{
	static FRigMapperRigDescriptor MakeRigDescriptor(const FString& InMeshPath, const FString& InCurveName)
	{
		FRigMapperRigDescriptor Descriptor;
		Descriptor.SkeletalMesh = FSoftObjectPath(InMeshPath);
		Descriptor.Elements.Add({ InCurveName, ERigMapperRigElementSource::MeshCurve });
		Descriptor.RecomputeElementListHash();
		return Descriptor;
	}

	/** An anim sequence that is in memory only, with a clean package, so that a refused write is seen to leave it clean. */
	static UAnimSequence* MakeUnsavedAnimSequence(const FString& InPackageName, USkeletalMesh& InMesh)
	{
		UPackage* Package = CreatePackage(*InPackageName);
		UAnimSequence* Sequence = NewObject<UAnimSequence>(
			Package,
			*FPackageName::GetLongPackageAssetName(InPackageName),
			RF_Public | RF_Standalone);
		Sequence->SetSkeleton(InMesh.GetSkeleton());
		Sequence->SetPreviewMesh(&InMesh);
		URigMapperEditorSubsystem::SetAnimSequenceRate(Sequence, FFrameRate(30, 1), false);
		Package->SetDirtyFlag(false);
		return Sequence;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetAccessEditorEntryPointsTest,
	"RigMapper.AssetAccess.EditorEntryPoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetAccessEditorEntryPointsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetAccess;

	URigMapperAuthoringSubsystem* Authoring = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!Authoring)
	{
		AddError(TEXT("The RigMapper authoring subsystem is required."));
		return false;
	}
	// A real skeleton: a sequence created with a boneless one would assert in async compression.
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, SkeletalCubePath);
	if (!Mesh || !Mesh->GetSkeleton())
	{
		AddError(TEXT("The engine skeletal cube with a skeleton is required."));
		return false;
	}

	const FString Folder = MakeTestFolder();
	const FString AnimPackageName = Folder / TEXT("AS_Target");
	const FString NewAnimName = TEXT("AS_New");
	const FString NewAnimPackageName = Folder / NewAnimName;
	const FString DefinitionPackageName = Folder / TEXT("RM_Pairs");
	const FRigMapperRigDescriptor SourceRig = MakeRigDescriptor(TEXT("/Game/AccessSource/Source.Source"), TEXT("SourceCurve"));
	const FRigMapperRigDescriptor TargetRig = MakeRigDescriptor(TEXT("/Game/AccessTarget/Target.Target"), TEXT("TargetCurve"));
	const FString DraftPackageName = Folder / FRigMapperCrossRigPairFinder::BuildDraftAssetName(SourceRig, TargetRig);
	const FString CsvPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("RigMapperAssetAccess"), TEXT(".csv"));

	FScopedPrivateUndo Undo;
	FScopedPermissions Permissions;
	URigMapperDefinition* Definition = nullptr;
	ON_SCOPE_EXIT
	{
		Permissions.Lift();
		if (Definition)
		{
			Authoring->CloseSession(Definition, true);
		}
		Undo.Restore();
		ReleaseTestPackage(AnimPackageName);
		ReleaseTestPackage(NewAnimPackageName);
		ReleaseTestPackage(DefinitionPackageName);
		ReleaseTestPackage(DraftPackageName);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteTestFolderFromDisk(Folder);
		IFileManager::Get().Delete(*CsvPath);
	};
	if (!CanRunTest(*this, { Folder }, &Undo))
	{
		return true;
	}

	const TArray<FString> CsvLines = { TEXT("curve_name, frame_number, value"), TEXT("CurveA, 0, 1.0"), TEXT("CurveA, 1, 0.5") };
	if (!TestTrue(TEXT("The test CSV is written"), FFileHelper::SaveStringArrayToFile(CsvLines, *CsvPath)))
	{
		return false;
	}
	FFilePath CsvFile;
	CsvFile.FilePath = CsvPath;
	FDirectoryPath NewAssetFolder;
	NewAssetFolder.Path = Folder;

	UAnimSequence* Target = MakeUnsavedAnimSequence(AnimPackageName, *Mesh);
	const FFrameRate RateBefore = URigMapperEditorSubsystem::GetAnimSequenceRate(Target);
	Definition = MakeUnsavedDefinition(DefinitionPackageName);
	if (!TestTrue(TEXT("A Pose Pairs session opens"), Authoring->OpenSession(Definition).bSucceeded))
	{
		return false;
	}
	FRigMapperScriptRigSettings SourceDraft;
	SourceDraft.Mesh = FSoftObjectPath(SkeletalCubePath);
	if (!TestTrue(TEXT("The source draft takes a mesh"), Authoring->SetRigDraft(Definition, true, SourceDraft).bSucceeded))
	{
		return false;
	}
	Definition->GetPackage()->SetDirtyFlag(false);

	Permissions.MakeFolderReadOnly(Folder);

	const FRigMapperScriptSessionInfo MeshCleared = Authoring->ClearRigDraftFields(Definition, true, { ERigMapperScriptRigDraftField::Mesh });
	TestFalse(TEXT("Clearing the draft mesh of a read-only definition is refused"), MeshCleared.bSucceeded);
	TestEqual(TEXT("The refused clear keeps the draft mesh"), MeshCleared.DraftSource.Mesh, SourceDraft.Mesh);

	AddExpectedErrorPlain(TEXT("Cannot convert curves:"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Converting into a read-only anim sequence is refused"),
		URigMapperEditorSubsystem::ConvertCsvToAnimSequence(CsvFile, Target, TArray<URigMapperDefinition*>()));

	AddExpectedErrorPlain(TEXT("Cannot set the frame rate:"), EAutomationExpectedErrorFlags::Contains, 1);
	URigMapperEditorSubsystem::SetAnimSequenceRate(Target, FFrameRate(60, 1), false);
	TestEqual(TEXT("A read-only anim sequence keeps its frame rate"), URigMapperEditorSubsystem::GetAnimSequenceRate(Target), RateBefore);
	TestFalse(TEXT("The refused anim sequence writes left its package clean"), Target->GetPackage()->IsDirty());

	AddExpectedErrorPlain(TEXT("Cannot create anim sequence:"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("Creating an anim sequence in a read-only folder is refused"), URigMapperEditorSubsystem::ConvertCsvToAnimSequenceNew(
		CsvFile, Mesh, TArray<URigMapperDefinition*>(), FFrameRate(30, 1), NewAssetFolder, FName(*NewAnimName)));
	TestNull(TEXT("The refused creation left no package"), FindPackage(nullptr, *NewAnimPackageName));

	// Once here and once for the refused mesh reference below.
	AddExpectedMessagePlain(TEXT("Cannot create a draft definition:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	TestNull(TEXT("Creating a draft in a read-only folder is refused"), FRigMapperCrossRigPairFinder::CreateDraftDefinition(SourceRig, TargetRig, Folder));
	TestNull(TEXT("The refused draft left no package"), FindPackage(nullptr, *DraftPackageName));

	// The permission is checked before the commit, so no reviewed proposal is needed to see it refused.
	const FRigMapperScriptSessionInfo Committed = Authoring->CommitProposal(Definition, false, -1);
	TestFalse(TEXT("Committing into a read-only definition is refused"), Committed.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The commit refusal gives the permission as its reason: %s"), *Committed.Status),
		Committed.Status.Contains(ReadOnlyText));
	TestFalse(TEXT("The refused commit left the definition package clean"), Definition->GetPackage()->IsDirty());

	Permissions.Lift();
	Permissions.HideFolder(Folder);

	AddExpectedErrorPlain(TEXT("Cannot load curves:"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Reading curves from a hidden anim sequence is refused"),
		URigMapperEditorSubsystem::ConvertAnimSequenceToCsv(Target, CsvFile, TArray<URigMapperDefinition*>(), false));
	const FRigMapperScriptSessionInfo Opened = Authoring->OpenSession(Definition);
	TestFalse(TEXT("A Pose Pairs session does not open a hidden definition"), Opened.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The session refusal gives the permission as its reason: %s"), *Opened.Status), Opened.Status.Contains(HiddenText));
	TestFalse(TEXT("The definition editor does not open a hidden definition"), URigMapperAssetService::OpenDefinition(Definition).bSucceeded);
	TestFalse(TEXT("The Pose Pairs tab does not open a hidden definition"), URigMapperAssetService::OpenPosePairs(Definition).bSucceeded);
	TestFalse(TEXT("A hidden definition is not closed"), URigMapperAssetService::CloseDefinition(Definition, false).bSucceeded);

	// Lifting the permissions shows that they caused each refusal.
	Permissions.Lift();

	// The mesh pair a draft stores must pass the reference filter, as a preview mesh change does.
	{
		const FRigMapperRigDescriptor CubeRig = MakeRigDescriptor(SkeletalCubePath, TEXT("SourceCurve"));
		const FString CubeDraftName = FRigMapperCrossRigPairFinder::BuildDraftAssetName(CubeRig, TargetRig);
		const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = GEditor->OnMakeAssetReferenceFilter();
		ON_SCOPE_EXIT
		{
			GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
			ReleaseTestPackage(Folder / CubeDraftName);
		};
		GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FRefusePackageReferenceFilter>(FName(TEXT("/Engine/EngineMeshes/SkeletalCube")));
		});
		TestNull(TEXT("A draft whose source mesh the reference filter refuses is not created"),
			FRigMapperCrossRigPairFinder::CreateDraftDefinition(CubeRig, TargetRig, Folder));
		const FString CubeDraftObjectPath = Folder / CubeDraftName + TEXT(".") + CubeDraftName;
		TestFalse(TEXT("The refused draft is not left as a usable asset"),
			IsValid(FindObject<URigMapperDefinition>(nullptr, *CubeDraftObjectPath)));
	}
	URigMapperEditorSubsystem::SetAnimSequenceRate(Target, FFrameRate(60, 1), false);
	TestTrue(TEXT("Setting the frame rate dirties the package once the folder is writable"), Target->GetPackage()->IsDirty());
	TestNotNull(TEXT("Creating a draft succeeds once the folder is writable"),
		FRigMapperCrossRigPairFinder::CreateDraftDefinition(SourceRig, TargetRig, Folder));
	TestTrue(TEXT("A Pose Pairs session opens once the definition is visible"), Authoring->OpenSession(Definition).bSucceeded);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
