// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestFiles.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests::AssetIO
{
	/** Owner of the writable-folder deny entry that the non-writable test adds */
	static const FName DenyListOwner(TEXT("DisplayClusterScriptAssetIOSpec"));

	static TArray<FString> GetSortedKeys(const TMap<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Map)
	{
		TArray<FString> Keys;
		Map.GenerateKeyArray(Keys);
		Keys.Sort();
		return Keys;
	}

	static TArray<FString> GetSortedKeys(const TMap<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Map)
	{
		TArray<FString> Keys;
		Map.GenerateKeyArray(Keys);
		Keys.Sort();
		return Keys;
	}

	static UDisplayClusterConfigurationCluster* GetCluster(UDisplayClusterBlueprint* Blueprint)
	{
		UDisplayClusterConfigurationData* ConfigData = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
		return ConfigData ? ConfigData->Cluster.Get() : nullptr;
	}

	static UDisplayClusterConfigurationCluster* GetCluster(ADisplayClusterRootActor* Stage)
	{
		UDisplayClusterConfigurationData* ConfigData = Stage ? Stage->GetConfigData() : nullptr;
		return ConfigData ? ConfigData->Cluster.Get() : nullptr;
	}
}

BEGIN_DEFINE_SPEC(FAssetIOScriptSpec, "DisplayCluster.Script.AssetIO", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;
	UDisplayClusterBlueprint* Blueprint = nullptr;
	UDisplayClusterBlueprint* ImportedBlueprint = nullptr;
	UWorld* World = nullptr;
	TArray<FString> TempFiles;

	/** Remembers a file for deletion after the test; returns it */
	FString TrackFile(const FString& FilePath);

	/** Imports an .ndisplay file into a new asset with the import factory's code path */
	UDisplayClusterBlueprint* ImportWithFactory(const FString& FilePath);

	/** Calls the function through a script frame and checks that it raises with a message containing ExpectedText and adds no transaction */
	void ExpectRaises(DisplayClusterScriptTestUtils::FScriptCallParams& Params, const FString& What, const FString& ExpectedText);

END_DEFINE_SPEC(FAssetIOScriptSpec)

FString FAssetIOScriptSpec::TrackFile(const FString& FilePath)
{
	if (FilePath.IsEmpty())
	{
		AddError(TEXT("A test file couldn't be written"));
	}
	else
	{
		TempFiles.Add(FilePath);
	}

	return FilePath;
}

UDisplayClusterBlueprint* FAssetIOScriptSpec::ImportWithFactory(const FString& FilePath)
{
	const FString AssetName = FString::Printf(TEXT("ScriptTestImport_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/%s"), *AssetName));
	if (Package == nullptr || Subsystem == nullptr)
	{
		AddError(TEXT("Couldn't create the package to import into"));
		return nullptr;
	}

	// Rooted like the packages of DisplayClusterTestUtils::CreateDisplayClusterAsset, so CleanUpAssetAndPackage's garbage
	// collection can't free the package before it is unloaded
	Package->AddToRoot();

	// UDisplayClusterConfiguratorFactory::FactoryCreateFile calls this
	return Subsystem->ImportAsset(Package, FName(*AssetName), FilePath);
}

void FAssetIOScriptSpec::ExpectRaises(DisplayClusterScriptTestUtils::FScriptCallParams& Params, const FString& What, const FString& ExpectedText)
{
	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);

	TestTrue(FString::Printf(TEXT("%s raises"), *What), bRaised);
	TestTrue(FString::Printf(TEXT("%s: the error '%s' contains '%s'"), *What, *Error, *ExpectedText), Error.Contains(ExpectedText));
	TestEqual(FString::Printf(TEXT("%s adds no transaction"), *What), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
}

void FAssetIOScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::Tests::AssetIO;
	using DisplayClusterScriptTestUtils::FScriptCallParams;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
		if (Subsystem == nullptr)
		{
			AddError(TEXT("The Configurator editor subsystem doesn't exist"));
		}
	});

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(DenyListOwner);

		if (ImportedBlueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(ImportedBlueprint);
			ImportedBlueprint = nullptr;
		}

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}

		DisplayClusterScriptTestFiles::DeleteTestFiles(TempFiles);
	});

	Describe("Every asset function", [this]()
	{
		It("raises for an asset that has no compiled config", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			// Never compiled, so it has no generated class and no config
			UDisplayClusterBlueprint* Uncompiled = NewObject<UDisplayClusterBlueprint>(GetTransientPackage(), NAME_None, RF_Transient);
			const FString MPCDIFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestMPCDIFile(TEXT("Uncompiled")));

			for (const TCHAR* FunctionName : { TEXT("ExportConfig"), TEXT("ExportConfigToString"), TEXT("ReimportConfig"), TEXT("ValidateConfig"), TEXT("ImportMPCDI") })
			{
				FScriptCallParams Params(Subsystem, FunctionName);
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Uncompiled);
				if (Params.GetFunction() != nullptr && Params.GetFunction()->FindPropertyByName(TEXT("FilePath")) != nullptr)
				{
					Params.Set<FString>(TEXT("FilePath"), MPCDIFile);
				}

				ExpectRaises(Params, FString::Printf(TEXT("%s with an uncompiled asset"), FunctionName), TEXT("has no config data"));
			}
		});
	});

	Describe("ExportConfig", [this]()
	{
		It("writes the .ndisplay file, records it as the export path, matches ExportConfigToString and adds no transaction", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			UDisplayClusterConfigurationData* ConfigData = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			if (Subsystem == nullptr || ConfigData == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			const FString FilePath = TrackFile(DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("Export"), TEXT("ndisplay")));
			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

			Subsystem->ExportConfig(Blueprint, FilePath);

			TestTrue(TEXT("The file exists"), FPaths::FileExists(FilePath));
			TestEqual(TEXT("PathToConfig is the export path"), ConfigData->PathToConfig, FilePath);

			FString FileText;
			TestTrue(TEXT("The file can be read"), FFileHelper::LoadFileToString(FileText, *FilePath));

			const FString ConfigString = Subsystem->ExportConfigToString(Blueprint);
			TestEqual(TEXT("ExportConfigToString returns the file's JSON"), ConfigString, FileText);
			TestTrue(TEXT("The JSON is an nDisplay config with the test nodes"), ConfigString.Contains(TEXT("\"nDisplay\"")) && ConfigString.Contains(TEXT("\"Node_1\"")));

			TestEqual(TEXT("Exporting adds no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
		});

		It("round-trips nodes, viewports and the primary node through the import factory", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 2);
			UDisplayClusterConfigurationCluster* SourceCluster = GetCluster(Blueprint);
			if (Subsystem == nullptr || SourceCluster == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			const FString FilePath = TrackFile(DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("RoundTrip"), TEXT("ndisplay")));
			Subsystem->ExportConfig(Blueprint, FilePath);

			ImportedBlueprint = ImportWithFactory(FilePath);
			UDisplayClusterConfigurationCluster* ImportedCluster = GetCluster(ImportedBlueprint);
			if (ImportedCluster == nullptr)
			{
				AddError(TEXT("The exported file couldn't be imported"));
				return;
			}

			TestEqual(TEXT("Same nodes"), GetSortedKeys(ImportedCluster->Nodes), GetSortedKeys(SourceCluster->Nodes));
			TestEqual(TEXT("Same primary node"), ImportedCluster->PrimaryNode.Id, SourceCluster->PrimaryNode.Id);

			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& SourceNode : SourceCluster->Nodes)
			{
				const UDisplayClusterConfigurationClusterNode* ImportedNode = ImportedCluster->Nodes.FindRef(SourceNode.Key);
				if (ImportedNode == nullptr || SourceNode.Value == nullptr)
				{
					AddError(FString::Printf(TEXT("Node %s wasn't imported"), *SourceNode.Key));
					continue;
				}

				TestEqual(FString::Printf(TEXT("Same viewports on %s"), *SourceNode.Key), GetSortedKeys(ImportedNode->Viewports), GetSortedKeys(SourceNode.Value->Viewports));
			}

			UDisplayClusterConfigurationData* ImportedConfig = ImportedBlueprint ? ImportedBlueprint->GetOrLoadConfig() : nullptr;
			if (ImportedConfig != nullptr)
			{
				TestEqual(TEXT("The import path is the exported file"), ImportedConfig->ImportedPath, FilePath);
			}
		});

		It("raises for a null asset, a cluster without a primary node, an empty path and an unwritable path", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			UDisplayClusterConfigurationCluster* Cluster = GetCluster(Blueprint);
			if (Subsystem == nullptr || Cluster == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			const FString FilePath = TrackFile(DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("ExportRaise"), TEXT("ndisplay")));

			{
				FScriptCallParams Params(Subsystem, TEXT("ExportConfig"));
				Params.Set<FString>(TEXT("FilePath"), FilePath);
				ExpectRaises(Params, TEXT("ExportConfig with a null asset"), TEXT("Blueprint is null"));
			}

			{
				FScriptCallParams Params(Subsystem, TEXT("ExportConfig"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), TEXT(""));
				ExpectRaises(Params, TEXT("ExportConfig with an empty path"), TEXT("FilePath is empty"));
			}

			{
				// A directory can't be created where a file exists
				const FString NotADirectory = TrackFile(DisplayClusterScriptTestFiles::WriteTestTextFile(TEXT("NotADirectory"), TEXT("txt"), TEXT("file")));

				// In case the platform creates the directory after all, the write itself fails and logs
				AddExpectedMessagePlain(TEXT("Couldn't save data to file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

				FScriptCallParams Params(Subsystem, TEXT("ExportConfig"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), NotADirectory / TEXT("Export.ndisplay"));
				ExpectRaises(Params, TEXT("ExportConfig with an unwritable path"), TEXT("ExportConfig:"));
			}

			{
				Cluster->PrimaryNode.Id = TEXT("");

				FScriptCallParams Params(Subsystem, TEXT("ExportConfig"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), FilePath);
				ExpectRaises(Params, TEXT("ExportConfig without a primary node"), TEXT("no valid primary node"));
				TestFalse(TEXT("No file is written without a primary node"), FPaths::FileExists(FilePath));
			}
		});
	});

	Describe("ExportConfigToString", [this]()
	{
		It("raises for a null asset", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			FScriptCallParams Params(Subsystem, TEXT("ExportConfigToString"));
			ExpectRaises(Params, TEXT("ExportConfigToString with a null asset"), TEXT("Blueprint is null"));
		});
	});

	Describe("ReimportConfig", [this]()
	{
		It("re-reads the import path when FilePath is empty, resets what the file doesn't carry, and leaves no transaction", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			if (Subsystem == nullptr || Blueprint == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			const FString FilePath = TrackFile(DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("Reimport"), TEXT("ndisplay")));
			Subsystem->ExportConfig(Blueprint, FilePath);

			ImportedBlueprint = ImportWithFactory(FilePath);
			UDisplayClusterConfigurationData* ConfigData = ImportedBlueprint ? ImportedBlueprint->GetOrLoadConfig() : nullptr;
			if (ConfigData == nullptr || ConfigData->Cluster == nullptr)
			{
				AddError(TEXT("The exported file couldn't be imported"));
				return;
			}

			// Edits the file doesn't know about
			ConfigData->Cluster->PrimaryNode.Id = TEXT("Node_1");
			ConfigData->StageSettings.bEnableInnerFrustums = false;

			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			Subsystem->ReimportConfig(ImportedBlueprint, TEXT(""));

			UDisplayClusterConfigurationData* NewConfigData = ImportedBlueprint->GetOrLoadConfig();
			if (NewConfigData == nullptr || NewConfigData->Cluster == nullptr)
			{
				AddError(TEXT("The asset has no config after the reimport"));
				return;
			}

			TestEqual(TEXT("The topology is re-read from the file"), NewConfigData->Cluster->PrimaryNode.Id, FString(TEXT("Node_0")));
			TestTrue(TEXT("Stage settings go back to defaults, as documented"), NewConfigData->StageSettings.bEnableInnerFrustums);
			TestEqual(TEXT("The import path is unchanged"), NewConfigData->ImportedPath, FilePath);
			TestEqual(TEXT("Reimporting adds no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
			TestFalse(TEXT("No transaction is left open"), GEditor != nullptr && GEditor->IsTransactionActive());
		});

		It("reads a new FilePath and records it as the import path", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			UDisplayClusterConfigurationCluster* SourceCluster = GetCluster(Blueprint);
			if (Subsystem == nullptr || SourceCluster == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			const FString FirstPath = TrackFile(DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("ReimportFirst"), TEXT("ndisplay")));
			Subsystem->ExportConfig(Blueprint, FirstPath);

			ImportedBlueprint = ImportWithFactory(FirstPath);
			if (GetCluster(ImportedBlueprint) == nullptr)
			{
				AddError(TEXT("The exported file couldn't be imported"));
				return;
			}

			// A second file with a third node
			if (DisplayClusterTestUtils::AddClusterNodeToCluster(Blueprint, SourceCluster, TEXT("Node_2"), false) == nullptr)
			{
				AddError(TEXT("Couldn't add a node to the source asset"));
				return;
			}

			const FString SecondPath = TrackFile(DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("ReimportSecond"), TEXT("ndisplay")));
			Subsystem->ExportConfig(Blueprint, SecondPath);

			Subsystem->ReimportConfig(ImportedBlueprint, SecondPath);

			UDisplayClusterConfigurationData* NewConfigData = ImportedBlueprint->GetOrLoadConfig();
			if (NewConfigData == nullptr || NewConfigData->Cluster == nullptr)
			{
				AddError(TEXT("The asset has no config after the reimport"));
				return;
			}

			TestTrue(TEXT("The new file's node is imported"), NewConfigData->Cluster->Nodes.Contains(TEXT("Node_2")));
			TestEqual(TEXT("The new file is the import path"), NewConfigData->ImportedPath, SecondPath);
		});

		It("raises for a null asset, no import path, a missing file and an unparsable file", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			if (Subsystem == nullptr || Blueprint == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			{
				FScriptCallParams Params(Subsystem, TEXT("ReimportConfig"));
				ExpectRaises(Params, TEXT("ReimportConfig with a null asset"), TEXT("Blueprint is null"));
			}

			{
				// Created with the factory, not imported
				FScriptCallParams Params(Subsystem, TEXT("ReimportConfig"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				ExpectRaises(Params, TEXT("ReimportConfig without an import path"), TEXT("wasn't imported from a file"));
			}

			{
				FScriptCallParams Params(Subsystem, TEXT("ReimportConfig"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("Missing"), TEXT("ndisplay")));
				ExpectRaises(Params, TEXT("ReimportConfig with a missing file"), TEXT("doesn't exist"));
			}

			{
				const FString BrokenFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestTextFile(TEXT("Unparsable"), TEXT("ndisplay"), TEXT("NOT_JSON_CONTENT {")));

				// The config loader logs why it failed
				AddExpectedMessagePlain(FPaths::GetBaseFilename(BrokenFile), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
				AddExpectedMessagePlain(TEXT("NOT_JSON_CONTENT"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

				FScriptCallParams Params(Subsystem, TEXT("ReimportConfig"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), BrokenFile);
				ExpectRaises(Params, TEXT("ReimportConfig with an unparsable file"), TEXT("couldn't parse"));
			}
		});
	});

	Describe("ImportMPCDI", [this]()
	{
		It("creates a node and viewport per region with the MPCDI policy, in one undoable transaction that includes placed stages", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			World = DisplayClusterTestUtils::CreateWorld();
			ADisplayClusterRootActor* Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
			UDisplayClusterConfigurationCluster* AssetCluster = GetCluster(Blueprint);
			UDisplayClusterConfigurationCluster* StageCluster = GetCluster(Stage);
			if (Subsystem == nullptr || AssetCluster == nullptr || StageCluster == nullptr)
			{
				AddError(TEXT("The test asset or stage couldn't be created"));
				return;
			}

			const FString MPCDIFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestMPCDIFile(TEXT("Import")));
			FString ExpectedFileParameter = MPCDIFile;
			FPaths::NormalizeFilename(ExpectedFileParameter);

			const FString RegionA = DisplayClusterScriptTestFiles::MPCDIRegionIds[0];
			const FString RegionB = DisplayClusterScriptTestFiles::MPCDIRegionIds[1];
			const TArray<FString> RegionIds = { RegionA, RegionB };

			TArray<FString> ReturnedNodeIds;

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, MPCDIFile, &ReturnedNodeIds]()
				{
					ReturnedNodeIds = Subsystem->ImportMPCDI(Blueprint, MPCDIFile, FDisplayClusterMPCDIImportOptions());
				},
				[this, AssetCluster, StageCluster, RegionIds]()
				{
					for (const FString& RegionId : RegionIds)
					{
						const FString NodeId = RegionId + TEXT("_Node");
						TestFalse(FString::Printf(TEXT("Undo removed %s from the asset"), *NodeId), AssetCluster->Nodes.Contains(NodeId));
						TestFalse(FString::Printf(TEXT("Undo removed %s from the stage"), *NodeId), StageCluster->Nodes.Contains(NodeId));
					}
					TestTrue(TEXT("Undo kept the existing node"), AssetCluster->Nodes.Contains(TEXT("Node_0")));
				},
				[this, AssetCluster, StageCluster, RegionIds, ExpectedFileParameter]()
				{
					TSet<FString> Hosts;
					for (const FString& RegionId : RegionIds)
					{
						const FString NodeId = RegionId + TEXT("_Node");
						const FString ViewportId = RegionId + TEXT("_Viewport");

						const UDisplayClusterConfigurationClusterNode* Node = AssetCluster->Nodes.FindRef(NodeId);
						const UDisplayClusterConfigurationViewport* Viewport = Node ? Node->Viewports.FindRef(ViewportId).Get() : nullptr;
						if (Viewport == nullptr)
						{
							AddError(FString::Printf(TEXT("The asset has no %s with viewport %s"), *NodeId, *ViewportId));
							continue;
						}

						Hosts.Add(Node->Host);

						const FDisplayClusterConfigurationProjection& Policy = Viewport->ProjectionPolicy;
						TestEqual(FString::Printf(TEXT("%s uses the mpcdi policy"), *ViewportId), Policy.Type, FString(TEXT("mpcdi")));
						TestEqual(FString::Printf(TEXT("%s file"), *ViewportId), Policy.Parameters.FindRef(TEXT("file")), ExpectedFileParameter);
						TestEqual(FString::Printf(TEXT("%s buffer"), *ViewportId), Policy.Parameters.FindRef(TEXT("buffer")), FString(DisplayClusterScriptTestFiles::MPCDIBufferId));
						TestEqual(FString::Printf(TEXT("%s region"), *ViewportId), Policy.Parameters.FindRef(TEXT("region")), RegionId);
						TestEqual(FString::Printf(TEXT("%s covers the region's resolution"), *ViewportId), Viewport->Region.W, 960);

						const UDisplayClusterConfigurationClusterNode* StageNode = StageCluster->Nodes.FindRef(NodeId);
						const UDisplayClusterConfigurationViewport* StageViewport = StageNode ? StageNode->Viewports.FindRef(ViewportId).Get() : nullptr;
						if (StageViewport == nullptr)
						{
							AddError(FString::Printf(TEXT("The placed stage has no %s with viewport %s"), *NodeId, *ViewportId));
							continue;
						}

						TestEqual(FString::Printf(TEXT("The stage's %s uses the mpcdi policy"), *ViewportId), StageViewport->ProjectionPolicy.Type, FString(TEXT("mpcdi")));
					}

					TestTrue(TEXT("Host addresses start at 127.0.0.1 and increment"), Hosts.Contains(TEXT("127.0.0.1")) && Hosts.Contains(TEXT("127.0.0.2")));
				});

			TArray<FString> SortedNodeIds = ReturnedNodeIds;
			SortedNodeIds.Sort();
			TestEqual(TEXT("ImportMPCDI returns the node ids"), SortedNodeIds, TArray<FString>({ RegionA + TEXT("_Node"), RegionB + TEXT("_Node") }));

			TestTrue(TEXT("The transaction records the placed stage's cluster (Multi-User replicates it)"),
				DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(StageCluster));
		});

		It("raises for a null asset, a missing or corrupt file, an unknown component, a bad host address and a non-writable folder", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			if (Subsystem == nullptr || Blueprint == nullptr)
			{
				AddError(TEXT("The test asset couldn't be created"));
				return;
			}

			const FString MPCDIFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestMPCDIFile(TEXT("ImportRaise")));

			{
				FScriptCallParams Params(Subsystem, TEXT("ImportMPCDI"));
				Params.Set<FString>(TEXT("FilePath"), MPCDIFile);
				ExpectRaises(Params, TEXT("ImportMPCDI with a null asset"), TEXT("Blueprint is null"));
			}

			{
				FScriptCallParams Params(Subsystem, TEXT("ImportMPCDI"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("Missing"), TEXT("mpcdi")));
				ExpectRaises(Params, TEXT("ImportMPCDI with a missing file"), TEXT("doesn't exist"));
			}

			{
				const FString CorruptFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestTextFile(TEXT("Corrupt"), TEXT("mpcdi"), TEXT("not a zip archive")));

				// The MPCDI loader logs why it failed
				AddExpectedMessagePlain(TEXT("MPCDI file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

				FScriptCallParams Params(Subsystem, TEXT("ImportMPCDI"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), CorruptFile);
				ExpectRaises(Params, TEXT("ImportMPCDI with a corrupt file"), TEXT("can't be read"));
			}

			{
				FDisplayClusterMPCDIImportOptions Options;
				Options.ParentComponentName = TEXT("NoSuchComponent");

				FScriptCallParams Params(Subsystem, TEXT("ImportMPCDI"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), MPCDIFile);
				Params.Set<FDisplayClusterMPCDIImportOptions>(TEXT("Options"), Options);
				ExpectRaises(Params, TEXT("ImportMPCDI with an unknown component"), TEXT("NoSuchComponent"));
			}

			{
				FDisplayClusterMPCDIImportOptions Options;
				Options.FirstHostAddress = TEXT("not-an-address");

				FScriptCallParams Params(Subsystem, TEXT("ImportMPCDI"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), MPCDIFile);
				Params.Set<FDisplayClusterMPCDIImportOptions>(TEXT("Options"), Options);
				ExpectRaises(Params, TEXT("ImportMPCDI with a host address that isn't IPv4"), TEXT("isn't an IPv4 address"));
			}

			{
				IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(DenyListOwner, *Blueprint->GetPackage()->GetName());

				FScriptCallParams Params(Subsystem, TEXT("ImportMPCDI"));
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("FilePath"), MPCDIFile);
				Params.Set<FDisplayClusterMPCDIImportOptions>(TEXT("Options"), FDisplayClusterMPCDIImportOptions());
				ExpectRaises(Params, TEXT("ImportMPCDI into a non-writable folder"), TEXT("isn't writable"));

				IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(DenyListOwner);
			}

			UDisplayClusterConfigurationCluster* Cluster = GetCluster(Blueprint);
			TestTrue(TEXT("Nothing was imported"), Cluster != nullptr && Cluster->Nodes.Num() == 1);
		});
	});

	Describe("GetMPCDIRegions", [this]()
	{
		It("lists every buffer region with its resolution, position and size, and adds no transaction", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			const FString MPCDIFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestMPCDIFile(TEXT("Regions")));
			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

			TArray<FDisplayClusterMPCDIRegion> Regions = Subsystem->GetMPCDIRegions(MPCDIFile);
			Regions.Sort([](const FDisplayClusterMPCDIRegion& A, const FDisplayClusterMPCDIRegion& B) { return A.RegionId < B.RegionId; });

			if (!TestEqual(TEXT("Both regions are listed"), Regions.Num(), 2))
			{
				return;
			}

			for (int32 Index = 0; Index < Regions.Num(); ++Index)
			{
				const FDisplayClusterMPCDIRegion& Region = Regions[Index];
				TestEqual(TEXT("Buffer id"), Region.BufferId, FString(DisplayClusterScriptTestFiles::MPCDIBufferId));
				TestEqual(TEXT("Region id"), Region.RegionId, FString(DisplayClusterScriptTestFiles::MPCDIRegionIds[Index]));
				TestEqual(TEXT("Resolution in pixels"), Region.Resolution, FIntPoint(960, 1080));
				TestTrue(TEXT("Normalized size"), Region.Size.Equals(FVector2D(0.5, 1.0), UE_KINDA_SMALL_NUMBER));
				TestTrue(TEXT("Normalized position"), Region.Position.Equals(FVector2D(0.5 * Index, 0.0), UE_KINDA_SMALL_NUMBER));
			}

			TestEqual(TEXT("Reading regions adds no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
		});

		It("raises for a missing or corrupt file", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			{
				FScriptCallParams Params(Subsystem, TEXT("GetMPCDIRegions"));
				Params.Set<FString>(TEXT("FilePath"), DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("Missing"), TEXT("mpcdi")));
				ExpectRaises(Params, TEXT("GetMPCDIRegions with a missing file"), TEXT("doesn't exist"));
			}

			{
				FScriptCallParams Params(Subsystem, TEXT("GetMPCDIRegions"));
				Params.Set<FString>(TEXT("FilePath"), TEXT(""));
				ExpectRaises(Params, TEXT("GetMPCDIRegions with an empty path"), TEXT("doesn't exist"));
			}

			{
				const FString CorruptFile = TrackFile(DisplayClusterScriptTestFiles::WriteTestTextFile(TEXT("CorruptRegions"), TEXT("mpcdi"), TEXT("not a zip archive")));
				AddExpectedMessagePlain(TEXT("MPCDI file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

				FScriptCallParams Params(Subsystem, TEXT("GetMPCDIRegions"));
				Params.Set<FString>(TEXT("FilePath"), CorruptFile);
				ExpectRaises(Params, TEXT("GetMPCDIRegions with a corrupt file"), TEXT("can't be read"));
			}
		});
	});
}

#endif
