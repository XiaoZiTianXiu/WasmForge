// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsRoundtripTest.h"

#include "PlainPropsBuildSchema.h"
#include "PlainPropsLinker.h"
#include "PlainPropsLoadMember.h"
#include "PlainPropsMount.h"
#include "PlainPropsParse.h"
#include "PlainPropsPrint.h"
#include "PlainPropsRestoreOverridableInternal.h"
#include "PlainPropsSaveOverridableInternal.h"
#include "PlainPropsSpecify.h"
#include "PlainPropsUObjectBindingsInternal.h"
#include "PlainPropsUObjectDiffInternal.h"
#include "PlainPropsUObjectHooks.h"
#include "PlainPropsUObjectLoadSave.h"
#include "PlainPropsUObjectMetaBindingsInternal.h"
#include "PlainPropsUObjectRuntime.h"
#include "PlainPropsWrite.h"

#include "Algo/Find.h"
#include "Async/ParallelFor.h"
#include "HAL/FileManager.h"
#include "JsonObjectGraph/Stringify.h"
#include "Logging/StructuredLog.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"
#include "Serialization/BufferWriter.h"
#include "Serialization/LargeMemoryReader.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/UnversionedPropertySerializationInternal.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/LinkerLoad.h"
#include "UObject/LinkerSave.h"
#include "UObject/NameBatchSerialization.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/TextProperty.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/OverridableManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "StructUtils/UserDefinedStruct.h"

namespace PlainProps::UE
{

////////////////////////////////////////////////////////////////////////////////

bool IsHookingEditor()
{
#if WITH_EDITOR
	const TCHAR* Params = FCommandLine::Get();
	if (!FParse::Param(Params, TEXT("pphooks")))
	{
		return false;
	}

	if (FString Value; !FParse::Value(Params, TEXT("-sandbox="), Value))
	{
		return false;
	}
#endif // WITH_EDITOR

	return (WITH_EDITOR != 0);
}

static bool IsRunningResaveCommandlet()
{
	return (GetCommandletNameFromCmdline() == TEXT("ResavePlainProps"));
}

PLAINPROPSUOBJECT_API EBindMode GetBindModeFromCommandLine()
{
	if (!IsRunningCommandlet())
	{
		return IsHookingEditor() ? EBindMode::Source : EBindMode::None;
	}

	FStringView Params = FCommandLine::Get();

	if (Params.Find(TEXT("-bind=source")) != INDEX_NONE)
	{
		return EBindMode::Source;
	}

	if (Params.Find(TEXT("-bind=runtime")) != INDEX_NONE)
	{
		return EBindMode::Runtime;
	}

	return IsRunningResaveCommandlet() ? EBindMode::Source : EBindMode::All;
}

PLAINPROPSUOBJECT_API EBatchType GetBatchTypeFromCommandLine()
{
	if (!IsRunningCommandlet())
	{
		return EBatchType::Linker;
	}

	FStringView Params = FCommandLine::Get();

	if (Params.Find(TEXT("-batch=linker")) != INDEX_NONE)
	{
		return EBatchType::Linker;
	}

	return IsRunningResaveCommandlet() ? EBatchType::Linker : EBatchType::Plain;
}

////////////////////////////////////////////////////////////////////////////////

enum class EMarkupFormat { Yaml, Json };

static FStringView GetMarkupExtension(EMarkupFormat MarkupFormat)
{
	return (MarkupFormat == EMarkupFormat::Yaml) ? TEXTVIEW(".yaml") : TEXTVIEW(".json");
}

static FString GetPackageRelativePath(UPackage* Package)
{
	static FString EngineDir = FPaths::ConvertRelativePathToFull(FPaths::EngineDir());
	static FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());

	const FString& Extension =
		Package->ContainsMap() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();

	FString LocalFilename;
	bool bHasFilename = FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), LocalFilename, Extension);
	check(bHasFilename);
	LocalFilename = FPaths::ConvertRelativePathToFull(MoveTemp(LocalFilename));

	if (LocalFilename.StartsWith(EngineDir, ESearchCase::IgnoreCase))
	{
		return TEXT("Engine/") + LocalFilename.Mid(EngineDir.Len());
	}
	else if (LocalFilename.StartsWith(ProjectDir, ESearchCase::IgnoreCase))
	{
		return FApp::GetProjectName() + FString(TEXT("/")) + LocalFilename.Mid(ProjectDir.Len());
	}

	checkNoEntry();
	return {};
}

static FString GetRoundtripDir()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PlainProps"));
}

static FString GetResaveDir()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PlainPacks"));
}

static FString GetRoundtripPackageFilename(UPackage* Package)
{
	return FPaths::Combine(GetRoundtripDir(), GetPackageRelativePath(Package));
}

static FString GetResavePackageFilename(UPackage* Package)
{
	return FPaths::Combine(GetResaveDir(), GetPackageRelativePath(Package));
}

static void SetLoadedPath(UPackage* Package, FStringView SavePackageFilename)
{
	FPackagePath PackagePath = FPackagePath::FromLocalPath(SavePackageFilename);
	Package->SetLoadedPath(PackagePath);
}

static FString GetMarkupFilename(FName PackageName, const FPackagePath& PackagePath, EMarkupFormat MarkupFormat, FStringView Suffix = {})
{
	TStringBuilder<256> NameStr;
	PackageName.AppendString(NameStr);
	
	TStringBuilder<256> Path;
#if UE_SUPPORT_FULL_PACKAGEPATH
	PackagePath.AppendLocalBaseFilenameWithPath(Path);
	// keep path, but replace base name with the in-memory name that may include 8848/8849 roundtrip numbers
	Path.RemoveSuffix(FPathViews::GetBaseFilename(Path.ToView()).Len());
	Path.Append(FPathViews::GetBaseFilename(NameStr));
#else
	Path << FPaths::Combine(GetRoundtripDir(), NameStr);
#endif
	if (Suffix.Len())
	{
		Path << Suffix;
	}
	Path << GetMarkupExtension(MarkupFormat);
	return Path.ToString();
}

static void StringifyUObjectToJsonFile(const UObject* Object)
{
	if (!Object)
	{
		return;
	}

	EJsonStringifyFlags StringifyFlags =
		EJsonStringifyFlags::DisableDeltaEncoding | EJsonStringifyFlags::DisableNativeSerializers;
	if (FUtf8String Json(::UE::JsonObjectGraph::Stringify({Object}, {StringifyFlags})); Json.Len())
	{
		UPackage* Package = Object->GetPackage();
		TStringBuilder<256> Suffix;
		if (Object->GetOuter())
		{
			Suffix.AppendChar('.');
			Object->GetFName().AppendString(Suffix);
		}
		Suffix << ".Stringify";
		FString StringifyPath = GetMarkupFilename(Package->GetFName(), Package->GetLoadedPath(), EMarkupFormat::Json, Suffix.ToView());
		UE_LOGFMT(LogPlainPropsUObject, Log, "Writing {StringifyPath} ({KB}KB)...", *StringifyPath, Json.Len() >> 10);
		if (TUniquePtr<FArchive> Ar(IFileManager::Get().CreateFileWriter(*StringifyPath)); Ar)
		{
			Ar->Serialize((void*)Json.GetCharArray().GetData(), Json.GetCharArray().Num() - 1);
		}
	}
}

struct FMemoryPropertyBatch
{
	TArray<FText> Texts; // Tricky to serialize intrusively

	static FSoleMemberSpec Spec(FName*, FDeclId Id)
	{
		return {Id, GUE.Members.Id, Specify<uint64>()};
	}

	static void Save(FMemberBuilder& Out, FName In, const FSaveContext&)
	{
		Out.Add(GUE.Members.Id, FSensitiveName(In).ToUnstableInt());
	}

	static void Load(FName& Out, FStructLoadView In)
	{
		Out = FSensitiveName::FromUnstableInt(LoadSole<FSensitiveName::IntType>(In)).ToName();
	}

	static FSoleMemberSpec Spec(FText*, FDeclId Id)
	{
		return {Id, GUE.Members.Id, Specify<int32>()};
	}

	void Save(FMemberBuilder& Out, const FText& In, const FSaveContext&)
	{
		Out.Add(GUE.Members.Id, Texts.Num());
		Texts.Add(In);
	}

	void Load(FText& Out, FStructLoadView In) const
	{
		Out = Texts[LoadSole<int32>(In)];
	}

	static FSoleMemberSpec Spec(FObjectHandle*, FDeclId Id)
	{
		return {Id, GUE.Members.Id, Specify<uint64>()};
	}

	static void Save(FMemberBuilder& Out, FObjectHandle In, const FSaveContext&)
	{
		static_assert(sizeof(In) == sizeof(uint64));
		Out.Add(GUE.Members.Id, reinterpret_cast<const uint64&>(In));
	}
	
	static constexpr void Plan(FObjectHandle*, FMemcpyLoadPlan& Out)
	{
		Out.Size = sizeof(FObjectHandle);
	}

	static FSoleMemberSpec Spec(FWeakObjectPtr*, FDeclId Id)
	{
		return {Id, GUE.Members.Id, Specify<uint64>()};
	}

	static void Save(FMemberBuilder& Out, const FWeakObjectPtr& In, const FSaveContext&)
	{
		// Save ObjectSerialNumber + ObjectIndex a single uint64
		static_assert(sizeof(FWeakObjectPtr) == sizeof(uint64));
		Out.Add(GUE.Members.Id, reinterpret_cast<const uint64&>(In));
	}

	static constexpr void Plan(FWeakObjectPtr*, FMemcpyLoadPlan& Out)
	{
		Out.Size = sizeof(FWeakObjectPtr);
	}

	static FSoleMemberSpec Spec(FSoftObjectPtr*, FDeclId Id)
	{
		return {Id, GUE.Members.Id, FMemberSpec(GUE.Structs.SoftObjectPath)};
	}

	static void Save(FMemberBuilder& Out, const FSoftObjectPtr& In, const FSaveContext& Ctx)
	{
		FBuiltStruct* SoftPath = SaveStruct(&In.GetUniqueID(), GUE.Structs.SoftObjectPath, Ctx);
		Out.AddStruct(GUE.Members.Id, GUE.Structs.SoftObjectPath, SoftPath);
	}

	static void Load(FSoftObjectPtr& Out, FStructLoadView In)
	{
		Out.ResetWeakPtr();
		LoadSoleStruct(&Out.GetUniqueID(), In);
	}
	
	static FSoleMemberSpec Spec(FLazyObjectPtr*, FDeclId Id)
	{
		return {Id, GUE.Members.Id, FMemberSpec(GUE.Structs.Guid)};
	}
	
	static void Save(FMemberBuilder& Out, const FLazyObjectPtr& In, const FSaveContext& Ctx)
	{
		FBuiltStruct* Guid = SaveStruct(&In.GetUniqueID(), GUE.Structs.Guid, Ctx);
		Out.AddStruct(GUE.Members.Id, GUE.Structs.Guid, Guid);
	}

