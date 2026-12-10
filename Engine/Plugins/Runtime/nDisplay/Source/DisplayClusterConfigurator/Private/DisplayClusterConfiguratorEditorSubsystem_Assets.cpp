// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterScriptErrors.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "Containers/DisplayClusterWarpContainers.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorUtils.h"
#include "DisplayClusterRootActor.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "IAssetTools.h"
#include "IDisplayClusterWarp.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "MPCDI/DisplayClusterConfiguratorMPCDIImporter.h"
#include "Misc/DisplayClusterHelpers.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "Validation/DisplayClusterConfigEditorValidator.h"

#define LOCTEXT_NAMESPACE "DisplayClusterConfiguratorEditorSubsystem"

namespace UE::DisplayClusterConfigurator::AssetScript
{
	using UE::DisplayCluster::Script::RaiseError;

	/** The asset's config, or null (with an error raised) when the asset is null or has no compiled config */
	static UDisplayClusterConfigurationData* GetConfigOrRaise(UDisplayClusterBlueprint* Blueprint, const TCHAR* FunctionName)
	{
		if (Blueprint == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: Blueprint is null"), FunctionName));
			return nullptr;
		}

		UDisplayClusterConfigurationData* ConfigData = Blueprint->GetGeneratedClass() ? Blueprint->GetOrLoadConfig() : nullptr;
		if (ConfigData == nullptr || ConfigData->Cluster == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: %s has no config data. Compile the asset and try again"), FunctionName, *Blueprint->GetPathName()));
			return nullptr;
		}

		return ConfigData;
	}

	/** Full path of an MPCDI or other projection resource file, resolved as the projection policies resolve it; empty if it doesn't exist */
	static FString ResolveResourceFile(const FString& FilePath)
	{
		if (FilePath.TrimStartAndEnd().IsEmpty())
		{
			return FString();
		}

		const FString FullPath = DisplayClusterHelpers::filesystem::GetFullPathForConfigResource(FilePath);
		return (!FullPath.IsEmpty() && FPaths::FileExists(FullPath)) ? FullPath : FString();
	}

	/** Reads the buffers and regions of an MPCDI file; raises and returns false if the file is missing or can't be parsed */
	static bool ReadMPCDIFileOrRaise(const FString& FilePath, const TCHAR* FunctionName, FString& OutFullPath, TMap<FString, TMap<FString, FDisplayClusterWarpMPCDIAttributes>>& OutStructure)
	{
		OutFullPath = ResolveResourceFile(FilePath);
		if (OutFullPath.IsEmpty())
		{
			RaiseError(FString::Printf(TEXT("%s: the MPCDI file '%s' doesn't exist"), FunctionName, *FilePath));
			return false;
		}

		if (!IDisplayClusterWarp::Get().ReadMPCDFileStructure(OutFullPath, OutStructure))
		{
			RaiseError(FString::Printf(TEXT("%s: the MPCDI file '%s' can't be read or parsed"), FunctionName, *OutFullPath));
			return false;
		}

		return true;
	}

	/** Stages of the asset placed in loaded editor (non-PIE) worlds */
	static TArray<ADisplayClusterRootActor*> GetPlacedStages(UDisplayClusterBlueprint* Blueprint)
	{
		TArray<ADisplayClusterRootActor*> Stages;

		UClass* GeneratedClass = Blueprint->GetGeneratedClass();
		UObject* DefaultObject = GeneratedClass ? GeneratedClass->GetDefaultObject(false) : nullptr;
		if (DefaultObject == nullptr)
		{
			return Stages;
		}

		TArray<UObject*> Instances;
		DefaultObject->GetArchetypeInstances(Instances);

		for (UObject* Instance : Instances)
		{
			ADisplayClusterRootActor* Stage = Cast<ADisplayClusterRootActor>(Instance);
			if (Stage == nullptr || !IsValid(Stage) || Stage->IsTemplate())
			{
				continue;
			}

			const UWorld* World = Stage->GetWorld();
			if (World == nullptr || World->WorldType == EWorldType::PIE)
			{
				continue;
			}

			Stages.Add(Stage);
		}

		return Stages;
	}

