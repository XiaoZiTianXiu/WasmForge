// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "GraphDsl/GraphDslErrorCodes.h"
#include "GraphDsl/GraphDslService.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/CoreRedirects.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslMapGuardTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

/** Every spelling of an asset path that would load an unopened map, or a sub-object of an unloaded
 *  package, must be refused without loading anything, by the service and by the toolset alike. */
BEGIN_DEFINE_SPEC(FBlueprintDslMapGuardSpec, "GraphDsl.Blueprint.MapGuard", BlueprintDslTest::SpecFlags)
	// A copy of an engine map under a fresh /Temp package the asset registry has never scanned.
	FString Root;
	FString MapPackage;
	// A copy of a non-map package, standing in for an asset with nested Blueprints such as a variant-sets director.
	FString NonMapPackage;
	bool bReady = false;

	// Whether SourcePackage was copied to TargetPackage. Only a source the install lacks may skip the cases; failing to copy one that
	// exists fails the test, since the cases would otherwise pass without exercising the guard.
	bool CopyPackageFile(const TCHAR* SourcePackage, const FString& TargetPackage)
	{
		FString SourceFile;
		if (!FPackageName::DoesPackageExist(SourcePackage, &SourceFile))
		{
			AddInfo(FString::Printf(TEXT("%s, the package to copy, is missing; skipped."), SourcePackage));
			return false;
		}
		const FString TargetFile = FPackageName::LongPackageNameToFilename(TargetPackage, FPaths::GetExtension(SourceFile, /*bIncludeDot*/ true));
		if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(TargetFile), /*Tree*/ true))
		{
			AddError(FString::Printf(TEXT("Could not create the directory for %s."), *TargetFile));
			return false;
		}
		const uint32 CopyResult = IFileManager::Get().Copy(*TargetFile, *SourceFile);
		if (CopyResult != COPY_OK)
		{
			AddError(FString::Printf(TEXT("Could not copy %s to %s (copy result %u)."), *SourceFile, *TargetFile, CopyResult));
			return false;
		}
		return true;
	}

	static bool IsLoaded(const FString& PackageName)
	{
		const UPackage* Package = FindPackage(nullptr, *PackageName);
		return Package && Package->IsFullyLoaded();
	}

	// The refusal text stays out of the assertion: it matches the expected-error filters, which would swallow the failure. It goes to an
	// info line instead, which those filters, matching errors only, leave alone.
	void ExpectErrorCode(const FString& What, bool bHasCode, const FString& Refusal)
	{
		if (!TestTrue(What, bHasCode))
		{
			AddInfo(FString::Printf(TEXT("The refusal was: %s"), *Refusal));
		}
	}

	// Path must be refused with Code by Read and by FindNodeReferences, leaving PackageName unloaded.
	void ExpectRefused(const FString& Path, FName Code, const FString& PackageName)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result =
			FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Path, FString(), /*bIncludePositions*/ false);
		if (TestTrue(FString::Printf(TEXT("the read of %s is refused"), *Path), Result.HasError()))
		{
			const FString Message = Result.GetError().FormatForModel();
			ExpectErrorCode(FString::Printf(TEXT("the refusal of %s is %s"), *Path, *Code.ToString()), TestKit::HasErrorCode(Message, Code), Message);
		}

		UE::ToolsetRegistry::FToolCallExceptionHandler Errors;
		Errors.CaptureErrorsIn([&Path]()
		{
			UBlueprintDslToolset::FindNodeReferences(Path, TEXT("print"));
		});
		ExpectErrorCode(FString::Printf(TEXT("FindNodeReferences refuses %s with %s"), *Path, *Code.ToString()),
			Errors.GetException().Contains(Code.ToString(), ESearchCase::CaseSensitive), Errors.GetException());

		TestFalse(FString::Printf(TEXT("%s is still not loaded after %s"), *PackageName, *Path), IsLoaded(PackageName));
	}

	void ExpectNotLoaded(const FString& Path, const FString& PackageName)
	{
		ExpectRefused(Path, UE::GraphDsl::ErrorCodes::AssetPackageNotLoaded, PackageName);
	}
END_DEFINE_SPEC(FBlueprintDslMapGuardSpec)

