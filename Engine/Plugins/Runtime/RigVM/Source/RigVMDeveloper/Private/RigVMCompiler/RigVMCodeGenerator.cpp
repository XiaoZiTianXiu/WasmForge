// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMCompiler/RigVMCodeGenerator.h"
#include "AssetRegistry/AssetData.h"
#include "RigVMCompiler/RigVMCodeEnvironment.h"
#include "HAL/FileManager.h"
#include "HAL/FileManagerGeneric.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "RigVMCore/RigVMFunction.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "RigVMDeveloperModule.h"
#include "RigVMRuntimeAsset.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"

namespace UE::RigVM::CodeGeneration::Private
{
	// True for '<Function>_<HeaderHash>_<ContentHash>', the name a nativized function is generated
	// under. Lets a node left pointing at a nativized struct be told apart from one that is
	// unresolved for any other reason.
	static bool LooksLikeNativizedName(const FString& InName)
	{
		TArray<FString> Parts;
		InName.ParseIntoArray(Parts, TEXT("_"));
		if (Parts.Num() < 3)
		{
			return false;
		}

		auto IsLowercaseHex8 = [](const FString& InPart)
		{
			if (InPart.Len() != 8)
			{
				return false;
			}
			for (const TCHAR Character : InPart)
			{
				const bool bIsHexDigit =
					(Character >= TEXT('0') && Character <= TEXT('9')) ||
					(Character >= TEXT('a') && Character <= TEXT('f'));
				if (!bIsHexDigit)
				{
					return false;
				}
			}
			return true;
		};

		return IsLowercaseHex8(Parts.Last()) && IsLowercaseHex8(Parts[Parts.Num() - 2]);
	}

	// Says why nativization cannot proceed in terms of the asset, not of the compiler.
	//
	// The compiler's own account of an unresolvable pin type is a guess about a missing plugin, and
	// the message that actually names the missing struct comes from package deserialization - so it
	// is a Warning, in an unrelated log category, and absent from every run after the one that
	// loaded the asset. Both facts below survive a failed compile, because both come from the model
	// rather than from bytecode.
	static void ReportNativizationBlockers(IRigVMEditorAssetInterface* InEditorAsset, const FString& InAssetPathName)
	{
		const FRigVMClient* Client = InEditorAsset->GetRigVMClient();
		if (Client == nullptr)
		{
			return;
		}

		const FString AssetPackagePath = FSoftObjectPath(InAssetPathName).GetLongPackageName();

		TArray<FString> UnresolvedNativizedNodes;
		TArray<FString> UnresolvedOtherNodes;
		TSet<FString> ForeignFunctionHosts;

		for (const URigVMGraph* Graph : Client->GetAllModels(true, true))
		{
			if (Graph == nullptr)
			{
				continue;
			}

			for (const URigVMNode* Node : Graph->GetNodes())
			{
				if (const URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node))
				{
					const FString HostPath =
						ReferenceNode->GetReferencedFunctionHeader().LibraryPointer.GetHostPath().ToString();
					const FString HostPackagePath = FSoftObjectPath(HostPath).GetLongPackageName();
					if (!HostPackagePath.IsEmpty() && HostPackagePath != AssetPackagePath)
					{
						ForeignFunctionHosts.Add(HostPackagePath);
					}
					continue;
				}

				// Unit nodes only. Dispatch, entry, return and library nodes all have no script
				// struct by design, so a null one there means nothing.
				const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node);
				if (UnitNode && UnitNode->GetScriptStruct() == nullptr)
				{
					if (LooksLikeNativizedName(Node->GetName()))
					{
						UnresolvedNativizedNodes.Add(Node->GetNodePath());
					}
					else
					{
						UnresolvedOtherNodes.Add(Node->GetNodePath());
					}
				}
			}
		}

		for (const FString& NodePath : UnresolvedNativizedNodes)
		{
			UE_LOGF(LogRigVMDeveloper, Error,
				"  Node '%ls' is a nativized function struct that is not compiled into this build. "
				"Nativize the asset that owns it and rebuild the target module, or replace the node "
				"with the original function.",
				*NodePath);
		}

		for (const FString& NodePath : UnresolvedOtherNodes)
		{
			UE_LOGF(LogRigVMDeveloper, Error, "  Node '%ls' could not resolve its function.", *NodePath);
		}

		if (!ForeignFunctionHosts.IsEmpty())
		{
			TArray<FString> SortedHosts = ForeignFunctionHosts.Array();
			SortedHosts.Sort();
			UE_LOGF(LogRigVMDeveloper, Error,
				"  '%ls' uses functions owned by: %ls. Those assets have to be nativized and compiled "
				"in before this one can be.",
				*InAssetPathName, *FString::Join(SortedHosts, TEXT(", ")));
		}
	}
}