	/** Records the stage's config objects in the open transaction before the asset change reaches them */
	static void ModifyStageConfig(ADisplayClusterRootActor* Stage)
	{
		Stage->Modify();

		UDisplayClusterConfigurationData* ConfigData = Stage->GetConfigData();
		if (ConfigData == nullptr)
		{
			return;
		}

		ConfigData->Modify();

		UDisplayClusterConfigurationCluster* Cluster = ConfigData->Cluster;
		if (Cluster == nullptr)
		{
			return;
		}

		Cluster->Modify();
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : Cluster->Nodes)
		{
			if (UDisplayClusterConfigurationClusterNode* NodeObject = Node.Value.Get())
			{
				NodeObject->Modify();
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : NodeObject->Viewports)
				{
					if (UDisplayClusterConfigurationViewport* ViewportObject = Viewport.Value.Get())
					{
						ViewportObject->Modify();
					}
				}
			}
		}
	}

	/** Converts an Options component name to the importer's FName; empty means none */
	static FName ToComponentName(const FString& ComponentName)
	{
		const FString Trimmed = ComponentName.TrimStartAndEnd();
		return Trimmed.IsEmpty() ? NAME_None : FName(*Trimmed);
	}
}

void UDisplayClusterConfiguratorEditorSubsystem::ExportConfig(UDisplayClusterBlueprint* Blueprint, const FString& FilePath)
{
	using namespace UE::DisplayClusterConfigurator::AssetScript;

	UDisplayClusterConfigurationData* ConfigData = GetConfigOrRaise(Blueprint, TEXT("ExportConfig"));
	if (ConfigData == nullptr)
	{
		return;
	}

	// The editor's Export command has the same requirement (FDisplayClusterConfiguratorBlueprintEditor::CanExportConfig)
	const FString& PrimaryNodeId = ConfigData->Cluster->PrimaryNode.Id;
	if (PrimaryNodeId.IsEmpty() || !ConfigData->Cluster->Nodes.Contains(PrimaryNodeId))
	{
		RaiseError(FString::Printf(TEXT("ExportConfig: %s has no valid primary node. Set one with set_primary_node"), *Blueprint->GetPathName()));
		return;
	}

	const FString TrimmedPath = FilePath.TrimStartAndEnd();
	if (TrimmedPath.IsEmpty())
	{
		RaiseError(TEXT("ExportConfig: FilePath is empty"));
		return;
	}

	// Relative paths are relative to the project directory
	const FString FullPath = FPaths::IsRelative(TrimmedPath) ? FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TrimmedPath) : FPaths::ConvertRelativePathToFull(TrimmedPath);
	const FString Directory = FPaths::GetPath(FullPath);
	if (Directory.IsEmpty() || !IFileManager::Get().MakeDirectory(*Directory, true))
	{
		RaiseError(FString::Printf(TEXT("ExportConfig: can't create the directory of '%s'"), *FullPath));
		return;
	}

	// Same steps as the editor's Export (FDisplayClusterConfiguratorBlueprintEditor::SaveToFile)
	Blueprint->PrepareConfigForExport();
	if (!SaveConfig(ConfigData, FullPath))
	{
		RaiseError(FString::Printf(TEXT("ExportConfig: couldn't write '%s'"), *FullPath));
		return;
	}

	Blueprint->SetConfigPath(FullPath);
}

FString UDisplayClusterConfiguratorEditorSubsystem::ExportConfigToString(UDisplayClusterBlueprint* Blueprint)
{
	using namespace UE::DisplayClusterConfigurator::AssetScript;

	UDisplayClusterConfigurationData* ConfigData = GetConfigOrRaise(Blueprint, TEXT("ExportConfigToString"));
	if (ConfigData == nullptr)
	{
		return FString();
	}

	Blueprint->PrepareConfigForExport();

	FString ConfigString;
	if (!ConfigAsString(ConfigData, ConfigString))
	{
		RaiseError(FString::Printf(TEXT("ExportConfigToString: couldn't serialize the config of %s"), *Blueprint->GetPathName()));
		return FString();
	}

	return ConfigString;
}