void FBlueprintDslMapGuardSpec::Define()
{
	BeforeEach([this]()
	{
		Root = FString::Printf(TEXT("/Temp/GraphDslMapGuard_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		MapPackage = Root / TEXT("MapGuard");
		NonMapPackage = Root / TEXT("LVS");
		bReady = CopyPackageFile(TEXT("/Engine/Maps/Entry"), MapPackage)
			&& CopyPackageFile(TEXT("/Engine/EngineResources/DefaultTexture"), NonMapPackage);
		AddExpectedErrorPlain(TEXT("isn't loaded"), EAutomationExpectedErrorFlags::Contains, -1);
		AddExpectedErrorPlain(TEXT("is not an object path"), EAutomationExpectedErrorFlags::Contains, -1);
	});

	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(Root), /*RequireExists*/ false, /*Tree*/ true);
	});

	It(TEXT("WrongObjectNameInMap"), [this]()
	{
		if (!bReady) { return; }
		ExpectNotLoaded(MapPackage + TEXT(".NotTheWorld"), MapPackage);
	});

	It(TEXT("UnscannedMap"), [this]()
	{
		// An asset-registry scan that hasn't reached the package leaves it unlisted, as here.
		if (!bReady) { return; }
		TArray<FAssetData> Listed;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*MapPackage), Listed);
		TestEqual(TEXT("the registry lists nothing in the copied map"), Listed.Num(), 0);
		ExpectNotLoaded(MapPackage + TEXT(".MapGuard"), MapPackage);
		ExpectNotLoaded(MapPackage, MapPackage);
	});

	It(TEXT("PartlyLoadedPackageShell"), [this]()
	{
		if (!bReady) { return; }
		UPackage* Shell = CreatePackage(*MapPackage);
		ON_SCOPE_EXIT
		{
			Shell->MarkAsGarbage();
		};
		TestFalse(TEXT("the package shell isn't fully loaded"), Shell->IsFullyLoaded());
		ExpectNotLoaded(MapPackage + TEXT(".MapGuard"), MapPackage);
		ExpectNotLoaded(MapPackage + TEXT(".MapGuard:PersistentLevel"), MapPackage);
	});

	It(TEXT("CoreRedirectToMap"), [this]()
	{
		if (!bReady) { return; }
		const FString OldPackage = Root / TEXT("OldMap");
		const TArray<FCoreRedirect> Redirects = { FCoreRedirect(ECoreRedirectFlags::Type_Package, OldPackage, MapPackage) };
		FCoreRedirects::AddRedirectList(Redirects, TEXT("GraphDslMapGuardTest"));
		ON_SCOPE_EXIT
		{
			FCoreRedirects::RemoveRedirectList(Redirects, TEXT("GraphDslMapGuardTest"));
		};
		ExpectNotLoaded(OldPackage + TEXT(".MapGuard"), MapPackage);
	});

	It(TEXT("RedirectorToMap"), [this]()
	{
		if (!bReady) { return; }
		// The registry entry a scanned redirector left behind when its map was renamed.
		const FString OldPackage = Root / TEXT("OldRedirector");
		FAssetDataTagMap Tags;
		Tags.Add(FName("DestinationObject"), MapPackage + TEXT(".MapGuard"));
		FAssetRegistryState State;
		State.AddAssetData(new FAssetData(FName(*OldPackage), FName(*Root), FName("OldRedirector"),
			UObjectRedirector::StaticClass()->GetClassPathName(), MoveTemp(Tags)));
		IAssetRegistry::GetChecked().AppendState(State);
		ExpectNotLoaded(OldPackage + TEXT(".OldRedirector"), MapPackage);
		ExpectNotLoaded(OldPackage, MapPackage);
	});

	It(TEXT("NullSoftPathForms"), [this]()
	{
		// Spellings FSoftObjectPath parses as null, which the loader still resolves segment by segment.
		if (!bReady) { return; }
		for (const FString& Path : { MapPackage + TEXT("."), MapPackage + TEXT("..MapGuard"), MapPackage + TEXT(".MapGuard:") })
		{
			ExpectRefused(Path, UE::GraphDsl::ErrorCodes::AssetLoadFailed, MapPackage);
		}
	});

	It(TEXT("NestedInUnloadedNonMapPackage"), [this]()
	{
		if (!bReady) { return; }
		ExpectNotLoaded(NonMapPackage + TEXT(".LVS:DirectorBP"), NonMapPackage);
		ExpectNotLoaded(NonMapPackage + TEXT(".LVS.DirectorBP"), NonMapPackage);
	});
}

}  // namespace BlueprintDslMapGuardTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