FAutoConsoleCommand FCmdRigVMGenerateCode
(
	TEXT("RigVM.GenerateNativizedCode"),
	TEXT("Generates code for a given rigvm based asset."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		auto PrintHelp = []()
		{
			UE_LOGF(LogRigVMDeveloper, Warning, "Valid Arguments:\n"
				"asset=pathname - the asset to parse\n"
				"language=CPlusPlus - the language to generate (CPlusPlus or Verse)\n"
				"module=MyModule - the module name to use for the exports\n"
				"output=MyFolder - the [optional] folder to export the files to\n"
				"json=PathToMyJson - the [optional] filepath to save the json file to\n"
				"write=0 - the [optional] settings to enable writing out the files.");
		};
		
		if (Args.Num() < 1)
		{
			PrintHelp();
			return;
		}

		ERigVMCodeLanguage::Type Language = ERigVMCodeLanguage::CPlusPlus;
		
		FString AssetPathName;
		FRigVMCodeConversionSettings Settings;
	 	Settings.OutputFolder = TEXT("/Temp");
		Settings.bWriteFiles = false;

		for (const FString& Arg : Args)
		{
			if(Arg.Len() > 6 && Arg.StartsWith(TEXT("asset="), ESearchCase::IgnoreCase))
			{
				AssetPathName = Arg.Mid(6); // remove asset= from the start. 
			}
			else if(Arg.Len() > 7 && Arg.StartsWith(TEXT("module="), ESearchCase::IgnoreCase))
			{
				Settings.TargetModule = Arg.Mid(7); // remove module= from the start.
			}
			else if(Arg.Len() > 9 && Arg.StartsWith(TEXT("language="), ESearchCase::IgnoreCase))
			{
				const FString LanguageString = Arg.Mid(9); // remove language= from the start.
				if (LanguageString.Equals(TEXT("CPlusPlus"), ESearchCase::IgnoreCase))
				{
					Language = ERigVMCodeLanguage::CPlusPlus;
				}
				else if (LanguageString.Equals(TEXT("Verse"), ESearchCase::IgnoreCase))
				{
					Language = ERigVMCodeLanguage::Verse;
				}
				else
				{
					PrintHelp();
					return;
				}
			}
			else if(Arg.Len() > 7 && Arg.StartsWith(TEXT("output="), ESearchCase::IgnoreCase))
			{
				Settings.OutputFolder = Arg.Mid(7); // remove output= from the start.
				if (!FPaths::DirectoryExists(Settings.OutputFolder))
				{
					UE_LOGF(LogRigVMDeveloper, Warning, "Output Folder '%ls' does not exist", *Settings.OutputFolder);
					return;
				}
			}
			else if(Arg.Len() > 5 && Arg.StartsWith(TEXT("json="), ESearchCase::IgnoreCase))
			{
				Settings.JsonFilePath = Arg.Mid(5); // remove json= from the start.
			}
			else if(Arg.Len() > 6 && Arg.StartsWith(TEXT("write="), ESearchCase::IgnoreCase))
			{
				Settings.bWriteFiles =
					Arg.Mid(6).Equals(TEXT("1")) ||
					Arg.Mid(6).Equals(TEXT("true"), ESearchCase::IgnoreCase) ||
					Arg.Mid(6).Equals(TEXT("on"), ESearchCase::IgnoreCase); 
			}
		}

		// TargetModule is required rather than defaulted: it becomes the module's API macro and
		// scopes the generated user defined type names, so a stand-in value emits an undefined
		// macro and generated code that cannot compile.
		if (AssetPathName.IsEmpty() || Settings.TargetModule.IsEmpty())
		{
			PrintHelp();
			return;
		}

		FScopedSlowTask SlowTask(3.f /* Number of steps */, FText());
		SlowTask.MakeDialog(true, false);
		SlowTask.EnterProgressFrame(0.f, NSLOCTEXT("RigVMCodeGenerator", "LoadingAsset", "Loading Asset..."));

		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		FAssetData AssetData = AssetRegistryModule.Get().GetAssetByObjectPath(FSoftObjectPath(AssetPathName));
		if (!AssetData.IsValid())
		{
			UE_LOGF(LogRigVMDeveloper, Error, "The AssetData '%ls' could not be found in the Asset Registry.", *AssetPathName);
			return;
		}

		if (SlowTask.ShouldCancel())
		{
			return;
		}
		SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeGenerator", "ParsingAsset", "Parsing Asset..."));

		UObject* AssetObject = AssetData.GetAsset();
		IRigVMEditorAssetInterface* EditorAsset = Cast<IRigVMEditorAssetInterface>(AssetObject);
		if (!EditorAsset)
		{
			if (IRigVMRuntimeAssetInterface* RuntimeAsset = Cast<IRigVMRuntimeAssetInterface>(AssetObject))
			{
				EditorAsset = Cast<IRigVMEditorAssetInterface>(RuntimeAsset->GetEditorOnlyData());
			}
		}
		if (!EditorAsset)
		{
			UE_LOGF(LogRigVMDeveloper, Error, "The Asset '%ls' is not a RigVM editor asset.", *AssetPathName);
			return;
		}

		// The identity the generated class registers under, so it has to be the hash the asset has when
		// it runs normally - the recompiles below deliberately compile it differently. bCreateIfNeeded
		// so an asset not yet compiled this session compiles while the settings are still normal.
		TOptional<uint32> CanonicalVMHash;
		if (const URigVM* AssetVM = EditorAsset->GetVM(true))
		{
			CanonicalVMHash = AssetVM->GetCanonicalVMHash();
		}

		// Temporarily disable nativization and force a recompile to ensure
		// canonical bytecode (no nativized substitutions) for code generation.
		const int32 PreviousNativizationLevel = CVarRigVMEnableNativizedVMs->GetInt();
		CVarRigVMEnableNativizedVMs->Set(0);

		FRigVMCompileSettings& CompileSettings = EditorAsset->GetVMCompileSettings();

		// The recompile also turns every public function the asset owns into a callable, so the
		// asset emits code for all of them rather than only the ones it happens to call.
		const bool bPreviousCompileAllPublicFunctions = CompileSettings.bCompileAllPublicFunctionsToCallables;
		CompileSettings.bCompileAllPublicFunctionsToCallables = true;

		// GetAssetStatus() cannot be trusted here: with the asset unopened nothing binds
		// ASTSettings.ReportDelegate, so a failed compile never sets bErrorsDuringCompilation and
		// RecompileVM marks the asset up to date. Bind our own, chaining to whatever was there.
		const FRigVMReportDelegate PreviousReportDelegate = CompileSettings.ASTSettings.ReportDelegate;
		bool bCompileReportedErrors = false;
		CompileSettings.ASTSettings.ReportDelegate = FRigVMReportDelegate::CreateLambda(
			[&bCompileReportedErrors, PreviousReportDelegate]
			(EMessageSeverity::Type InSeverity, UObject* InSubject, const FString& InMessage)
			{
				if (InSeverity == EMessageSeverity::Error)
				{
					bCompileReportedErrors = true;
				}
				(void)PreviousReportDelegate.ExecuteIfBound(InSeverity, InSubject, InMessage);
			});

		ON_SCOPE_EXIT
		{
			CompileSettings.ASTSettings.ReportDelegate = PreviousReportDelegate;
			CompileSettings.bCompileAllPublicFunctionsToCallables = bPreviousCompileAllPublicFunctions;
			CVarRigVMEnableNativizedVMs->Set(PreviousNativizationLevel);
			EditorAsset->RecompileVM();
		};

		EditorAsset->RecompileVM();

		// A failed compile still leaves a VM behind - an empty one, hash 0, with no entries and no
		// callables. Every check downstream is about generation, so without this the command renders
		// that empty VM into a complete-looking set of files: a nativized VM that claims hash 0,
		// dispatches no entry, and types its work memory as FPropertyBagMissingStruct.
		if (bCompileReportedErrors || EditorAsset->GetAssetStatus() == ERigVMAssetStatus::RVMA_Error)
		{
			UE_LOGF(LogRigVMDeveloper, Error,
				"Cannot nativize '%ls' - it does not compile. Nothing was written.", *AssetPathName);
			UE::RigVM::CodeGeneration::Private::ReportNativizationBlockers(EditorAsset, AssetPathName);
			return;
		}

		Settings.CanonicalVMHash = CanonicalVMHash;

		const TSharedPtr<FRigVMCodeConverter> Converter = MakeShared<FRigVMCodeConverter>(EditorAsset, Settings);

		if (SlowTask.ShouldCancel())
		{
			return;
		}
		SlowTask.EnterProgressFrame(1.f, NSLOCTEXT("RigVMCodeGenerator", "GeneratingCode", "Generating Code..."));

		if (!Settings.JsonFilePath.IsEmpty())
		{
			const std::string path(StringCast<ANSICHAR>(*Settings.JsonFilePath).Get());
			std::ofstream json_output_file(path);
			json_output_file << Converter->GetJson().dump(4);
			UE_LOGF(LogRigVMDeveloper, Display, "Json data -> '%ls'", *Settings.JsonFilePath)
		}
			
		FRigVMCodeGenerator Generator(Language);
		TArray<TSharedPtr<FRigVMCodeOutput>> Outputs = Generator.GenerateAll(Converter);
		for (const TSharedPtr<FRigVMCodeOutput>& Output : Outputs)
		{
			if (!Output.IsValid())
			{
				continue;
			}
			
			if (!Output->Content.IsSet())
			{
				UE_LOGF(LogRigVMDeveloper, Error, "Template '%ls' failed to generate (%ls).", *Output->Name, *Output->ErrorMessage)
			}
			else if (Output->bSaved.Get(false))
			{
				UE_LOGF(LogRigVMDeveloper, Display, "Template '%ls' -> '%ls'", *Output->Name, *Output->FilePath)
			}
			else if (Generator.DidGenerationFail())
			{
				UE_LOGF(LogRigVMDeveloper, Warning, "Template '%ls' rendered but was not written.", *Output->Name)
			}
			else
			{
				UE_LOGF(LogRigVMDeveloper, Display, "Template '%ls' -> '%ls'\n\n%ls", *Output->Name, *Output->FilePath, *Output->Content.GetValue())
			}
		}
	})
);