void UDisplayClusterConfiguratorEditorSubsystem::ReimportConfig(UDisplayClusterBlueprint* Blueprint, const FString& FilePath)
{
	using namespace UE::DisplayClusterConfigurator::AssetScript;

	UDisplayClusterConfigurationData* ConfigData = GetConfigOrRaise(Blueprint, TEXT("ReimportConfig"));
	if (ConfigData == nullptr)
	{
		return;
	}

	const FString RequestedPath = FilePath.TrimStartAndEnd().IsEmpty() ? ConfigData->ImportedPath.TrimStartAndEnd() : FilePath.TrimStartAndEnd();
	if (RequestedPath.IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("ReimportConfig: %s wasn't imported from a file. Pass the .ndisplay file to read"), *Blueprint->GetPathName()));
		return;
	}

	// Resolved as IDisplayClusterConfiguration::LoadConfig resolves it
	const FString ResolvedPath = FPaths::IsRelative(RequestedPath) ? DisplayClusterHelpers::filesystem::GetFullPathForConfig(RequestedPath) : RequestedPath;
	if (!FPaths::FileExists(ResolvedPath))
	{
		RaiseError(FString::Printf(TEXT("ReimportConfig: the file '%s' doesn't exist"), *ResolvedPath));
		return;
	}

	// Replaces the config and recompiles the asset, which reinstances its placed stages; also sets ImportedPath and PathToConfig
	if (ReloadConfig(Blueprint, ResolvedPath) == nullptr)
	{
		RaiseError(FString::Printf(TEXT("ReimportConfig: couldn't parse '%s' as an nDisplay config"), *ResolvedPath));
	}
}

TArray<FDisplayClusterConfigValidationMessage> UDisplayClusterConfiguratorEditorSubsystem::ValidateConfig(UDisplayClusterBlueprint* Blueprint)
{
	using namespace UE::DisplayClusterConfigurator::AssetScript;

	if (GetConfigOrRaise(Blueprint, TEXT("ValidateConfig")) == nullptr)
	{
		return {};
	}

	return UE::DisplayClusterConfigurator::Validation::ValidateBlueprintConfig(Blueprint);
}