	static void Load(FLazyObjectPtr& Out, FStructLoadView In)
	{
		Out.ResetWeakPtr();
		LoadSoleStruct(&Out.GetUniqueID(), In);
	}
};

////////////////////////////////////////////////////////////////////////////////////////////////

struct FMemoryBatch
{
	TArray64<uint8>				Data;
	TArray<FStructId>			RuntimeIds; // To avoid reindexing schema FType
	FMemoryPropertyBatch		Properties; // Contains FTexts referenced from Data
};

class FMemoryBatchLoader
{
public:
	FMemoryBatchLoader(const FCustomBindings& Customs, FMemoryView Data, TConstArrayView<FStructId> RuntimeIds)
	{
		// Read and mount schemas
		FByteReader It(Data);
		verify(It.Grab<uint32>() == Magics[0]);
		verify(It.Grab<uint32>() == Magics[1]);
		It.SkipAlignmentPadding<uint32>();
		uint32 SchemasSize = It.Grab<uint32>();
		const FSchemaBatch* SavedSchemas = ValidateSchemas(It.GrabSlice(SchemasSize));
		verify(It.Grab<uint32>() == Magics[2]);
		
		FSchemaBatchId Batch = MountReadSchemas(SavedSchemas);

		// Read objects
 		while (uint64 NumBytes = It.GrabVarIntU())
		{	
			FByteReader ObjIt(It.GrabSlice(NumBytes));
			verify(ObjIt.Grab<uint32>() == Magics[3]);
			FStructSchemaId Id = { ObjIt.Grab<uint32>() };
			check(Id != FStructSchemaId{});
			Objects.Add({ { Id, Batch }, ObjIt });
		}
		
		verify(It.Grab<uint32>() == Magics[4]);
		verify(GrabNumAndArray<uint32>(It).Num() == Objects.Num());

		// Skip the default instances section (not exercised by the in-memory test)
		verify(It.Grab<uint32>() == Magics[5]);
		verify(It.GrabVarIntU() == 0);

		It.CheckEmpty();
		check(!Objects.IsEmpty());

		// Finally create load plans
		Plans = CreateLoadPlans(Batch, Customs, GUE.Schemas, RuntimeIds, ESchemaFormat::InMemoryNames);
	}

	~FMemoryBatchLoader()
	{
		check(LoadIdx == Objects.Num()); // Test should load all saved objects
		Plans.Reset();
		UnmountReadSchemas(Objects[0].Schema.Batch);
	}

	FORCENOINLINE void Load(UObject* Dst)
	{
		FStructView In = Objects[LoadIdx];
		LoadStruct(Dst, In.Values, In.Schema.Id, *Plans);
		++LoadIdx;
	}

	FORCENOINLINE void Reload(UObject* Dst, int32 ReloadIdx)
	{
		FStructView In = Objects[ReloadIdx];
		LoadStruct(Dst, In.Values, In.Schema.Id, *Plans);
	}

private:
	FLoadBatchPtr				Plans;
	TArray<FStructView>			Objects;
	int32						LoadIdx = 0;
	
	template<typename T>
	static TConstArrayView<T> GrabNumAndArray(/* in-out */ FByteReader& It)
	{
		uint32 Num = It.Grab<uint32>();
		return MakeArrayView(reinterpret_cast<const T*>(It.GrabBytes(Num * sizeof(T))), Num);
	}
};



#if PP_WITH_ENGINE_HOOKS

bool ShouldUseHooks(FArchive&);

#endif // PP_WITH_ENGINE_HOOKS



////////////////////////////////////////////////////////////////////////////////////////////////

// Similar to PlainProps FMemoryBatch but for storing FArchive property serialization results
struct FArchivedProperties
{
	TArray<uint8>			Data;
	TArray<FText>			Texts;
};

static constexpr uint32 RoundtripPortFlags = PPF_UseDeprecatedProperties | PPF_ForceTaggedSerialization;

// Match FMemoryPropertyBatch somewhat for a fair comparison, e.g. save FText on side and FName as integer
class FPropertyWriter final : public FMemoryWriter
{
	TArray<FText>& Texts;
public:
	FPropertyWriter(FArchivedProperties& Out) 
	: FMemoryWriter(Out.Data)
	, Texts(Out.Texts)
	{
		SetPortFlags(RoundtripPortFlags);
	}

	FORCENOINLINE void WriteProperties(UObject* Object, UObject* Defaults)
	{
		UClass* Class = Object->GetClass();
		// See DiffClass in UObject::SerializeScriptProperties
		UClass* DefaultsClass = Object->HasAnyFlags(RF_ClassDefaultObject) ? Class->GetSuperClass() : Class;
		Class->SerializeTaggedProperties(*this, reinterpret_cast<uint8*>(Object), DefaultsClass, reinterpret_cast<uint8*>(Defaults));
	}

	virtual FArchive& operator<<(FText& Value) override
	{
		int32 Idx = INDEX_NONE;
		if (!Value.IsEmpty())
		{
			Idx = Texts.Num();
			Texts.Add(Value);
		}
		return WriteValue(Idx);
	}
	virtual FArchive& operator<<(FName& Value) override				{ return WriteValue(FSensitiveName(Value).ToUnstableInt());}
	virtual FArchive& operator<<(UObject*& Value) override			{ return WriteValue(reinterpret_cast<uint64&>(Value)); }
	virtual FArchive& operator<<(FObjectPtr& Value) override		{ return WriteValue(reinterpret_cast<uint64&>(Value)); }
	virtual FArchive& operator<<(FWeakObjectPtr& Value) override	{ return WriteValue(reinterpret_cast<uint64&>(Value)); }
	virtual FArchive& operator<<(FLazyObjectPtr& Value) override	{ return WriteValue(Value.GetUniqueID()); }
	virtual FArchive& operator<<(FSoftObjectPtr& Value) override	{ Value.GetUniqueID().SerializePath(*this); return *this; }
	virtual FArchive& operator<<(FSoftObjectPath& Value) override	{ Value.SerializePath(*this); return *this; }
	virtual FString GetArchiveName() const override					{ return "FPropertyWriter"; }

	template<typename T>
	FArchive& WriteValue(T Value)
	{
		return *this << Value;
	}
};

class FPropertyReader final : public FMemoryReader
{
	const TArray<FText>& Texts;
public:
	FPropertyReader(const FArchivedProperties& Out)
	: FMemoryReader(Out.Data)
	, Texts(Out.Texts)
	{
		SetPortFlags(RoundtripPortFlags);
	}

	FORCENOINLINE void ReadProperties(UObject* Object, UObject* Defaults)
	{
		UClass* Class = Object->GetClass();
		// See DiffClass in UObject::SerializeScriptProperties
		UClass* DefaultsClass = Object->HasAnyFlags(RF_ClassDefaultObject) ? Class->GetSuperClass() : Class;
		Class->SerializeTaggedProperties(*this, reinterpret_cast<uint8*>(Object), DefaultsClass, reinterpret_cast<uint8*>(Defaults));
	}

	virtual FArchive& operator<<(FText& Value) override
	{ 
		int32 Idx = ReadValue<int32>();
		Value = Idx == INDEX_NONE ? FText::GetEmpty() : Texts[Idx];
		return *this;
	}

	virtual FArchive& operator<<(FName& Value) override
	{
		Value = FSensitiveName::FromUnstableInt(ReadValue<FSensitiveName::IntType>()).ToName();
		return *this;
	}

	virtual FArchive& operator<<(UObject*& Value) override			{ reinterpret_cast<uint64&>(Value) = ReadValue<uint64>(); return *this; }
	virtual FArchive& operator<<(FObjectPtr& Value) override		{ reinterpret_cast<uint64&>(Value) = ReadValue<uint64>(); return *this; }
	virtual FArchive& operator<<(FWeakObjectPtr& Value) override	{ reinterpret_cast<uint64&>(Value) = ReadValue<uint64>(); return *this; }
	virtual FArchive& operator<<(FLazyObjectPtr& Value) override	{ Value.ResetWeakPtr(); Value.GetUniqueID() = ReadValue<FUniqueObjectGuid>(); return *this; }
	virtual FArchive& operator<<(FSoftObjectPtr& Value) override	{ Value.ResetWeakPtr(); Value.GetUniqueID().SerializePath(*this); return *this; }
	virtual FArchive& operator<<(FSoftObjectPath& Value) override	{ Value.SerializePath(*this); return *this; }
	virtual FString GetArchiveName() const override					{ return "FPropertyReader"; }

	template<typename T>
	T ReadValue()
	{
		T Out;
		*this << Out;
		return Out;
	}
};

////////////////////////////////////////////////////////////////////////////////////////////////

struct FInstance
{
	FString PathName;
	UObject* Orig;
	UObject* Arch;
	UObject* Base;
	UObject* PP;
	UObject* TPS;
	UObject* UPS;
	FBindId Id;

	void Init()
	{
		UClass* Class = Orig->GetClass();
		Class->GetDefaultObject(/* create lazily */ true);
		Arch = Orig->GetArchetype();
		check(Arch != Orig);

		if (Arch->GetClass() != Class)
		{
			Arch->GetClass()->GetDefaultObject(/* create lazily */ true);
		}

		Id = GUE.Names.IndexBindId(IndexStruct(Class));
	}
};