FAutoConsoleCommand FCmdRigVMRegisterNativizedCallables
(
	TEXT("RigVM.RegisterNativizedCallables"),
	TEXT("Scans the registry for nativized callable functions and registers them. Use 'dryrun' argument to only log without registering."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const bool bDryRun = Args.ContainsByPredicate([](const FString& Arg)
		{
			return Arg.Equals(TEXT("dryrun"), ESearchCase::IgnoreCase);
		});

		if (bDryRun)
		{
			// Dry run: scan and log all nativized functions without registering.
			static const FName NativizedCallableHashMeta(TEXT("NativizedCallableHash"));
			const auto& Functions = FRigVMRegistry::Get().GetFunctions();
			int32 Count = 0;

			UE_LOGF(LogRigVMDeveloper, Display, "=== Nativized Callable Scan (dry run) ===");
			for (int32 Idx = 0; Idx < Functions.Num(); ++Idx)
			{
				const FRigVMFunction& Function = Functions[Idx];
				if (Function.Struct == nullptr)
				{
					continue;
				}
				const FString& HashStr = Function.Struct->GetMetaData(NativizedCallableHashMeta);
				if (HashStr.IsEmpty())
				{
					continue;
				}
				const uint32 Hash = static_cast<uint32>(FCString::Strtoui64(*HashStr, nullptr, 10));
				const FRigVMFunction* Existing = FRigVMRegistry::Get().FindFunctionByCallableHash(Hash);
				UE_LOGF(LogRigVMDeveloper, Display,
					"  [%d] %ls  hash=0x%08X  struct=%ls  %s",
					Idx, *Function.Name, Hash, *Function.Struct->GetName(),
					Existing ? "(already registered)" : "(not yet registered)");
				++Count;
			}
			UE_LOGF(LogRigVMDeveloper, Display, "=== Found %d nativized callable(s) ===", Count);
		}
		else
		{
			// Full registration.
			const int32 Count = FRigVMRegistry::Get().RegisterNativizedCallables();
			UE_LOGF(LogRigVMDeveloper, Display,
				"RegisterNativizedCallables: registered %d nativized callable(s).", Count);
		}
	})
);

FRigVMCodeGenerator::FRigVMCodeGenerator(ERigVMCodeLanguage::Type InLanguage)
	: Language(InLanguage)
{
	FString LanguageName;
	switch (InLanguage)
	{
		case ERigVMCodeLanguage::CPlusPlus:
		{
			LanguageName = TEXT("CPlusPlus");
			break;
		}
		default:
		{
			return;
		}
	}

	const FString PluginContentDir = FPaths::EnginePluginsDir() / TEXT("Runtime/RigVM/Content");
	const FString TemplatesDir = FPaths::Combine(PluginContentDir, TEXT("CodeGeneration"), LanguageName);
	const FString TemplateSearchPath = FPaths::Combine(*TemplatesDir, TEXT("*.template"));
	TArray<FString> TemplateFileNames;
	FFileManagerGeneric::Get().FindFiles(TemplateFileNames, *TemplateSearchPath, true, false);

	for (const FString& TemplateFileName : TemplateFileNames)
	{
		TSharedPtr<FRigVMCodeTemplate> Template = MakeShared<FRigVMCodeTemplate>();
		Template->Name = TemplateFileName.LeftChop(9); // remove .template
		Template->FilePath = FPaths::Combine(TemplatesDir, TemplateFileName);
		CodeTemplates.Add(Template);
	}
}

const TSharedPtr<FRigVMCodeTemplate>& FRigVMCodeGenerator::GetTemplate(const FString& InName) const
{
	for (const TSharedPtr<FRigVMCodeTemplate>& CodeTemplate : CodeTemplates)
	{
		if (CodeTemplate->Name.Equals(InName, ESearchCase::IgnoreCase))
		{
			return CodeTemplate;
		}
	}

	static TSharedPtr<FRigVMCodeTemplate> EmptyTemplate;
	return EmptyTemplate;
}

TSharedPtr<FRigVMCodeOutput> FRigVMCodeGenerator::Generate(const TSharedPtr<FRigVMCodeConverter>& InConverter, const FString& InTemplateName) const
{
	TSharedPtr<FRigVMCodeTemplate> CodeTemplate = GetTemplate(InTemplateName);
	if (!CodeTemplate)
	{
		UE_LOGF(LogRigVMDeveloper, Error, "The Code Template '%ls' cannot be found.", *InTemplateName);
		return nullptr;
	}
	return Generate(InConverter, CodeTemplate);
}

