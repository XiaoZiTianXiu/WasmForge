// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/Skeleton.h"
#include "AssetExportTask.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BoneWeights.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Exporters/Exporter.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "IMeshReductionManagerModule.h"
#include "MeshDescription.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"
#include "SkeletalMeshAttributes.h"
#include "SkeletalMeshEditorSubsystem.h"
#include "SkeletalMeshTypes.h"
#include "SkinnedAssetCompiler.h"
#include "StaticToSkeletalMeshConverter.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

// One test per area of the Python API of USkeletalMeshEditorSubsystem: the success path of each function, then each error
// it raises. The errors of the shared helpers (mesh, names, LOD indices, permissions) are covered once.
namespace UE::SkeletalMeshEditorScripting::Tests
{
	static const FName PermissionOwner(TEXT("SkeletalMeshEditorScriptingTests"));
	static const FString TestFolder(TEXT("/Game/SkeletalMeshEditorScriptingTests"));
	static const FString DefaultMaterialPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"));

	USkeletalMeshEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<USkeletalMeshEditorSubsystem>() : nullptr;
	}

	struct FTestMeshOptions
	{
		/** Moves the head vertices, e.g. to export the shape of a morph target. */
		FVector3f HeadOffset = FVector3f::ZeroVector;
		/** Binds the head vertices to the spine, e.g. to export other skin weights. */
		bool bHeadOnSpine = false;
		/** A package to make the mesh an asset in, transient otherwise. */
		UPackage* Package = nullptr;
	};

	void AddQuad(FMeshDescription& MeshDescription, FSkeletalMeshAttributes& Attributes, FName SlotName, float Height, int32 BoneIndex)
	{
		const FPolygonGroupID PolygonGroupID = MeshDescription.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames().Set(PolygonGroupID, SlotName);
		const UE::AnimationCore::FBoneWeights Binding = UE::AnimationCore::FBoneWeights::Create({ UE::AnimationCore::FBoneWeight(static_cast<FBoneIndexType>(BoneIndex), 1.0f) });
		const FVector3f Corners[4] = { FVector3f(-10.0f, 0.0f, Height - 10.0f), FVector3f(10.0f, 0.0f, Height - 10.0f), FVector3f(10.0f, 0.0f, Height + 10.0f), FVector3f(-10.0f, 0.0f, Height + 10.0f) };
		FVertexID VertexIDs[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			VertexIDs[Corner] = MeshDescription.CreateVertex();
			Attributes.GetVertexPositions().Set(VertexIDs[Corner], Corners[Corner]);
			Attributes.GetVertexSkinWeights().Set(VertexIDs[Corner], Binding);
		}
		const int32 Triangles[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
		for (const int32 (&Triangle)[3] : Triangles)
		{
			TArray<FVertexInstanceID> VertexInstanceIDs;
			for (int32 Corner : Triangle)
			{
				VertexInstanceIDs.Add(MeshDescription.CreateVertexInstance(VertexIDs[Corner]));
			}
			MeshDescription.CreateTriangle(PolygonGroupID, VertexInstanceIDs);
		}
	}

	/** Bones Root, Spine and Head; sections Body (bound to Spine) and Head (bound to Head), using material slots of these names. */
	USkeletalMesh* NewTestMesh(const FTestMeshOptions& Options = {})
	{
		static const FName BoneNames[] = { TEXT("Root"), TEXT("Spine"), TEXT("Head") };
		const FTransform BonePoses[] = { FTransform::Identity, FTransform(FVector(0.0, 0.0, 50.0)), FTransform(FVector(0.0, 0.0, 50.0)) };

		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		{
			FReferenceSkeletonModifier Modifier(Skeleton);
			for (int32 BoneIndex = 0; BoneIndex < UE_ARRAY_COUNT(BoneNames); ++BoneIndex)
			{
				Modifier.Add(FMeshBoneInfo(BoneNames[BoneIndex], BoneNames[BoneIndex].ToString(), BoneIndex - 1), BonePoses[BoneIndex]);
			}
		}

		FMeshDescription MeshDescription;
		FSkeletalMeshAttributes Attributes(MeshDescription);
		Attributes.Register();
		for (int32 BoneIndex = 0; BoneIndex < UE_ARRAY_COUNT(BoneNames); ++BoneIndex)
		{
			const FBoneID BoneID = Attributes.CreateBone();
			Attributes.GetBoneNames().Set(BoneID, BoneNames[BoneIndex]);
			Attributes.GetBoneParentIndices().Set(BoneID, BoneIndex - 1);
			Attributes.GetBonePoses().Set(BoneID, BonePoses[BoneIndex]);
		}
		AddQuad(MeshDescription, Attributes, TEXT("Body"), 50.0f, 1);
		AddQuad(MeshDescription, Attributes, TEXT("Head"), 100.0f + Options.HeadOffset.Z, Options.bHeadOnSpine ? 1 : 2);

		// Parameters only holds a view on the materials
		const FName Body(TEXT("Body"));
		const FName Head(TEXT("Head"));
		const TArray<FSkeletalMaterial> Materials({ FSkeletalMaterial(nullptr, Body, Body), FSkeletalMaterial(nullptr, Head, Head) });
		FStaticToSkeletalMeshConverter::FInitializationParams Parameters;
		Parameters.Materials = Materials;
		Parameters.bRecomputeNormals = true;

		USkeletalMesh* Mesh = Options.Package
			? NewObject<USkeletalMesh>(Options.Package, FName(*FPackageName::GetShortName(Options.Package)), RF_Public | RF_Standalone | RF_Transactional)
			: NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		{
			constexpr bool bCallPostEditChange = false;
			constexpr bool bReregisterComponents = false;
			FScopedSkeletalMeshPostEditChange PostEditChange(Mesh, bCallPostEditChange, bReregisterComponents);
			TArray<const FMeshDescription*> MeshDescriptions({ &MeshDescription });
			FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromMeshDescriptions(Mesh, MeshDescriptions, Skeleton->GetReferenceSkeleton(), Parameters);
		}
		Mesh->SetSkeleton(Skeleton);
		Mesh->Build();
		FSkinnedAssetCompilingManager::Get().FinishCompilation({ Mesh });
		if (Options.Package)
		{
			FAssetRegistryModule::AssetCreated(Mesh);
		}
		return Mesh;
	}

	/** Exports a mesh to an FBX file of the automation transient folder, to import it back. Returns the file, empty on failure. */
	FString ExportToFbx(USkeletalMesh* Mesh, const FString& FileName)
	{
		const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir());
		constexpr bool bCreateTree = true;
		IFileManager::Get().MakeDirectory(*Folder, bCreateTree);
		UAssetExportTask* Task = NewObject<UAssetExportTask>();
		Task->Object = Mesh;
		Task->Filename = Folder / FileName;
		Task->bAutomated = true;
		Task->bPrompt = false;
		Task->bReplaceIdentical = true;
		return UExporter::RunAssetExportTask(Task) && FPaths::FileExists(Task->Filename) ? Task->Filename : FString();
	}

	bool IsMeshReductionAvailable()
	{
		return FModuleManager::Get().LoadModuleChecked<IMeshReductionManagerModule>(TEXT("MeshReductionInterface")).GetSkeletalMeshReductionInterface() != nullptr;
	}

	void DeleteAsset(UObject* Asset)
	{
		UEditorAssetSubsystem* EditorAssets = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
		if (Asset && EditorAssets)
		{
			EditorAssets->DeleteLoadedAsset(Asset);
		}
	}

	/** Refuses every reference, as a UEFN project refuses e.g. free content referencing paid content. */
	class FRefuseAllReferencesFilter : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = INVTEXT("Refused by the test filter.");
			}
			return false;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingMeshTest, "Editor.SkeletalMeshEditor.Scripting.Mesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewTestMesh();

	const FSkeletalMeshEditorMeshInfo Info = Subsystem->GetMeshInfo(Mesh);
	TestEqual(TEXT("GetMeshInfo counts the bones"), Info.NumBones, 3);
	TestEqual(TEXT("GetMeshInfo counts the LODs"), Info.NumLODs, 1);
	TestEqual(TEXT("GetMeshInfo lists the material slots"), Info.MaterialSlotNames, TArray<FString>({ TEXT("Body"), TEXT("Head") }));
	TestFalse(TEXT("GetMeshInfo returns the skeleton"), Info.Skeleton.IsEmpty());

	const TMap<FString, FString> Properties = Subsystem->GetMeshProperties(Mesh);
	TestTrue(TEXT("GetMeshProperties lists an editable property"), Properties.Contains(TEXT("PositiveBoundsExtension")));
	TestFalse(TEXT("GetMeshProperties leaves out the materials, edited with their own functions"), Properties.Contains(TEXT("Materials")));

	Subsystem->SetMeshProperties(Mesh, { { TEXT("PositiveBoundsExtension"), TEXT("(X=1.000000,Y=2.000000,Z=3.000000)") } });
	TestEqual(TEXT("SetMeshProperties sets the property"), Mesh->GetPositiveBoundsExtension(), FVector(1.0, 2.0, 3.0));
	GEditor->UndoTransaction();
	TestEqual(TEXT("SetMeshProperties is one undo step"), Mesh->GetPositiveBoundsExtension(), FVector::ZeroVector);

	const FString PhysicsAssetPath = Subsystem->CreatePhysicsAssetAtPath(Mesh, TestFolder / TEXT("PA_Mesh"));
	UPhysicsAsset* PhysicsAsset = Mesh->GetPhysicsAsset();
	ON_SCOPE_EXIT
	{
		DeleteAsset(PhysicsAsset);
	};
	TestFalse(TEXT("CreatePhysicsAssetAtPath returns the new asset"), PhysicsAssetPath.IsEmpty());
	TestEqual(TEXT("CreatePhysicsAssetAtPath assigns the new asset"), Subsystem->GetMeshInfo(Mesh).PhysicsAsset, PhysicsAssetPath);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:SkeletalMesh] SkeletalMesh is null"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetMeshInfo(nullptr);
	AddExpectedErrorPlain(TEXT("[NotFound:Materials] No editable property 'Materials'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetMeshProperties(Mesh, { { TEXT("Materials"), TEXT("()") } });
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PositiveBoundsExtension]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetMeshProperties(Mesh, { { TEXT("PositiveBoundsExtension"), TEXT("NotAVector") } });

	UPhysicsAsset* Incompatible = NewObject<UPhysicsAsset>(GetTransientPackage(), NAME_None, RF_Transient);
	USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(Incompatible);
	Body->BoneName = TEXT("NotABone");
	Incompatible->SkeletalBodySetups.Add(Body);
	// The legacy compatibility check logs the bone it misses
	AddExpectedErrorPlain(TEXT("IsPhysicsAssetCompatible failed: bone NotABone"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PhysicsAsset] Physics asset"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetMeshProperties(Mesh, { { TEXT("PhysicsAsset"), Incompatible->GetPathName() } });
	TestEqual(TEXT("An incompatible physics asset is not assigned"), Mesh->GetPhysicsAsset(), PhysicsAsset);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Invalid asset path 'NotAPath'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(Mesh, TEXT("NotAPath"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] An asset already exists"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(Mesh, TestFolder / TEXT("PA_Mesh"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:SkeletalMesh] The mesh has no bones"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient), TestFolder / TEXT("PA_NoBones"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingPermissionsTest, "Editor.SkeletalMeshEditor.Scripting.Permissions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingPermissionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	const FString Folder = TestFolder / TEXT("Permissions");
	FTestMeshOptions Options;
	Options.Package = CreatePackage(*(Folder / TEXT("SK_Permissions")));
	USkeletalMesh* Asset = NewTestMesh(Options);
	IAssetTools& AssetTools = IAssetTools::Get();
	ON_SCOPE_EXIT
	{
		AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
		AssetTools.UnregisterIsObjectPathAllowedDelegate(PermissionOwner);
		DeleteAsset(Asset);
	};
	TestEqual(TEXT("An accessible mesh is read"), Subsystem->GetMeshInfo(Asset).NumBones, 3);

	// A read-only folder can be read, not edited or created in
	AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(Folder));
	TestEqual(TEXT("A read-only mesh is read"), Subsystem->GetMeshInfo(Asset).NumBones, 3);
	AddExpectedErrorPlain(TEXT("[ReadOnly:SkeletalMesh]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetMeshProperties(Asset, { { TEXT("PositiveBoundsExtension"), TEXT("(X=1.000000,Y=1.000000,Z=1.000000)") } });
	TestEqual(TEXT("A read-only mesh is not edited"), Asset->GetPositiveBoundsExtension(), FVector::ZeroVector);
	AddExpectedErrorPlain(TEXT("[ReadOnly:AssetPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(NewTestMesh(), Folder / TEXT("PA_ReadOnly"));
	AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);

	// A hidden folder, or a path the editor does not allow, is reported as not found
	AssetTools.GetFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(Folder));
	AddExpectedErrorPlain(TEXT("[NotFound:SkeletalMesh]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetMeshInfo(Asset);
	AddExpectedErrorPlain(TEXT("[NotFound:AssetPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(NewTestMesh(), Folder / TEXT("PA_Hidden"));
	AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);

	AssetTools.RegisterIsObjectPathAllowedDelegate(PermissionOwner, FIsObjectPathAllowed::CreateLambda([Folder](const FString& ObjectPath, FText* OutErrorMessage)
	{
		return !ObjectPath.StartsWith(Folder);
	}));
	AddExpectedErrorPlain(TEXT("[NotFound:SkeletalMesh]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetMeshInfo(Asset);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Asset path"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(NewTestMesh(), Folder / TEXT("PA_NotAllowed"));
	AssetTools.UnregisterIsObjectPathAllowedDelegate(PermissionOwner);

	// Without a filter, as in UE projects, every reference is allowed
	USkeletalMesh* Mesh = NewTestMesh();
	Subsystem->AddMaterialSlot(Mesh, TEXT("Allowed"), DefaultMaterialPath);
	TestEqual(TEXT("A material is referenced without a filter"), Subsystem->GetMeshInfo(Mesh).MaterialSlotNames.Num(), 3);

	const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = GEditor->OnMakeAssetReferenceFilter();
	GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
	{
		return MakeShared<FRefuseAllReferencesFilter>();
	});
	ON_SCOPE_EXIT
	{
		GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
	};
	AddExpectedErrorPlain(TEXT("[InvalidArgument:MaterialPath] Cannot reference"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddMaterialSlot(Mesh, TEXT("Refused"), DefaultMaterialPath);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:MaterialInterface] Cannot reference"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetMaterialSlotProperties(Mesh, TEXT("Body"), { { TEXT("MaterialInterface"), DefaultMaterialPath } });
	TestEqual(TEXT("Refused references are not set"), Subsystem->GetMeshInfo(Mesh).MaterialSlotNames.Num(), 3);
	TestNull(TEXT("A refused material is not set"), Mesh->GetMaterials()[0].MaterialInterface.Get());

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath] Cannot reference"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->CreatePhysicsAssetAtPath(Mesh, TestFolder / TEXT("PA_Refused"));
	TestNull(TEXT("A refused physics asset is not assigned"), Mesh->GetPhysicsAsset());
	TestNull(TEXT("A refused physics asset is not created"), FindObject<UPhysicsAsset>(nullptr, *(TestFolder / TEXT("PA_Refused.PA_Refused"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingBonesTest, "Editor.SkeletalMeshEditor.Scripting.Bones", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewTestMesh();

	const TArray<FSkeletalMeshEditorBoneInfo> Bones = Subsystem->ListBones(Mesh);
	if (!TestEqual(TEXT("ListBones lists the bones"), Bones.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("The root has no parent"), Bones[0].ParentName, FString());
	TestEqual(TEXT("Head is a child of Spine"), Bones[2].ParentName, FString(TEXT("Spine")));
	TestEqual(TEXT("Head is 100 above the origin"), Bones[2].ComponentTransform.GetLocation(), FVector(0.0, 0.0, 100.0));
	TestEqual(TEXT("GetReferencePoseBoneTransform reads the transform relative to the parent"), Subsystem->GetReferencePoseBoneTransform(Mesh, TEXT("Head")).GetLocation(), FVector(0.0, 0.0, 50.0));
	constexpr bool bComponentSpace = true;
	TestEqual(TEXT("GetReferencePoseBoneTransform reads the transform relative to the root"), Subsystem->GetReferencePoseBoneTransform(Mesh, TEXT("Head"), bComponentSpace).GetLocation(), FVector(0.0, 0.0, 100.0));
	AddExpectedErrorPlain(TEXT("[NotFound:BoneName] No bone 'NotABone'. Bones: Root, Spine, Head"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetReferencePoseBoneTransform(Mesh, TEXT("NotABone"));

	// The reference pose of the mesh, not the one of its skeleton
	USkeletalMesh* MovedHeadMesh = NewTestMesh();
	FReferenceSkeletonModifier(MovedHeadMesh->GetRefSkeleton(), MovedHeadMesh->GetSkeleton()).UpdateRefPoseTransform(2, FTransform(FVector(0.0, 0.0, 60.0)));
	TestEqual(TEXT("ListBones reads the reference pose of the mesh"), Subsystem->ListBones(MovedHeadMesh).Last().ComponentTransform.GetLocation(), FVector(0.0, 0.0, 110.0));
	TestEqual(TEXT("GetReferencePoseBoneTransform reads the reference pose of the mesh"), Subsystem->GetReferencePoseBoneTransform(MovedHeadMesh, TEXT("Head"), bComponentSpace).GetLocation(), FVector(0.0, 0.0, 110.0));
	TestEqual(TEXT("The skeleton keeps its reference pose"), MovedHeadMesh->GetSkeleton()->GetReferenceSkeleton().GetRefBonePose()[2].GetLocation(), FVector(0.0, 0.0, 50.0));

	TestFalse(TEXT("ListOpenMeshes leaves out a mesh no editor shows"), Subsystem->ListOpenMeshes().Contains(Mesh));
	AddExpectedErrorPlain(TEXT("[NotFound:SkeletalMesh] "), EAutomationExpectedErrorFlags::Contains, 3);
	Subsystem->GetSelectedBones(Mesh);
	Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Spine"));
	Subsystem->SetSelectedBones(Mesh, { TEXT("Spine") });
	AddExpectedErrorPlain(TEXT("[NotFound:BoneNames] No bone 'NotABone'. Bones"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetSelectedBones(Mesh, { TEXT("NotABone") });

	UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!TestTrue(TEXT("The mesh opens in the Skeletal Mesh Editor"), AssetEditors->OpenEditorForAsset(Mesh)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		AssetEditors->CloseAllEditorsForAsset(Mesh);
	};
	TestTrue(TEXT("ListOpenMeshes lists the mesh open in the editor"), Subsystem->ListOpenMeshes().Contains(Mesh));
	Subsystem->SetSelectedBones(Mesh, { TEXT("Spine"), TEXT("Head") });
	TArray<FString> Selected = Subsystem->GetSelectedBones(Mesh);
	Selected.Sort();
	TestEqual(TEXT("SetSelectedBones selects the bones in the editor"), Selected, TArray<FString>({ TEXT("Head"), TEXT("Spine") }));
	Subsystem->SetSelectedBones(Mesh, {});
	TestTrue(TEXT("An empty selection deselects all"), Subsystem->GetSelectedBones(Mesh).IsEmpty());

	// Preview pose
	TestEqual(TEXT("The preview pose starts as the reference pose"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Spine")).GetLocation(), FVector(0.0, 0.0, 50.0));
	Subsystem->SetPreviewBoneTransform(Mesh, TEXT("Spine"), FTransform(FVector(0.0, 10.0, 50.0)));
	TestTrue(TEXT("SetPreviewBoneTransform moves the bone"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Spine")).GetLocation().Equals(FVector(0.0, 10.0, 50.0), 0.01));
	TestTrue(TEXT("The children of the bone follow"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Head"), true).GetLocation().Equals(FVector(0.0, 10.0, 100.0), 0.01));
	TestTrue(TEXT("The reference pose does not change"), Mesh->GetRefSkeleton().GetRefBonePose()[1].GetLocation().Equals(FVector(0.0, 0.0, 50.0)));
	Subsystem->SetPreviewBoneTransform(Mesh, TEXT("Head"), FTransform(FVector(5.0, 0.0, 100.0)), true);
	TestTrue(TEXT("SetPreviewBoneTransform moves a bone in world space"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Head"), true).GetLocation().Equals(FVector(5.0, 0.0, 100.0), 0.01));
	GEditor->UndoTransaction();
	TestTrue(TEXT("SetPreviewBoneTransform is one undo step"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Head"), true).GetLocation().Equals(FVector(0.0, 10.0, 100.0), 0.01));
	Subsystem->ResetPreviewBoneTransforms(Mesh, { TEXT("Spine") });
	TestTrue(TEXT("ResetPreviewBoneTransforms resets the bone"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Spine")).GetLocation().Equals(FVector(0.0, 0.0, 50.0), 0.01));
	Subsystem->SetPreviewBoneTransform(Mesh, TEXT("Head"), FTransform(FRotator(0.0, 0.0, 30.0), FVector(0.0, 0.0, 50.0)));
	Subsystem->ResetPreviewBoneTransforms(Mesh, {});
	TestTrue(TEXT("ResetPreviewBoneTransforms resets all bones"), Subsystem->GetPreviewBoneTransform(Mesh, TEXT("Head")).GetRotation().Equals(FQuat::Identity, 0.001));
	AddExpectedErrorPlain(TEXT("[NotFound:BoneName] No bone 'NotABone' in the preview"), EAutomationExpectedErrorFlags::Contains, 2);
	Subsystem->GetPreviewBoneTransform(Mesh, TEXT("NotABone"));
	Subsystem->SetPreviewBoneTransform(Mesh, TEXT("NotABone"), FTransform::Identity);
	AddExpectedErrorPlain(TEXT("[NotFound:BoneNames] No bone 'NotABone' in the preview"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ResetPreviewBoneTransforms(Mesh, { TEXT("NotABone") });
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingSocketsTest, "Editor.SkeletalMeshEditor.Scripting.Sockets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingSocketsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewTestMesh();

	const FSkeletalMeshEditorSocketInfo Hand = Subsystem->AddSocket(Mesh, TEXT("Hand"), TEXT("Spine"), FTransform(FVector(1.0, 2.0, 3.0)));
	TestTrue(TEXT("AddSocket adds a socket to the mesh"), Hand.Name == TEXT("Hand") && Hand.BoneName == TEXT("Spine") && !Hand.bIsOnSkeleton);
	TestEqual(TEXT("AddSocket sets the transform"), Hand.RelativeLocation, FVector(1.0, 2.0, 3.0));
	const FSkeletalMeshEditorSocketInfo Hat = Subsystem->AddSocket(Mesh, TEXT("Hat"), TEXT("Head"), FTransform::Identity, true);
	TestTrue(TEXT("AddSocket adds a socket to the skeleton"), Hat.bIsOnSkeleton && Mesh->GetSkeleton()->FindSocket(TEXT("Hat")) != nullptr);
	TestEqual(TEXT("ListSockets lists the mesh and skeleton sockets"), Subsystem->ListSockets(Mesh).Num(), 2);

	TestTrue(TEXT("GetSocketProperties lists the transform"), Subsystem->GetSocketProperties(Mesh, TEXT("Hand")).Contains(TEXT("RelativeScale")));
	const FSkeletalMeshEditorSocketInfo Scaled = Subsystem->SetSocketProperties(Mesh, TEXT("Hand"), { { TEXT("RelativeScale"), TEXT("(X=2.000000,Y=2.000000,Z=2.000000)") } });
	TestEqual(TEXT("SetSocketProperties sets the property"), Scaled.RelativeScale, FVector(2.0));
	GEditor->UndoTransaction();
	TestEqual(TEXT("SetSocketProperties is one undo step"), Mesh->FindSocket(TEXT("Hand"))->RelativeScale, FVector(1.0));

	const FSkeletalMeshEditorSocketInfo Moved = Subsystem->SetSocketBone(Mesh, TEXT("Hand"), TEXT("Head"));
	TestTrue(TEXT("SetSocketBone keeps the transform relative to the bone"), Moved.BoneName == TEXT("Head") && Moved.RelativeLocation == FVector(1.0, 2.0, 3.0));
	TestEqual(TEXT("SetSocketName renames the socket"), Subsystem->SetSocketName(Mesh, TEXT("Hand"), TEXT("Grip")).Name, FString(TEXT("Grip")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:SocketName] '' is not a valid name"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddSocket(Mesh, TEXT(""), TEXT("Spine"), FTransform::Identity);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:SocketName] A socket named 'Hat'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddSocket(Mesh, TEXT("Hat"), TEXT("Spine"), FTransform::Identity);
	AddExpectedErrorPlain(TEXT("[NotFound:BoneName] No bone 'NotABone'"), EAutomationExpectedErrorFlags::Contains, 2);
	Subsystem->AddSocket(Mesh, TEXT("Other"), TEXT("NotABone"), FTransform::Identity);
	Subsystem->SetSocketBone(Mesh, TEXT("Grip"), TEXT("NotABone"));
	AddExpectedErrorPlain(TEXT("[NotFound:SocketName] No socket 'Hand'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetSocketProperties(Mesh, TEXT("Hand"));
	AddExpectedErrorPlain(TEXT("[NotFound:SocketName] No editable property 'SocketName'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetSocketProperties(Mesh, TEXT("Grip"), { { TEXT("SocketName"), TEXT("Renamed") } });
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName] A socket named 'Hat'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetSocketName(Mesh, TEXT("Grip"), TEXT("Hat"));
	AddExpectedErrorPlain(TEXT("[NotFound:SocketNames] No socket 'NotASocket'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveSockets(Mesh, { TEXT("Grip"), TEXT("NotASocket") });
	TestEqual(TEXT("RemoveSockets removes nothing when a name is wrong"), Subsystem->ListSockets(Mesh).Num(), 2);

	TestEqual(TEXT("SetSocketProperties edits a skeleton socket"), Subsystem->SetSocketProperties(Mesh, TEXT("Hat"), { { TEXT("RelativeScale"), TEXT("(X=3.000000,Y=3.000000,Z=3.000000)") } }).RelativeScale, FVector(3.0));
	Subsystem->RemoveSockets(Mesh, { TEXT("Grip"), TEXT("Hat") });
	TestTrue(TEXT("RemoveSockets removes mesh and skeleton sockets"), Subsystem->ListSockets(Mesh).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingLODsTest, "Editor.SkeletalMeshEditor.Scripting.LODs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingLODsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewTestMesh();

	const TArray<FSkeletalMeshEditorLODInfo> LODs = Subsystem->ListLODs(Mesh);
	if (!TestEqual(TEXT("ListLODs lists the LOD"), LODs.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("The LOD has the two sections and their triangles"), LODs[0].NumSections == 2 && LODs[0].NumTriangles == 4 && !LODs[0].bIsGenerated);
	TestTrue(TEXT("GetLODProperties lists the reduction settings"), Subsystem->GetLODProperties(Mesh, 0).Contains(TEXT("ReductionSettings")));
	Subsystem->SetLODProperties(Mesh, 0, { { TEXT("LODHysteresis"), TEXT("0.250000") } });
	TestEqual(TEXT("SetLODProperties sets the property"), Mesh->GetLODInfo(0)->LODHysteresis, 0.25f);

	AddExpectedErrorPlain(TEXT("[NotFound:LODIndex] No LOD 3"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GetLODProperties(Mesh, 3);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:LODIndex] The first LOD cannot be removed"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveLOD(Mesh, 0);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:LODCount]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->GenerateLODs(Mesh, 0);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:LODIndex] Import LODs 1 to 1"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ImportLODFromFile(Mesh, 5, TEXT("Unused.fbx"));
	AddExpectedErrorPlain(TEXT("[NotFound:FilePath] No file at"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ImportLODFromFile(Mesh, 1, FPaths::AutomationTransientDir() / TEXT("NotAFile.fbx"));

	if (!IsMeshReductionAvailable())
	{
		AddExpectedErrorPlain(TEXT("[OperationFailed:LODCount] No skeletal mesh reduction"), EAutomationExpectedErrorFlags::Contains, 1);
		TestNull(TEXT("GenerateLODs needs a mesh reduction"), Subsystem->GenerateLODs(Mesh, 2));
		return true;
	}
	TStrongObjectPtr<USkeletalMeshEditorAsyncResult> Result(Subsystem->GenerateLODs(Mesh, 2));
	if (!TestNotNull(TEXT("GenerateLODs returns a result"), Result.Get()))
	{
		return false;
	}
	if (!Result->bIsComplete)
	{
		AddExpectedErrorPlain(TEXT("[OperationFailed:SkeletalMesh] An asynchronous edit"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->SetLODProperties(Mesh, 0, { { TEXT("LODHysteresis"), TEXT("0.5") } });
	}
	TStrongObjectPtr<USkeletalMesh> StrongMesh(Mesh);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Result, StrongMesh, Subsystem]()
	{
		if (!Result->bIsComplete)
		{
			return false;
		}
		TestTrue(TEXT("GenerateLODs completes without an error"), Result->Error.IsEmpty());
		TestEqual(TEXT("GenerateLODs adds a LOD"), Result->Value.NumLODs, 2);
		TestTrue(TEXT("The new LOD is generated"), Subsystem->ListLODs(StrongMesh.Get()).Last().bIsGenerated);
		Subsystem->RemoveLOD(StrongMesh.Get(), 1);
		TestEqual(TEXT("RemoveLOD removes the LOD"), Subsystem->GetMeshInfo(StrongMesh.Get()).NumLODs, 1);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingImportLODTest, "Editor.SkeletalMeshEditor.Scripting.ImportLOD", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingImportLODTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMesh> Mesh(NewTestMesh());
	const FString File = ExportToFbx(NewTestMesh(), TEXT("SkeletalMeshEditorScripting_LOD.fbx"));
	if (!TestFalse(TEXT("The LOD is exported"), File.IsEmpty()))
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMeshEditorAsyncResult> Result(Subsystem->ImportLODFromFile(Mesh.Get(), 1, File));
	if (!TestNotNull(TEXT("ImportLODFromFile returns a result"), Result.Get()))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Result, Mesh]()
	{
		if (!Result->bIsComplete)
		{
			return false;
		}
		TestTrue(TEXT("ImportLODFromFile completes without an error"), Result->Error.IsEmpty());
		TestEqual(TEXT("ImportLODFromFile adds the LOD"), Result->Value.NumLODs, 2);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingSectionsTest, "Editor.SkeletalMeshEditor.Scripting.Sections", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingSectionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewTestMesh();

	const TArray<FSkeletalMeshEditorSectionInfo> Sections = Subsystem->ListSections(Mesh, 0);
	if (!TestEqual(TEXT("ListSections lists the sections"), Sections.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("The sections use their material slots"), Sections[0].MaterialSlotName == TEXT("Body") && Sections[1].MaterialSlotName == TEXT("Head"));
	TestTrue(TEXT("A section has its geometry"), Sections[0].NumTriangles == 2 && Sections[0].NumVertices > 0);

	FSkeletalMeshEditorSectionSettings Settings = Sections[0].Settings;
	Settings.bCastShadow = false;
	Settings.bRecomputeTangent = true;
	Settings.RecomputeTangentsVertexMaskChannel = TEXT("Green");
	const FSkeletalMeshEditorSectionInfo Set = Subsystem->SetSectionSettings(Mesh, 0, Sections[0].Index, Settings);
	TestTrue(TEXT("SetSectionSettings sets the settings"), !Set.Settings.bCastShadow && Set.Settings.bRecomputeTangent && Set.Settings.RecomputeTangentsVertexMaskChannel == TEXT("Green"));
	TestTrue(TEXT("The settings survive a build"), !Subsystem->ListSections(Mesh, 0)[0].Settings.bCastShadow);
	TestEqual(TEXT("SetSectionMaterialSlot sets the slot"), Subsystem->SetSectionMaterialSlot(Mesh, 0, Sections[0].Index, TEXT("Head")).MaterialSlotName, FString(TEXT("Head")));

	AddExpectedErrorPlain(TEXT("[NotFound:SectionIndex] No section 7"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetSectionSettings(Mesh, 0, 7, Settings);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Settings] 'Purple' is not a vertex color channel"), EAutomationExpectedErrorFlags::Contains, 1);
	Settings.RecomputeTangentsVertexMaskChannel = TEXT("Purple");
	Subsystem->SetSectionSettings(Mesh, 0, Sections[0].Index, Settings);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Settings] GenerateUpToLODIndex"), EAutomationExpectedErrorFlags::Contains, 1);
	Settings.RecomputeTangentsVertexMaskChannel = TEXT("None");
	Settings.GenerateUpToLODIndex = -2;
	Subsystem->SetSectionSettings(Mesh, 0, Sections[0].Index, Settings);
	AddExpectedErrorPlain(TEXT("[NotFound:MaterialSlotName] No material slot 'NotASlot'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetSectionMaterialSlot(Mesh, 0, Sections[0].Index, TEXT("NotASlot"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingMaterialSlotsTest, "Editor.SkeletalMeshEditor.Scripting.MaterialSlots", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingMaterialSlotsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	USkeletalMesh* Mesh = NewTestMesh();

	TestEqual(TEXT("ListMaterialSlots lists the slots"), Subsystem->ListMaterialSlots(Mesh).Num(), 2);
	const FSkeletalMeshEditorMaterialSlotInfo Extra = Subsystem->AddMaterialSlot(Mesh, TEXT("Extra"), DefaultMaterialPath);
	TestTrue(TEXT("AddMaterialSlot adds the slot with its material"), Extra.Name == TEXT("Extra") && Extra.Material.Contains(TEXT("DefaultMaterial")));
	TestTrue(TEXT("GetMaterialSlotProperties lists the overlay material"), Subsystem->GetMaterialSlotProperties(Mesh, TEXT("Extra")).Contains(TEXT("OverlayMaterialInterface")));
	const FSkeletalMeshEditorMaterialSlotInfo Spare = Subsystem->SetMaterialSlotProperties(Mesh, TEXT("Extra"),
		{ { TEXT("MaterialSlotName"), TEXT("Spare") }, { TEXT("OverlayMaterialInterface"), DefaultMaterialPath } });
	TestTrue(TEXT("SetMaterialSlotProperties renames the slot and sets its overlay"), Spare.Name == TEXT("Spare") && Spare.OverlayMaterial.Contains(TEXT("DefaultMaterial")));

	Subsystem->RemoveMaterialSlot(Mesh, TEXT("Body"));
	TestEqual(TEXT("RemoveMaterialSlot removes the slot"), Subsystem->GetMeshInfo(Mesh).MaterialSlotNames, TArray<FString>({ TEXT("Head"), TEXT("Spare") }));
	TestEqual(TEXT("A section keeps its slot after the slots before it move down"), Subsystem->ListSections(Mesh, 0).Last().MaterialSlotName, FString(TEXT("Head")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:SlotName] A material slot named 'Head'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddMaterialSlot(Mesh, TEXT("Head"), FString());
	AddExpectedErrorPlain(TEXT("[NotFound:MaterialPath]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddMaterialSlot(Mesh, TEXT("Missing"), TEXT("/Engine/NotAFolder/NotAMaterial"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:MaterialSlotName] A material slot named 'Head'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetMaterialSlotProperties(Mesh, TEXT("Spare"), { { TEXT("MaterialSlotName"), TEXT("Head") } });
	AddExpectedErrorPlain(TEXT("[NotFound:SlotName] No material slot 'Body'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveMaterialSlot(Mesh, TEXT("Body"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingMorphTargetsTest, "Editor.SkeletalMeshEditor.Scripting.MorphTargets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingMorphTargetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMesh> Mesh(NewTestMesh());

	AddExpectedErrorPlain(TEXT("[NotFound:MorphTargetName] No morph target 'NotAMorphTarget'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RenameMorphTarget(Mesh.Get(), TEXT("NotAMorphTarget"), TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[NotFound:MorphTargetNames] No morph target 'NotAMorphTarget'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveMorphTargets(Mesh.Get(), { TEXT("NotAMorphTarget") });
	AddExpectedErrorPlain(TEXT("[InvalidArgument:MorphTargetName]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ImportMorphTargetFromFile(Mesh.Get(), 0, TEXT("Unused.fbx"), TEXT(""));

	FTestMeshOptions Raised;
	Raised.HeadOffset = FVector3f(0.0f, 0.0f, 5.0f);
	const FString File = ExportToFbx(NewTestMesh(Raised), TEXT("SkeletalMeshEditorScripting_Morph.fbx"));
	if (!TestFalse(TEXT("The shape is exported"), File.IsEmpty()))
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMeshEditorAsyncResult> Result(Subsystem->ImportMorphTargetFromFile(Mesh.Get(), 0, File, TEXT("Raise")));
	if (!TestNotNull(TEXT("ImportMorphTargetFromFile returns a result"), Result.Get()))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Result, Mesh, Subsystem]()
	{
		if (!Result->bIsComplete)
		{
			return false;
		}
		TestTrue(TEXT("ImportMorphTargetFromFile completes without an error"), Result->Error.IsEmpty());
		const TArray<FSkeletalMeshEditorMorphTargetInfo> MorphTargets = Subsystem->ListMorphTargets(Mesh.Get());
		TestTrue(TEXT("The morph target is imported for the LOD"), MorphTargets.Num() == 1 && MorphTargets[0].Name == TEXT("Raise") && MorphTargets[0].LODIndices.Contains(0));
		Subsystem->RenameMorphTarget(Mesh.Get(), TEXT("Raise"), TEXT("Lift"));
		TestEqual(TEXT("RenameMorphTarget renames it"), Subsystem->GetMeshInfo(Mesh.Get()).MorphTargetNames, TArray<FString>({ TEXT("Lift") }));
		Subsystem->RemoveMorphTargets(Mesh.Get(), { TEXT("Lift") });
		TestTrue(TEXT("RemoveMorphTargets removes it"), Subsystem->ListMorphTargets(Mesh.Get()).IsEmpty());
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingSkinWeightProfilesTest, "Editor.SkeletalMeshEditor.Scripting.SkinWeightProfiles", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingSkinWeightProfilesTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMesh> Mesh(NewTestMesh());

	AddExpectedErrorPlain(TEXT("[NotFound:ProfileName] No skin weight profile 'NotAProfile'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->RemoveSkinWeightProfile(Mesh.Get(), TEXT("NotAProfile"));
	AddExpectedErrorPlain(TEXT("[NotFound:FilePath] No file at"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ImportSkinWeightProfileFromFile(Mesh.Get(), 0, FPaths::AutomationTransientDir() / TEXT("NotAFile.fbx"), TEXT("Alt"));

	FTestMeshOptions Rebound;
	Rebound.bHeadOnSpine = true;
	const FString File = ExportToFbx(NewTestMesh(Rebound), TEXT("SkeletalMeshEditorScripting_Weights.fbx"));
	if (!TestFalse(TEXT("The other weights are exported"), File.IsEmpty()))
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMeshEditorAsyncResult> Result(Subsystem->ImportSkinWeightProfileFromFile(Mesh.Get(), 0, File, TEXT("Alt")));
	if (!TestNotNull(TEXT("ImportSkinWeightProfileFromFile returns a result"), Result.Get()))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Result, Mesh, Subsystem]()
	{
		if (!Result->bIsComplete)
		{
			return false;
		}
		TestTrue(TEXT("ImportSkinWeightProfileFromFile completes without an error"), Result->Error.IsEmpty());
		const TArray<FSkeletalMeshEditorSkinWeightProfileInfo> Profiles = Subsystem->ListSkinWeightProfiles(Mesh.Get());
		TestTrue(TEXT("The profile is imported for the LOD"), Profiles.Num() == 1 && Profiles[0].Name == TEXT("Alt") && Profiles[0].LODIndices.Contains(0));
		AddExpectedErrorPlain(TEXT("[NotFound:LODIndex] No LOD 3"), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->RemoveSkinWeightProfile(Mesh.Get(), TEXT("Alt"), 3);
		Subsystem->RemoveSkinWeightProfile(Mesh.Get(), TEXT("Alt"));
		TestTrue(TEXT("RemoveSkinWeightProfile removes it"), Subsystem->ListSkinWeightProfiles(Mesh.Get()).IsEmpty());
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorScriptingToolsetTest, "Editor.SkeletalMeshEditor.Scripting.Toolset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorScriptingToolsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshEditorScripting::Tests;
	USkeletalMeshEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// The toolset registry asks the class default object, which must hand tool calls to the live subsystem
	const IToolsetProvider* Provider = GetDefault<USkeletalMeshEditorSubsystem>();
	TestTrue(TEXT("Tools dispatch on an instance"), Provider->UsesInstanceDispatch());
	TestEqual(TEXT("Tools dispatch on the live subsystem"), Provider->ResolveToolDispatchTarget(), static_cast<UObject*>(Subsystem));

	int32 NumPythonCallable = 0;
	for (TFieldIterator<UFunction> It(USkeletalMeshEditorSubsystem::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		const UFunction* Function = *It;
		if (Function->HasMetaData(TEXT("PythonCallable")))
		{
			++NumPythonCallable;
			TestTrue(FString::Printf(TEXT("%s is an MCP tool with an access mode"), *Function->GetName()),
				Function->HasMetaData(TEXT("AICallable")) && Function->HasMetaData(TEXT("AIAccessMode")));
		}
	}
	TestTrue(TEXT("The subsystem has PythonCallable functions"), NumPythonCallable > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