static UObject* MakeEmptyInstance(UObject* Obj, FName Name)
{
	FStaticConstructObjectParameters Params(Obj->GetClass());
	Params.Outer = Obj->GetOuter();//GetTransientPackage();
	Params.Name = Name;
	Params.SetFlags = Obj->GetFlags();
	Params.Template = Obj->GetArchetype();
	Params.ExternalPackage = (Params.SetFlags & RF_HasExternalPackage) ? Obj->GetExternalPackage() : nullptr;
	Params.bAssumeTemplateIsArchetype = true;
	Params.bCopyTransientsFromClassDefaults = !(Params.SetFlags & RF_ClassDefaultObject);
	UObject* Result = StaticConstructObject_Internal(Params);

	// When creating CDOs the name passed-in will be ignored and the default name will be used instead.
	// (e.g., Default__MyType). To avoid reusing the same instance we force a rename.
	if (Result->GetFName() != Name)
	{
		Result->Rename(*Name.ToString(), nullptr, REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
	}

	return Result;
}

static bool IncludeClass(UClass* Class)
{
	static const FName Exclusions[] = {
		"CitySampleUnrealEdEngine", // Cloning MTAccessDetector crash
		"GameFeaturePluginStateMachine", // Cloning ensure
		"WorldSettings", // QAGame
		// CitySample - Enum value 8 is undeclared in /Script/Engine.ERichCurveTangentMode, illegal value detected in /Script/Engine.RichCurveKey::TangentMode
		// Enum value 7 is undeclared in /Script/Text3D.EText3DFontStyleFlags, illegal value detected in /Script/Text3DEditor.Text3DEditorFont::FontStyleFlags
		// FontStyleFlags	Monospace | Bold | Italic (7 '\a')	UnrealEditor-Text3DEditor.dll!EText3DFontStyleFlags
		"Text3DEditorFontSubsystem",
	};
	static const FName SuperExclusions[] = { "LevelScriptActor" };

	if (!!Algo::Find(Exclusions, Class->GetFName()))
	{
		return false;
	}

	// Exclude IDOs
	static constexpr EClassFlags IdoFlags = CLASS_NotPlaceable | CLASS_Hidden | CLASS_HideDropDown;
	if (Class->HasAllClassFlags(IdoFlags))
	{
		return false;
	}

	for (UStruct* Super = Class->GetInheritanceSuper(); Super; Super = Super->GetInheritanceSuper())
	{
		if (!!Algo::Find(SuperExclusions, Super->GetFName()))
		{
			return false;
		}
	}
	return true;
}

FORCENOINLINE static void SavePlainProps(FBatchSaver& Batch, TConstArrayView<FInstance> Instances)
{
	for (const FInstance& Instance : Instances)
	{
		Batch.Save(Instance.Id, Instance.Orig, Instance.Arch);
	}
}

FORCENOINLINE static void LoadPlainProps(FMemoryBatchLoader& Batch, TConstArrayView<FInstance> Instances)
{
	for (const FInstance& Instance : Instances)
	{	
		Batch.Load(Instance.PP);
	}
}

template<bool bUps>
FORCENOINLINE void SaveArchive(FPropertyWriter& Archive, TConstArrayView<FInstance> Instances)
{
	Archive.SetUseUnversionedPropertySerialization(bUps);
	for (const FInstance& Instance : Instances)
	{
		Archive.WriteProperties(Instance.Orig, Instance.Arch);
	}
}

template<bool bUps>
FORCENOINLINE void LoadArchive(FPropertyReader& Archive, TConstArrayView<FInstance> Instances)
{
	Archive.SetUseUnversionedPropertySerialization(bUps);
	for (const FInstance& Instance : Instances)
	{
		Archive.ReadProperties(bUps ? Instance.UPS : Instance.TPS, Instance.Arch);
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////

class FStableNameBatchIds final : public FStableBatchIds
{
	TConstArrayView<FSensitiveName> Names;
public:
	FStableNameBatchIds(FSchemaBatchId Batch, TConstArrayView<FSensitiveName> InNames) : FStableBatchIds(Batch), Names(InNames) {}
	using FStableBatchIds::AppendString;

	virtual uint32				NumNames() const override							{ return static_cast<uint32>(Names.Num()); }
	virtual void				AppendString(FUtf8Builder& Out, FNameId Name) const override { Names[Name.Idx].AppendString(Out); }
};

[[nodiscard]] static FSchemaBatchId ParseBatch(
	TArray64<uint8>& OutData,
	TArray<FStructView>& OutObjects,
	FUtf8StringView MarkupView,
	EMarkupFormat MarkupFormat=EMarkupFormat::Yaml)
{
	// Parse markup
	switch (MarkupFormat)
	{
	case EMarkupFormat::Yaml: ParseYamlBatch(OutData, MarkupView); break;
	case EMarkupFormat::Json: ParseJsonBatch(OutData, MarkupView); break;
	}

	// Grab and mount parsed schemas
	FByteReader It(MakeMemoryView(OutData));
	const uint32 SchemasSize = It.Grab<uint32>();
	FMemoryView SchemasView = It.GrabSlice(SchemasSize);
	const FSchemaBatch* Schemas = ValidateSchemas(SchemasView);
	FSchemaBatchId Batch = MountReadSchemas(Schemas);

	// Grab parsed objects
	while (uint64 NumBytes = It.GrabVarIntU())
	{	
		FByteReader ObjIt(It.GrabSlice(NumBytes));
		FStructSchemaId Schema = { ObjIt.Grab<uint32>() };
		OutObjects.Add({ { Schema, Batch }, ObjIt });
	}
	
	return Batch;
}

static uint32 RoundtripText(
	const FBatchIds& BatchIds,
	TConstArrayView<FStructView> Objects,
	TConstArrayView<FInstance> Instances,
	ESchemaFormat Format,
	EMarkupFormat MarkupFormat,
	FUtf8StringBuilderBase& OutMarkup)
{
	// Print markup
	UE_LOGFMT(LogPlainPropsUObject, Log, "Printing to PlainProps text using {Format}...", ToString(Format));
	OutMarkup.Reserve(INT_MAX);
	switch (MarkupFormat)
	{
	case EMarkupFormat::Yaml: PrintYamlBatch(OutMarkup, BatchIds, Objects); break;
	case EMarkupFormat::Json: PrintJsonBatch(OutMarkup, BatchIds, Objects); break;
	}
	FUtf8StringView MarkupView = OutMarkup.ToView();

	// Parse text markup
	UE_LOGFMT(LogPlainPropsUObject, Log, "Parsing PlainProps text using {Format}...", ToString(Format));
	TArray64<uint8> Data;
	TArray<FStructView> ParsedObjects;
	FSchemaBatchId ParsedBatch = ParseBatch(Data, ParsedObjects, MarkupView, MarkupFormat);

	uint32 NumDiffs = 0;
	if (Format == ESchemaFormat::StableNames && Instances.Num())
	{
		UE_LOGFMT(LogPlainPropsUObject, Display, "Diffing PlainProps parsed objects using {Format}...", ToString(Format));

		// Diff schemas
		check(!DiffSchemas(BatchIds.GetBatchId(), ParsedBatch));

		// Diff objects
		check(Objects.Num() == ParsedObjects.Num());
		check(Objects.Num() >= Instances.Num());
		const int32 NumObjects = FMath::Min(Objects.Num(), ParsedObjects.Num());
		TUtf8StringBuilder<256> Diffs;
		for (int32 I = 0; I < NumObjects; ++I)
		{
			FStructView In = Objects[I];
			FStructView Parsed = ParsedObjects[I];
			FReadDiffPath DiffPath;
			if (DiffStruct(In, Parsed, DiffPath))
			{
				PrintDiff(Diffs, BatchIds, DiffPath);
				Diffs.Append(" in ");
				if (I < Instances.Num())
				{
					Diffs.Append(Instances[I].PathName);
				}
				else
				{
					Diffs.Append("<default instance>");
				}
				Diffs.Append("\n");
				++NumDiffs;
			}
		}
		const TCHAR* Extension = (MarkupFormat == EMarkupFormat::Yaml) ? TEXT("yaml") : TEXT("json");
		UE_LOGFMT(LogPlainPropsUObject, Display,
			"Detected {NumDiffs} diffs in {Objs} PlainProps parsed objects from {KB}KB {Format} text using StableNames\n{Diffs}",
			NumDiffs, NumObjects, OutMarkup.Len() >> 10, Extension, Diffs.ToString());
	}

	// Unmount parsed schemas
	UnmountReadSchemas(ParsedBatch);
	return NumDiffs;
}

class FBatchTextRoundtripper
{
public:
	FBatchTextRoundtripper(FMemoryView Data, ESchemaFormat InFormat, EMarkupFormat InMarkupFormat)
	: Format(InFormat)
	, MarkupFormat(InMarkupFormat)
	{
		FByteReader It(Data);
		verify(It.Grab<uint32>() == Magics[0]);

		// Read FNames when using Stable Names
		if (Format == ESchemaFormat::StableNames)
		{
			ReadStableNames(It);
		}
		
		// Read and mount schemas
		verify(It.Grab<uint32>() == Magics[1]);
		It.SkipAlignmentPadding<uint32>();
		const uint32 SchemasSize = It.Grab<uint32>();
		FMemoryView SavedSchemasView = It.GrabSlice(SchemasSize);
		const FSchemaBatch* SavedSchemas = ValidateSchemas(SavedSchemasView);

		verify(It.Grab<uint32>() == Magics[2]);
		FSchemaBatchId Batch = MountReadSchemas(SavedSchemas);
		
		// Read objects
		while (uint64 NumBytes = It.GrabVarIntU())
		{	
			FByteReader ObjIt(It.GrabSlice(NumBytes));
			verify(ObjIt.Grab<uint32>() == Magics[3]);
			FStructSchemaId Id = { ObjIt.Grab<uint32>() };
			Objects.Add({ { Id, Batch }, ObjIt });
		}
		
		verify(It.Grab<uint32>() == Magics[4]);
		(void)GrabNumAndArray<uint32>(It); // object map - consume to reach the instances section

		// Read default instances stored on the side, keyed by object index
		verify(It.Grab<uint32>() == Magics[5]);
		while (uint64 NumBytes = It.GrabVarIntU())
		{
			FByteReader InstanceIt(It.GrabSlice(NumBytes));
			(void)InstanceIt.Grab<uint32>(); // object index
			const FStructSchemaId DefaultInstanceId = { InstanceIt.Grab<uint32>() };
			DefaultInstances.Add({ { DefaultInstanceId, Batch }, InstanceIt });
		}
		check(!Objects.IsEmpty());

		// Create BatchIds 
		if (Format == ESchemaFormat::StableNames)
		{
			BatchIds = MakeUnique<FStableNameBatchIds>(Batch, Names);
		}
		else
		{
			BatchIds = MakeUnique<FMemoryBatchIds>(Batch, GUE.Names);
		}
	}

	void ReadStableNames(FByteReader& It)
	{
		TConstArrayView<uint8> NameBatch = GrabNumAndArray<uint8>(It);
		TConstArrayView<int32> Numbers = GrabNumAndArray<int32>(It);
		FMemoryReaderView Ar(NameBatch);
		TArray<FDisplayNameEntryId> Entries = LoadNameBatch(Ar);
		Names.Reserve(Entries.Num());
		check(Entries.Num() == Numbers.Num());
		for (int64 Idx = 0, Num = Entries.Num(); Idx < Num; ++Idx)
		{
			Names.Emplace(Entries[Idx].ToName(Numbers[Idx]));
		}
	}

	~FBatchTextRoundtripper()
	{
		UnmountReadSchemas(BatchIds->GetBatchId());
	}

	uint32 RoundtripTextForDiffTest(TConstArrayView<FInstance> Instances) const
	{
		check(DefaultInstances.IsEmpty());
		TUtf8StringBuilder<64> Markup;
		uint32 NumDiffs = PlainProps::UE::RoundtripText(*BatchIds, Objects, Instances, Format, MarkupFormat, Markup);
		FStringView Filename = (Format == ESchemaFormat::InMemoryNames) ?
			TEXTVIEW("DiffTest_InMemoryNames") : TEXTVIEW("DiffTest_StableNames");
		FString MarkupPath = FPaths::Combine(GetRoundtripDir(), Filename);
		MarkupPath += GetMarkupExtension(MarkupFormat);
		WriteTextFile(Markup.ToView(), *MarkupPath);
		return NumDiffs;
	}

	uint32 RoundtripTextForPackage() const
	{
		const TArray<FStructView> AllObjects = GetObjectsWithDefaultInstances();
		TUtf8StringBuilder<64> Markup;
		return PlainProps::UE::RoundtripText(*BatchIds, AllObjects, {}, Format, MarkupFormat, Markup);
	}

	void PrintPackageToFile(const UPackage* Package) const
	{
		PrintPackageToFile(Package->GetFName(), Package->GetLoadedPath());
	}

	void PrintPackageToFile(FName PackageName, const FPackagePath& LoadedPath) const
	{
		PrintMarkup(*GetMarkupFilename(PackageName, LoadedPath, MarkupFormat));
	}

private:
	static void WriteTextFile(FUtf8StringView MarkupView, const TCHAR* MarkupPath)
	{
		if (TUniquePtr<FArchive> FileWriter(IFileManager::Get().CreateFileWriter(MarkupPath)); FileWriter)
		{
			UE_LOGFMT(LogPlainPropsUObject, Log, "Writing {MarkupPath} ({KB}KB)",
					MarkupPath, MarkupView.Len() >> 10);
			FileWriter->Serialize((void*)MarkupView.GetData(), MarkupView.Len());
		}
	}

	void PrintMarkup(const TCHAR* MarkupPath) const
	{
		const TArray<FStructView> AllObjects = GetObjectsWithDefaultInstances();
		TUtf8StringBuilder<64> Markup;
		Markup.Reserve(2 << 10);
		switch (MarkupFormat)
		{
		case EMarkupFormat::Yaml: PrintYamlBatch(Markup, *BatchIds, AllObjects); break;
		case EMarkupFormat::Json: PrintJsonBatch(Markup, *BatchIds, AllObjects); break;
		}
		WriteTextFile(Markup.ToView(), MarkupPath);
	}

	TArray<FStructView> GetObjectsWithDefaultInstances() const
	{
		TArray<FStructView> AllObjects;
		AllObjects.Reserve(Objects.Num() + DefaultInstances.Num());
		AllObjects.Append(Objects);
		AllObjects.Append(DefaultInstances);
		return AllObjects;
	}

	TArray<FStructView>			Objects;
	TArray<FStructView>			DefaultInstances;
	TArray<FSensitiveName>		Names;
	TUniquePtr<FBatchIds>		BatchIds;
	ESchemaFormat				Format;
	EMarkupFormat				MarkupFormat;
	
	template<typename T>
	static TConstArrayView<T> GrabNumAndArray(/* in-out */ FByteReader& It)
	{
		uint32 Num = It.Grab<uint32>();
		return MakeArrayView(reinterpret_cast<const T*>(It.GrabBytes(Num * sizeof(T))), Num);
	}
};

////////////////////////////////////////////////////////////////////////////////

struct FDiffDebug
{
	TArray<FInstance*> Instances;
	volatile const UTF8CHAR* Str;
};
static FDiffDebug GPpDiff, GTpsDiff, GUpsDiff;

////////////////////////////////////////////////////////////////////////////////

#if PP_WITH_ENGINE_HOOKS

static UPackage* PinPackage(UPackage* Package)
{
	if (Package)
	{
		Package->AddRef();
		ForEachObjectWithPackage(Package, [](UObject* Obj)
		{
			Obj->AddRef();
			return true;
		});
	}
	return Package;
}

static UPackage* UnpinPackage(UPackage* Package)
{
	if (Package)
	{
		Package->ReleaseRef();
		ForEachObjectWithPackage(Package, [](UObject* Obj)
		{
			Obj->ReleaseRef();
			return true;
		});
	}
	return Package;
}

bool UseObjectOverride(UObject* Object, FArchive& Ar)
{
	if (UStruct* Struct = Cast<UStruct>(Object))
	{
		FBindId Id = GUE.Names.IndexBindId(PlainProps::UE::IndexStructMeta(Struct));
		return GUE.Customs.FindStruct(Id) != nullptr;
	}
	return false;
}

class FLinkerSandbox
{
public:
	FLinkerSandbox()
	: SandboxDir(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PlainProps"))))
	{}

	// Roundtrip api
	FString Save(TConstArrayView<UObject*> Objects, ERoundtrip InOptions);
	int32 LoadAndDiff(const FLinkerDiffFilter& DiffFilter, FDropPackagesFunc DropPackagesFunc);

	// Hooks api
	void SavePlainProps(const FLinkerSave& LinkerSave);
	bool LoadObject(const FSerializeOverrideContext& Context);
	bool LoadProperties(const FSerializeOverrideContext& Context);

	// Internal api
	UPackage* MountBaselinePackage(FName PackageName, bool bClone);
	UPackage* MountPlainPropsPackage(FName PackageName, bool bClone);
	UPackage* LoadBaselinePackage(UPackage* Package);
	UPackage* LoadPlainPropsPackage(UPackage* Package);
	void PrintPackageToFile(FName PackageName, const FPackagePath& PackagePath, EMarkupFormat MarkupFormat);
	void Empty();

private:
	static constexpr uint32 LoadFlags = (LOAD_Async | LOAD_NoVerify | LOAD_SkipLoadImportedPackages);
	static constexpr uint32 BaseNumber = 8848;
	static constexpr uint32 PPNumber = 8849;

	struct FMountedBatch
	{
		FName OriginalName;
		FName CloneName;
		TUniquePtr<FLoadingHooks> Hooks;
	};

	FMountedBatch* EnsureBegin(UObject* Object);

	FString SandboxDir;
	bool bAllAssets = false;
	ERoundtrip SaveOptions = ERoundtrip::None;
	uint32 NumExcludedPackages = 0;
	TArray<FName> PackageNames;
	TArray<UPackage*> SavedPackages;
	TMap<FName, TArray<FText>> SavedTexts;
	TMap<FName, FMountedBatch*> BatchByOriginalName;
	TMap<FName, FPackagePath> MountedBaselinePackages;
	TMap<FName, TUniquePtr<FMountedBatch>> MountedPlainpropsPackages;
};

void FLinkerSandbox::SavePlainProps(const FLinkerSave& LinkerSave)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(SavePlainProps);
	FName PackageName = LinkerSave.LinkerRoot->GetFName();

	UE_LOGFMT(LogPlainPropsUObject, Log, " Saving PlainProps for {PackageName}...", PackageName);
	TArray<FText>& Texts = SavedTexts.FindOrAdd(PackageName);
	FUObjectPacket Packet = CreateUObjectPacket(LinkerSave, &Texts);
	WriteUObjectPacket(*(LinkerSave.Saver), Packet);

	if (EnumHasAnyFlags(SaveOptions, ERoundtrip::TextMemory | ERoundtrip::TextStable))
	{
		EMarkupFormat MarkupFormat = EnumHasAnyFlags(SaveOptions, ERoundtrip::JSON) ? EMarkupFormat::Json : EMarkupFormat::Yaml;
		FBatchTextRoundtripper StableBatch(Packet, ESchemaFormat::StableNames, MarkupFormat);
		StableBatch.RoundtripTextForPackage();
	}
}

UPackage* FLinkerSandbox::MountBaselinePackage(FName PackageName, bool bClone)
{
	FName NewPackageName = bClone ? FName(*WriteToString<256>("/CloneBaseline", PackageName)) : PackageName;
	UE_LOGFMT(LogPlainPropsUObject, Log, " Mounting baseline for {Package}...", NewPackageName);
	UPackage* Out = NewObject<UPackage>(/*Outer*/nullptr, NewPackageName);
	MountedBaselinePackages.Add(NewPackageName, FPackagePath::FromPackageNameUnchecked(PackageName));
	return Out;
}

UPackage* FLinkerSandbox::MountPlainPropsPackage(FName PackageName, bool bClone)
{
	FName NewPackageName = bClone ? FName(*WriteToString<256>("/ClonePlainProps", PackageName)) : PackageName;
	UE_LOGFMT(LogPlainPropsUObject, Log, " Mounting plainprops for {Package}...", NewPackageName);
	UPackage* Out = NewObject<UPackage>(/*Outer*/nullptr, NewPackageName);
	TUniquePtr<FMountedBatch> MountedInstance(new FMountedBatch());
	MountedInstance->OriginalName = PackageName;
	MountedInstance->CloneName = NewPackageName;
	BatchByOriginalName.Add(PackageName, MountedInstance.Get());
	MountedPlainpropsPackages.Add(NewPackageName, MoveTemp(MountedInstance));
	return Out;
}

void FLinkerSandbox::Empty()
{
	BatchByOriginalName.Empty();
	MountedBaselinePackages.Empty();
	MountedPlainpropsPackages.Empty();
	SavedTexts.Empty();
}

UPackage* FLinkerSandbox::LoadBaselinePackage(UPackage* Package)
{
	if (const FPackagePath* PackagePath = MountedBaselinePackages.Find(Package->GetFName()))
	{
		UE_LOGFMT(LogPlainPropsUObject, Log, " Loading baseline for {Package}...", Package->GetFName());
		return LoadPackage(Package, *PackagePath, LoadFlags);
	}
	return nullptr;
}

UPackage* FLinkerSandbox::LoadPlainPropsPackage(UPackage* Package)
{
	if (TUniquePtr<FMountedBatch>* BatchPtr = MountedPlainpropsPackages.Find(Package->GetFName()))
	{
		FMountedBatch& Batch = **BatchPtr;
		UE_LOGFMT(LogPlainPropsUObject, Log, " Loading PlainProps for {Package}...", Batch.CloneName);
		return LoadPackage(Package, FPackagePath::FromPackageNameUnchecked(Batch.OriginalName), LoadFlags);
	}

	return nullptr;
}

void FLinkerSandbox::PrintPackageToFile(FName PackageName, const FPackagePath& PackagePath, EMarkupFormat MarkupFormat)
{
	if (FMountedBatch** BatchPtr = BatchByOriginalName.Find(PackageName); BatchPtr && (*BatchPtr)->Hooks)
	{
		FMountedBatch& Batch = **BatchPtr;
		FBatchTextRoundtripper StableBatch(FMemoryView(Batch.Hooks->GetPacket()), ESchemaFormat::StableNames, MarkupFormat);
		StableBatch.PrintPackageToFile(PackageName, PackagePath);
	}
}

FLinkerSandbox::FMountedBatch* FLinkerSandbox::EnsureBegin(UObject* Object)
{
	FName PackageName = Object->GetPackage()->GetFName();
	TUniquePtr<FMountedBatch>* BatchPtr = MountedPlainpropsPackages.Find(PackageName);
	if (!BatchPtr)
	{
		return nullptr;
	}
	FMountedBatch& Batch = **BatchPtr;
	if (!Batch.Hooks)
	{
		FLinkerLoad& LinkerLoad = *static_cast<FLinkerLoad*>(Object->GetLinker());

		TPair<FSensitiveName, FSensitiveName> RemapPackageName(FSensitiveName(Batch.OriginalName), FSensitiveName(Batch.CloneName));
		FLoadingHooks::FState State = {
			.LinkerLoad = LinkerLoad,
			.NameRemap = RemapPackageName,
			.Texts = CopyTemp(SavedTexts.FindChecked(Batch.OriginalName)),
		};
		Batch.Hooks = MakeUnique<FLoadingHooks>(LinkerLoad, MoveTemp(State));
		check(Batch.Hooks->GetPacket().IsValid());
	}
	return &Batch;
}

// see SerializeObject in PlainPropsUObjectHooks
bool FLinkerSandbox::LoadObject(const FSerializeOverrideContext& Context)
{
	UObject* Object = const_cast<UObject*>(Context.Object);

	if (Object == nullptr)
	{
		return true;
	}

	FMountedBatch* Batch = EnsureBegin(Object);
	checkf(Batch || !bAllAssets,
		TEXT("Missing package '%s' when roundtripping all assets"), *Object->GetPackage()->GetFName().ToString());
	if (!Batch)
	{
		return false;
	}

	FLinkerLoad* Linker = Object->GetLinker();
	check(Linker != nullptr);
	return Batch->Hooks->OnSerializeObject(*Linker, Object);
}

// see SerializeProperties in PlainPropsUObjectHooks
bool FLinkerSandbox::LoadProperties(const FSerializeOverrideContext& Context)
{
	UObject* Object = const_cast<UObject*>(Context.Object);
	FArchive* Archive = Context.Archive;

	if (!ShouldUseHooks(*Archive))
	{
		return false;
	}

	const FLinkerLoad* Linker = Object->GetLinker();
	if (Linker == nullptr)
	{
		return false;
	}

	FMountedBatch* Batch = EnsureBegin(Object);
	checkf(Batch || !bAllAssets,
		TEXT("Missing package '%s' when roundtripping all assets"), *Object->GetPackage()->GetFName().ToString());
	if (!Batch)
	{
		return false;
	}

	return Batch->Hooks->OnSerializeProperties(*Archive, Object);
}

#endif

////////////////////////////////////////////////////////////////////////////////

static bool IsNativeCDO(UObject* Object)
{
	return Object->HasAllFlags(RF_ClassDefaultObject) && Object->GetClass()->HasAllClassFlags(CLASS_Native);
}

using FDiffSet = TSet<FDiffPath>;

FDiffSet Flatten(const FDiffTree& DiffTree)
{
	FDiffSet DiffSet;

	FDiffPath CurrentPath;
	CurrentPath.Reserve(DiffTree.Num());

	for (int32 N = DiffTree.Num() - 1; N >= 0; --N)
	{
		FDiffNode Node = DiffTree[N];

		int32 PrecedingSibling = Node.PrecedingSibling;

		// The preceding sibling index has no meaning when we convert into a path.
		Node.PrecedingSibling = INDEX_NONE;
		CurrentPath.Add(Node);

		bool bHasPrecedingSibling = (PrecedingSibling != INDEX_NONE);

		// Terminate the path if we have finished a 'run'.
		if ((N == 0) || bHasPrecedingSibling)
		{
			DiffSet.Add(CurrentPath);

			if (bHasPrecedingSibling)
			{
				// The previous sibling shares the same parent path as this node.
				CurrentPath.Pop();
			}
		}
	}

	return DiffSet;
}

int32 RoundtripViaPlainBatch(TConstArrayView<UObject*> Objects, ERoundtrip Options)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(RoundtripViaPlainBatch);

	TArray<FInstance> Instances;
	if (Objects.Num())
	{
		UE_LOGFMT(LogPlainPropsUObject, Display, "Gathering UObjects in Assets...");
		for (UObject* Object : Objects)
		{
			if (Object->IsA<UPackage>())
			{
				ForEachObjectWithPackage(Object->GetPackage(), [&Instances](UObject* Obj)
				{
					UClass* Class = Obj->GetClass();
					if (ShouldBind(Class) && IncludeClass(Class))
					{
						Instances.Emplace(Obj->GetPathName(), Obj);
					}
					return true;
				});
			}
			else
			{
				Instances.Emplace(Object->GetPathName(), Object);
			}
		}
	}
	else
	{
		UE_LOGFMT(LogPlainPropsUObject, Display, "Gathering all non-empty UObjects...");
		static constexpr EObjectFlags SkipFlags =  RF_MirroredGarbage | RF_InheritableComponentTemplate;
		for (TObjectIterator<UObject> It(SkipFlags); It; ++It)
		{
			UObject* Object = *It;
			UClass* Class = Object->GetClass();
			if (ShouldBind(Class) && IncludeClass(Class) && !IsNativeCDO(Object))
			{
				Instances.Emplace(Object->GetPathName(), Object);
			}
		}
	}

	UE_LOGFMT(LogPlainPropsUObject, Display, "Sorting {Num} UObjects ...", Instances.Num());
	Algo::Sort(Instances, [](const FInstance& A, const FInstance& B)
	{
		return FPlatformString::Strcmp(*A.PathName, *B.PathName) < 0;
	});

	// Create CDOs if needed and then clones for PP and TPS tests
	UE_LOGFMT(LogPlainPropsUObject, Display, "Cloning {Num} UObjects up to 4 times...", Instances.Num());
	for (FInstance& Instance : Instances)
	{
		Instance.Init();
	}
	FlushAsyncLoading();

	for (FInstance& Instance : Instances)
	{
		uint32 N = 1 + &Instance - Instances.GetData();
		Instance.Base = Instance.Arch ? MakeEmptyInstance(Instance.Orig, FName("Base", N)) : nullptr;
		if (EnumHasAnyFlags(Options, ERoundtrip::PP))
		{
			Instance.PP = MakeEmptyInstance(Instance.Orig, FName("PP", N));
		}
		if (EnumHasAnyFlags(Options, ERoundtrip::TPS))
		{
			Instance.TPS = MakeEmptyInstance(Instance.Orig, FName("TPS", N));
		}
		if (EnumHasAnyFlags(Options, ERoundtrip::UPS))
		{
			Instance.UPS = MakeEmptyInstance(Instance.Orig, FName("UPS", N));
		}

		check(!Instance.PP  || (Instance.PP  != Instance.Base));
		check(!Instance.TPS || (Instance.TPS != Instance.Base));
		check(!Instance.UPS || (Instance.UPS != Instance.Base));
	}

	FMemoryBatch Plain;
	TCustomPropertyBindings<FMemoryPropertyBatch> Customs(Plain.Properties, GUE.Customs);

	// We want to ignore diffs that happen during TPS serialization when comparing the
	// results of PlainProps serialization. For this reason we start with TPS. Such
	// differences could be a result of the way objects are instantiated in the test.
	FArchivedProperties Tps;
	if (EnumHasAnyFlags(Options, ERoundtrip::TPS))
	{
		UE_LOGFMT(LogPlainPropsUObject, Display, "Saving UObjects to TPS archive...");
		FPropertyWriter Archive(/* out */ Tps);
		SaveArchive<false>(Archive, Instances);
	}

	if (EnumHasAnyFlags(Options, ERoundtrip::TPS))
	{
		UE_LOGFMT(LogPlainPropsUObject, Display, "Loading UObjects from TPS archive...");
		FPropertyReader Archive(Tps);
		LoadArchive<false>(Archive, Instances);
	}

	static const FName SkipClasses[] = {
	"BodySetup", // Skips some structs due to native FCollisionResponse::operator==
	"NiagaraScript", "NiagaraNodeFunctionCall", "NiagaraMeshRendererProperties", // FNiagaraTypeDefinition::Serialize resets ClassStructOrEnum
	};

	const EDiffGather GatherMode = EDiffGather::All;

	// Map: OriginalInstance -> Diff Paths, that we use as an ignore list.
	// When a diff happens during the original vs TPS comparison we want to
	// exclude it during the original vs PlainProps comparison.
	TMap<UObject*, FDiffSet> IgnoreDiffMap;

	if (EnumHasAnyFlags(Options, ERoundtrip::TPS))
	{
		// Diff original vs TPS
		UE_LOGFMT(LogPlainPropsUObject, Display, "Diffing UObjects roundtripped via TPS...");
		FDiffContext DiffCtx = { {GUE.Schemas, Customs.Overlay }, GatherMode };
		TUtf8StringBuilder<256> TpsDiffs;
		TArray<int32> TpsDiffIdxs;
		for (FInstance& Instance : Instances)
		{
			if (Algo::Find(SkipClasses, Instance.Orig->GetClass()->GetFName()))
			{
				continue;
			}

			if (DiffStructs(Instance.Orig, Instance.TPS, Instance.Id, /* in-out */ DiffCtx))
			{
				check(!DiffCtx.Diffs.IsEmpty());

				FDiffSet DiffSet = Flatten(DiffCtx.Diffs);
				check((GatherMode == EDiffGather::All) || (DiffSet.Num() == 1));

				GTpsDiff.Instances.Add(&Instance);
				PrintDiffs(/* out */ TpsDiffs, GUE.Names, DiffSet.Array());

				IgnoreDiffMap.Add(Instance.Orig, MoveTemp(DiffSet));

				DiffCtx.Reset();
				TpsDiffs.Append(" in ");
				TpsDiffs.Append(Instance.Orig->GetFullName());
				TpsDiffs.Append("\n");
				TpsDiffIdxs.Add(&Instance - &Instances[0]);
				
				//FArchivedProperties Tmp;
				//FPropertyWriter(/* out */ Tmp).WriteProperties(Instance.Orig, Instance.Base);
				//FPropertyReader(Tmp).ReadProperties(Instance.UPS, Instance.Base);

				//FDiffContext TmpCtx = DiffCtx;
				//bool bOU = DiffStructs(Instance.Id, Instance.Orig, Instance.UPS, /* in-out */ TmpCtx);
				//bool bOT = DiffStructs(Instance.Id, Instance.Orig, Instance.TPS, /* in-out */ TmpCtx);
				//bool bOP = DiffStructs(Instance.Id, Instance.Orig, Instance.PP, /* in-out */ TmpCtx);
				//TUtf8StringBuilder<256> TmpDiff;
				//PrintDiff(/* out */ TmpDiff, TmpCtx.Out, GUE.Names);
			}
		}
		GTpsDiff.Str = TpsDiffs.GetData();
		UE_LOGFMT(LogPlainPropsUObject, Display, "Detected {Diffs} diffs in {Objs} UObjects saved in a {KB}KB value stream using TPS", TpsDiffIdxs.Num(), Instances.Num(), Tps.Data.NumBytes() / 1024);
	}

	// Save
	uint32 NumTextDiffs = 0;
	UE_LOGFMT(LogPlainPropsUObject, Display, "Saving UObjects to PlainProps with InMemoryNames...");
	{
		FBatchSaver Batch(Customs.Overlay, GUObjectArray.GetObjectArrayNum());
		SavePlainProps(Batch, Instances);
		Plain.Data = Batch.Write(/* out */ &Plain.RuntimeIds);

		if (EnumHasAnyFlags(Options, ERoundtrip::TextMemory))
		{
			EMarkupFormat MarkupFormat = EnumHasAnyFlags(Options, ERoundtrip::JSON) ? EMarkupFormat::Json : EMarkupFormat::Yaml;
			FBatchTextRoundtripper MemoryBatch(MakeMemoryView(Plain.Data), ESchemaFormat::InMemoryNames, MarkupFormat);
			NumTextDiffs += MemoryBatch.RoundtripTextForDiffTest(Instances);
		}
		if (EnumHasAnyFlags(Options, ERoundtrip::TextStable))
		{
			UE_LOGFMT(LogPlainPropsUObject, Display, "Saving UObjects to PlainProps with StableNames...");
			TArray64<uint8> StableData = Batch.Write();

			EMarkupFormat MarkupFormat = EnumHasAnyFlags(Options, ERoundtrip::JSON) ? EMarkupFormat::Json : EMarkupFormat::Yaml;
			FBatchTextRoundtripper StableBatch(MakeMemoryView(StableData), ESchemaFormat::StableNames, MarkupFormat);
			NumTextDiffs += StableBatch.RoundtripTextForDiffTest(Instances);
		}
	}

	// Load
	uint32 NumPpDiffs = 0;
	if (EnumHasAnyFlags(Options, ERoundtrip::PP))
	{
		UE_LOGFMT(LogPlainPropsUObject, Display, "Loading UObjects from PlainProps...");
		FMemoryBatchLoader Batch(Customs.Overlay, MakeMemoryView(Plain.Data), Plain.RuntimeIds);
		LoadPlainProps(Batch, Instances);

		// Diff original vs PlainProps
		UE_LOGFMT(LogPlainPropsUObject, Display, "Diffing UObjects roundtripped via PlainProps...");
		FDiffContext DiffCtx = { {GUE.Schemas, Customs.Overlay }, GatherMode };
		TUtf8StringBuilder<256> PpDiffPaths;

		for (FInstance& Instance : Instances)
		{
			if (DiffStructs(Instance.Orig, Instance.PP, Instance.Id, /* in-out */ DiffCtx))
			{
				check(!DiffCtx.Diffs.IsEmpty());

				FDiffSet DiffSet = Flatten(DiffCtx.Diffs);
				check((GatherMode == EDiffGather::All) || (DiffSet.Num() == 1));

				FDiffSet FiltertedDiffs;
				const FDiffSet* IgnoreDiffs = IgnoreDiffMap.Find(Instance.Orig);
				if (IgnoreDiffs)
				{
					FiltertedDiffs = DiffSet.Difference(*IgnoreDiffs);
				}

				FDiffSet& Diffs = IgnoreDiffs ? FiltertedDiffs : DiffSet;

				if (!Diffs.IsEmpty())
				{
					PpDiffPaths.Append("\n");
					GPpDiff.Instances.Add(&Instance);
					PrintDiffs(/* out */ PpDiffPaths, GUE.Names, Diffs.Array());

					//Batch.Reload(Instance.UPS, &Instance - Instances.GetData());
					PpDiffPaths.Append(" in ");
					PpDiffPaths.Append(Instance.Orig->GetFullName());
					++NumPpDiffs;
				}

				DiffCtx.Reset();
			}
		}
		GPpDiff.Str = PpDiffPaths.GetData();
		UE_LOGFMT(LogPlainPropsUObject, Display, "Detected {Diffs} diffs in {Objs} UObjects saved in a {KB}KB value stream using PlainProps{DiffText}", NumPpDiffs, Instances.Num(), Plain.Data.NumBytes() / 1024, PpDiffPaths.ToString());
		for (const FInstance* Instance : GPpDiff.Instances)
		{
			StringifyUObjectToJsonFile(Instance->Orig);
			StringifyUObjectToJsonFile(Instance->PP);
		}
	}

	if (EnumHasAnyFlags(Options, ERoundtrip::UPS))
	{
		FArchivedProperties Ups;
		UE_LOGFMT(LogPlainPropsUObject, Display, "Saving UObjects to UPS archive...");
		{
			FPropertyWriter Archive(/* out */ Ups);
			SaveArchive<true>(Archive, Instances);
		}

		UE_LOGFMT(LogPlainPropsUObject, Display, "Loading UObjects from UPS archive...");
		{
			FPropertyReader Archive(Ups);
			LoadArchive<true>(Archive, Instances);
		}

		// Diff original vs UPS
		UE_LOGFMT(LogPlainPropsUObject, Display, "Diffing UObjects roundtripped via UPS...");
		FDiffContext DiffCtx = { {GUE.Schemas, Customs.Overlay }, GatherMode };
		TUtf8StringBuilder<256> UpsDiffs;
		TArray<int32> UpsDiffIdxs;
		for (FInstance& Instance : Instances)
		{
			if (Algo::Find(SkipClasses, Instance.Orig->GetClass()->GetFName()))
			{
				continue;
			}

			if (DiffStructs(Instance.Orig, Instance.UPS, Instance.Id, /* in-out */ DiffCtx))
			{
				check(!DiffCtx.Diffs.IsEmpty());

				FDiffSet DiffSet = Flatten(DiffCtx.Diffs);
				check((GatherMode == EDiffGather::All) || (DiffSet.Num() == 1));

				GUpsDiff.Instances.Add(&Instance);
				PrintDiffs(/* out */ UpsDiffs, GUE.Names, DiffSet.Array());
				
				DiffCtx.Reset();
				UpsDiffs.Append(" in ");
				UpsDiffs.Append(Instance.Orig->GetFullName());
				UpsDiffs.Append("\n");	
				UpsDiffIdxs.Add(&Instance - &Instances[0]);
			}
		}
		GUpsDiff.Str = UpsDiffs.GetData();
		UE_LOGFMT(LogPlainPropsUObject, Display, "Detected {Diffs} diffs in {Objs} UObjects saved in a {KB}KB value stream using UPS", UpsDiffIdxs.Num(), Instances.Num(), Ups.Data.NumBytes() / 1024);
	}

	return NumTextDiffs + NumPpDiffs;
}

////////////////////////////////////////////////////////////////////////////////

#if PP_WITH_ENGINE_HOOKS

struct FScopedSaveHooks
{
	FORCENOINLINE FScopedSaveHooks(FLinkerSandbox* Sandbox)
	{
		check(SaveSandbox == nullptr);
		SaveSandbox = Sandbox;
		FSavePackageSettings& SavePackageSettings = FSavePackageSettings::GetDefaultSettings();
		ExternalWriteExportsFunc = SavePackageSettings.ExternalWriteExportsFunc;
		SavePackageSettings.ExternalWriteExportsFunc = &SavePlainProps;
	}

	~FScopedSaveHooks()
	{
		SaveSandbox = nullptr;
		FSavePackageSettings& SavePackageSettings = FSavePackageSettings::GetDefaultSettings();
		SavePackageSettings.ExternalWriteExportsFunc = ExternalWriteExportsFunc;
	}

	static void SavePlainProps(const FLinkerSave& LinkerSave)
	{
		SaveSandbox->SavePlainProps(LinkerSave);
	}

	void(*ExternalWriteExportsFunc)(const FLinkerSave& LinkerSave) = nullptr;
	inline static FLinkerSandbox* SaveSandbox;
};

struct FScopedLoadHooks
{
	FScopedLoadHooks(FLinkerSandbox* Sandbox) : SerializeOverrideFunc(GSerializeOverride)
	{
		check(LoadSandbox == nullptr);
		LoadSandbox = Sandbox;
		GSerializeOverride = [] (const FSerializeOverrideContext& Context)
		{
			switch (Context.Type)
			{
			case FSerializeOverrideContext::EType::OBJECT:		return SerializeObject(Context);
			case FSerializeOverrideContext::EType::PROPERTIES:	return SerializeProperties(Context);
			default:											return false;
			}
		};
	}

	~FScopedLoadHooks()
	{
		LoadSandbox = nullptr;
		GSerializeOverride = SerializeOverrideFunc;
	}

	static bool SerializeObject(const FSerializeOverrideContext& Context)
	{
		return LoadSandbox->LoadObject(Context);
	}
	static bool SerializeProperties(const FSerializeOverrideContext& Context)
	{
		return LoadSandbox->LoadProperties(Context);
	}

	bool (*SerializeOverrideFunc)(const FSerializeOverrideContext&) = nullptr;
	inline static FLinkerSandbox* LoadSandbox;
};
#else
struct FScopeEmptyBase
{
	FScopeEmptyBase() {}
	~FScopeEmptyBase() {}
};
struct FScopedSaveHooks : public FScopeEmptyBase
{
	FScopedSaveHooks(FLinkerSandbox* Sandbox) {};
};
struct FScopedLoadHooks : public FScopeEmptyBase
{
	FScopedLoadHooks(FLinkerSandbox* Sandbox) {};
};
class FLinkerSandbox
{
public:
	FString Save(TConstArrayView<UObject*>, ERoundtrip) { return {}; }
	int32 LoadAndDiff(const FLinkerDiffFilter&, FDropPackagesFunc) { return 0; }
};
#endif // PP_WITH_ENGINE_HOOKS

// Transforms /Game/Package_01 which is represented as "/Game/Package" and number 1 into being
// represented as "/Game/Package_01" and number 0, so that number 0 can be replace by a new number.
// This works for packages named: /Game/Package_01, /Game/Package_02, ..., /Game/Package_10
static FName GenerateDroppedPackageName(FName Name, int32 NewNumber = 0)
{
	if (NewNumber == 0)
	{
		return MakeUniqueObjectName(nullptr, UPackage::StaticClass(), NAME_TrashedPackage);
	}
	if (Name.GetNumber())
	{
		Name = FName(*Name.ToString(), 0);
	}
	return FName(Name, NewNumber);
}

// Always drop all loaded blueprints even when roundtripping single assets,
// else they can hold stale references to blueprint generated classes inside the dropped packages.
static void CollectLoadedBlueprintsToDrop(TArray<UPackage*>& Packages)
{
	TSet<UPackage*> ExistingSet;
	ExistingSet.Reserve(Packages.Num());
	for (UPackage* Pkg : Packages)
	{
		ExistingSet.Add(Pkg);
	}

	TArray<UObject*> AllPackages;
	GetObjectsOfClass(UPackage::StaticClass(), AllPackages);

	for (UObject* PackageObj : AllPackages)
	{
		if (!PackageObj->HasAnyFlags(RF_WasLoaded) || PackageObj->HasAnyFlags(RF_NewerVersionExists))
		{
			continue;
		}
		UPackage* Package = Cast<UPackage>(PackageObj);
		if (Package->HasAnyPackageFlags(PKG_CompiledIn))
		{
			continue;
		}
		if (ExistingSet.Contains(Package))
		{
			continue;
		}

		bool bShouldDrop = false;
		ForEachObjectWithPackage(Package, [&bShouldDrop](UObject* Object)
		{
			UClass* Class = Object->GetClass();
			if (Class->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
			{
				bShouldDrop = true;
				return false;
			}
			return true;
		});
		if (bShouldDrop)
		{
			Packages.Add(Package);
		}
	}
}

static void DropPackages(TArray<UPackage*>&& Packages, FDropPackagesFunc DropPackagesFunc, int32 NewNumber = INDEX_NONE)
{
	UE_LOGFMT(LogPlainPropsUObject, Display, "Dropping schemas for {Num} packages...", Packages.Num());
	// Drop schemas only for the saved packages.
	for (UPackage* Package : Packages)
	{
		ForEachObjectWithPackage(Package, [](UObject* Object)
		{
			if(const UStruct* Struct = Cast<UStruct>(Object))
			{
				FBindId Id = GUE.Names.IndexBindId(PlainProps::UE::IndexStruct(Struct));
				UE::DropStruct(Id, Struct);
			}
			return true;
		});
	}

	// Drop all blueprints to not have any old ones lingering aobut, but keep their schemas.
	// Blueprint dependencies will be reloaded from disk using the legacy path.
	// Schemas from the original load should still match.
	CollectLoadedBlueprintsToDrop(Packages);
	UE_LOGFMT(LogPlainPropsUObject, Display, "Dropping {Num} packages...", Packages.Num());

	DropPackagesFunc(MoveTemp(Packages), NewNumber);
}

#if PP_WITH_ENGINE_HOOKS
FString FLinkerSandbox::Save(TConstArrayView<UObject*> Objects, ERoundtrip InOptions)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FLinkerRoundtrip_Save);
	SaveOptions = InOptions;

	IFileManager::Get().DeleteDirectory(*SandboxDir, /*RequireExists*/ false, /*Tree*/ true);

	{
		TArray<UObject*> AllPackages;
		// Collect all packages
		if (!Objects.Num())
		{
			GetObjectsOfClass(UPackage::StaticClass(), AllPackages);
		}
		// Collect specified packages
		if (Objects.Num())
		{
			for (UObject* Object : Objects)
			{
				AllPackages.AddUnique(Object->GetPackage());
			}
		}

		// Filter out in-memory packages
		// and pin the remaining packages and their objects because UPackage::Save may trigger GC after bp compilation
		for (UObject* PackageObj : AllPackages)
		{
			if (!PackageObj->HasAnyFlags(RF_WasLoaded))
			{
				continue;
			}
			UPackage* Package = Cast<UPackage>(PackageObj);
			if (Package->HasAnyPackageFlags(PKG_CompiledIn))
			{
				continue;
			}
			// todo: re-enable StateTree once we have UPropertyBag support
			// Failed to compile 'StateTree /ShooterExplorer/AI/StateTrees/Trees/L_STT_FollowPlayer.L_STT_FollowPlayer', errors follow.
			// StateTreeEditor State 'Movement': Task 'STT Go To': Resolving path in Parameter 'Global/Parameters': Malformed path '<Stop Distance>'.
			bool bExclude = false;
			static FName StateTree("StateTreeEditorData");
			ForEachObjectWithPackage(Package, [&bExclude](UObject* Object)
			{
				UClass* Class = Object->GetClass();
				if (Class->GetFName() == StateTree)
				{
					bExclude = true;
					return false;
				}
				return true;
			});
			NumExcludedPackages += bExclude;
			if (bExclude)
			{
				continue;
			}
			SavedPackages.Add(Package);
			PinPackage(Package);
		}
	}
	const int32 NumPackagesToSave = SavedPackages.Num();

	bAllAssets = !Objects.Num() && !NumExcludedPackages;
	SavedTexts.Reserve(NumPackagesToSave);
	BatchByOriginalName.Reserve(NumPackagesToSave);
	MountedBaselinePackages.Reserve(NumPackagesToSave);
	MountedPlainpropsPackages.Reserve(NumPackagesToSave);

	UE_LOGFMT(LogPlainPropsUObject, Display, "Saving {NumPackagesToSave}/{TotalNum} packages...",
		NumPackagesToSave, NumPackagesToSave + NumExcludedPackages);

	{
		FScopedSaveHooks SaveScope(this);

		TRACE_CPUPROFILER_EVENT_SCOPE(SavePackages);
		for (TArray<UPackage*>::TIterator It(SavedPackages); It; ++It)
		{
			UPackage* Package = *It;
			UObject* Asset = Package->FindAssetInPackage();
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Standalone;
			SaveArgs.SaveFlags = SAVE_Async;
			// Always use either one of TPS (default) or UPS for saving the baseline package
			if (EnumHasAnyFlags(SaveOptions, ERoundtrip::UPS))
			{
				SaveArgs.SaveFlags |= SAVE_Unversioned_Properties;
			}

			const FString SaveFilename = GetRoundtripPackageFilename(Package);
			SetLoadedPath(Package, SaveFilename);

			FSavePackageResultStruct Result = UPackage::Save(Package, Asset, *SaveFilename, SaveArgs);
			if (Result.Result == ESavePackageResult::Success)
			{
				PackageNames.Add(Package->GetFName());
			}
			else
			{
				++NumExcludedPackages;
				UnpinPackage(Package);
				It.RemoveCurrent();
			}
		}

		UPackage::WaitForAsyncFileWrites();
		// Unpin remaining packages, no more GC is expected, and some DropPackage callbacks tend to recreate uobjects.
		for (UPackage* Package : SavedPackages)
		{
			UnpinPackage(Package);
		}
	}
	check(SavedPackages.Num() == PackageNames.Num());
	return SandboxDir;
}

int32 FLinkerSandbox::LoadAndDiff(const FLinkerDiffFilter& DiffFilter, FDropPackagesFunc DropPackagesFunc)
{
	int32 RoundtripResult = 0;
	TRACE_CPUPROFILER_EVENT_SCOPE(FLinkerRoundtrip_LoadAndDiff);

	TArray<UPackage*> BaselinePackages;
	TArray<UPackage*> PlainPropsPackages;
	const int32 NumPackages = SavedPackages.Num();
	uint32 NumIgnoredDiffs = 0;
	uint32 NumDetectedDiffs = 0;
	uint32 NumTextDiffs = 0;

	// Roundtrip plain props and diff against baseline (TPS or UPS)
	if (EnumHasAnyFlags(SaveOptions, ERoundtrip::PP))
	{
		TBitArray<> InstancedSet;
		InstancedSet.Reserve(NumPackages);
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DropSavedPackages);
			DropPackages(CopyTemp(SavedPackages), DropPackagesFunc);
			// Some packages may have been reloaded as a result of the drop package callbacks,
			// mark that these should be loaded as instanced packages, i.e. with new unique in-memory package names
			for (FName PackageName : PackageNames)
			{
				InstancedSet.Add(FindObjectFast<UPackage>(/*Outer*/nullptr, PackageName) != nullptr);
			}
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(MountPlainPropsPackages);
			UE_LOGFMT(LogPlainPropsUObject, Display, "Mounting {Num} plain props packages...", NumPackages);
			for (int32 I = 0; I < NumPackages; ++I)
			{
				PlainPropsPackages.Add(MountPlainPropsPackage(PackageNames[I], InstancedSet[I]));
			}
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(LoadPlainPropsPackages);
			UE_LOGFMT(LogPlainPropsUObject, Display, "Loading {Num} plain props packages...", NumPackages);
			FScopedLoadHooks LoadScope(this);
			double Start = FPlatformTime::Seconds();
			for (UPackage* Package : PlainPropsPackages)
			{
				LoadPlainPropsPackage(Package);
			}
			UE_LOGF(LogPlainPropsUObject, Display, "Loaded %d plainprops packages in %.2f s",
				NumPackages, FPlatformTime::Seconds() - Start);
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DropPlainPropsPackages);
			DropPackages(CopyTemp(PlainPropsPackages), DropPackagesFunc, FLinkerSandbox::PPNumber);
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(MountBaselinePackages);
			UE_LOGFMT(LogPlainPropsUObject, Display, "Mounting {Num} baseline packages...", NumPackages);
			for (int32 I = 0; I < NumPackages; ++I)
			{
				BaselinePackages.Add(MountBaselinePackage(PackageNames[I], InstancedSet[I]));
			}
		}
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(LoadBaselinePackages);
			UE_LOGFMT(LogPlainPropsUObject, Display, "Loading {Num} baseline packages...", NumPackages);
			double Start = FPlatformTime::Seconds();
			for (UPackage* Package : BaselinePackages)
			{
				LoadBaselinePackage(Package);
			}
			UE_LOGF(LogPlainPropsUObject, Display, "Loaded %d baseline packages in %.2f s",
				NumPackages, FPlatformTime::Seconds() - Start);
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DropBaselinePackages);
			DropPackages(CopyTemp(BaselinePackages), DropPackagesFunc, FLinkerSandbox::BaseNumber);
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DiffPackages);
			UE_LOGFMT(LogPlainPropsUObject, Display, "Diffing {Num} packages...", NumPackages);

			EParallelForFlags Flags = EParallelForFlags::Unbalanced;
			Flags |= FPlatformMisc::IsDebuggerPresent() ? EParallelForFlags::ForceSingleThread : EParallelForFlags::None;

			FDiffObjectFilter Filter = 
			{
				DiffFilter.BypassNativeIdenticalStructs,
				DiffFilter.IgnoreStructs,
				DiffFilter.IgnorePropertiesForStructs,
				DiffFilter.IgnorePropertiesForBases,
				DiffFilter.IgnoreCastFlags,
			};

			std::atomic<uint32> NumDiffs = 0;
			std::atomic<uint32> NumIgnored = 0;

			FGCScopeGuard GCGuard;
			// Make batches big enough to dispatch to around the number of allowed reference collector worker context
			constexpr int32 MaxConcurrentBatches = 16;
			const int32 DiffMinBatchSize = FMath::Max(128, FMath::DivideAndRoundUp(NumPackages, MaxConcurrentBatches));
			ParallelFor(TEXT("DiffPackage"), NumPackages, DiffMinBatchSize,
				[this, &NumDiffs, &NumIgnored, &BaselinePackages, &PlainPropsPackages, &Filter](int32 I)
			{
				FDiffObjectContext Ctx = CreateDefaultDiffObjectContext(BaselinePackages[I], PlainPropsPackages[I], Filter, FLinkerSandbox::BaseNumber, FLinkerSandbox::PPNumber);
				{
					TRACE_CPUPROFILER_EVENT_SCOPE(DiffObjects);
					DiffObjects(Ctx);
				}
				if (Ctx.Diffs.Num())
				{
					TUtf8StringBuilder<2048> Diff;
					PrintDiff(Diff, Ctx);
					UE_LOGFMT(LogPlainPropsUObject, Display, "");
					UE_LOGFMT(LogPlainPropsUObject, Display, "Detected diff in package {PackageName}:\n{Diff}",
						PackageNames[I], Diff.ToString());
					++NumDiffs;

					{
						TRACE_CPUPROFILER_EVENT_SCOPE(PrintToMarkup);
						EMarkupFormat MarkupFormat = EnumHasAnyFlags(SaveOptions, ERoundtrip::JSON) ? EMarkupFormat::Json : EMarkupFormat::Yaml;
						PrintPackageToFile(PackageNames[I], PlainPropsPackages[I]->GetLoadedPath(), MarkupFormat);
					}

					{
						TRACE_CPUPROFILER_EVENT_SCOPE(StringifyToJson);
						const FDiffObjectNode& RootNode = Ctx.Diffs.Last();
						const FDiffObjectNode* ObjectDiffNode = GetObjectDiffNode(Ctx);
						StringifyUObjectToJsonFile(static_cast<const UObject*>(RootNode.A));
						StringifyUObjectToJsonFile(static_cast<const UObject*>(RootNode.B));
						if (ObjectDiffNode && ObjectDiffNode != &RootNode)
						{
							StringifyUObjectToJsonFile(static_cast<const UObject*>(ObjectDiffNode->A));
							StringifyUObjectToJsonFile(static_cast<const UObject*>(ObjectDiffNode->B));
						}
					}
				}
				else if (Ctx.NumIgnoredDiffs)
				{
					++NumIgnored;
				}

				if (Ctx.OverrideDiffs.Num())
				{
					UE_LOGFMT(LogPlainPropsUObject, Display, "");
					UE_LOGFMT(LogPlainPropsUObject, Display, "Detected override diff in package {PackageName}",
						PackageNames[I]);

					FOverridableManager& OverrideManager = FOverridableManager::Get();

					for (FDiffOverride& Diff : Ctx.OverrideDiffs)
					{
						const FOverriddenPropertySet* OverridesA = OverrideManager.GetOverriddenProperties(Diff.A);
						const FOverriddenPropertySet* OverridesB = OverrideManager.GetOverriddenProperties(Diff.B);

						UE_LOGF(LogPlainPropsUObject, Display, "A: %ls", *Diff.A->GetPathName());
						UE_LOGF(LogPlainPropsUObject, Display, "A overrides:");
						UE_LOGF(LogPlainPropsUObject, Display, "\n%ls", OverridesA ? *OverridesA->ToDebugString() : TEXT("NULL"));
						UE_LOGF(LogPlainPropsUObject, Display, "B overrides");
						UE_LOGF(LogPlainPropsUObject, Display, "\n%ls", OverridesB ? *OverridesB->ToDebugString() : TEXT("NULL"));
					}
				}
			}, Flags);
			NumIgnoredDiffs = NumIgnored;
			NumDetectedDiffs = NumDiffs;
		}
	}

	RoundtripResult = NumDetectedDiffs + NumTextDiffs;
	UE_LOGFMT(LogPlainPropsUObject, Display, "");
	UE_CLOGFMT(RoundtripResult, LogPlainPropsUObject, Display, "See log file for paths to text dumps of diffing objects.");
	UE_LOGFMT(LogPlainPropsUObject, Display, "----------------------------------------");
	UE_LOGFMT(LogPlainPropsUObject, Display, "Linker Roundtripping Stats");
	UE_LOGFMT(LogPlainPropsUObject, Display, "----------------------------------------");
	UE_LOGFMT(LogPlainPropsUObject, Display, "Loaded packages:    {Num}", PackageNames.Num());
	UE_LOGFMT(LogPlainPropsUObject, Display, "Excluded packages:  {NumExcludedPackages}", NumExcludedPackages);
	UE_LOGFMT(LogPlainPropsUObject, Display, "Loaded exports:     {NumLoaded}", FBatchLoader::NumLoaded);
	UE_LOGFMT(LogPlainPropsUObject, Display, "Bound meta schemas: {NumMetaBound}", FBatchLoader::NumMetaBound);
	UE_LOGFMT(LogPlainPropsUObject, Display, "Updated load plans: {NumPlansUpdated}", FBatchLoader::NumPlansUpdated);
	UE_LOGFMT(LogPlainPropsUObject, Display, "Ignored diffs:      {NumIgnored}", NumIgnoredDiffs);
	UE_LOGFMT(LogPlainPropsUObject, Display, "Detected diffs:     {NumDiffs}", NumDetectedDiffs);
	UE_CLOGFMT(EnumHasAnyFlags(SaveOptions, ERoundtrip::TextMemory | ERoundtrip::TextStable),
			  LogPlainPropsUObject, Display, "Text diffs:         {NumTextDiffs}", NumTextDiffs);
	UE_LOGFMT(LogPlainPropsUObject, Display, "----------------------------------------");
	UE_LOGFMT(LogPlainPropsUObject, Display, "Result: {Status}", RoundtripResult ? "Failure" : "Success");

	TRACE_CPUPROFILER_EVENT_FLUSH();
	
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(CollectGarbage);
		UE_LOGFMT(LogPlainPropsUObject, Log, "Collecting garbage...");
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