TArray<FString> UDisplayClusterConfiguratorEditorSubsystem::ImportMPCDI(UDisplayClusterBlueprint* Blueprint, const FString& FilePath, const FDisplayClusterMPCDIImportOptions& Options)
{
	using namespace UE::DisplayClusterConfigurator::AssetScript;

	UDisplayClusterConfigurationData* ConfigData = GetConfigOrRaise(Blueprint, TEXT("ImportMPCDI"));
	if (ConfigData == nullptr)
	{
		return {};
	}

	if (Blueprint->SimpleConstructionScript == nullptr)
	{
		RaiseError(FString::Printf(TEXT("ImportMPCDI: %s has no components"), *Blueprint->GetPathName()));
		return {};
	}

	const FString PackageName = Blueprint->GetPackage()->GetName();
	if (!IAssetTools::Get().AllPassWritableFolderFilter({ PackageName }))
	{
		RaiseError(FString::Printf(TEXT("ImportMPCDI: the folder of %s isn't writable"), *PackageName));
		return {};
	}

	FString FullPath;
	TMap<FString, TMap<FString, FDisplayClusterWarpMPCDIAttributes>> MPCDIStructure;
	if (!ReadMPCDIFileOrRaise(FilePath, TEXT("ImportMPCDI"), FullPath, MPCDIStructure))
	{
		return {};
	}

	FDisplayClusterConfiguratorMPCDIImporterParams ImportParams;
	ImportParams.ParentComponentName = ToComponentName(Options.ParentComponentName);
	ImportParams.ViewPointComponentName = ToComponentName(Options.ViewPointComponentName);
	ImportParams.OriginComponentName = ToComponentName(Options.OriginComponentName);
	ImportParams.bIncrementHostIPAddress = Options.bIncrementHostAddress;
	ImportParams.bCreateStageGeometryComponents = Options.bCreateStageGeometry;

	struct FNamedComponent
	{
		const TCHAR* OptionName;
		FName ComponentName;
	};

	const FNamedComponent NamedComponents[] =
	{
		{ TEXT("ParentComponentName"), ImportParams.ParentComponentName },
		{ TEXT("ViewPointComponentName"), ImportParams.ViewPointComponentName },
		{ TEXT("OriginComponentName"), ImportParams.OriginComponentName },
	};

	for (const FNamedComponent& NamedComponent : NamedComponents)
	{
		if (!NamedComponent.ComponentName.IsNone() && !FDisplayClusterConfiguratorMPCDIImporter::HasBlueprintSceneComponent(Blueprint, NamedComponent.ComponentName))
		{
			RaiseError(FString::Printf(TEXT("ImportMPCDI: Options.%s names component '%s', which %s doesn't have"),
				NamedComponent.OptionName, *NamedComponent.ComponentName.ToString(), *Blueprint->GetPathName()));
			return {};
		}
	}

	if (!FIPv4Address::Parse(Options.FirstHostAddress.TrimStartAndEnd(), ImportParams.HostStartingIPAddress))
	{
		RaiseError(FString::Printf(TEXT("ImportMPCDI: Options.FirstHostAddress '%s' isn't an IPv4 address"), *Options.FirstHostAddress));
		return {};
	}

	TArray<FString> ClusterNodeIds;
	bool bImported = false;
	{
		FScopedTransaction Transaction(LOCTEXT("ImportMPCDI", "Import MPCDI"), !GIsTransacting);

		// The importer edits these objects; some of its edits use non-transactable property handles
		Blueprint->Modify();
		Blueprint->SimpleConstructionScript->Modify();
		ConfigData->Modify();
		ConfigData->Cluster->Modify();

		const TArray<ADisplayClusterRootActor*> Stages = GetPlacedStages(Blueprint);
		for (ADisplayClusterRootActor* Stage : Stages)
		{
			ModifyStageConfig(Stage);
		}

		bImported = FDisplayClusterConfiguratorMPCDIImporter::ImportMPCDIIntoBlueprint(FullPath, Blueprint, ImportParams, &ClusterNodeIds);

		// As the Config Editor does after an import. The generated class is updated when the asset is next compiled.
		FDisplayClusterConfiguratorUtils::MarkDisplayClusterBlueprintAsModified(Blueprint, true);
		Blueprint->MarkPackageDirty();

		// Placed stages pick up the new nodes, viewports and screens in the same transaction
		for (ADisplayClusterRootActor* Stage : Stages)
		{
			// Through AActor, where it is public
			static_cast<AActor*>(Stage)->RerunConstructionScripts();
		}
	}

	if (!bImported)
	{
		RaiseError(FString::Printf(TEXT("ImportMPCDI: some regions of '%s' couldn't be imported (see the log). Undo removes the regions that were imported"), *FullPath));
		return {};
	}

	return ClusterNodeIds;
}

TArray<FDisplayClusterMPCDIRegion> UDisplayClusterConfiguratorEditorSubsystem::GetMPCDIRegions(const FString& FilePath)
{
	using namespace UE::DisplayClusterConfigurator::AssetScript;

	FString FullPath;
	TMap<FString, TMap<FString, FDisplayClusterWarpMPCDIAttributes>> MPCDIStructure;
	if (!ReadMPCDIFileOrRaise(FilePath, TEXT("GetMPCDIRegions"), FullPath, MPCDIStructure))
	{
		return {};
	}

	TArray<FDisplayClusterMPCDIRegion> Regions;
	for (const TPair<FString, TMap<FString, FDisplayClusterWarpMPCDIAttributes>>& Buffer : MPCDIStructure)
	{
		for (const TPair<FString, FDisplayClusterWarpMPCDIAttributes>& Region : Buffer.Value)
		{
			FDisplayClusterMPCDIRegion& OutRegion = Regions.AddDefaulted_GetRef();
			OutRegion.BufferId = Buffer.Key;
			OutRegion.RegionId = Region.Key;
			OutRegion.Resolution = Region.Value.Region.Resolution;
			OutRegion.Position = Region.Value.Region.Pos;
			OutRegion.Size = Region.Value.Region.Size;
		}
	}

	return Regions;
}

#undef LOCTEXT_NAMESPACE
