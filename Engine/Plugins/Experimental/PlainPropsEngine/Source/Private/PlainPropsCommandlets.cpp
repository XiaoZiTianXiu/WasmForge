// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsCommandlets.h"
#include "PlainPropsEngineBindings.h"
#include "PlainPropsRoundtripTest.h"
#include "PlainPropsTestBindings.h"
#include "PlainPropsTestAssets.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "HAL/PlatformFileManager.h"
#include "IPlatformFileSandboxWrapper.h"
#include "Misc/AsciiSet.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CoreMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UObject/PackageReload.h"
#include "UObject/UObjectIterator.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Engine/AssetManager.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#endif

namespace PlainProps::UE
{

PLAINPROPSUOBJECT_API EBatchType	GetBatchTypeFromCommandLine();
PLAINPROPSUOBJECT_API EBindMode		GetBindModeFromCommandLine();

} // namespace PlainProps::UE

// Temporary maintained filter to ignore diffs reported by RoundtripViaLinkerBatch
// that currently relies on IsIdentical property comparisons of loaded objects.
// This will be replaced with a more robust and scalable approach that also captures custom bound data.
static PlainProps::UE::FLinkerDiffFilter LinkerDiffFilter
{
	.BypassNativeIdenticalStructs
	{
		"FontData",							// Native FFontData::operator== with object pointers
		"GameplayEffectVersion",			// FGameplayEffectVersion::Identical is hardcoded to return false
		"NiagaraMeshMaterialOverride",		// Native FNiagaraMeshMaterialOverride::operator== with object pointers
	},
	.IgnoreStructs
	{
		// Runtime struct ignore diff list
		"NiagaraCompileHash",				// FNiagaraCompileHash has just a single TArray<uint8> DataHash property

		// Missing struct bindings
		"InstancedPropertyBag",				// FInstancedPropertyBag in CoreUObject
		"ShaderValueTypeHandle",			// FShaderValueTypeHandle in ComputeFramework
		"Spline",							// FSpline in Engine,
											// requires GeometryCore binding for TMultiSpline
		"UniversalObjectLocator",			// FUniversalObjectLocator in Engine,
											// requires Engine binding for FUniversalObjectLocatorFragment
	},
	.IgnorePropertiesForStructs
	{
		TPair<FName, FName>("BaseId",							"NiagaraGraphScriptUsageInfo"		),
		TPair<FName, FName>("ChangeId",							"NiagaraNode"						),
		TPair<FName, FName>("ChangeId",							"NiagaraGraph"						),
		TPair<FName, FName>("LastBuiltTraversalDataChangeId",	"NiagaraGraph"						),
		TPair<FName, FName>("LayerUsageDebugColor",				"LandscapeLayerInfoObject"			),
		TPair<FName, FName>("UniqueId",							"NiagaraParameterDefinitionsBase"	),
		TPair<FName, FName>("Version",							"NiagaraDataChannelVariable"		),
	},
	.IgnorePropertiesForBases
	{
		{"GraphGuid",	"EdGraph"},
		{"NodeGuid",	"EdGraphNode"},
	},
};

static void FlushAsyncOperations(const TCHAR* Context)
{
	UE_LOGFMT(LogPlainPropsEngine, Display, "FlushAsyncOperations : {Context} ...", Context);
	
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(Context);
	FlushAsyncLoading();
	(*GFlushStreamingFunc)();
#if WITH_EDITOR
	FAssetCompilingManager::Get().FinishAllCompilation();
#endif
}

static void LoadObjectsString(TArray<UObject*>& Out, FStringView AssetString)
{
	while (!AssetString.IsEmpty())
	{
		int32 CommaIdx;
		bool bHasMore = AssetString.FindChar(',', CommaIdx);
		FStringView PathStr = bHasMore ? AssetString.Left(CommaIdx) : AssetString;
		AssetString.RightChopInline(bHasMore ? CommaIdx + 1 : AssetString.Len());

		if (!PathStr.IsEmpty())
		{
			FSoftObjectPath AssetPath(PathStr);
			UObject* Object = AssetPath.TryLoad();
			checkf(Object, TEXT("Failed to load %s (%s)"), *AssetPath.ToString(), *FString(PathStr));
			Out.Add(Object);
		}
	}
}

