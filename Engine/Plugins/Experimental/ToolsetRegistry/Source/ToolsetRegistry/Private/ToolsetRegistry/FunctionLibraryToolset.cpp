// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/FunctionLibraryToolset.h"

#include "Async/Future.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/SharedPointer.h"
#include "UObject/FieldIterator.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtrTemplates.h"
#include "UObject/UObjectGlobals.h"

#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/JsonValueOrError.h"
#include "ToolsetRegistry/ManifestBaker.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/ObjectFunctionToolCall.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/ToolsetErrorReporting.h"
#include "ToolsetRegistry/ToolsetManifestPaths.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"
#include "ToolsetRegistry/ValueOrErrorFuture.h"

namespace UE::ToolsetRegistry::Private
{
	// Hidden tools stay out of the suggestions so they remain indistinguishable from tools that do not exist.
	static FString DescribeUnknownTool(const FString& ToolsetName, const FString& ToolName, const TMap<FString, TSharedPtr<FObjectFunctionToolCall>>& Tools, const TArray<FName>& HiddenTools)
	{
		TArray<FString> Names;

		for (const TPair<FString, TSharedPtr<FObjectFunctionToolCall>>& Pair : Tools)
		{
			if (!HiddenTools.Contains(FName(*Pair.Key)))
			{
				Names.Add(Pair.Key);
			}
		}

		if (Names.IsEmpty())
		{
			return FString::Printf(TEXT("Unknown tool %s"), *ToolName);
		}

		const Internal::FStringSimilaritySummarizer Summarizer(ToolName);
		// Hosts expose discovery under different tool names, so name the action rather than a tool.
		const FString HowToList = FString::Printf(TEXT("describe toolset %s to see them all"), *ToolsetName);
		const FString Closest = Summarizer.Summarize(Names, HowToList, 3, 3);

		return FString::Printf(TEXT("Unknown tool %s in toolset %s. Closest tools: %s"), *ToolName, *ToolsetName, *Closest);
	}

	// Registration only. Registering against an interface costs the compile-time check
	// TSubclassOf<UToolsetDefinition> used to give, so the diagnostic has to name both halves
	// for the failure to be actionable.
	static bool IsToolsetClass(const UClass* InClass, const TCHAR* Verb)
	{
		if (!InClass->ImplementsInterface(UToolsetProvider::StaticClass()))
		{
			UE_LOGF(LogToolsetRegistry, Error,
				"Cannot %ls '%ls': it does not implement IToolsetProvider. Derive from "
				"UToolsetDefinition, or add IToolsetProvider to the class's base list.",
				Verb, *InClass->GetPathName());
			return false;
		}

		// A Blueprint can declare the interface without supplying the C++ half, which satisfies
		// ImplementsInterface while leaving nothing for the registry to dispatch on.
		if (Cast<IToolsetProvider>(InClass->GetDefaultObject()) == nullptr)
		{
			UE_LOGF(LogToolsetRegistry, Error,
				"Cannot %ls '%ls': it declares IToolsetProvider in Blueprint only. Derive from "
				"UToolsetDefinition, or from a C++ class that implements the interface.",
				Verb, *InClass->GetPathName());
			return false;
		}

		return true;
	}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	// Returns ModuleName's manifest from -ToolsetDevManifestDir, or nullptr if there is none.
	static UToolsetRegistryManifest* LoadDevManifest(FName ModuleName)
	{
		FString Dir;
		if (!FParse::Value(FCommandLine::Get(), TEXT("ToolsetDevManifestDir="), Dir))
		{
			return nullptr;
		}

		const FString FilePath = FPaths::Combine(Dir, ModuleName.ToString() + TEXT(".json"));
		FString JsonText;
		if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
		{
			UE_LOGF(LogToolsetRegistry, Log,
				"No dev manifest for module '%ls' at '%ls'; using the cooked manifest", *ModuleName.ToString(), *FilePath);
			return nullptr;
		}

		TSharedPtr<FJsonObject> Root;
		UToolsetRegistryManifest* Manifest = NewObject<UToolsetRegistryManifest>(GetTransientPackage());
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(JsonText), Root) || !Root.IsValid()
			|| !FJsonObjectConverter::JsonObjectToUStruct(Root.ToSharedRef(), UToolsetRegistryManifest::StaticClass(), Manifest)
			|| Manifest->ModuleName != ModuleName)
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Dev manifest at '%ls' is not a manifest for module '%ls'; using the cooked manifest", *FilePath, *ModuleName.ToString());
			return nullptr;
		}

		UE_LOGF(LogToolsetRegistry, Display, "Using dev manifest for module '%ls' from '%ls'", *ModuleName.ToString(), *FilePath);
		return Manifest;
	}
