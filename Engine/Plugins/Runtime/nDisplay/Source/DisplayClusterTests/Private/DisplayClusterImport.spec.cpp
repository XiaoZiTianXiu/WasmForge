// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DisplayClusterTestUtils.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorFactory.h"
#include "DisplayClusterRootActor.h"
#include "IDisplayClusterConfiguration.h"

#include "AssetImportTask.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

/**
 * Regression tests for UE-416698.
 *
 * UDisplayClusterConfiguratorFactory can create a new config and import a file. UFactory::ImportObject() took the
 * create-new path for it, so an import through this factory called FactoryCreateNew() with the root actor class and hit
 * check(Class->IsChildOf(UDisplayClusterBlueprint::StaticClass())), crashing the editor.
 */
namespace UE::DisplayCluster::ImportTest
{
	const TCHAR* const DestinationPath = TEXT("/Temp/DisplayClusterImportTest");
	const TCHAR* const NodeId = TEXT("Node_Imported");
	const TCHAR* const ViewportId = TEXT("VP_Imported");

	FString GetTestFileDir()
	{
		return FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("DisplayClusterImport"));
	}
}

BEGIN_DEFINE_SPEC(FDisplayClusterImportSpec, "DisplayCluster.Import", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	/** An .ndisplay file exported from a config built in code. */
	FString ConfigFile;

	/** A file with the .ndisplay extension that is not a config. */
	FString InvalidFile;

	/** Assets the test imported, deleted after it. */
	TArray<UObject*> ImportedAssets;

	/** Writes ConfigFile and InvalidFile. */
	void WriteTestFiles();

	/** Imports Filename the way a script does, with the given factory or, if it is null, the one AssetTools picks. */
	UAssetImportTask* Import(const FString& Filename, const FString& AssetName, UFactory* Factory);

END_DEFINE_SPEC(FDisplayClusterImportSpec)

void FDisplayClusterImportSpec::Define()
{
	using namespace UE::DisplayCluster::ImportTest;

	BeforeEach([this]()
	{
		WriteTestFiles();
	});

	AfterEach([this]()
	{
		for (UObject* Asset : ImportedAssets)
		{
			if (IsValid(Asset))
			{
				FAssetRegistryModule::AssetDeleted(Asset);
				DisplayClusterTestUtils::CleanUpAssetAndPackage(Asset);
			}
		}

		ImportedAssets.Reset();
		IFileManager::Get().DeleteDirectory(*GetTestFileDir(), /*RequireExists*/ false, /*Tree*/ true);
	});

	It("should import a config file through an explicit DisplayClusterConfiguratorFactory", [this]()
	{
		UAssetImportTask* Task = Import(ConfigFile, TEXT("ExplicitFactoryImport"), NewObject<UDisplayClusterConfiguratorFactory>());
		if (!Task)
		{
			return;
		}

		const TArray<UObject*>& Objects = Task->GetObjects();
		if (!TestEqual(TEXT("Imported objects"), Objects.Num(), 1))
		{
			return;
		}

		UDisplayClusterBlueprint* Blueprint = Cast<UDisplayClusterBlueprint>(Objects[0]);
		if (!TestNotNull(TEXT("The import is an nDisplay Blueprint"), Blueprint) || Blueprint == nullptr)
		{
			return;
		}

		UDisplayClusterConfigurationData* Config = Blueprint->GetOrLoadConfig();
		if (TestNotNull(TEXT("Imported config"), Config) && Config != nullptr)
		{
			TestNotNull(TEXT("Imported cluster node"), Config->GetNode(NodeId));
			TestNotNull(TEXT("Imported viewport"), Config->GetViewport(NodeId, ViewportId));
		}
	});

	It("should import a config file with no factory set, through DisplayClusterConfiguratorFactory", [this]()
	{
		TestTrue(TEXT("The reimport factory ranks below the import factory"),
			GetDefault<UDisplayClusterConfiguratorReimportFactory>()->ImportPriority < GetDefault<UDisplayClusterConfiguratorFactory>()->ImportPriority);

		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			UAssetImportTask* Task = Import(ConfigFile, TEXT("AutoFactoryImport"), /*Factory*/ nullptr);
			if (!Task || !TestEqual(FString::Printf(TEXT("Pass %d: imported objects"), Pass), Task->GetObjects().Num(), 1))
			{
				return;
			}

			UDisplayClusterBlueprint* Blueprint = Cast<UDisplayClusterBlueprint>(Task->GetObjects()[0]);
			if (!TestNotNull(FString::Printf(TEXT("Pass %d: the import is an nDisplay Blueprint"), Pass), Blueprint) || Blueprint == nullptr)
			{
				return;
			}

			UDisplayClusterConfigurationData* Config = Blueprint->GetOrLoadConfig();
			TestNotNull(FString::Printf(TEXT("Pass %d: imported cluster node"), Pass), Config ? Config->GetNode(NodeId) : nullptr);

			// Delete it before the next pass imports the same file to the same path again.
			FAssetRegistryModule::AssetDeleted(Blueprint);
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			ImportedAssets.Reset();
		}
	});

	It("should fail an import of a file that is not a config", [this]()
	{
		AddExpectedError(TEXT("Couldn't deserialize json file"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("No parser implemented for file"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedMessage(TEXT("Failed to import"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		if (UAssetImportTask* Task = Import(InvalidFile, TEXT("InvalidFileImport"), NewObject<UDisplayClusterConfiguratorFactory>()))
		{
			TestEqual(TEXT("Imported objects"), Task->GetObjects().Num(), 0);
		}
	});

	It("should fail FactoryCreateNew for a class other than an nDisplay Blueprint", [this]()
	{
		AddExpectedError(TEXT("Cannot create an nDisplay config of class"), EAutomationExpectedErrorFlags::Contains, 1);

		UDisplayClusterConfiguratorFactory* Factory = NewObject<UDisplayClusterConfiguratorFactory>();
		UPackage* Package = CreatePackage(*FPaths::Combine(DestinationPath, TEXT("WrongClass")));
		UObject* Result = Factory->FactoryCreateNew(ADisplayClusterRootActor::StaticClass(), Package, TEXT("WrongClass"), RF_Transient | RF_Public, nullptr, GWarn);
		TestNull(TEXT("FactoryCreateNew with the root actor class"), Result);

		DisplayClusterTestUtils::CleanUpPackage(Package);
	});
}

void FDisplayClusterImportSpec::WriteTestFiles()
{
	using namespace UE::DisplayCluster::ImportTest;

	const FString TestFileDir = GetTestFileDir();
	ConfigFile = FPaths::Combine(TestFileDir, TEXT("ImportTestConfig.ndisplay"));
	InvalidFile = FPaths::Combine(TestFileDir, TEXT("NotAConfig.ndisplay"));
	IFileManager::Get().MakeDirectory(*TestFileDir, /*Tree*/ true);

	TestTrue(TEXT("Invalid file written"), FFileHelper::SaveStringToFile(TEXT("This is not an nDisplay config."), *InvalidFile));

	UDisplayClusterBlueprint* SourceAsset = DisplayClusterTestUtils::CreateDisplayClusterAsset();
	if (!TestNotNull(TEXT("Source config asset"), SourceAsset) || SourceAsset == nullptr)
	{
		return;
	}

	UDisplayClusterConfigurationData* SourceConfig = SourceAsset->GetOrLoadConfig();
	if (TestNotNull(TEXT("Source config"), SourceConfig) && SourceConfig != nullptr)
	{
		UDisplayClusterConfigurationClusterNode* Node = DisplayClusterTestUtils::AddClusterNodeToCluster(SourceAsset, SourceConfig->Cluster, NodeId, /*bCallPostEditChange*/ false);
		if (TestNotNull(TEXT("Source cluster node"), Node) && Node != nullptr)
		{
			TestNotNull(TEXT("Source viewport"), DisplayClusterTestUtils::AddViewportToClusterNode(SourceAsset, Node, ViewportId, /*bCallPostEditChange*/ false));
		}

		FKismetEditorUtilities::CompileBlueprint(SourceAsset);
		SourceAsset->PrepareConfigForExport();
		TestTrue(TEXT("Config file written"), IDisplayClusterConfiguration::Get().SaveConfig(SourceAsset->GetOrLoadConfig(), ConfigFile));
	}

	FAssetRegistryModule::AssetDeleted(SourceAsset);
	DisplayClusterTestUtils::CleanUpAssetAndPackage(SourceAsset);
}

UAssetImportTask* FDisplayClusterImportSpec::Import(const FString& Filename, const FString& AssetName, UFactory* Factory)
{
	using namespace UE::DisplayCluster::ImportTest;

	UAssetImportTask* Task = NewObject<UAssetImportTask>();
	Task->Filename = Filename;
	Task->DestinationPath = DestinationPath;
	Task->DestinationName = AssetName;
	Task->bAutomated = true;
	Task->bSave = false;
	Task->bReplaceExisting = true;
	Task->Factory = Factory;

	// The import can collect garbage, and nothing else references the task.
	Task->AddToRoot();
	FAssetToolsModule::GetModule().Get().ImportAssetTasks({ Task });
	Task->RemoveFromRoot();

	// DisplayClusterTestUtils::CleanUpAssetAndPackage() expects both rooted, as CreateDisplayClusterAsset() leaves them.
	for (UObject* Asset : Task->GetObjects())
	{
		Asset->AddToRoot();
		Asset->GetPackage()->AddToRoot();
	}

	ImportedAssets.Append(Task->GetObjects());
	return Task;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