TSharedPtr<FRigVMCodeOutput> FRigVMCodeGenerator::Generate(const TSharedPtr<FRigVMCodeConverter>& InConverter, const TSharedPtr<FRigVMCodeTemplate>& InCodeTemplate)
{
	if (!InConverter.IsValid() || !InCodeTemplate.IsValid())
	{
		return nullptr;
	}
	return InConverter->Render(InCodeTemplate);
}

/** The plugin whose directory contains InPath, or null. Innermost wins, so nested plugins resolve. */
static TSharedPtr<IPlugin> FindPluginContainingPath(const FString& InPath)
{
	FString Path = FPaths::ConvertRelativePathToFull(InPath);
	FPaths::NormalizeDirectoryName(Path);

	TSharedPtr<IPlugin> InnermostPlugin;
	int32 InnermostBaseDirLen = 0;
	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetDiscoveredPlugins())
	{
		FString BaseDir = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir());
		FPaths::NormalizeDirectoryName(BaseDir);

		const bool bContainsPath = Path.Equals(BaseDir, ESearchCase::IgnoreCase) ||
			Path.StartsWith(BaseDir + TEXT("/"), ESearchCase::IgnoreCase);
		if (bContainsPath && BaseDir.Len() > InnermostBaseDirLen)
		{
			InnermostPlugin = Plugin;
			InnermostBaseDirLen = BaseDir.Len();
		}
	}
	return InnermostPlugin;
}

/**
 * Warns when the output lands in a plugin that declares no module. Nothing downstream reports it:
 * the files are written, and the build simply never sees them, so the rig keeps running as bytecode
 * with no indication that nativizing it did nothing.
 */
static void WarnIfOutputPluginCannotCompile(const FRigVMCodeConversionSettings& InSettings)
{
	if (InSettings.OutputFolder.IsEmpty())
	{
		return;
	}

	const TSharedPtr<IPlugin> OutputPlugin = FindPluginContainingPath(InSettings.OutputFolder);
	if (!OutputPlugin.IsValid())
	{
		return;
	}

	// Two independent ways to say the same thing, and either is enough: NoCode is the author's
	// declaration, an empty Modules array is the structural fact. Naming which one fired tells the
	// reader which line of the descriptor to go and change.
	const FPluginDescriptor& Descriptor = OutputPlugin->GetDescriptor();
	const bool bDeclaredNoCode = Descriptor.bNoCode;
	const bool bHasNoModules = Descriptor.Modules.IsEmpty();
	if (!bDeclaredNoCode && !bHasNoModules)
	{
		return;
	}

	const FString Reason = bDeclaredNoCode
		? (bHasNoModules ? TEXT("is marked \"NoCode\" and declares no module")
			: TEXT("is marked \"NoCode\""))
		: TEXT("declares no module");

	UE_LOGF(LogRigVMDeveloper, Warning,
		"Plugin '%ls' %ls, so nothing compiles the code generated into '%ls'. Declare module '%ls' in "
		"'%ls.uplugin', drop the \"NoCode\" flag, and add a matching '%ls.Build.cs'. Until the plugin "
		"changes, the next compilation ignores these nativized rigs, functions and types and every rig "
		"keeps running as bytecode.",
		*OutputPlugin->GetName(), *Reason, *InSettings.OutputFolder, *InSettings.TargetModule,
		*OutputPlugin->GetName(), *InSettings.TargetModule);
}

TArray<TSharedPtr<FRigVMCodeOutput>> FRigVMCodeGenerator::GenerateAll(const TSharedPtr<FRigVMCodeConverter>& InConverter)
{
	TArray<TSharedPtr<FRigVMCodeOutput>> Outputs;

	bGenerationFailed = false;

	// Up front and unconditionally: where the output goes is a setup fact, not an outcome, and gating
	// it on success hid it from the run that most needs it.
	if (InConverter.IsValid())
	{
		WarnIfOutputPluginCannotCompile(InConverter->Settings);
	}

	// Nativized user defined types first: both the shared functions and the per-asset files
	// declare members of those types.
	TArray<TSharedPtr<FRigVMCodeOutput>> UserDefinedTypeOutputs = GenerateUserDefinedTypes(InConverter);
	Outputs.Append(MoveTemp(UserDefinedTypeOutputs));

	// Generate shared callable functions first (inner callables before outer)
	// so they are available when outer callables or per-asset files reference them.
	TArray<TSharedPtr<FRigVMCodeOutput>> SharedOutputs = GenerateSharedFunctions(InConverter);
	Outputs.Append(MoveTemp(SharedOutputs));

	// Generate per-asset template files (the original behavior).
	FScopedSlowTask SlowTask(static_cast<float>(CodeTemplates.Num()), FText());
	for (const TSharedPtr<FRigVMCodeTemplate>& CodeTemplate : CodeTemplates)
	{
		// Skip SharedFn* templates — they are rendered per-callable by GenerateSharedFunctions.
		if (CodeTemplate->Name.StartsWith(TEXT("SharedFn")))
		{
			SlowTask.EnterProgressFrame(1.f);
			continue;
		}
		// Skip the nativized type templates - they are rendered per type by GenerateUserDefinedTypes.
		if (CodeTemplate->Name.Equals(TEXT("UserDefinedTypeHeader")) ||
			CodeTemplate->Name.Equals(TEXT("UserDefinedEnumHeader")))
		{
			SlowTask.EnterProgressFrame(1.f);
			continue;
		}
		const FString Message = FString::Printf(TEXT("Generating code for template '%s'..."), *CodeTemplate->Name);
		UE_LOGF(LogRigVMDeveloper, Display, "%ls", *Message);
		SlowTask.EnterProgressFrame(0.f, FText::FromString(Message));

		const TSharedPtr<FRigVMCodeOutput> Output = Generate(InConverter, CodeTemplate);
		if (!Output.IsValid() || !Output->Content.IsSet())
		{
			bGenerationFailed = true;
		}
		Outputs.Add(Output);
		SlowTask.EnterProgressFrame(1.f);
	}

	// Everything above rendered into memory. Write only now, and only if the whole set is good.
	// A partial set is worse than none: the asset's VM header includes a nativized header per
	// callable, so one missing function makes the generated code fail to compile - and the files
	// that did land look to the next run like a function already nativized.
	if (InConverter.IsValid() && InConverter->Settings.bWriteFiles)
	{
		if (bGenerationFailed)
		{
			UE_LOGF(LogRigVMDeveloper, Error,
				"Generation failed - nothing was written to '%ls'. Any files already there are from "
				"an earlier run and were left untouched.",
				*InConverter->Settings.OutputFolder);
		}
		else
		{
			// Track what this run brings into existence so a write that fails part-way can take it
			// back. Files that were already there are left alone: the same UniqueShortName means the
			// same content, so overwriting one changed nothing worth restoring.
			TArray<TSharedPtr<FRigVMCodeOutput>> CreatedOutputs;
			for (const TSharedPtr<FRigVMCodeOutput>& Output : Outputs)
			{
				if (!Output.IsValid() || !Output->Content.IsSet())
				{
					continue;
				}

				const bool bExistedBeforeThisRun = FPaths::FileExists(Output->FilePath);
				Output->bSaved = Output->Save();
				if (!Output->bSaved.GetValue())
				{
					bGenerationFailed = true;
					UE_LOGF(LogRigVMDeveloper, Error, "Cannot write file '%ls'", *Output->FilePath);
					break;
				}

				if (!bExistedBeforeThisRun)
				{
					CreatedOutputs.Add(Output);
				}
			}

			if (bGenerationFailed)
			{
				for (const TSharedPtr<FRigVMCodeOutput>& CreatedOutput : CreatedOutputs)
				{
					IFileManager::Get().Delete(*CreatedOutput->FilePath, false, true);
					CreatedOutput->bSaved = false;
				}
				UE_LOGF(LogRigVMDeveloper, Error,
					"Writing failed part-way - removed the %d file(s) this run created in '%ls'.",
					CreatedOutputs.Num(), *InConverter->Settings.OutputFolder);
			}
		}
	}

	return Outputs;
}

