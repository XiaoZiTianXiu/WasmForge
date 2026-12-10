// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetScriptingUtils.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "IAssetTools.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "SkeletalMeshConversionSubsystem.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshCompiler.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace UE::SkeletalMeshConversion::Tests
{
	static const FName PermissionOwner(TEXT("SkeletalMeshConversionTests"));
	static const FString TestFolder(TEXT("/Game/SkeletalMeshConversionTests"));

	USkeletalMeshConversionSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<USkeletalMeshConversionSubsystem>() : nullptr;
	}

	/** A static mesh asset made of a vertical quad from Z = 20 to Z = 120, with one material slot. */
	UStaticMesh* NewTestStaticMesh(const FString& PackageName)
	{
		UPackage* Package = CreatePackage(*PackageName);
		UStaticMesh* StaticMesh = NewObject<UStaticMesh>(Package, FName(*FPackageName::GetShortName(PackageName)), RF_Public | RF_Standalone | RF_Transactional);
		const FName SlotName(TEXT("Body"));
		StaticMesh->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface), SlotName, SlotName));
		StaticMesh->AddSourceModel();

		constexpr int32 LODIndex = 0;
		FMeshDescription* MeshDescription = StaticMesh->CreateMeshDescription(LODIndex);
		FStaticMeshAttributes Attributes(*MeshDescription);
		Attributes.Register();
		const FPolygonGroupID PolygonGroupID = MeshDescription->CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[PolygonGroupID] = SlotName;
		const FVector3f Corners[] = { { -50.0f, 0.0f, 20.0f }, { 50.0f, 0.0f, 20.0f }, { 50.0f, 0.0f, 120.0f }, { -50.0f, 0.0f, 120.0f } };
		TArray<FVertexInstanceID> VertexInstanceIDs;
		for (const FVector3f& Corner : Corners)
		{
			const FVertexID VertexID = MeshDescription->CreateVertex();
			Attributes.GetVertexPositions()[VertexID] = Corner;
			VertexInstanceIDs.Add(MeshDescription->CreateVertexInstance(VertexID));
		}
		MeshDescription->CreateTriangle(PolygonGroupID, { VertexInstanceIDs[0], VertexInstanceIDs[1], VertexInstanceIDs[2] });
		MeshDescription->CreateTriangle(PolygonGroupID, { VertexInstanceIDs[0], VertexInstanceIDs[2], VertexInstanceIDs[3] });
		StaticMesh->CommitMeshDescription(LODIndex);

		constexpr bool bSilent = true;
		StaticMesh->Build(bSilent);
		FStaticMeshCompilingManager::Get().FinishCompilation({ StaticMesh });
		FAssetRegistryModule::AssetCreated(StaticMesh);
		return StaticMesh;
	}

	/** The path the subsystem returns for an internal object path: the content browser's. */
	FString ToVirtualPath(const FString& InternalPath)
	{
		return AssetScriptingUtils::ConvertToVirtualPath(InternalPath);
	}

	/** The loaded object at a path the subsystem returned. */
	template<typename ObjectType>
	ObjectType* FindReturnedObject(const FString& ReturnedPath)
	{
		FString InternalPath;
		return !ReturnedPath.IsEmpty() && AssetScriptingUtils::TryConvertToInternalPath(ReturnedPath, InternalPath) ? FindObject<ObjectType>(nullptr, *InternalPath) : nullptr;
	}

	void DeleteAssets(const TArray<FString>& ObjectPaths)
	{
		UEditorAssetSubsystem* EditorAssets = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
		for (const FString& ObjectPath : ObjectPaths)
		{
			UObject* Asset = FindReturnedObject<UObject>(ObjectPath);
			if (Asset && EditorAssets)
			{
				EditorAssets->DeleteLoadedAsset(Asset);
			}
		}
	}

	/** Refuses references to skeletal meshes. */
	class FRefuseSkeletalMeshReferencesFilter : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason) const override
		{
			if (AssetData.AssetClassPath != USkeletalMesh::StaticClass()->GetClassPathName())
			{
				return true;
			}
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = INVTEXT("Refused by the test filter.");
			}
			return false;
		}
	};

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshConversionTest, "Editor.SkeletalMeshModelingTools.Conversion.Convert", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshConversionTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshConversion::Tests;
	USkeletalMeshConversionSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UStaticMesh* StaticMesh = NewTestStaticMesh(TestFolder / TEXT("SM_Crate"));
	TArray<FString> CreatedAssets({ ToVirtualPath(StaticMesh->GetPathName()) });
	ON_SCOPE_EXIT
	{
		DeleteAssets(CreatedAssets);
	};

	const FSkeletalMeshConversionResult NewSkeleton = Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, FSkeletalMeshConversionOptions());
	CreatedAssets.Append({ NewSkeleton.SkeletalMesh, NewSkeleton.Skeleton });
	TestEqual(TEXT("The skeletal mesh is named after the static mesh"), NewSkeleton.SkeletalMesh, ToVirtualPath(TestFolder / TEXT("SKM_Crate.SKM_Crate")));
	TestEqual(TEXT("The skeleton is named after the static mesh"), NewSkeleton.Skeleton, ToVirtualPath(TestFolder / TEXT("SK_Crate.SK_Crate")));
	const USkeletalMesh* SkeletalMesh = FindReturnedObject<USkeletalMesh>(NewSkeleton.SkeletalMesh);
	if (!TestNotNull(TEXT("The skeletal mesh is created"), SkeletalMesh))
	{
		return false;
	}
	const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
	TestEqual(TEXT("A new skeleton has a single bone"), RefSkeleton.GetRawBoneNum(), 1);
	TestEqual(TEXT("The root bone is at the bottom center of the static mesh"), RefSkeleton.GetRefBonePose()[0].GetTranslation(), FVector(0.0, 0.0, 20.0));
	TestEqual(TEXT("The skeletal mesh uses the new skeleton"), ToVirtualPath(SkeletalMesh->GetSkeleton()->GetPathName()), NewSkeleton.Skeleton);
	TestEqual(TEXT("The material slots are converted"), SkeletalMesh->GetMaterials().Num(), 1);

	FSkeletalMeshConversionOptions Options;
	Options.SkeletonImportOption = EReferenceSkeletonImportOption::UseExistingSkeleton;
	Options.Skeleton = NewSkeleton.Skeleton;
	Options.BindingBoneName = RefSkeleton.GetBoneName(0).ToString();
	Options.SkeletalMeshSuffixToAdd = TEXT("_OnSkeleton");
	const FSkeletalMeshConversionResult OnSkeleton = Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Options);
	CreatedAssets.Add(OnSkeleton.SkeletalMesh);
	TestEqual(TEXT("UseExistingSkeleton names the skeletal mesh"), OnSkeleton.SkeletalMesh, ToVirtualPath(TestFolder / TEXT("SKM_Crate_OnSkeleton.SKM_Crate_OnSkeleton")));
	TestEqual(TEXT("UseExistingSkeleton uses the skeleton"), OnSkeleton.Skeleton, NewSkeleton.Skeleton);

	Options.SkeletonImportOption = EReferenceSkeletonImportOption::UseExistingSkeletalMesh;
	Options.SkeletalMesh = NewSkeleton.SkeletalMesh;
	Options.Skeleton.Reset();
	Options.SkeletalMeshSuffixToAdd = TEXT("_OnMesh");
	Options.DestinationPath = TestFolder / TEXT("Converted/");
	const FSkeletalMeshConversionResult OnMesh = Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Options);
	CreatedAssets.Add(OnMesh.SkeletalMesh);
	TestEqual(TEXT("UseExistingSkeletalMesh creates the skeletal mesh in the destination folder"), OnMesh.SkeletalMesh, ToVirtualPath(TestFolder / TEXT("Converted/SKM_Crate_OnMesh.SKM_Crate_OnMesh")));
	TestEqual(TEXT("UseExistingSkeletalMesh uses the skeleton of the mesh"), OnMesh.Skeleton, NewSkeleton.Skeleton);

	const FSkeletalMeshConversionResult Again = Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, FSkeletalMeshConversionOptions());
	CreatedAssets.Append({ Again.SkeletalMesh, Again.Skeleton });
	TestTrue(TEXT("A taken name gets a number"), !Again.SkeletalMesh.IsEmpty() && Again.SkeletalMesh != NewSkeleton.SkeletalMesh);
	TestTrue(TEXT("A taken skeleton name gets a number"), !Again.Skeleton.IsEmpty() && Again.Skeleton != NewSkeleton.Skeleton);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:StaticMesh] StaticMesh is null"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(nullptr, FSkeletalMeshConversionOptions());
	AddExpectedErrorPlain(TEXT("is not an asset."), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient), FSkeletalMeshConversionOptions());
	const FString EmptyMeshPackageName = TestFolder / TEXT("SM_Empty");
	UStaticMesh* EmptyMesh = NewObject<UStaticMesh>(CreatePackage(*EmptyMeshPackageName), FName(*FPackageName::GetShortName(EmptyMeshPackageName)), RF_Public);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:StaticMesh] The static mesh has no source geometry"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(EmptyMesh, FSkeletalMeshConversionOptions());

	FSkeletalMeshConversionOptions Invalid;
	Invalid.DestinationPath = TEXT("NotAFolder");
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DestinationPath] Invalid folder 'NotAFolder'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Invalid);
	Invalid = FSkeletalMeshConversionOptions();
	Invalid.SkeletalMeshPrefixToAdd = TEXT("Not.Valid_");
	AddExpectedErrorPlain(TEXT("[InvalidArgument:SkeletalMeshPrefixToAdd]"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Invalid);
	Invalid = FSkeletalMeshConversionOptions();
	Invalid.SkeletalMeshPrefixToAdd = Invalid.SkeletonPrefixToAdd;
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Options] The skeleton and the skeletal mesh would both be named"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Invalid);
	Invalid = FSkeletalMeshConversionOptions();
	Invalid.SkeletonImportOption = EReferenceSkeletonImportOption::UseExistingSkeleton;
	Invalid.Skeleton = TestFolder / TEXT("NotASkeleton");
	AddExpectedErrorPlain(TEXT("[NotFound:Skeleton] No Skeleton at"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Invalid);
	Invalid.Skeleton = NewSkeleton.Skeleton;
	Invalid.BindingBoneName = TEXT("NotABone");
	AddExpectedErrorPlain(TEXT("[NotFound:BindingBoneName] No bone 'NotABone'. Bones: Root"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Invalid);
	Invalid = FSkeletalMeshConversionOptions();
	Invalid.SkeletonImportOption = EReferenceSkeletonImportOption::UseExistingSkeletalMesh;
	Invalid.SkeletalMesh = TestFolder / TEXT("NotAMesh");
	AddExpectedErrorPlain(TEXT("[NotFound:SkeletalMesh] No SkeletalMesh at"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Invalid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshConversionPermissionsTest, "Editor.SkeletalMeshModelingTools.Conversion.Permissions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshConversionPermissionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshConversion::Tests;
	USkeletalMeshConversionSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	const FString Folder = TestFolder / TEXT("Permissions");
	UStaticMesh* StaticMesh = NewTestStaticMesh(Folder / TEXT("SM_Permissions"));
	const FSkeletalMeshConversionResult Converted = Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, FSkeletalMeshConversionOptions());
	IAssetTools& AssetTools = IAssetTools::Get();
	const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = GEditor->OnMakeAssetReferenceFilter();
	ON_SCOPE_EXIT
	{
		AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
		AssetTools.UnregisterIsObjectPathAllowedDelegate(PermissionOwner);
		AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->UnregisterOwner(PermissionOwner);
		GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
		DeleteAssets({ ToVirtualPath(StaticMesh->GetPathName()), Converted.SkeletalMesh, Converted.Skeleton });
	};
	TestFalse(TEXT("An accessible static mesh is converted"), Converted.SkeletalMesh.IsEmpty());
	const FString ExpectedMeshPath = Folder / TEXT("SKM_Permissions_Refused.SKM_Permissions_Refused");
	FSkeletalMeshConversionOptions Refused;
	Refused.SkeletalMeshSuffixToAdd = TEXT("_Refused");
	Refused.SkeletonSuffixToAdd = TEXT("_Refused");

	// A read-only static mesh is converted, in a folder the user can write to
	AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(Folder));
	AddExpectedErrorPlain(TEXT("[ReadOnly:DestinationPath] Folder"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Refused);
	TestNull(TEXT("Nothing is created in a read-only folder"), FindObject<USkeletalMesh>(nullptr, *ExpectedMeshPath));
	FSkeletalMeshConversionOptions Writable = Refused;
	Writable.DestinationPath = TestFolder / TEXT("Writable");
	const FSkeletalMeshConversionResult FromReadOnly = Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Writable);
	DeleteAssets({ FromReadOnly.SkeletalMesh, FromReadOnly.Skeleton });
	TestFalse(TEXT("A read-only static mesh is converted"), FromReadOnly.SkeletalMesh.IsEmpty());
	AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);

	// A hidden static mesh, or a path the editor does not allow, is reported as not found
	AssetTools.GetFolderPermissionList()->AddDenyListItem(PermissionOwner, FStringView(Folder));
	AddExpectedErrorPlain(TEXT("[NotFound:StaticMesh]"), EAutomationExpectedErrorFlags::Contains, 2);
	TestTrue(TEXT("A hidden static mesh is not converted"), Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Writable).SkeletalMesh.IsEmpty());
	AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
	AssetTools.RegisterIsObjectPathAllowedDelegate(PermissionOwner, FIsObjectPathAllowed::CreateLambda([Folder](const FString& ObjectPath, FText* OutErrorMessage)
	{
		return !ObjectPath.StartsWith(Folder);
	}));
	TestTrue(TEXT("A static mesh at a path the editor does not allow is not converted"), Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Writable).SkeletalMesh.IsEmpty());
	AssetTools.UnregisterIsObjectPathAllowedDelegate(PermissionOwner);

	// Asset classes the project does not allow creating
	const TSharedRef<FPathPermissionList>& CreateAssetPermissionList = AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset);
	CreateAssetPermissionList->AddDenyListItem(PermissionOwner, USkeletalMesh::StaticClass()->GetClassPathName().ToString());
	AddExpectedErrorPlain(TEXT("Creating SkeletalMesh assets is not allowed"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Refused);
	CreateAssetPermissionList->UnregisterOwner(PermissionOwner);
	TestNull(TEXT("A class the project does not allow creating creates nothing"), FindObject<USkeletalMesh>(nullptr, *ExpectedMeshPath));

	// References the editor's asset pickers would refuse create nothing
	GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
	{
		return MakeShared<FRefuseAllReferencesFilter>();
	});
	// Each message starts with the path of the referencing asset
	const FString VirtualFolder = ToVirtualPath(Folder);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:StaticMesh] '") + VirtualFolder + TEXT("/SKM_Permissions_Refused"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Refused);
	Refused.SkeletonImportOption = EReferenceSkeletonImportOption::UseExistingSkeleton;
	Refused.Skeleton = Converted.Skeleton;
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Skeleton] '") + VirtualFolder + TEXT("/SKM_Permissions_Refused"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Refused);

	// A skeleton without a preview mesh gets the new mesh as its preview, so it must be allowed to reference it
	USkeleton* ConvertedSkeleton = FindReturnedObject<USkeleton>(Converted.Skeleton);
	if (TestNotNull(TEXT("Converted skeleton"), ConvertedSkeleton))
	{
		constexpr bool bMarkAsDirty = false;
		ConvertedSkeleton->SetPreviewMesh(nullptr, bMarkAsDirty);
		GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FRefuseSkeletalMeshReferencesFilter>();
		});
		AddExpectedErrorPlain(TEXT("[InvalidArgument:Skeleton] '") + VirtualFolder + TEXT("/SK_Permissions."), EAutomationExpectedErrorFlags::Contains, 1);
		Subsystem->ConvertStaticMeshToSkeletalMesh(StaticMesh, Refused);
	}
	TestNull(TEXT("A refused reference creates no skeletal mesh"), FindObject<USkeletalMesh>(nullptr, *ExpectedMeshPath));
	TestNull(TEXT("A refused reference creates no skeleton"), FindObject<USkeleton>(nullptr, *(Folder / TEXT("SK_Permissions_Refused.SK_Permissions_Refused"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshConversionToolsetTest, "Editor.SkeletalMeshModelingTools.Conversion.Toolset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshConversionToolsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkeletalMeshConversion::Tests;
	USkeletalMeshConversionSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// The toolset registry asks the class default object, which must hand tool calls to the live subsystem
	const IToolsetProvider* Provider = GetDefault<USkeletalMeshConversionSubsystem>();
	TestTrue(TEXT("Tools dispatch on an instance"), Provider->UsesInstanceDispatch());
	TestEqual(TEXT("Tools dispatch on the live subsystem"), Provider->ResolveToolDispatchTarget(), static_cast<UObject*>(Subsystem));

	int32 NumPythonCallable = 0;
	for (TFieldIterator<UFunction> It(USkeletalMeshConversionSubsystem::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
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