#if UE_BUILD_DEBUG
	// Note: Empty is too slow to be enabled by default.
	// It will reset and flush all the linkers which loads and detaches all bulk data from the saved memory archive.
	// This takes ~15s for ~3000 packages in Release config.
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(Empty);
		Empty();
	}
#endif

	return RoundtripResult;
}
#endif // PP_WITH_ENGINE_HOOKS

////////////////////////////////////////////////////////////////////////////////

FLinkerRoundtrip::FLinkerRoundtrip() : Impl(MakeUnique<FLinkerSandbox>()) {}
FLinkerRoundtrip::~FLinkerRoundtrip() = default;
FString FLinkerRoundtrip::Save(TConstArrayView<UObject*> Objects, ERoundtrip Options)
{
	return Impl->Save(Objects, Options);
}
int32 FLinkerRoundtrip::LoadAndDiff(const FLinkerDiffFilter& DiffFilter, FDropPackagesFunc DropPackagesFunc)
{
	return Impl->LoadAndDiff(DiffFilter, DropPackagesFunc);
}

////////////////////////////////////////////////////////////////////////////////

#if PP_WITH_ENGINE_HOOKS
FLinkerSandbox& GetTestPackageSandbox()
{
	static FLinkerSandbox GTestPackageSandbox;
	return GTestPackageSandbox;
}
#endif