#endif
}

namespace UE::ToolsetRegistry
{

	FFunctionLibraryToolset::FFunctionLibraryToolset(FToolsetManifestEntry&& InEntry) :
		Entry(MoveTemp(InEntry))
	{
		UClass* ResolvedClass = Entry.ToolsetClass.TryLoadClass<UObject>();
		checkf(ResolvedClass,
			TEXT("FFunctionLibraryToolset: could not resolve toolset class %ls "
				 "from the baked manifest entry. The manifest does not match the running code; "
				 "re-cook to regenerate."),
			*Entry.ToolsetClass.ToString());
		// Providers share no base, so the load above is constrained only to UObject and a stale
		// path can resolve to something that is not a toolset.
		checkf(ResolvedClass->ImplementsInterface(UToolsetProvider::StaticClass()),
			TEXT("FFunctionLibraryToolset: manifest class %ls does not implement IToolsetProvider. "
				 "The manifest does not match the running code; re-cook to regenerate."),
			*Entry.ToolsetClass.ToString());
		ToolsetClass = ResolvedClass;
		ToolsetName = FFunctionLibraryToolset::GetToolsetClassName(ResolvedClass);
		GenerateToolCallObjects();
	}

	TSharedPtr<FFunctionLibraryToolset> FFunctionLibraryToolset::CreateForClass(
		TNotNull<UClass*> InToolsetClass)
	{
		if (!Private::IsToolsetClass(InToolsetClass, TEXT("register")))
		{
			return nullptr;
		}

		const FString ToolsetName = GetToolsetClassName(InToolsetClass);
		FToolsetManifestEntry Entry;

#if WITH_METADATA
		// When GIsEditor is false, python toolsets do not work.
		// There is a current design decision (bug?) that meta data on renamed objects is orphaned when GIsEditor is false
		// This means python toolsets do not work (meta data is lost). From what I can tell, this is intentional since it's not really a supported path (-game and very specific commandlets)
		// As such, the easiest thing to do is just return here silently. Otherwise we get a ton of warning spam about missing meta data.
		// The other option is to remove the GIsEditor check in Engine/Source/Runtime/CoreUObject/Private/UObject/MetaData.cpp : FMetaDataUtilities::FMoveMetadataHelperContext (but this seems risky)
		static const FName PythonGeneratedClassName(TEXT("PythonGeneratedClass"));
		if (!GIsEditor && InToolsetClass->GetClass()->GetFName() == PythonGeneratedClassName)
		{
			return nullptr;
		}

		Entry = BakeEntryForToolsetClass(InToolsetClass);
#else
		// Cooked non-editor: UFunction metadata is stripped, use the pre-baked manifest.
		const FString PackageName = InToolsetClass->GetPackage()->GetName();
		const FName ModuleName = GetManifestModuleForClass(InToolsetClass);
		if (ModuleName.IsNone())
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Cannot register Toolset %ls: %ls is not a /Script/ module package, so it has no cooked manifest",
				*ToolsetName, *PackageName);
			return nullptr;
		}
		const FString ManifestObjectPath = GetCookedManifestObjectPath(ModuleName);
		UToolsetRegistryManifest* Manifest = nullptr;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
		Manifest = Private::LoadDevManifest(ModuleName);
