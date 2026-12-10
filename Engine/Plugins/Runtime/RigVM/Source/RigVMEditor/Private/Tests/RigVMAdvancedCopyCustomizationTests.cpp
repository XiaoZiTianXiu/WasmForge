// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PackageTools.h"
#include "StructUtils/UserDefinedStruct.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetToolsSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "RigVMAdvancedCopyCustomization.h"
#include "RigVMTypeUtils.h"
#include "Engine/UserDefinedEnum.h"
#include "RigVMBlueprintLegacy.h"
#include "RigVMCore/RigVMVariableDescription.h"
#include "RigVMEditorAsset.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMRuntimeAsset.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "RigVMRegistryTestTypes.h"
#include "RigVMCore/RigVMTemplate.h"
#include "RigVMCore/RigVMRegistry.h"

namespace UE::RigVM::AdvancedCopy::Tests
{
	/** Build a synthetic FAssetRenameData with no actual asset behind it - enough to exercise the redirect map builder. */
	static FAssetRenameData MakeRename(const TCHAR* OldPath, const TCHAR* NewPath)
	{
		FAssetRenameData Data;
		Data.OldObjectPath = FSoftObjectPath(OldPath);
		Data.NewObjectPath = FSoftObjectPath(NewPath);
		return Data;
	}

	/**
	 * Reach the UDS path map on a runtime asset via the public interface (the override on the concrete
	 * class is protected). Returns a reference so callers can mutate.
	 */
	static TMap<FString, FSoftObjectPath>& GetStructMap(URigVMRuntimeAsset* RuntimeAsset)
	{
		IRigVMRuntimeAssetInterface* Iface = static_cast<IRigVMRuntimeAssetInterface*>(RuntimeAsset);
		return Iface->GetUserDefinedStructGuidToPathName();
	}