bool SaveTestPackage(UPackage* Package, const FString& Filename, const FSavePackageArgs& SaveArgs)
{
	bool bDidSave = false;

#if PP_WITH_ENGINE_HOOKS
	check(Package);

	FScopedSaveHooks SaveScope(&GetTestPackageSandbox());

	// We need a valid path to be set on the package for when we load it back.
	SetLoadedPath(Package, Filename);

	const FSavePackageResultStruct SavePackageResult = UPackage::Save(Package, nullptr, *Filename, SaveArgs);

	IFileManager& FileManager = IFileManager::Get();

	bDidSave = SavePackageResult.IsSuccessful() && FileManager.FileExists(*Filename);
#endif

	return bDidSave;
}

UPackage* LoadTestPackage(const FString& Filename)
{
	UPackage* Package = nullptr;

#if PP_WITH_ENGINE_HOOKS
	FLinkerSandbox& LinkerSandbox = GetTestPackageSandbox();
	FScopedLoadHooks LoadScope(&LinkerSandbox);

	FName PackageName = FName(*Filename);

	Package = LinkerSandbox.MountPlainPropsPackage(PackageName, /*bClone*/false);
	LinkerSandbox.LoadPlainPropsPackage(Package);
#endif

	return Package;
}



////////////////////////////////////////////////////////////////////////////////