static void LoadObjectsFile(TArray<UObject*>& Out, FStringView FileString)
{
	FString FilePath(FileString.RightChop(5));
	FString AssetString;
	if (FFileHelper::LoadFileToString(AssetString, *FilePath))
	{
		AssetString.ReplaceInline(TEXT("\r\n"), TEXT(","), ESearchCase::CaseSensitive);
		AssetString.ReplaceInline(TEXT("\n"), TEXT(","), ESearchCase::CaseSensitive);
		LoadObjectsString(Out, AssetString);
	}
	else
	{
		checkf(false, TEXT("Failed to read assets file '%s'"), *FilePath);
	}
}

static void LoadObjectsTest(TArray<UObject*>& Out)
{
	using namespace PlainProps::UE;
	Out.Append(CreateTestAssets());
}

static void LoadObjectsAll(TArray<UObject*>& Out, bool bMapsOnly=false)
{
	UE_LOGFMT(LogPlainPropsEngine, Display, "Loading asset registry...");

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(AssetRegistryConstants::ModuleName);
	AssetRegistryModule.Get().SearchAllAssets(true);

	TArray<FAssetData> Assets;

	if (bMapsOnly)
	{
		// find all .umaps in asset registry
		UE_LOGFMT(LogPlainPropsEngine, Display, "Gathering all maps...");
		AssetRegistryModule.Get().GetAssetsByClass(FTopLevelAssetPath("/Script/Engine", "World"), /* out */ Assets, true);
		UE_LOGFMT(LogPlainPropsEngine, Display, "Loading all {Assets} maps...", Assets.Num());
	}
	else
	{
		// find all .uassets and .umaps in asset registry
		UE_LOGFMT(LogPlainPropsEngine, Display, "Gathering all assets...");
		AssetRegistryModule.Get().GetAllAssets(Assets, true);
		UE_LOGFMT(LogPlainPropsEngine, Display, "Loading all {Assets} assets...", Assets.Num());
	}

	for (FAssetData& Map : Assets)
	{
		FSoftObjectPath AssetPath = Map.GetSoftObjectPath();
		AssetPath.LoadAsync({});
	}
}