TArray<TSharedPtr<FRigVMCodeOutput>> FRigVMCodeGenerator::GenerateUserDefinedTypes(const TSharedPtr<FRigVMCodeConverter>& InConverter)
{
	TArray<TSharedPtr<FRigVMCodeOutput>> Outputs;
	Outputs.Append(GenerateUserDefinedTypesOfKind(InConverter, TEXT("UserDefinedStructs"), TEXT("UserDefinedTypeHeader")));
	Outputs.Append(GenerateUserDefinedTypesOfKind(InConverter, TEXT("UserDefinedEnums"), TEXT("UserDefinedEnumHeader")));
	return Outputs;
}

TArray<TSharedPtr<FRigVMCodeOutput>> FRigVMCodeGenerator::GenerateUserDefinedTypesOfKind(
	const TSharedPtr<FRigVMCodeConverter>& InConverter, const FString& InJsonKey, const FString& InTemplateName)
{
	TArray<TSharedPtr<FRigVMCodeOutput>> Outputs;

	if (!InConverter.IsValid() || InConverter->HasError())
	{
		return Outputs;
	}

	const inja::json& FullJson = InConverter->GetJson();
	const std::string JsonKey = StringCast<ANSICHAR>(*InJsonKey).Get();
	if (!FullJson.contains(JsonKey) || FullJson[JsonKey].empty())
	{
		return Outputs;
	}

	const TSharedPtr<FRigVMCodeTemplate>& HeaderTemplate = GetTemplate(InTemplateName);
	if (!HeaderTemplate.IsValid())
	{
		// A discovered type with no template would leave the generated code naming a struct that
		// was never declared, so this is fatal rather than a reason to carry on.
		UE_LOGF(LogRigVMDeveloper, Error,
			"%ls template not found - cannot emit the nativized user defined types this asset needs.", *InTemplateName);
		bGenerationFailed = true;
		return Outputs;
	}
	HeaderTemplate->LoadIfRequired();

	const FRigVMCodeConversionSettings& ConvSettings = InConverter->Settings;
	const FString TemplateFolder = FPaths::GetPath(HeaderTemplate->FilePath);
	const inja::json& UserDefinedTypesArray = FullJson[JsonKey];

	FScopedSlowTask SlowTask(static_cast<float>(UserDefinedTypesArray.size()), FText());

	for (int32 Index = 0; Index < static_cast<int32>(UserDefinedTypesArray.size()); ++Index)
	{
		const inja::json& UserDefinedType = UserDefinedTypesArray[Index];
		const std::string HeaderBaseNameStd = UserDefinedType.value("HeaderBaseName", std::string());
		const FString HeaderBaseName = FString(UTF8_TO_TCHAR(HeaderBaseNameStd.c_str()));

		const FString Message = FString::Printf(TEXT("Generating nativized user defined type '%s'..."), *HeaderBaseName);
		UE_LOGF(LogRigVMDeveloper, Display, "%ls", *Message);
		SlowTask.EnterProgressFrame(0.f, FText::FromString(Message));

		// The template resolves its subject through this index rather than a narrowed array,
		// so the rest of the JSON stays available to it.
		inja::json UserDefinedTypeJson = FullJson;
		UserDefinedTypeJson["CurrentUserDefinedTypeIndex"] = Index;
		UserDefinedTypeJson["CodeGenVersion"] = static_cast<int32>(CurrentCodeGenVersion);

		TSharedPtr<FRigVMCodeOutput> Output = MakeShared<FRigVMCodeOutput>();
		Output->Name = HeaderBaseName + TEXT(".h");
		Output->OutputFolder = ConvSettings.OutputFolder;
		Output->FilePath = FPaths::Combine(ConvSettings.OutputFolder, Output->Name);

		FRigVMCodeEnvironment Environment(TemplateFolder, InConverter.Get());

		const std::string Content = StringCast<ANSICHAR>(*HeaderTemplate->GetContent()).Get();
		const std::string_view ContentView(Content.c_str(), Content.length());

#if PLATFORM_EXCEPTIONS_DISABLED
		Output->Content = FRigVMCodeConverter::FromJson(Environment.render(ContentView, UserDefinedTypeJson));
#else
		try
		{
			Output->Content = FRigVMCodeConverter::FromJson(Environment.render(ContentView, UserDefinedTypeJson));
		}
		catch (inja::RenderError& e)
		{
			Output->ErrorMessage = FRigVMCodeConverter::FromJson(e.message);
			Output->Content.Reset();
			UE_LOGF(LogRigVMDeveloper, Error,
				"Render error in nativized user defined type '%ls': '%ls', line %d, column %d",
				*HeaderBaseName, *Output->ErrorMessage,
				static_cast<int32>(e.location.line), static_cast<int32>(e.location.column));
		}
		catch (inja::InjaError& e)
		{
			Output->ErrorMessage = FRigVMCodeConverter::FromJson(e.message);
			Output->Content.Reset();
			UE_LOGF(LogRigVMDeveloper, Error,
				"Template error in nativized user defined type '%ls': '%ls'",
				*HeaderBaseName, *Output->ErrorMessage);
		}
#endif

		// Deliberately not written here: GenerateAll owns the write phase, so a type that renders
		// while a later callable fails leaves nothing on disk to mistake for a finished run.
		if (!Output->Content.IsSet())
		{
			bGenerationFailed = true;
		}

		Outputs.Add(Output);
		SlowTask.EnterProgressFrame(1.f);
	}

	return Outputs;
}