static bool RoundtripSavePackagesInner(UPackage* Package, const FString& Filename, const FSavePackageArgs& SaveArgs)
{
	bool bDidSave = false;

	check(Package);

	// We need a valid path to be set on the package for when we load it back.
	SetLoadedPath(Package, Filename);

	const FSavePackageResultStruct SavePackageResult = UPackage::Save(Package, nullptr, *Filename, SaveArgs);

	IFileManager& FileManager = IFileManager::Get();

	bDidSave = SavePackageResult.IsSuccessful() && FileManager.FileExists(*Filename);

	return bDidSave;
}

int32 RoundtripSavePackages(TConstArrayView<UObject*> Objects, EResave Options)
{
	TArray<UObject*> GatheredObjects;

	if (Objects.IsEmpty())
	{
		static constexpr EObjectFlags SkipFlags =  RF_MirroredGarbage|RF_InheritableComponentTemplate;
		for (TObjectIterator<UObject> Iter(SkipFlags); Iter; ++Iter)
		{
			UObject* Object = *Iter;
			UClass* Class = Object->GetClass();
			if (ShouldBind(Class) && IncludeClass(Class) && !IsNativeCDO(Object))
			{
				GatheredObjects.Add(Object);
			}
		}
		Objects = GatheredObjects;
	}

	TArray<UObject*> AllPackages;
	for (UObject* Object : Objects)
	{
		AllPackages.AddUnique(Object->GetPackage());
	}

	if (!AllPackages.Num())
	{
		GetObjectsOfClass(UPackage::StaticClass(), AllPackages);
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(RoundtripSavePackages);

	TSet<UPackage*> Packages;
	for (UObject* PackageAsObject : AllPackages)
	{
		UPackage* Package = Cast<UPackage>(PackageAsObject);
		if (Package->HasAnyFlags(RF_HasExternalPackage|RF_WasLoaded))
		{
			Packages.Add(Package);
		}
	}

	UE_LOGFMT(LogPlainPropsUObject, Display, "Saving {Num} packages...", Packages.Num());

#if PP_WITH_ENGINE_HOOKS
	{
		static EResave SaveOptions;
		SaveOptions = Options;
		static auto SaveThunk = [] (const FLinkerSave& Linker)
		{
			FUObjectPacket Packet = CreateUObjectPacket(Linker);
			WriteUObjectPacket(*(Linker.Saver), Packet);

			if (EnumHasAnyFlags(SaveOptions, EResave::Yaml))
			{
				FBatchTextRoundtripper StableBatch(Packet, ESchemaFormat::StableNames, EMarkupFormat::Yaml);
				StableBatch.PrintPackageToFile(Linker.LinkerRoot);
			}
			if (EnumHasAnyFlags(SaveOptions, EResave::Json))
			{
				FBatchTextRoundtripper StableBatch(Packet, ESchemaFormat::StableNames, EMarkupFormat::Json);
				StableBatch.PrintPackageToFile(Linker.LinkerRoot);
			}
		};

		FSavePackageSettings& SavePackageSettings = FSavePackageSettings::GetDefaultSettings();
		SavePackageSettings.ExternalWriteExportsFunc = SaveThunk;
	}
	ON_SCOPE_EXIT {
		FSavePackageSettings& SavePackageSettings = FSavePackageSettings::GetDefaultSettings();
		SavePackageSettings.ExternalWriteExportsFunc = nullptr;
	};
#endif

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Standalone;

	int32 NumSaved = 0;
	for (UPackage* Package : Packages)
	{
		FString FileName = GetResavePackageFilename(Package);
		if (!RoundtripSavePackagesInner(Package, FileName, SaveArgs))
		{
			continue;
		}

		++NumSaved;

#if PP_WITH_ENGINE_HOOKS
		if (EnumHasAnyFlags(Options, EResave::Stringify))
		{
			StringifyUObjectToJsonFile(Package);
		}
#endif // PP_WITH_ENGINE_HOOKS
	}

	UE_LOGFMT(LogPlainPropsUObject, Display, "Saved {Num}/{Total} packages.", NumSaved, Packages.Num());
	return 0;
}

} // namespace PlainProps::UE