static TArray<UObject*> LoadObjects(FStringView Params)
{
	TArray<UObject*> Objects;

	// E.g.
	// -assets=/BRRoot/BRRoot.BRRoot,/Game/Maps/FrontEnd
	// -assets=maps
	// -assets=all

	if (int32 Index = Params.Find(TEXT("-load=")); Index != INDEX_NONE)
	{
		check(!TEXT("'-load=...' is now '-assets=...'"));
		return Objects;
	}

	if (int32 Index = Params.Find(TEXT("-assets=")); Index == INDEX_NONE)
	{
		return Objects;
	}
	else
	{
		Params.RightChopInline(Index + 8);
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(LoadAssets);

	const TCHAR* It = Params.GetData();
	FStringView AssetString(It, FAsciiSet::FindFirstOrEnd(It, FAsciiSet(" ")) - It);
	UE_LOGFMT(LogPlainPropsEngine, Display, "Loading {AssetString}...", AssetString);

	if (AssetString == TEXT("maps"))
	{
		LoadObjectsAll(Objects, true);
	}
	else if (AssetString == TEXT("all"))
	{
		LoadObjectsAll(Objects);
	}
	else if (AssetString == TEXT("test"))
	{
		LoadObjectsTest(Objects);
	}
	else if (AssetString.StartsWith(TEXT("file:")))
	{
		LoadObjectsFile(Objects, AssetString);
	}
	else
	{
		LoadObjectsString(Objects, AssetString);
	}


	FlushAsyncOperations(TEXT("InitialFlush"));
	return Objects;
}

static FName GenerateDroppedPackageName(FName Name, int32 NewNumber = INDEX_NONE)
{
	if (NewNumber == INDEX_NONE)
	{
		return MakeUniqueObjectName(nullptr, UPackage::StaticClass(), NAME_TrashedPackage);
	}
	// Transform /Game/Package_01 which is represented as "/Game/Package" and number 1 into being
	// represented as "/Game/Package_01" and number 0, so that number 0 can be replace by the new number.
	// This works for packages named: /Game/Package_01, /Game/Package_02, ..., /Game/Package_10
	if (Name.GetNumber())
	{
		Name = FName(*Name.ToString(), 0);
	}
	return FName(Name, NewNumber + 1);
}

// Code inspired by UPackageTools::ReloadPackages
static void DropPackages(TArray<UPackage*>&& Packages, int32 NewNumber)
{
	// Silence benign per package warning "FPathExistence failed to gather correct capitalization" warning per package.
	// It is triggered from BP->ClearEditorReferences() that forces an AR scan and the GetFilenameOnDisk with the sandbox 
	// active does not match the original GetFilenameOnDisk path cached on boot.
	FSelfRegisteringExec::StaticExec(nullptr, TEXT("log LogAssetRegistry Error"), *GLog);
	ON_SCOPE_EXIT { FSelfRegisteringExec::StaticExec(nullptr, TEXT("log LogAssetRegistry Log"), *GLog); };

	FlushAsyncOperations(TEXT("DropPackages"));

	TArray<UObject*> AllObjects;
	TArray<UObject*> ObjectsInPackage;
	TArray<FName> NewNames;

	SortPackagesForReload(Packages);
	NewNames.Reserve(Packages.Num());
	AllObjects.Reserve(10*Packages.Num());
	for (UPackage* Package : Packages)
	{
		GetObjectsWithPackage(Package, ObjectsInPackage, EGetObjectsFlags::IncludeNestedObjects, RF_Transient, EInternalObjectFlags::Garbage);
		AllObjects.Append(ObjectsInPackage);
		FName NewName = GenerateDroppedPackageName(Package->GetFName(), NewNumber);
		NewNames.Add(NewName);
		UE_LOGFMT(LogPlainPropsEngine, Log, " Dropping package {Package} with {Num} objects => {NewName}",
			Package->GetFName(), ObjectsInPackage.Num(), NewName);
		ObjectsInPackage.Reset();
	}

	FCoreDelegates::CleanupUnloadingObjects.Broadcast(AllObjects);

#if WITH_EDITOR
	for (UObject* Obj : AllObjects)
	{
		// Asset manager can hold hard references to this object and prevent GC
		{
			const FPrimaryAssetId PrimaryAssetId = UAssetManager::Get().GetPrimaryAssetIdForObject(Obj);
			if (PrimaryAssetId.IsValid())
			{
				UAssetManager::Get().UnloadPrimaryAsset(PrimaryAssetId);
			}
		}

		if (UBlueprint* BP = Cast<UBlueprint>(Obj))
		{
			BP->ClearEditorReferences();

			// Remove from cached dependent lists.
			for (const TWeakObjectPtr<UBlueprint> Dependency : BP->CachedDependencies)
			{
				if (UBlueprint* ResolvedDependency = Dependency.Get())
				{
					ResolvedDependency->CachedDependents.Remove(BP);
				}
			}

			BP->CachedDependencies.Reset();

			// Remove from cached dependency lists.
			for (const TWeakObjectPtr<UBlueprint> Dependent : BP->CachedDependents)
			{
				if (UBlueprint* ResolvedDependent = Dependent.Get())
				{
					ResolvedDependent->CachedDependencies.Remove(BP);
				}
			}

			BP->CachedDependents.Reset();
		}
		else if (UBlueprintGeneratedClass* BPGC = Cast<UBlueprintGeneratedClass>(Obj))
		{
			FKismetEditorUtilities::OnBlueprintGeneratedClassUnloaded.Broadcast(BPGC);
		}
		// else if (UWorld* World = Cast<UWorld>(Obj))
		// {
		// 	if (World->bIsWorldInitialized)
		// 	{
		// 		World->CleanupWorld();
		// 	}
		// }
	}
#endif

	for (UObject* Obj : AllObjects)
	{
		Obj->SetFlags(RF_NewerVersionExists);
	}

	for (int32 I = 0; I < Packages.Num(); ++I)
	{
		Packages[I]->Rename(*NewNames[I].ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
		Packages[I]->SetFlags(RF_NewerVersionExists);
	}
}

// ALevelEntity::PreSaveFromRoot called during save requires a verse::level_entity
// that is created from PreRegisterAllComponents.
static void InitWorlds()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(InitWorlds);

	UE_LOGFMT(LogPlainPropsEngine, Display, "Init worlds...");

	// Code inspired by UCookOnTheFlyServer::ValidateSourcePackage
	FWorldInitializationValues IVS;
	IVS.AllowAudioPlayback(false);
	IVS.RequiresHitProxies(false);
	IVS.ShouldSimulatePhysics(false);
	IVS.EnableTraceCollision(true);
	IVS.SetTransactional(false);
	IVS.CreateWorldPartition(true);
	IVS.CreateAISystem(false);
	IVS.CreateNavigation(false);

	for (TObjectIterator<UWorld> It; It; ++It)
	{
		if (!It->bIsWorldInitialized)
		{
			UE_LOGFMT(LogPlainPropsEngine, Log, "Init world {World}...", It->GetFName());
			It->InitWorld(IVS);
			It->UpdateWorldComponents(true, true);
		}
	}
}

struct FScopedSandboxFile
{
	FScopedSandboxFile(const FString& SandboxDir)
	{
		Sandbox = FSandboxPlatformFile::Create(/*bEntireEngineWillUseThisSandbox*/ false);
		IPlatformFile& CurrentTop = FPlatformFileManager::Get().GetPlatformFile();
		if (Sandbox->Initialize(&CurrentTop, *FString::Printf(TEXT("-Sandbox=%s"), *SandboxDir)))
		{
			bInserted = FPlatformFileManager::Get().InsertPlatformFile(Sandbox.Get());
		}
		checkf(bInserted, TEXT("Failed to mount sandbox at %s"), *SandboxDir);
		UE_LOGFMT(LogPlainPropsEngine, Display, "Mounted sandbox at {Dir}", *Sandbox->GetSandboxDirectory());
	}

	~FScopedSandboxFile()
	{
		if (bInserted)
		{
			FPlatformFileManager::Get().RemovePlatformFile(Sandbox.Get());
		}
	}

	TUniquePtr<FSandboxPlatformFile> Sandbox;
	bool bInserted = false;
};

//////////////////////////////////////////////////////////////////////////

UTestPlainPropsCommandlet::UTestPlainPropsCommandlet(const FObjectInitializer& Init)
: Super(Init)
{}

int32 UTestPlainPropsCommandlet::Main(const FString& Params)
{
	using namespace PlainProps;
	using namespace PlainProps::UE;

	EBatchType BatchType = GetBatchTypeFromCommandLine();
	EBindMode Mode = GetBindModeFromCommandLine();

	TArray<UObject*> Objects = LoadObjects(Params);

	InitWorlds();
	SchemaBindAllTypes(Mode, BatchType);

	// Default roundtrip options
	ERoundtrip Options = ERoundtrip::PP | ERoundtrip::UPS | ERoundtrip::TPS;

	// For linker batches always load PP with either one of TPS or UPS as a base
	if (BatchType == EBatchType::Linker)
	{
		Options = (Params.Find("-ups") != INDEX_NONE) ?
			ERoundtrip::PP | ERoundtrip::UPS :
			ERoundtrip::PP | ERoundtrip::TPS;
	}

	// Parse roundtrip options
	if (Params.Find("-pp") != INDEX_NONE)
	{
		Options = ERoundtrip::PP | ERoundtrip::TextMemory;
	}
	if (Params.Find("-text") != INDEX_NONE)
	{
		Options |= ERoundtrip::TextMemory | ERoundtrip::TextStable;
	}

	if (Params.Find("-json") != INDEX_NONE)
	{
		Options |= ERoundtrip::JSON;
	}

	UE_LOGFMT(LogPlainPropsEngine, Display, "Starting roundtrip test...");

	// Roundtrip
	int32 Result;
	if (BatchType == EBatchType::Linker)
	{
		FLinkerRoundtrip Roundtrip;
		FScopedSandboxFile Sandbox(Roundtrip.Save(Objects, Options));
		Result = Roundtrip.LoadAndDiff(LinkerDiffFilter, DropPackages);
	}
	else
	{
		Result = RoundtripViaPlainBatch(Objects, Options);
	}
	
	TRACE_CPUPROFILER_EVENT_FLUSH();
	FPlatformMisc::RequestExit(true, TEXT("TestPlainProps"));
	UE_LOGFMT(LogPlainPropsEngine, Display, "Done!");
	return Result;
}



////////////////////////////////////////////////////////////////////////////////
UResavePlainPropsCommandlet::UResavePlainPropsCommandlet(const FObjectInitializer& Init)
: Super(Init)
{
}

////////////////////////////////////////////////////////////////////////////////
int32 UResavePlainPropsCommandlet::Main(const FString& Params)
{
	using namespace PlainProps;
	using namespace PlainProps::UE;

	EResave Options{};
	if (Params.Find("-text") != INDEX_NONE)
	{
		Options = EResave::Stringify | EResave::Yaml | EResave::Json;
	}
	if (Params.Find("-stringify") != INDEX_NONE)
	{
		Options |= EResave::Stringify;
	}
	if (Params.Find("-yaml") != INDEX_NONE)
	{
		Options |= EResave::Yaml;
	}
	if (Params.Find("-json") != INDEX_NONE)
	{
		Options |= EResave::Json;
	}

	InitWorlds();

	TArray<UObject*> Objects = LoadObjects(Params);

	EBindMode Mode = GetBindModeFromCommandLine();
	EBatchType BatchType = GetBatchTypeFromCommandLine();
	SchemaBindAllTypes(Mode, BatchType);

	return RoundtripSavePackages(MoveTemp(Objects), Options);
}