#endif
		if (!Manifest)
		{
			Manifest = LoadObject<UToolsetRegistryManifest>(nullptr, *ManifestObjectPath);
		}
		if (!Manifest)
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Cannot register Toolset %ls: no baked manifest at %ls",
				*ToolsetName, *ManifestObjectPath);
			return nullptr;
		}
		const FToolsetManifestEntry* EntryPtr = Manifest->Toolsets.Find(FName(*ToolsetName));
		if (!EntryPtr)
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Cannot register Toolset %ls: no entry in baked manifest at %ls "
				"(is the toolset missing AIRuntimeCallable tools?)",
				*ToolsetName, *ManifestObjectPath);
			return nullptr;
		}
		// Copy: the manifest UAsset is shared and may be re-consulted (e.g. re-registration
		// after unregister). Copies of FToolsetManifestEntry are cheap-ish and correct.
		Entry = *EntryPtr;
		FilterEntryToRuntimeCallable(Entry, ToolsetName);
#endif

		if (Entry.Tools.IsEmpty())
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Unable to register Toolset %ls: invalid tool list", *ToolsetName);
			return nullptr;
		}

		return MakeShared<FFunctionLibraryToolset>(MoveTemp(Entry));
	}

	bool FFunctionLibraryToolset::IsValid() const
	{
		const TStrongObjectPtr<UClass> Toolset = ToolsetClass.Pin();
		return Toolset && !Toolset->HasAnyClassFlags(CLASS_NewerVersionExists);
	}

	FString FFunctionLibraryToolset::GetToolsetVersion() const
	{
		static const FString UnknownVersion(TEXT("Unknown"));
		TStrongObjectPtr<UClass> Toolset = ToolsetClass.Pin();
		if (!Toolset)
		{
			return UnknownVersion;
		}

		const IToolsetProvider* Definition =
			Cast<IToolsetProvider>(Toolset.Get()->GetDefaultObject());
		if (!ensure(Definition))
		{
			return UnknownVersion;
		}

		return Definition->GetToolsetVersion();
	}

	TArray<FName> FFunctionLibraryToolset::GetToolsToHide() const
	{
		const TStrongObjectPtr<UClass> Toolset = ToolsetClass.Pin();
		if (!Toolset)
		{
			return {};
		}

		UObject* CDO = Toolset.Get()->GetDefaultObject();
		if (!ensure(Cast<IToolsetProvider>(CDO)))
		{
			return {};
		}

		FToolsetRegistry* Registry = FToolsetRegistry::Get();
		if (Registry == nullptr)
		{
			// No registry (cooked / no-editor): nothing registered, so nothing to hide.
			return {};
		}

		TArray<FName> Hidden;
		for (const TScriptInterface<IToolsetPermissionProvider>& Provider : Registry->GetToolsetPermissionProviders())
		{
			// Execute_ rather than calling through the interface pointer: these are Blueprint
			// events, so the generated thunk is what routes to an override.
			if (IToolsetProvider::Execute_IsToolsetHidden(CDO, Provider))
			{
				TArray<FName> EveryTool;
				Entry.Tools.GenerateKeyArray(EveryTool);
				return EveryTool;
			}

			for (const FName& ToolName : IToolsetProvider::Execute_GetToolsToHide(CDO, Provider))
			{
				Hidden.AddUnique(ToolName);
			}
		}
		return Hidden;
	}

	FToolsetJsonSchema FFunctionLibraryToolset::GetJsonSchemaInternal() const
	{
		const TArray<FName> Hidden = GetToolsToHide();
		if (Hidden.IsEmpty())
		{
			// Nothing withheld: hand back the baked schema untouched. This is the default state, so
			// the rebuild below only ever runs for a host that restricts something.
			return Entry.JsonSchema.Get();
		}

		const TSharedPtr<FJsonObject>& Object = Entry.JsonSchema.Get().GetJsonObject();
		const TArray<TSharedPtr<FJsonValue>>* SchemaTools = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(TEXT("tools"), SchemaTools))
		{
			return Entry.JsonSchema.Get();
		}

		TArray<TSharedPtr<FJsonValue>> VisibleTools;
		for (const TSharedPtr<FJsonValue>& ToolValue : *SchemaTools)
		{
			const TSharedPtr<FJsonObject>* ToolObject = nullptr;
			FString QualifiedName;
			if (ToolValue->TryGetObject(ToolObject) &&
				(*ToolObject)->TryGetStringField(TEXT("name"), QualifiedName))
			{
				// Schema entries are named "Toolset.Tool"; GetToolsToHide reports bare UFunction names,
				// so match on the qualified name ending in ".ToolName" rather than splitting it apart.
				bool bIsHidden = false;
				for (const FName& HiddenName : Hidden)
				{
					if (QualifiedName.EndsWith(TEXT(".") + HiddenName.ToString(), ESearchCase::IgnoreCase))
					{
						bIsHidden = true;
						break;
					}
				}
				if (bIsHidden)
				{
					continue;
				}
			}
			VisibleTools.Add(ToolValue);
		}

		// Copy so the baked schema keeps every tool for the next caller.
		TSharedRef<FJsonObject> VisibleSchema = MakeShared<FJsonObject>(*Object);
		VisibleSchema->SetArrayField(TEXT("tools"), VisibleTools);
		return FToolsetJsonSchema(VisibleSchema);
	}

	UObject* FFunctionLibraryToolset::ResolveDispatchTarget() const
	{
		const TStrongObjectPtr<UClass> Toolset = ToolsetClass.Pin();
		if (!Toolset)
		{
			return nullptr;
		}

		UObject* CDO = Toolset.Get()->GetDefaultObject();
		const IToolsetProvider* Definition = Cast<IToolsetProvider>(CDO);
		if (!ensure(Definition))
		{
			// The constructor rejects a class that does not implement the interface, but that
			// check is compiled out of shipping. Refuse rather than dispatch tools onto a class
			// that is not a toolset; the caller reports it as an unresolved target.
			return nullptr;
		}

		if (!Definition->UsesInstanceDispatch())
		{
			return CDO;
		}
		return Definition->ResolveToolDispatchTarget();
	}

	void FFunctionLibraryToolset::GenerateToolCallObjects()
	{
		Tools.Empty();

		TStrongObjectPtr<UClass> Toolset = ToolsetClass.Pin();
		if (!Toolset)
		{
			return;
		}

		UObject* Target = ResolveDispatchTarget();
		if (!Target)
		{
			// Instance dispatch with no instance yet. ExecuteToolInternal retries the
			// resolution on every call, so this is recoverable rather than fatal.
			return;
		}
		BoundDispatchTarget = Target;

		for (const TPair<FName, FToolsetToolManifestEntry>& Pair : Entry.Tools)
		{
			UFunction* Function = Toolset->FindFunctionByName(Pair.Key);
			if (!Function)
			{
				UE_LOGF(LogToolsetRegistry, Warning,
					"Baked manifest references UFunction '%ls' on toolset '%ls' but the class does not have it. Skipping.",
					*Pair.Key.ToString(), *ToolsetName);
				continue;
			}

			Tools.Add(
				Function->GetName(),
				FObjectFunctionToolCall::Create(
					TNotNull<UObject*>(Target),
					TNotNull<UFunction*>(Function),
					Pair.Value));
		}
	}

	TFuture<TValueOrError<FString, FString>> FFunctionLibraryToolset::ExecuteToolInternal(
		const FString& ToolName, const FString& JsonInput, FToolCallContext Context)
	{
		using namespace UE::ToolsetRegistry::Internal;

		const TStrongObjectPtr<UClass> Toolset = ToolsetClass.Pin();
		if (!Toolset)
		{
			return FStringValueOrErrorFuture::MakeError(TEXT("Invalid Toolset Class"));
		}

		UObject* Target = ResolveDispatchTarget();
		if (!Target)
		{
			return FStringValueOrErrorFuture::MakeError(FString::Printf(
				TEXT("Toolset %s uses instance dispatch but its dispatch target could not be "
					 "resolved. The instance does not exist yet, or has been destroyed."),
				*ToolsetName));
		}
		if (Target != BoundDispatchTarget.Get())
		{
			GenerateToolCallObjects();
		}

		// A tool the definition withholds must be indistinguishable from one that does not exist,
		// so this reports the same error as an unknown name rather than a distinct "hidden" one.
		const TArray<FName> HiddenTools = GetToolsToHide();
		if (HiddenTools.Contains(FName(*ToolName)))
		{
			return FStringValueOrErrorFuture::MakeError(Private::DescribeUnknownTool(ToolsetName, ToolName, Tools, HiddenTools));
		}

		const TSharedPtr<FObjectFunctionToolCall>* ToolCallPtr = Tools.Find(ToolName);
		if (!ToolCallPtr)
		{
			return FStringValueOrErrorFuture::MakeError(Private::DescribeUnknownTool(ToolsetName, ToolName, Tools, HiddenTools));
		}

		TSharedPtr<FObjectFunctionToolCall> ToolCall = *ToolCallPtr;
		check(ToolCall);

		FObjectFunctionToolCall::FFunctionInputParamsJson JsonParams;
		JsonParams.Set<FString>(JsonInput);

		// Capture script errors raised by the tool during execution. Note: script errors raised by
		// tools running outside of the game thread will not be captured correctly.
		TSharedPtr<FToolCallExceptionHandler> ExceptionHandler = MakeShared<FToolCallExceptionHandler>();
		ensureAlways(IsInGameThread());

		const FString ToolNameCopy = ToolName;
		return ToolCall->Execute(JsonParams, ExceptionHandler, MoveTemp(Context)).Next(
			[
				Toolset,  // Capture to keep alive.
				ToolCall = ToolCall,
				ExceptionHandler = ExceptionHandler,
				ToolNameCopy = ToolNameCopy
			](FJsonValueOrError&& ToolCallResult) -> TValueOrError<FString, FString>
			{
				ensureAlways(IsInGameThread());
				if (ToolCallResult.HasError())
				{
					return MakeError(ToolCallResult.StealError());
				}
				else if (
					FString ScriptException = ExceptionHandler->GetException();
					!ScriptException.IsEmpty())
				{
					// If the tool raised an error, return that.
					return MakeError(MoveTemp(ScriptException));
				}
				check(ToolCallResult.HasValue());
				TSharedPtr<FJsonValue> ResultValue = ToolCallResult.StealValue();
				if (!ResultValue.IsValid())
				{
					return MakeError(
						FString::Printf(
							TEXT("Unable to serialize result from executing tool %s"),
							*ToolNameCopy));
				}
				return MakeValue(
					UE::ToolsetRegistry::Internal::JsonToString(ResultValue.ToSharedRef()));
			});

	}

	TArray<FString> FFunctionLibraryToolset::GetToolNames() const
	{
		TArray<FString> ToolNames;
		Tools.GenerateKeyArray(ToolNames);
		return ToolNames;
	}

	/*static*/ FString FFunctionLibraryToolset::GetToolsetClassName(const UClass* InClass)
	{
		FString Name;
		if (InClass == nullptr)
		{
			return Name;
		}
		const FString ClassName = InClass->GetName();
		Name = ClassName;
		check(InClass->GetOuter());
		const FString PackageName = InClass->GetOuter()->GetName();
		int32 LastSlashIndex;
		FString QualifierName;
		if (ensure(PackageName.FindLastChar('/', LastSlashIndex)))
		{
			// Convert package name like "/Script/ToolsetRegistry" to a shorter qualifier like
			// "ToolsetRegistry".
			QualifierName = PackageName.RightChop(LastSlashIndex + 1);
			if (QualifierName.EndsWith(FString("_PY")))
			{
				// Special handling for Python packages: convert package name like
				// "/ToolsetRegistry/Python/toolset_registry/tests/demo_toolset_PY" as generated by
				// PyUtil::GetGeneratedTypeOuterAndName, to "toolset_registry.tests.demo_toolset".
				TArray<FString> PackageParts;
				PackageName.ParseIntoArray(PackageParts, TEXT("/"));
				int32 PythonPartIndex;
				if (PackageParts.FindLast(TEXT("Python"), PythonPartIndex))
				{
					PackageParts.RemoveAt(0, PythonPartIndex + 1);
				}
				if (int32 ChopIndex = PackageParts.Last().Find(TEXT("_PY")); ChopIndex != INDEX_NONE)
				{
					PackageParts.Last() = PackageParts.Last().Left(ChopIndex);
				}
				QualifierName = FString::Join(PackageParts, TEXT("."));
			}

			Name = QualifierName + TEXT(".") + ClassName;
		}
		return Name;
	}
}