	static TMap<FString, FSoftObjectPath>& GetEnumMap(URigVMRuntimeAsset* RuntimeAsset)
	{
		IRigVMRuntimeAssetInterface* Iface = static_cast<IRigVMRuntimeAssetInterface*>(RuntimeAsset);
		return Iface->GetUserDefinedEnumToPathName();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_BatchWithoutHostTest,
	"RigVM.Editor.AdvancedCopy.BatchWithoutRigVMHostIsSkipped",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_BatchWithoutHostTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigVM::AdvancedCopy::Tests;

	// Engine content only, so the test needs no fixtures: a material, a mesh and a texture are copied, no RigVM host among them.
	TArray<FAssetRenameData> Input;
	Input.Add(MakeRename(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"), TEXT("/Game/Copies/DefaultMaterial.DefaultMaterial")));
	Input.Add(MakeRename(TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Game/Copies/Cube.Cube")));
	Input.Add(MakeRename(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"), TEXT("/Game/Copies/DefaultTexture.DefaultTexture")));
	TestFalse(TEXT("A batch of non-RigVM assets does not trigger the post-copy remap"), URigVMAdvancedCopyCustomization::BatchContainsRigVMHost(Input));

	// A row the registry does not know and nothing has loaded cannot be a host either.
	Input.Add(MakeRename(TEXT("/Game/Nowhere/Unknown.Unknown"), TEXT("/Game/Copies/Unknown.Unknown")));
	TestFalse(TEXT("An unknown asset does not trigger the post-copy remap"), URigVMAdvancedCopyCustomization::BatchContainsRigVMHost(Input));

	TestFalse(TEXT("An empty batch does not trigger the post-copy remap"), URigVMAdvancedCopyCustomization::BatchContainsRigVMHost({}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_BuildRedirectMapTest,
	"RigVM.Editor.AdvancedCopy.BuildRedirectMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_BuildRedirectMapTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigVM::AdvancedCopy::Tests;

	// Mixed inputs: one valid pair, one with empty old path, one no-op (old == new).
	TArray<FAssetRenameData> Input;
	Input.Add(MakeRename(TEXT("/Game/Old/UDS.UDS"), TEXT("/Game/Copies/UDS.UDS")));
	Input.Add(MakeRename(TEXT("/Game/Old/Rig.Rig"),  TEXT("/Game/Copies/Rig.Rig")));
	Input.Add(MakeRename(TEXT(""),                   TEXT("/Game/Copies/Stray.Stray")));
	Input.Add(MakeRename(TEXT("/Game/Same/X.X"),     TEXT("/Game/Same/X.X")));

	const TMap<FSoftObjectPath, FSoftObjectPath> Result = URigVMAdvancedCopyCustomization::BuildRedirectMap(Input);

	TestEqual(TEXT("Two valid redirects survive"), Result.Num(), 2);
	const FSoftObjectPath* RemappedUDS = Result.Find(FSoftObjectPath(TEXT("/Game/Old/UDS.UDS")));
	TestNotNull(TEXT("UDS redirect present"), RemappedUDS);
	if (RemappedUDS)
	{
		TestEqual(TEXT("UDS redirect target"), RemappedUDS->ToString(), FString(TEXT("/Game/Copies/UDS.UDS")));
	}
	TestFalse(TEXT("Empty-source entry was dropped"), Result.Contains(FSoftObjectPath()));
	TestFalse(TEXT("No-op rename was dropped"), Result.Contains(FSoftObjectPath(TEXT("/Game/Same/X.X"))));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_ReplacePathsBoundaryTest,
	"RigVM.Editor.AdvancedCopy.ReplacePathsRespectsPathBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_ReplacePathsBoundaryTest::RunTest(const FString& Parameters)
{
	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
	Redirects.Add(FSoftObjectPath(TEXT("/Src/ABP_Hero.ABP_Hero")), FSoftObjectPath(TEXT("/Dst/ABP_Hero.ABP_Hero")));

	TArray<RigVMPathUtils::FPathReplacement> Replacements;
	RigVMPathUtils::BuildPathReplacements(Redirects, Replacements);
	const TArray<FString> SourceRoots = { TEXT("/Src/") };

	auto Apply = [&Replacements, &SourceRoots](const TCHAR* InValue, FString& OutValue)
	{
		return RigVMPathUtils::ApplyPathReplacements(InValue, Replacements, SourceRoots, OutValue);
	};

	FString Out;
	TestTrue(TEXT("asset path rewritten"), Apply(TEXT("/Src/ABP_Hero.ABP_Hero"), Out));
	TestEqual(TEXT("asset path result"), Out, FString(TEXT("/Dst/ABP_Hero.ABP_Hero")));
	TestTrue(TEXT("generated class path rewritten"), Apply(TEXT("/Src/ABP_Hero.ABP_Hero_C"), Out));
	TestEqual(TEXT("generated class result"), Out, FString(TEXT("/Dst/ABP_Hero.ABP_Hero_C")));
	TestTrue(TEXT("package path rewritten"), Apply(TEXT("/Src/ABP_Hero"), Out));
	TestEqual(TEXT("package path result"), Out, FString(TEXT("/Dst/ABP_Hero")));
	TestTrue(TEXT("quoted package path rewritten"), Apply(TEXT("(Path=\"/Src/ABP_Hero\")"), Out));
	TestEqual(TEXT("quoted package path result"), Out, FString(TEXT("(Path=\"/Dst/ABP_Hero\")")));

	TestFalse(TEXT("sibling package that extends the name is untouched"), Apply(TEXT("/Src/ABP_Hero_Alt.ABP_Hero_Alt"), Out));
	TestFalse(TEXT("package under a same-named folder is untouched"), Apply(TEXT("/Src/ABP_Hero/Sub.Sub"), Out));

	FString Twice;
	TestTrue(TEXT("first pass"), Apply(TEXT("/Src/ABP_Hero.ABP_Hero"), Out));
	TestFalse(TEXT("second pass changes nothing"), RigVMPathUtils::ApplyPathReplacements(Out, Replacements, { TEXT("/Src/"), TEXT("/Dst/") }, Twice));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_RemapUserDefinedTypeMapTest,
	"RigVM.Editor.AdvancedCopy.RemapUserDefinedTypeMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_RemapUserDefinedTypeMapTest::RunTest(const FString& Parameters)
{
	TMap<FString, FSoftObjectPath> SubjectMap;
	SubjectMap.Add(TEXT("GUID_A"), FSoftObjectPath(TEXT("/Game/Old/UDS_A.UDS_A")));
	SubjectMap.Add(TEXT("GUID_B"), FSoftObjectPath(TEXT("/Game/Old/UDS_B.UDS_B")));
	SubjectMap.Add(TEXT("GUID_C"), FSoftObjectPath(TEXT("/Game/Other/Wholly_Unrelated.Wholly_Unrelated")));

	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
	Redirects.Add(FSoftObjectPath(TEXT("/Game/Old/UDS_A.UDS_A")), FSoftObjectPath(TEXT("/Game/Copies/UDS_A.UDS_A")));
	Redirects.Add(FSoftObjectPath(TEXT("/Game/SomethingElse.SomethingElse")), FSoftObjectPath(TEXT("/Game/Whatever.Whatever")));

	const bool bChanged = IRigVMClientHost::RemapUserDefinedTypePathMap(SubjectMap, Redirects);

	TestTrue(TEXT("RemapUserDefinedTypeMap reports a change"), bChanged);
	TestEqual(TEXT("UDS_A path rewritten"), SubjectMap[TEXT("GUID_A")].ToString(), FString(TEXT("/Game/Copies/UDS_A.UDS_A")));
	TestEqual(TEXT("UDS_B path untouched (not in redirect map)"), SubjectMap[TEXT("GUID_B")].ToString(), FString(TEXT("/Game/Old/UDS_B.UDS_B")));
	TestEqual(TEXT("Unrelated entry untouched"), SubjectMap[TEXT("GUID_C")].ToString(), FString(TEXT("/Game/Other/Wholly_Unrelated.Wholly_Unrelated")));

	const bool bChangedAgain = IRigVMClientHost::RemapUserDefinedTypePathMap(SubjectMap, Redirects);
	TestFalse(TEXT("Second remap is a no-op"), bChangedAgain);

	// Same routine should be accessible from the canonical home on IRigVMClientHost.
	TMap<FString, FSoftObjectPath> Mirror;
	Mirror.Add(TEXT("GUID_A"), FSoftObjectPath(TEXT("/Game/Old/UDS_A.UDS_A")));
	TestTrue(TEXT("IRigVMClientHost::RemapUserDefinedTypePathMap matches forwarder"),
		IRigVMClientHost::RemapUserDefinedTypePathMap(Mirror, Redirects));
	TestEqual(TEXT("IRigVMClientHost forwarder produces same result"),
		Mirror[TEXT("GUID_A")].ToString(), FString(TEXT("/Game/Copies/UDS_A.UDS_A")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_RemapVariableDescriptionTest,
	"RigVM.Editor.AdvancedCopy.RemapVariableDescription",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_RemapVariableDescriptionTest::RunTest(const FString& Parameters)
{
	FRigVMGraphVariableDescription Desc;
	Desc.Name = TEXT("MyVar");
	Desc.CPPType = TEXT("FUserDefinedStruct_DEADBEEF");
	Desc.CPPTypeObject = nullptr;
	Desc.CPPTypeObjectPath = FName(TEXT("/Game/Old/UDS_A.UDS_A"));

	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
	Redirects.Add(FSoftObjectPath(TEXT("/Game/Old/UDS_A.UDS_A")), FSoftObjectPath(TEXT("/Game/Copies/UDS_A.UDS_A")));

	const bool bChanged = URigVMAdvancedCopyCustomization::RemapVariableDescription(Desc, Redirects);

	TestTrue(TEXT("RemapVariableDescription reports a change"), bChanged);
	TestEqual(TEXT("CPPTypeObjectPath rewritten to new asset"),
		Desc.CPPTypeObjectPath.ToString(), FString(TEXT("/Game/Copies/UDS_A.UDS_A")));
	TestEqual(TEXT("CPPType string unchanged (guid-based, no path)"),
		Desc.CPPType, FString(TEXT("FUserDefinedStruct_DEADBEEF")));

	FRigVMGraphVariableDescription Untouched;
	Untouched.CPPTypeObjectPath = FName(TEXT("/Game/Untouched/X.X"));
	const bool bChangedUntouched = URigVMAdvancedCopyCustomization::RemapVariableDescription(Untouched, Redirects);
	TestFalse(TEXT("Variable with unrelated type is not flagged changed"), bChangedUntouched);
	TestEqual(TEXT("Unrelated CPPTypeObjectPath untouched"),
		Untouched.CPPTypeObjectPath.ToString(), FString(TEXT("/Game/Untouched/X.X")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_RemapVariableDescriptionEnumTest,
	"RigVM.Editor.AdvancedCopy.RemapVariableDescriptionEnum",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_RemapVariableDescriptionEnumTest::RunTest(const FString& Parameters)
{
	// Counterpart to RemapVariableDescription above, which covers the user defined STRUCT case where the
	// CPPType token is GUID-based and must NOT change. A user defined ENUM token is path-derived
	// ("EUserDefinedEnum_<Name>_<hash of GetPathName()>"), so relocating the asset MUST rewrite it -
	// otherwise the copy and its source claim one type name and, since RigVM type equality is name-only,
	// whichever registers first wins and the loser's pins resolve to the wrong enum.
	UPackage* SourcePackage = NewObject<UPackage>(nullptr, TEXT("/Temp/AdvancedCopyEnumTest_Source"), RF_Transient);
	UPackage* CopyPackage = NewObject<UPackage>(nullptr, TEXT("/Temp/AdvancedCopyEnumTest_Copy"), RF_Transient);
	if (!TestNotNull(TEXT("Created source package"), SourcePackage) || !TestNotNull(TEXT("Created copy package"), CopyPackage))
	{
		return false;
	}

	// Same object NAME in both packages: that is what a copy looks like, and it is why only the path hash
	// distinguishes the two tokens.
	const FName SharedName(TEXT("E_AdvancedCopyTestEnum"));
	UUserDefinedEnum* SourceEnum = NewObject<UUserDefinedEnum>(SourcePackage, SharedName, RF_Public | RF_Transient);
	UUserDefinedEnum* CopyEnum = NewObject<UUserDefinedEnum>(CopyPackage, SharedName, RF_Public | RF_Transient);
	if (!TestNotNull(TEXT("Created source enum"), SourceEnum) || !TestNotNull(TEXT("Created copied enum"), CopyEnum))
	{
		return false;
	}

	const FString SourceToken = RigVMTypeUtils::CPPTypeFromEnum(SourceEnum);
	const FString CopyToken = RigVMTypeUtils::CPPTypeFromEnum(CopyEnum);
	TestNotEqual(TEXT("Source and copy tokens differ (path hash is part of the name)"), SourceToken, CopyToken);

	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
	Redirects.Add(FSoftObjectPath(SourceEnum), FSoftObjectPath(CopyEnum));

	// 1) Plain enum-typed variable.
	FRigVMGraphVariableDescription Desc;
	Desc.Name = TEXT("MyEnumVar");
	Desc.CPPType = SourceToken;
	Desc.CPPTypeObject = SourceEnum;
	Desc.CPPTypeObjectPath = FName(*FSoftObjectPath(SourceEnum).ToString());

	const bool bChanged = URigVMAdvancedCopyCustomization::RemapVariableDescription(Desc, Redirects);
	TestTrue(TEXT("RemapVariableDescription reports a change"), bChanged);
	TestEqual(TEXT("CPPTypeObject repointed at the copied enum"), Desc.CPPTypeObject.Get(), static_cast<UObject*>(CopyEnum));
	TestEqual(TEXT("CPPTypeObjectPath rewritten to the copied enum"),
		Desc.CPPTypeObjectPath.ToString(), FSoftObjectPath(CopyEnum).ToString());
	TestEqual(TEXT("CPPType token REGENERATED from the copied enum's path"), Desc.CPPType, CopyToken);

	// 2) Array of the enum: only the tail type carries the hash, the wrapping must survive.
	FRigVMGraphVariableDescription ArrayDesc;
	ArrayDesc.Name = TEXT("MyEnumArray");
	ArrayDesc.CPPType = RigVMTypeUtils::ArrayTypeFromBaseType(SourceToken);
	ArrayDesc.CPPTypeObject = SourceEnum;
	ArrayDesc.CPPTypeObjectPath = FName(*FSoftObjectPath(SourceEnum).ToString());

	URigVMAdvancedCopyCustomization::RemapVariableDescription(ArrayDesc, Redirects);
	TestEqual(TEXT("Array enum token regenerated and still an array"),
		ArrayDesc.CPPType, RigVMTypeUtils::ArrayTypeFromBaseType(CopyToken));

	// 3) Idempotent: running again over the already-remapped description changes nothing.
	const FString AfterFirst = Desc.CPPType;
	const bool bChangedAgain = URigVMAdvancedCopyCustomization::RemapVariableDescription(Desc, Redirects);
	TestFalse(TEXT("Second remap is a no-op"), bChangedAgain);
	TestEqual(TEXT("Token unchanged on the second pass"), Desc.CPPType, AfterFirst);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_CustomizationRegisteredTest,
	"RigVM.Editor.AdvancedCopy.CustomizationRegistered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_CustomizationRegisteredTest::RunTest(const FString& Parameters)
{
	const UAssetToolsSettings* Settings = GetDefault<UAssetToolsSettings>();
	if (!TestNotNull(TEXT("UAssetToolsSettings CDO is available"), Settings))
	{
		return false;
	}

	const FSoftClassPath ExpectedCustomization(URigVMAdvancedCopyCustomization::StaticClass());

	// We register both URigVMRuntimeAsset (new-style host) and URigVMBlueprint (legacy host); the
	// engine match uses IsChildOf, so subclasses (UControlRigRuntimeAsset, UControlRigBlueprint, ...)
	// inherit our customization through either of these two roots.
	const TArray<UClass*> ExpectedClasses = { URigVMRuntimeAsset::StaticClass(), URigVMBlueprint::StaticClass() };
	for (UClass* ExpectedClass : ExpectedClasses)
	{
		const FSoftClassPath ExpectedClassToCopy(ExpectedClass);
		const FAdvancedCopyMap* Match = Settings->AdvancedCopyCustomizations.FindByPredicate(
			[&ExpectedClassToCopy](const FAdvancedCopyMap& Entry)
			{
				return Entry.ClassToCopy == ExpectedClassToCopy;
			});

		if (!TestNotNull(*FString::Printf(TEXT("%s has an AdvancedCopy customization entry"), *ExpectedClass->GetName()), Match))
		{
			return false;
		}

		TestEqual(*FString::Printf(TEXT("%s customization class"), *ExpectedClass->GetName()),
			Match->AdvancedCopyCustomization, ExpectedCustomization);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_NoRedirectsIsNoOpTest,
	"RigVM.Editor.AdvancedCopy.NoRedirectsIsNoOp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_NoRedirectsIsNoOpTest::RunTest(const FString& Parameters)
{
	// Defensive: empty inputs must not crash and must not claim a mutation.
	TMap<FString, FSoftObjectPath> EmptyMap;
	const bool bChanged = IRigVMClientHost::RemapUserDefinedTypePathMap(EmptyMap, {});
	TestFalse(TEXT("Empty inputs report no change"), bChanged);

	FRigVMGraphVariableDescription EmptyDesc;
	const bool bDescChanged = URigVMAdvancedCopyCustomization::RemapVariableDescription(EmptyDesc, {});
	TestFalse(TEXT("Empty desc + empty redirects report no change"), bDescChanged);

	// Null path must be tolerated.
	IRigVMClientHost* NullHost = URigVMAdvancedCopyCustomization::FindClientHostForCopiedAsset(FSoftObjectPath());
	TestNull(TEXT("Null path produces no host"), NullHost);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_HostInterfaceUpdatesMapsTest,
	"RigVM.Editor.AdvancedCopy.HostInterfaceUpdatesMaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_HostInterfaceUpdatesMapsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigVM::AdvancedCopy::Tests;

	// Build a transient runtime asset + its editor-only data subobject. This is the same shape an
	// on-disk asset has (URigVMRuntimeAsset is the top-level, URigVMEditorAsset is its subobject and
	// the actual IRigVMClientHost implementor).
	URigVMRuntimeAsset* RuntimeAsset = NewObject<URigVMRuntimeAsset>(GetTransientPackage(),
		URigVMRuntimeAsset::StaticClass(), NAME_None, RF_Transient);
	if (!TestNotNull(TEXT("Created runtime asset"), RuntimeAsset))
	{
		return false;
	}

	RuntimeAsset->Initialize(URigVMEditorAsset::StaticClass());

#if WITH_EDITORONLY_DATA
	UObject* EditorOnly = RuntimeAsset->GetEditorOnlyData();
	if (!TestNotNull(TEXT("Editor asset created as subobject"), EditorOnly))
	{
		return false;
	}

	if (!TestTrue(TEXT("Editor asset implements IRigVMClientHost"),
		EditorOnly->Implements<URigVMClientHost>()))
	{
		return false;
	}

	IRigVMClientHost* Host = Cast<IRigVMClientHost>(EditorOnly);
	if (!TestNotNull(TEXT("Cast to IRigVMClientHost"), Host))
	{
		return false;
	}
#else
	// In WITH_EDITORONLY_DATA-off builds the editor subobject doesn't exist and there's nothing for
	// the host-side remap to target. Skip the rest of the assertions.
	return true;
#endif

#if WITH_EDITORONLY_DATA
	// Seed the runtime asset's UDS/UDE path maps with source-side entries.
	TMap<FString, FSoftObjectPath>& StructMap = GetStructMap(RuntimeAsset);
	TMap<FString, FSoftObjectPath>& EnumMap   = GetEnumMap(RuntimeAsset);

	StructMap.Reset();
	StructMap.Add(TEXT("GUID_STRUCT_A"), FSoftObjectPath(TEXT("/Game/Source/UDS_A.UDS_A")));
	StructMap.Add(TEXT("GUID_STRUCT_B"), FSoftObjectPath(TEXT("/Game/Untouched/UDS_B.UDS_B")));

	EnumMap.Reset();
	EnumMap.Add(TEXT("GUID_ENUM_A"), FSoftObjectPath(TEXT("/Game/Source/UDE_A.UDE_A")));

	TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
	Redirects.Add(FSoftObjectPath(TEXT("/Game/Source/UDS_A.UDS_A")), FSoftObjectPath(TEXT("/Game/Target/UDS_A.UDS_A")));
	Redirects.Add(FSoftObjectPath(TEXT("/Game/Source/UDE_A.UDE_A")), FSoftObjectPath(TEXT("/Game/Target/UDE_A.UDE_A")));

	// Invoke the contract exactly as the customization does in production.
	Host->OnAdvancedCopyComplete(Redirects);

	TestEqual(TEXT("Struct GUID_STRUCT_A now points at TARGET"),
		StructMap[TEXT("GUID_STRUCT_A")].ToString(), FString(TEXT("/Game/Target/UDS_A.UDS_A")));
	TestEqual(TEXT("Struct GUID_STRUCT_B (not in redirect set) untouched"),
		StructMap[TEXT("GUID_STRUCT_B")].ToString(), FString(TEXT("/Game/Untouched/UDS_B.UDS_B")));
	TestEqual(TEXT("Enum GUID_ENUM_A now points at TARGET"),
		EnumMap[TEXT("GUID_ENUM_A")].ToString(), FString(TEXT("/Game/Target/UDE_A.UDE_A")));

	// Isolation property: the redirect map is unidirectional. The SOURCE entries shouldn't have been
	// touched on the host (which is what we just verified), and mutating the SOURCE map after the
	// fact must not bleed through to the host's stored values either.
	TMap<FSoftObjectPath, FSoftObjectPath> SecondRedirects;
	SecondRedirects.Add(FSoftObjectPath(TEXT("/Game/Target/UDS_A.UDS_A")), FSoftObjectPath(TEXT("/Game/RenamedTarget/UDS_A_renamed.UDS_A_renamed")));
	Host->OnAdvancedCopyComplete(SecondRedirects);

	TestEqual(TEXT("Second pass forwards the target reference further"),
		StructMap[TEXT("GUID_STRUCT_A")].ToString(), FString(TEXT("/Game/RenamedTarget/UDS_A_renamed.UDS_A_renamed")));
	TestEqual(TEXT("Second pass leaves untouched entries alone"),
		StructMap[TEXT("GUID_STRUCT_B")].ToString(), FString(TEXT("/Game/Untouched/UDS_B.UDS_B")));
#endif

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMAdvancedCopyCustomization_FindClientHostTest,
	"RigVM.Editor.AdvancedCopy.FindClientHost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMAdvancedCopyCustomization_FindClientHostTest::RunTest(const FString& Parameters)
{
	// FindClientHostForCopiedAsset takes a SoftObjectPath; for an in-memory transient asset we don't
	// have a persistent path, but we can verify the runtime-asset -> editor-asset hop by constructing
	// one and asking via the soft path that points at it.
	const FString PackageName = TEXT("/Engine/Transient/RigVMAdvancedCopyTest_Pkg");
	UPackage* TransientPkg = CreatePackage(*PackageName);
	if (!TestNotNull(TEXT("Created transient package"), TransientPkg))
	{
		return false;
	}
	TransientPkg->SetFlags(RF_Transient);

	const FName AssetName = TEXT("TestRigVMAsset");
	URigVMRuntimeAsset* RuntimeAsset = NewObject<URigVMRuntimeAsset>(TransientPkg,
		URigVMRuntimeAsset::StaticClass(), AssetName, RF_Public | RF_Standalone | RF_Transient);

	if (!TestNotNull(TEXT("Created runtime asset"), RuntimeAsset))
	{
		return false;
	}

	RuntimeAsset->Initialize(URigVMEditorAsset::StaticClass());

	const FSoftObjectPath RuntimePath(RuntimeAsset);
	IRigVMClientHost* Host = URigVMAdvancedCopyCustomization::FindClientHostForCopiedAsset(RuntimePath);

#if WITH_EDITORONLY_DATA
	TestNotNull(TEXT("Hop: runtime asset path -> editor asset host"), Host);
#else
	TestNull(TEXT("No editor data => no host"), Host);
#endif

	// A SoftObjectPath that doesn't resolve to anything must yield nullptr (and not crash).
	const FSoftObjectPath NonexistentPath(TEXT("/Engine/Transient/AdvancedCopyTest_NonExistent.AdvancedCopyTest_NonExistent"));
	IRigVMClientHost* NoHost = URigVMAdvancedCopyCustomization::FindClientHostForCopiedAsset(NonexistentPath);
	TestNull(TEXT("Unresolvable path yields no host"), NoHost);

	return true;
}

// =============================================================================================

// =============================================================================================
// C++ type index stability across a registry remove + re-add (the module unload/reload path).
//
// FRigVMRegistry::RemoveType keeps the SoftObjectPathToTypeIndex entry for a C++ (non-user-defined)
// type so its indices can be reused when the owning module comes back, but it clears the type slot
// to the default (wildcard) FTypeInfo. FindOrAddType must therefore reuse those kept slots even
// though the slot's stored CPPType is now the wildcard rather than the real name. A guard that only
// reused on a name match skipped reuse here (wildcard != real name), appended fresh slots on every
// remount, and left the path->index map pointing at stale wildcard slots. This asserts reuse.
// =============================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigVMRegistryCppTypeIndexReusedAfterRemoveTest,
	"RigVM.Editor.Registry.CppTypeIndexReusedAfterRemove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigVMRegistryCppTypeIndexReusedAfterRemoveTest::RunTest(const FString& Parameters)
{
	FRigVMRegistry_RWLock& Registry = FRigVMRegistry_RWLock::Get();

	// A struct only this test registers (RigVMRegistryTestTypes.h): removing it exercises the "keep the entry, clear the slot" path
	// without clearing the permutations of templates that use an engine type, as removing FVector would.
	UScriptStruct* Struct = FRigVMRegistryTestStruct::StaticStruct();
	if (!TestNotNull(TEXT("Test struct"), Struct))
	{
		return false;
	}
	const FRigVMTemplateArgumentType TestStructType(Struct);

	// Ensure it's registered and capture its index (FindOrAddType returns the existing one if present).
	const TRigVMTypeIndex IndexBefore = Registry.FindOrAddType(TestStructType);
	if (IndexBefore == INDEX_NONE)
	{
		AddError(TEXT("The test struct is not a registrable RigVM type; the test cannot exercise the registry."));
		return false;
	}

	// Restore the type no matter how we leave, so the shared editor registry isn't left missing it.
	ON_SCOPE_EXIT
	{
		Registry.FindOrAddType(TestStructType);
	};

	// Simulate the owning module unloading: removes the type but keeps its path->index entry.
	if (!TestTrue(TEXT("RemoveType removed the test struct"), Registry.RemoveType(FSoftObjectPath(Struct))))
	{
		return false;
	}

	// Simulate the module remounting. The kept slot is now the wildcard default; FindOrAddType must
	// still reuse it. Before the fix this appended a new index instead (the regression this guards).
	const TRigVMTypeIndex IndexAfter = Registry.FindOrAddType(TestStructType);
	TestTrue(TEXT("C++ type index is reused across remove + re-add (a new index would be appended before the fix)"),
		IndexAfter == IndexBefore);

	// The lookup map must resolve to that same reused index, not a stale wildcard slot.
	TestTrue(TEXT("GetTypeIndex resolves to the reused index after re-add"),
		Registry.GetTypeIndex(TestStructType) == IndexBefore);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
