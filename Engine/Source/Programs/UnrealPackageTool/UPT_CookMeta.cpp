// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/Text.h"
#include "UnrealPackageTool.h"

#include "CookMetadata.h"
#include "HAL/FileManager.h"
// Undefine legacy macro that conflicts with function names in CLI11
#undef check

THIRD_PARTY_INCLUDES_START
#include "CLI/CLI.hpp"
THIRD_PARTY_INCLUDES_END

namespace UE::PackageTool
{

class FSubcommand_CookMeta : public FSubcommand
{
	FSharedParameters* Shared = nullptr;

	virtual void RegisterSubcommand(FSharedParameters* InShared, CLI::App* App) override;
	
	FString InputFilename;
	FString OutputFilename;

	bool bPlugins = false;
	bool bShaders = false;
	bool bAll = false;

	bool bShadersRaw = false;

	void Main();
};

FSubcommand_CookMeta GSubcommand_CookMeta;

void FSubcommand_CookMeta::RegisterSubcommand(FSharedParameters* InShared, CLI::App* App)
{
	CLI::App* Sub_CookMeta = App->add_subcommand("CookMeta", "Tools for operating on .ucookmeta files from cooked content.")
		->final_callback([this]() { Main(); })
		->require_subcommand();
	CLI::App* Sub_Dump = Sub_CookMeta->add_subcommand("Dump", "Dump the context of a ucookmeta file to text/json");

	Sub_Dump->add_option("--input,-i", "Path of input file to read from.")
		->each([this](const std::string& s) { InputFilename = ConvertPathParameter(s); })
		->required();

	Sub_Dump->add_option("--output,-o", "Path of output file to write to, otherwise writes to stdout.")
		->each([this](const std::string& s) { OutputFilename = ConvertPathParameter(s); });

	Sub_Dump->add_flag("--all,-a", bAll, "Dump all info, except large raw info tables");
	Sub_Dump->add_flag("--plugins,-p", bPlugins, "Dump information about plugins");
	Sub_Dump->add_flag("--shaders,-s", bShaders, "Include information about shaders in plugin info, requires --plugins");
	
	Sub_Dump->add_flag("--shaders-raw", bShadersRaw, "Dump VERY LARGE raw information about shaders. Not included in --all.");
}

void FSubcommand_CookMeta::Main()
{
	IFileManager& FM = IFileManager::Get();
	TUniquePtr<FArchive> Ar(FM.CreateFileReader(*InputFilename));
	if (!Ar)
	{
		throw CLI::Error("FailedToOpenInputFile", "Failed to open input file", 1);
	}

	UE::Cook::FCookMetadataState CookMeta;
	if (!CookMeta.Serialize(*Ar))
	{
		throw CLI::Error("FailedToReadInputFile", "Failed to deserialize input file", 1);
	}

	FStructuredOutput Out{OutputFilename.IsEmpty() ? CreateUnstructuredOutput() : CreateUnstructuredOutputFile(*OutputFilename)};
	FStructuredArchive::FRecord Root = Out->Open().EnterRecord();

	FString InvalidPluginString("INVALID");
	UE::Cook::ECookMetadataSizesPresent SizesPresent = CookMeta.GetSizesPresent();
	if (bPlugins || bAll)
	{ 
		FStructuredArchive::FRecord PluginsRecord = Root.EnterRecord(TEXT("PluginHierarchy"));
		UE::Cook::FCookMetadataPluginHierarchy P = CookMeta.GetPluginHierarchy();
		int32 NumRootPlugins = P.RootPlugins.Num();
		{
			FStructuredArchive::FArray Array = PluginsRecord.EnterArray(TEXT("RootPlugins"), NumRootPlugins);
			for (uint16 PluginIndex : P.RootPlugins)
			{
				if (P.PluginsEnabledAtCook.IsValidIndex(PluginIndex))
				{
					Array.EnterElement() << P.PluginsEnabledAtCook[PluginIndex].Name;
				}
				else
				{

					Array.EnterElement() << InvalidPluginString;
				}
			}
		}
		{
			int32 NumCustomFields = P.CustomFieldEntries.Num();
			FStructuredArchive::FArray Array = PluginsRecord.EnterArray(TEXT("CustomFields"), NumCustomFields);
			for (UE::Cook::FCookMetadataPluginHierarchy::FCustomFieldEntry& Entry : P.CustomFieldEntries)
			{
				FString TypeString = LexToString(Entry.Type);
				Array.EnterElement().EnterRecord() << SA_VALUE(TEXT("Name"), Entry.Name) << SA_VALUE(TEXT("Type"), TypeString);
			}
		}
		{ 
			int32 NumPlugins = P.PluginsEnabledAtCook.Num();
			FStructuredArchive::FArray Array = PluginsRecord.EnterArray(TEXT("Plugins"), NumPlugins);
			for (UE::Cook::FCookMetadataPluginEntry& Plugin : P.PluginsEnabledAtCook)
			{
				if (!bShaders && !bAll && Plugin.Type == UE::Cook::ECookMetadataPluginType::ShaderPseudo)
				{
					continue;
				}
				FStructuredArchive::FRecord R = Array.EnterElement().EnterRecord();
				R << SA_VALUE(TEXT("Name"), Plugin.Name);
				FText PluginTypeText = Plugin.GetPluginTypeAsText();
				R << SA_VALUE(TEXT("Type"), PluginTypeText);

				int32 NumDependencies = Plugin.DependencyCount();
				FStructuredArchive::FArray Deps = R.EnterArray(TEXT("Dependencies"), NumDependencies);
				for (uint32 DependencyIndex = Plugin.DependencyIndexStart; DependencyIndex < Plugin.DependencyIndexEnd; DependencyIndex++)
				{
					if (P.PluginDependencies.IsValidIndex(DependencyIndex) && P.PluginsEnabledAtCook.IsValidIndex(P.PluginDependencies[DependencyIndex]))
					{
						UE::Cook::FCookMetadataPluginEntry& Dep = P.PluginsEnabledAtCook[P.PluginDependencies[DependencyIndex]];
						if (bShaders || bAll || Dep.Type != UE::Cook::ECookMetadataPluginType::ShaderPseudo)
						{
							Deps.EnterElement() << Dep.Name;
						}
					}
					else
					{
						Deps.EnterElement() << InvalidPluginString;
					}
				}

				FStructuredArchive::FRecord Inclusive = R.EnterRecord(TEXT("InclusiveSizes"));
				Inclusive << SA_VALUE(TEXT("Streaming"), Plugin.InclusiveSizes[UE::Cook::EPluginSizeTypes::Streaming]);
				Inclusive << SA_VALUE(TEXT("Installed"), Plugin.InclusiveSizes[UE::Cook::EPluginSizeTypes::Installed]);
				Inclusive << SA_VALUE(TEXT("Optional"), Plugin.InclusiveSizes[UE::Cook::EPluginSizeTypes::Optional]);
				Inclusive << SA_VALUE(TEXT("OptionalSegment"), Plugin.InclusiveSizes[UE::Cook::EPluginSizeTypes::OptionalSegment]);
				FStructuredArchive::FRecord Exclusive = R.EnterRecord(TEXT("ExclusiveSizes"));
				Exclusive << SA_VALUE(TEXT("Streaming"), Plugin.ExclusiveSizes[UE::Cook::EPluginSizeTypes::Streaming]);
				Exclusive << SA_VALUE(TEXT("Installed"), Plugin.ExclusiveSizes[UE::Cook::EPluginSizeTypes::Installed]);
				Exclusive << SA_VALUE(TEXT("Optional"), Plugin.ExclusiveSizes[UE::Cook::EPluginSizeTypes::Optional]);
				Exclusive << SA_VALUE(TEXT("OptionalSegment"), Plugin.ExclusiveSizes[UE::Cook::EPluginSizeTypes::OptionalSegment]);
				int32 NumFields = Plugin.CustomFields.Num();
				FStructuredArchive::FArray CustomFields = R.EnterArray(TEXT("CustomFields"), NumFields);
				for (TPair<uint8, TVariant<bool, FString>>& Pair : Plugin.CustomFields)
				{
					FString Name(TEXT("INVALID"));
					if (P.CustomFieldEntries.IsValidIndex(Pair.Key))
					{
						Name = P.CustomFieldEntries[Pair.Key].Name;
					}
					FStructuredArchive::FRecord C = CustomFields.EnterElement().EnterRecord();
					C << SA_VALUE(TEXT("Name"), Name);
					Visit([&C](auto a) { C << SA_VALUE(TEXT("Value"), a); }, Pair.Value);
				}
			}
		}
	}

	if (bShadersRaw)
	{ 
		UE::Cook::FCookMetadataShaderPseudoHierarchy S = CookMeta.GetShaderPseudoHierarchy();
		FStructuredArchive::FRecord ShadersRecord = Root.EnterRecord(TEXT("ShaderPseudoHierarchy"));

		int32 NumShaderAssets = S.ShaderAssets.Num();
		FStructuredArchive::FArray ShaderAssets = ShadersRecord.EnterArray(TEXT("ShaderAssets"), NumShaderAssets);
		for (UE::Cook::FCookMetadataShaderPseudoAsset& Asset : S.ShaderAssets)
		{
			FStructuredArchive::FRecord AssetRec = ShaderAssets.EnterElement().EnterRecord();
			AssetRec << SA_VALUE(TEXT("Name"), Asset.Name);
			AssetRec << SA_VALUE(TEXT("CompressedSize"), Asset.CompressedSize);
		}
		
		int32 NumPackages = S.PackageShaderDependencyMap.Num();
		FStructuredArchive::FMap Packages = ShadersRecord.EnterMap(TEXT("PackageShaderDependencies"), NumPackages);
		for (TPair<FName, TPair<int32, int32>> Pair : S.PackageShaderDependencyMap)
		{
			FString Name = Pair.Key.ToString();
			int32 Count = Pair.Value.Value - Pair.Value.Key;
			FStructuredArchive::FArray Deps = Packages.EnterElement(Name).EnterArray(Count);
			for (int32 i = Pair.Value.Key; i != Pair.Value.Value; ++i)
			{
				FString DepName(TEXT("Invalid"));
				if (S.DependencyList.IsValidIndex(i) && S.ShaderAssets.IsValidIndex(S.DependencyList[i]))
				{
					DepName = S.ShaderAssets[S.DependencyList[i]].Name;
				}
				Deps.EnterElement() << DepName;
			}
		}
	}
}

}