TArray<TSharedPtr<FRigVMCodeOutput>> FRigVMCodeGenerator::GenerateSharedFunctions(const TSharedPtr<FRigVMCodeConverter>& InConverter)
{
	TArray<TSharedPtr<FRigVMCodeOutput>> Outputs;

	if (!InConverter.IsValid() || InConverter->HasError())
	{
		return Outputs;
	}

	// Early out if callable extraction is disabled.
	const FRigVMCodeConversionSettings& ConvSettings = InConverter->Settings;
	if (!ConvSettings.bExtractCallables)
	{
		return Outputs;
	}

	const inja::json& FullJson = InConverter->GetJson();
	if (!FullJson.contains("Callables") || !FullJson["Callables"].is_array())
	{
		return Outputs;
	}

	// Look up the shared function templates. Both must exist for generation to proceed.
	const TSharedPtr<FRigVMCodeTemplate>& HeaderTemplate = GetTemplate(TEXT("SharedFnHeader"));
	const TSharedPtr<FRigVMCodeTemplate>& BodyTemplate = GetTemplate(TEXT("SharedFnBody"));
	if (!HeaderTemplate.IsValid() || !BodyTemplate.IsValid())
	{
		UE_LOGF(LogRigVMDeveloper, Warning,
			UTF8TEXT("SharedFnHeader or SharedFnBody template not found — skipping shared function generation."));
		return Outputs;
	}

	HeaderTemplate->LoadIfRequired();
	BodyTemplate->LoadIfRequired();

	// -------------------------------------------------------------------------
	// Build a sorted list of extracted callable indices.
	// Topological order (inner-first): sort by FirstInstruction descending,
	// then by instruction range size ascending. This ensures nested callables
	// are generated before the callables that contain them.
	// -------------------------------------------------------------------------
	struct FCallableSortEntry
	{
		int32 Index;
		int32 FirstInstruction;
		int32 RangeSize;
	};

	TArray<FCallableSortEntry> ExtractedCallables;
	const inja::json& CallablesArray = FullJson["Callables"];

	for (int32 Idx = 0; Idx < static_cast<int32>(CallablesArray.size()); ++Idx)
	{
		const inja::json& Callable = CallablesArray[Idx];

		// Only process callables that have been marked for extraction.
		if (!Callable.value("IsExtracted", false))
		{
			continue;
		}

		FCallableSortEntry Entry;
		Entry.Index = Idx;
		Entry.FirstInstruction = Callable.value("FirstInstruction", 0);
		const int32 LastInstruction = Callable.value("LastInstruction", 0);
		Entry.RangeSize = LastInstruction - Entry.FirstInstruction + 1;
		ExtractedCallables.Add(Entry);
	}

	// Sort inner-first: higher FirstInstruction first; ties broken by smaller range first.
	ExtractedCallables.Sort([](const FCallableSortEntry& A, const FCallableSortEntry& B)
	{
		if (A.FirstInstruction != B.FirstInstruction)
		{
			return A.FirstInstruction > B.FirstInstruction;
		}
		return A.RangeSize < B.RangeSize;
	});

	// Resolve the template folder for the Inja include search path.
	const FString TemplateFolder = FPaths::GetPath(HeaderTemplate->FilePath);

	FScopedSlowTask SlowTask(static_cast<float>(ExtractedCallables.Num()), FText());

	// A function is nativized by the asset that owns it, never by an asset that merely calls it.
	// Otherwise the same function is emitted once per consumer, each rendered from a different
	// asset's document, and "nativized once" stops being true.
	const FString AssetPackagePath = FString(UTF8_TO_TCHAR(
		InConverter->GetJson().value("PackagePath", std::string()).c_str()));

	for (const FCallableSortEntry& Entry : ExtractedCallables)
	{
		const inja::json& Callable = CallablesArray[Entry.Index];
		const uint32 FunctionHash = Callable.value("FunctionHash", 0u);
		const uint32 HeaderHash = Callable.value("HeaderHash", 0u);
		const std::string ShortNameStd = Callable.value("UniqueShortName", std::string());
		const FString UniqueShortName = FString(UTF8_TO_TCHAR(ShortNameStd.c_str()));

		// Identity is the pair, not the content hash alone: two assets can define byte-identical
		// functions under different names, and those stay separate files.
		const uint32 CallableIdentity = HashCombine(HeaderHash, FunctionHash);

		// The callable's name is '<host object path>:<function name>', so the owning package is
		// everything before the object name.
		const FString CallableName = FString(UTF8_TO_TCHAR(Callable.value("Name", std::string()).c_str()));
		FString OwningPackagePath = CallableName;
		OwningPackagePath.Split(TEXT("."), &OwningPackagePath, nullptr);

		if (!AssetPackagePath.IsEmpty() && !OwningPackagePath.IsEmpty() && OwningPackagePath != AssetPackagePath)
		{
			// Ask the registry first: it answers "is this compiled into this editor", which is what the
			// generated #include binds to, and unlike a file test it does not only see this run's output
			// folder. No version check needed - the struct is linked, so a mismatch fails the build.
			// Keyed on the same pair as UniqueShortName, so a byte identical function owned by another
			// asset does not answer for this one.
			const uint32 NativizedCallableHash = Callable.value("NativizedCallableHash", 0u);
			const FRigVMFunction* RegisteredFunction = NativizedCallableHash != 0
				? FRigVMRegistry_RWLock::Get().FindFunctionByCallableHash(NativizedCallableHash) : nullptr;
			if (RegisteredFunction != nullptr)
			{
				// Name the module it came from, so a later include failure points at the module whose
				// layout decided the path rather than at this asset.
				FString OwningModule;
				if (const UScriptStruct* RegisteredStruct = RegisteredFunction->Struct)
				{
					OwningModule = FPackageName::GetShortName(RegisteredStruct->GetPackage()->GetName());
				}

				const std::string IncludePathStd = Callable.value("IncludePath", std::string());
				UE_LOGF(LogRigVMDeveloper, Display,
					UTF8TEXT("  Skipping '%ls' - owned by '%ls', already nativized into module '%ls'; "
						"including it as '%ls'."),
					*UniqueShortName, *OwningPackagePath, *OwningModule,
					UTF8_TO_TCHAR(IncludePathStd.c_str()));
				SlowTask.EnterProgressFrame(1.f);
				continue;
			}

			// The registry cannot answer for a function with promoted variables: the template
			// withholds NativizedCallableHash from those on purpose, so they are never registered.
			// Fall back to the files, which is also where an older schema is still detectable.
			// UniqueShortName carries both hashes, so a file under that name necessarily holds the
			// content this asset's bytecode expects - the name is the whole content check. What the
			// name cannot express is a file emitted by an older generator or schema, so confirm the
			// two version constants the template writes for exactly this purpose.
			// Both halves have to be there - the generated VM needs the body's translation unit, so
			// a lone header is not a nativized function.
			const FString ExpectedHeader = FPaths::Combine(ConvSettings.OutputFolder,
				UniqueShortName + TEXT("_NativizedFn.h"));
			const FString ExpectedBody = FPaths::Combine(ConvSettings.OutputFolder,
				UniqueShortName + TEXT("_NativizedFn.cpp"));
			FString ExistingContent;
			if (!FFileHelper::LoadFileToString(ExistingContent, *ExpectedHeader) ||
				!FPaths::FileExists(ExpectedBody))
			{
				bGenerationFailed = true;
				UE_LOGF(LogRigVMDeveloper, Error,
					"Function '%ls' is owned by '%ls' and has not been nativized. Nativize that asset "
					"first - this asset only emits code for the functions it owns.",
					*UniqueShortName, *OwningPackagePath);
			}
			else
			{
				const int32 ObjectVersion = Callable.value("RigVMObjectVersion", 0);
				const FString ExpectedCodeGen = FString::Printf(
					TEXT("CodeGenVersion = %u;"), static_cast<uint32>(CurrentCodeGenVersion));
				const FString ExpectedObjectVersion = FString::Printf(
					TEXT("RigVMObjectVersion = %d;"), ObjectVersion);

				if (ExistingContent.Contains(ExpectedCodeGen) && ExistingContent.Contains(ExpectedObjectVersion))
				{
					UE_LOGF(LogRigVMDeveloper, Display,
						UTF8TEXT("  Skipping '%ls' - owned by '%ls', already nativized."),
						*UniqueShortName, *OwningPackagePath);
				}
				else
				{
					bGenerationFailed = true;
					UE_LOGF(LogRigVMDeveloper, Error,
						"Function '%ls' is owned by '%ls' and was nativized by an older generator or "
						"schema (expected CodeGenVersion %u, RigVMObjectVersion %d). Re-nativize that "
						"asset first.",
						*UniqueShortName, *OwningPackagePath,
						static_cast<uint32>(CurrentCodeGenVersion), ObjectVersion);
				}
			}
			SlowTask.EnterProgressFrame(1.f);
			continue;
		}

		const FString Message = FString::Printf(
			TEXT("Generating shared function '%s' (hash 0x%08X)..."), *UniqueShortName, FunctionHash);
		UE_LOGF(LogRigVMDeveloper, Display, "%ls", *Message);
		SlowTask.EnterProgressFrame(0.f, FText::FromString(Message));

		// Skip if this function was already generated earlier in this session (lazy generation).
		if (GeneratedCallableMap.Contains(CallableIdentity))
		{
			UE_LOGF(LogRigVMDeveloper, Display,
				UTF8TEXT("  Skipping — already generated as '%ls'."), *GeneratedCallableMap[CallableIdentity]);
			SlowTask.EnterProgressFrame(1.f);
			continue;
		}

		// -----------------------------------------------------------------
		// Build per-callable JSON context: copy the full JSON and set
		// CurrentCallableIndex so templates know which callable to render.
		// The full Callables array is preserved so that inner callable
		// lookups (at(Callables, Instruction.CallableIndexToInvoke)) work.
		// -----------------------------------------------------------------
		inja::json CallableJson = FullJson;
		CallableJson["CurrentCallableIndex"] = Entry.Index;
		CallableJson["CodeGenVersion"] = static_cast<int32>(CurrentCodeGenVersion);

		// Declare only the work memory this callable reads.
		// PropertyOrder is the emission list; Properties stays the operand index space.
		// Properties could narrow too, but only alongside remapping every stored operand index,
		// including the copies embedded in each LazyBlock.
		if (CallableJson.contains("Memory") && CallableJson["Memory"].contains("Work"))
		{
			TSet<int32> ReferencedProperties;
			for (const inja::json& Instruction : CallableJson["Instructions"])
			{
				if (Instruction.value("CallableIndex", -1) != Entry.Index)
				{
					continue;
				}
				for (const inja::json& Operand : Instruction.value("Operands", inja::json::array()))
				{
					if (Operand.value("Type", std::string()) == "Work" && Operand.contains("Property"))
					{
						ReferencedProperties.Add(Operand["Property"].get<int32>());
					}
				}
			}

			// Filtered from the asset's order, not the set, so size descending packing survives.
			inja::json NarrowedOrder = inja::json::array();
			for (const inja::json& PropertyIndex : CallableJson["Memory"]["Work"]["PropertyOrder"])
			{
				if (ReferencedProperties.Contains(PropertyIndex.get<int32>()))
				{
					NarrowedOrder.push_back(PropertyIndex);
				}
			}
			CallableJson["Memory"]["Work"]["PropertyOrder"] = NarrowedOrder;
		}

		// Replace asset-scoped 2D array wrapper types with raw TArray<TArray<T>>
		// in Work properties so shared functions are asset-independent.
		// These properties are emitted without UPROPERTY() in the template.
		if (CallableJson.contains("Native2DArrays") && CallableJson.contains("Memory"))
		{
			// Build remapped→original lookup
			std::unordered_map<std::string, std::string> RemapToOriginal;
			for (const auto& ArrayStruct : CallableJson["Native2DArrays"])
			{
				RemapToOriginal[ArrayStruct.value("RemappedNativeType", std::string())] =
					ArrayStruct.value("OriginalNativeType", std::string());
			}

			// Patch Work properties: replace NativeType with original and flag them
			if (CallableJson["Memory"].contains("Work"))
			{
				auto& WorkProps = CallableJson["Memory"]["Work"]["Properties"];
				for (auto& Prop : WorkProps)
				{
					const std::string NativeType = Prop.value("NativeType", std::string());
					auto It = RemapToOriginal.find(NativeType);
					if (It != RemapToOriginal.end())
					{
						Prop["NativeType"] = It->second;
						Prop["IsNested2DArray"] = true;
					}
				}
			}
		}

		// Build InnerCallables: unique list of callables invoked by this callable.
		// Templates use this to emit #include directives and _Work members.
		{
			TSet<int32> SeenIndices;
			inja::json InnerCallablesArr = inja::json::array();

			for (const inja::json& InstructionIdx : Callable.value("InvokeCallableInstructions", inja::json::array()))
			{
				const inja::json& Inst = CallableJson["Instructions"][InstructionIdx.get<int32>()];
				const int32 InnerIdx = Inst.value("CallableIndexToInvoke", -1);
				if (InnerIdx >= 0 && !SeenIndices.Contains(InnerIdx))
				{
					SeenIndices.Add(InnerIdx);
					InnerCallablesArr.push_back(CallableJson["Callables"][InnerIdx]);
				}
			}

			CallableJson["InnerCallables"] = InnerCallablesArr;
		}

		// Compute frame array sizes for Initialize().
		// Block and callable indices are global across the asset, so we size
		// the frame arrays to cover the highest index used by this callable.
		{
			int32 MaxBlockIndex = -1;
			int32 MaxCallableIndex = -1;

			for (const auto& Block : CallableJson["Blocks"])
			{
				if (Block.value("CallableIndex", -1) == Entry.Index)
				{
					MaxBlockIndex = FMath::Max(MaxBlockIndex, Block.value("Index", -1));
				}
			}

			// Inner callables need slots in SliceOffsetsPerCallable.
			for (const auto& InstructionIdx : Callable.value("Instructions", inja::json::array()))
			{
				const inja::json& Inst = CallableJson["Instructions"][InstructionIdx.get<int32>()];
				if (Inst.contains("CallableIndexToInvoke"))
				{
					MaxCallableIndex = FMath::Max(MaxCallableIndex, Inst.value("CallableIndexToInvoke", -1));
				}
			}
			for (const auto& Block : CallableJson["Blocks"])
			{
				if (Block.value("CallableIndex", -1) == Entry.Index)
				{
					for (const auto& InstructionIdx : Block.value("Instructions", inja::json::array()))
					{
						const inja::json& Inst = CallableJson["Instructions"][InstructionIdx.get<int32>()];
						if (Inst.contains("CallableIndexToInvoke"))
						{
							MaxCallableIndex = FMath::Max(MaxCallableIndex, Inst.value("CallableIndexToInvoke", -1));
						}
					}
				}
			}

			CallableJson["FrameLazyBranchCount"] = MaxBlockIndex + 1;
			CallableJson["FrameCallableCount"] = MaxCallableIndex + 1;
		}

		// The output folder is always the configured output folder.
		// Module overrides affect the callable's TargetModule metadata (used by
		// templates for the UE_API macro) but do NOT change the filesystem path.
		const FString& OutputFolder = ConvSettings.OutputFolder;

		// Render header and body from their respective templates.
		auto RenderTemplate = [&](const TSharedPtr<FRigVMCodeTemplate>& InTemplate, const FString& InFileExtension) -> TSharedPtr<FRigVMCodeOutput>
		{
			TSharedPtr<FRigVMCodeOutput> Output = MakeShared<FRigVMCodeOutput>();
			Output->Name = UniqueShortName + TEXT("_NativizedFn") + InFileExtension;
			Output->OutputFolder = OutputFolder;
			Output->FilePath = FPaths::Combine(OutputFolder, Output->Name);

			FRigVMCodeEnvironment Environment(TemplateFolder, InConverter.Get());

			const std::string Content = StringCast<ANSICHAR>(*InTemplate->GetContent()).Get();
			const std::string_view ContentView(Content.c_str(), Content.length());

#if PLATFORM_EXCEPTIONS_DISABLED
			Output->Content = FRigVMCodeConverter::FromJson(Environment.render(ContentView, CallableJson));
#else
			try
			{
				Output->Content = FRigVMCodeConverter::FromJson(Environment.render(ContentView, CallableJson));
			}
			catch (inja::RenderError& e)
			{
				Output->ErrorMessage = FRigVMCodeConverter::FromJson(e.message);
				Output->Content.Reset();
				UE_LOGF(LogRigVMDeveloper, Error,
					"Render error in shared function '%ls' (%ls): '%ls', line %d, column %d",
					*UniqueShortName, *InFileExtension, *Output->ErrorMessage,
					static_cast<int32>(e.location.line), static_cast<int32>(e.location.column));
			}
			catch (inja::InjaError& e)
			{
				Output->ErrorMessage = FRigVMCodeConverter::FromJson(e.message);
				Output->Content.Reset();
				UE_LOGF(LogRigVMDeveloper, Error,
					"Template error in shared function '%ls' (%ls): '%ls'",
					*UniqueShortName, *InFileExtension, *Output->ErrorMessage);
			}
#endif

			return Output;
		};

		TSharedPtr<FRigVMCodeOutput> HeaderOutput = RenderTemplate(HeaderTemplate, TEXT(".h"));
		TSharedPtr<FRigVMCodeOutput> BodyOutput = RenderTemplate(BodyTemplate, TEXT(".cpp"));
		Outputs.Add(HeaderOutput);
		Outputs.Add(BodyOutput);

		// Record successful generation so subsequent passes skip this hash.
		// Only add to the map if both outputs rendered valid content.
		if (HeaderOutput->Content.IsSet() && BodyOutput->Content.IsSet())
		{
			GeneratedCallableMap.Add(CallableIdentity, UniqueShortName);
		}
		else
		{
			bGenerationFailed = true;
		}

		SlowTask.EnterProgressFrame(1.f);
	}

	return Outputs;
}

#undef TOJSON
#undef FROMJSON
