// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/Texture2D.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialParameters.h"
#include "UnrealCanvasPromoteAssets.h"
#include "UnrealCanvasExternalNames.h"
#include "Misc/Guid.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

namespace UE::UnrealCanvasBridge::Tests::PromoteAssets
{
	TSharedPtr<FJsonObject> Parse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object);
		return Object;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPromoteAssetsRoots,
	"UnrealCanvas.PromoteAssets.Roots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPromoteAssetsRoots::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::PromoteAssets;
	const FString CacheRoot = UE::UnrealCanvas::ExternalNames::ConversionCacheMountRoot;
	const FString CachedDog = CacheRoot + TEXT("mesh/ab12/Dog");

	TestEqual(TEXT("A root gains its slashes"), NormalizeRoot(TEXT(" /Temp ")), FString(TEXT("/Temp/")));
	TestEqual(TEXT("An unmounted root is still a root"), NormalizeRoot(CacheRoot), CacheRoot);
	TestTrue(TEXT("A relative path is no root"), NormalizeRoot(TEXT("Temp/")).IsEmpty());
	TestTrue(TEXT("The bare slash is no root"), NormalizeRoot(TEXT("/")).IsEmpty());

	const TArray<FString> Roots = DefaultFromRoots();
	TestEqual(TEXT("A package under a root"), RootOf(CachedDog, Roots), CacheRoot);
	TestEqual(TEXT("Roots ignore case, as package names do"), RootOf(TEXT("/temp/Props/Crate"), Roots), FString(TEXT("/Temp/")));
	TestTrue(TEXT("A package under no root"), RootOf(TEXT("/Game/Props/Crate"), Roots).IsEmpty());
	TestTrue(TEXT("A root's name as a prefix of another is not under it"), RootOf(TEXT("/TempStuff/Crate"), Roots).IsEmpty());

	TestEqual(TEXT("A copy keeps its path below its root"),
		DestinationFor(CachedDog, CacheRoot, TEXT("/Game/Hero")),
		FString(TEXT("/Game/Hero/mesh/ab12/Dog")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPromoteAssetsRequest,
	"UnrealCanvas.PromoteAssets.Request",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPromoteAssetsRequest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::PromoteAssets;
	using UE::UnrealCanvasBridge::Tests::PromoteAssets::Parse;

	FRequest Request;
	FString Error;
	TestTrue(TEXT("Reads assets, folder and the default roots"), ParseRequest(
		*Parse(TEXT("{\"Assets\": [\"/Temp/Props/Crate.Crate\", \"Texture2D'/Temp/Props/T_Crate.T_Crate'\"], \"Folder\": \"/Game/Props/\"}")),
		Request, Error));
	TestTrue(TEXT("Object paths and copied references become package names"),
		Request.Packages == TArray<FString>({ TEXT("/Temp/Props/Crate"), TEXT("/Temp/Props/T_Crate") }));
	TestEqual(TEXT("The folder loses its trailing slash"), Request.Folder, FString(TEXT("/Game/Props")));
	TestTrue(TEXT("The default roots"), Request.FromRoots == DefaultFromRoots());
	TestFalse(TEXT("Retargeted assets with unsaved changes are refused by default"), Request.bSaveReferencers);

	FRequest Refused;
	TestFalse(TEXT("A root under /Game is refused"), ParseRequest(
		*Parse(TEXT("{\"Assets\": [\"/Temp/A\"], \"Folder\": \"/Game/Props\", \"From\": [\"/Game/Imports\"]}")), Refused, Error));
	TestTrue(TEXT("It says /Game content is never copied"), Error.Contains(TEXT("never copies")));

	FRequest InsideRoot;
	TestFalse(TEXT("A folder under a root is refused"), ParseRequest(
		*Parse(TEXT("{\"Assets\": [\"/Temp/A\"], \"Folder\": \"/Temp/Out\"}")), InsideRoot, Error));

	FRequest NoAssets;
	TestFalse(TEXT("No assets is refused"), ParseRequest(*Parse(TEXT("{\"Assets\": [], \"Folder\": \"/Game/Props\"}")), NoAssets, Error));

	FRequest NoFolder;
	TestFalse(TEXT("No folder is refused"), ParseRequest(*Parse(TEXT("{\"Assets\": [\"/Temp/A\"]}")), NoFolder, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPromoteAssetsPlan,
	"UnrealCanvas.PromoteAssets.Plan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPromoteAssetsPlan::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::PromoteAssets;

	// A material instance in /Temp that uses a texture in /Temp (copied) and an engine material (kept), in memory only,
	// as an unsaved import is: the registry knows neither.
	const FString Base = FString::Printf(TEXT("/Temp/PromoteTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	UPackage* TexturePackage = CreatePackage(*(Base + TEXT("/T_Crate")));
	UTexture2D* Texture = NewObject<UTexture2D>(TexturePackage, TEXT("T_Crate"), RF_Public | RF_Standalone);
	UPackage* InstancePackage = CreatePackage(*(Base + TEXT("/MI_Crate")));
	UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(InstancePackage, TEXT("MI_Crate"), RF_Public | RF_Standalone);
	Instance->SetParentEditorOnly(UMaterial::GetDefaultMaterial(MD_Surface));
	Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Base")), Texture);

	FRequest Request;
	Request.Packages = { InstancePackage->GetName() };
	Request.Folder = FString::Printf(TEXT("/Game/PromoteTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	Request.FromRoots = DefaultFromRoots();

	FPlan Plan;
	FString Error;
	TestTrue(TEXT("Plans"), MakePlan(Request, Plan, Error));
	TestEqual(TEXT("Copies the instance and the texture it uses, each below the folder"), Plan.Copies.Num(), 2);
	if (Plan.Copies.Num() == 2)
	{
		const FString RelativeBase = Base.RightChop(FString(TEXT("/Temp")).Len());
		TestEqual(TEXT("The given asset first"), Plan.Copies[0].Value, Request.Folder + RelativeBase + TEXT("/MI_Crate"));
		TestEqual(TEXT("Then what it uses"), Plan.Copies[1].Value, Request.Folder + RelativeBase + TEXT("/T_Crate"));
	}
	TestTrue(TEXT("The engine material is kept where it is"), Plan.Kept.Contains(UMaterial::GetDefaultMaterial(MD_Surface)->GetPackage()->GetName()));
	TestTrue(TEXT("Nothing is taken"), Plan.Taken.IsEmpty());
	TestTrue(TEXT("Nothing is refused"), Plan.Refused.IsEmpty());

	FRequest Twice = Request;
	Twice.Packages.Add(TexturePackage->GetName());
	FPlan TwicePlan;
	TestTrue(TEXT("Plans with the texture given too"), MakePlan(Twice, TwicePlan, Error));
	TestEqual(TEXT("A package given and used is copied once"), TwicePlan.Copies.Num(), 2);

	Instance->ClearFlags(RF_Public | RF_Standalone);
	Texture->ClearFlags(RF_Public | RF_Standalone);
	Instance->MarkAsGarbage();
	Texture->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPromoteAssetsPlanSoftReference,
	"UnrealCanvas.PromoteAssets.PlanSoftReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPromoteAssetsPlanSoftReference::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::PromoteAssets;

	// A label in /Temp that names a texture in /Temp only by a soft reference, neither ever saved: only the loaded
	// objects know the texture is used.
	const FString Base = FString::Printf(TEXT("/Temp/PromoteTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	UPackage* TexturePackage = CreatePackage(*(Base + TEXT("/T_Soft")));
	UTexture2D* Texture = NewObject<UTexture2D>(TexturePackage, TEXT("T_Soft"), RF_Public | RF_Standalone);
	UPackage* LabelPackage = CreatePackage(*(Base + TEXT("/Label")));
	UPrimaryAssetLabel* Label = NewObject<UPrimaryAssetLabel>(LabelPackage, TEXT("Label"), RF_Public | RF_Standalone);
	Label->ExplicitAssets.Add(TSoftObjectPtr<UObject>(Texture));

	FRequest Request;
	Request.Packages = { LabelPackage->GetName() };
	Request.Folder = FString::Printf(TEXT("/Game/PromoteTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	Request.FromRoots = DefaultFromRoots();

	FPlan Plan;
	FString Error;
	TestTrue(TEXT("Plans"), MakePlan(Request, Plan, Error));
	TestEqual(TEXT("Copies the label and the texture it names softly"), Plan.Copies.Num(), 2);
	TestTrue(TEXT("The texture is among the copies"),
		Plan.Copies.ContainsByPredicate([&TexturePackage](const TPair<FString, FString>& Copy) { return Copy.Key == TexturePackage->GetName(); }));

	Label->ClearFlags(RF_Public | RF_Standalone);
	Texture->ClearFlags(RF_Public | RF_Standalone);
	Label->MarkAsGarbage();
	Texture->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPromoteAssetsPlanOneDestination,
	"UnrealCanvas.PromoteAssets.PlanOneDestination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPromoteAssetsPlanOneDestination::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::PromoteAssets;

	// Two roots that each hold <Guid>/T_Same: both would land on <Folder>/<Guid>/T_Same.
	const FString Guid = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString RootA = FString::Printf(TEXT("/Temp/PromoteRootA_%s/"), *Guid);
	const FString RootB = FString::Printf(TEXT("/Temp/PromoteRootB_%s/"), *Guid);
	UPackage* PackageA = CreatePackage(*(RootA + TEXT("Same/T_Same")));
	UTexture2D* TextureA = NewObject<UTexture2D>(PackageA, TEXT("T_Same"), RF_Public | RF_Standalone);
	UPackage* PackageB = CreatePackage(*(RootB + TEXT("Same/T_Same")));
	UTexture2D* TextureB = NewObject<UTexture2D>(PackageB, TEXT("T_Same"), RF_Public | RF_Standalone);

	FRequest Request;
	Request.Packages = { PackageA->GetName(), PackageB->GetName() };
	Request.Folder = FString::Printf(TEXT("/Game/PromoteTest_%s"), *Guid);
	Request.FromRoots = { RootA, RootB };

	FPlan Plan;
	FString Error;
	TestTrue(TEXT("Plans"), MakePlan(Request, Plan, Error));
	TestEqual(TEXT("Only the first is planned"), Plan.Copies.Num(), 1);
	TestEqual(TEXT("The second is refused"), Plan.Refused.Num(), 1);
	if (Plan.Refused.Num() == 1)
	{
		TestEqual(TEXT("Naming the second"), Plan.Refused[0].Name, PackageB->GetName());
		TestTrue(TEXT("And the first"), Plan.Refused[0].Reason.Contains(PackageA->GetName()));
	}

	TextureA->ClearFlags(RF_Public | RF_Standalone);
	TextureB->ClearFlags(RF_Public | RF_Standalone);
	TextureA->MarkAsGarbage();
	TextureB->MarkAsGarbage();
	return true;
}

#endif // WITH_AUTOMATION_TESTS
