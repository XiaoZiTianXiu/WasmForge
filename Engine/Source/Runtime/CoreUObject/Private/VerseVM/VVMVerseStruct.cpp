// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VerseVM/VVMVerseStruct.h"

#include "Logging/LogMacros.h"
#include "Templates/TypeHash.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/ObjectSaveContext.h"
#include "VerseVM/VVMClass.h"
#include "VerseVM/VVMEngineEnvironment.h"
#include "VerseVM/VVMExecutionContext.h"
#include "VerseVM/VVMUHTNativeLoader.h"
#include "VerseVM/VVMVerse.h"
#include "VerseVM/VVMVerseClass.h"

#if WITH_EDITOR
#include "UObject/CookedMetaData.h"
#endif

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
#include "UObject/GarbageCollectionSchema.h"
#include "VerseVM/VVMGlobalProgram.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(VVMVerseStruct)

const FTopLevelAssetPath UVerseStruct::VerseStructTopLevelAssetPath(FName("/Script/CoreUObject"), FName("VerseStruct"));

UVerseStruct::UVerseStruct(
	const FObjectInitializer& ObjectInitializer,
	UScriptStruct* InSuperStruct,
	ICppStructOps* InCppStructOps /*= nullptr*/,
	EStructFlags InStructFlags /*= STRUCT_NoFlags*/,
	SIZE_T ExplicitSize /*= 0*/,
	SIZE_T ExplicitAlignment /*= 0*/)
	: Super(
		ObjectInitializer,
		InSuperStruct,
		InCppStructOps,
		InStructFlags,
		ExplicitSize,
		ExplicitAlignment)
{
	// Mark this instance in such a way to prevent the loader from loading this UHT generated VNI object
	SetFlags(RF_WasLoaded | RF_LoadCompleted);
}

UVerseStruct::UVerseStruct(const FObjectInitializer& ObjectInitializer)
	: UScriptStruct(ObjectInitializer)
{
}

void UVerseStruct::Serialize(FArchive& Ar)
{
	using namespace UE::CoreUObject::Private;

	if (IsUHTNativeLoad(this, Ar))
	{
		FSetUHTNativeLoadSerializeContext SetSerializeContext(this);
		Super::Serialize(Ar);
		EnumAddFlags(StructFlags, EStructFlags(STRUCT_Native));
	}
	else
	{
		Super::Serialize(Ar);
	}
}

void UVerseStruct::Link(FArchive& Ar, bool bRelinkExistingProperties)
{
	Super::Link(Ar, bRelinkExistingProperties);

	// For native structs, we need to bind them explicitly here -- we need to do it
	// after Super::Link() (so it can find named properties/functions)
	if (IsNativeBound())
	{
		Verse::IEngineEnvironment* Environment = Verse::VerseVM::GetEngineEnvironment();
		ensure(Environment);
#if WITH_VERSE_BPVM
		Environment->TryBindVniType(this);
#endif
#if WITH_VERSE_VM || defined(__INTELLISENSE__)
		Environment->TryBindVniType(&Class->GetPackage(), this);
#endif
	}

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
	if (Ar.IsLoading() && !IsUHTNative() && !IsTuple())
	{
		Verse::FAllocationContext Context = Verse::FAllocationContextPromise{};
		SetShape(Context, Class->CreateShapeForExistingUStruct(Context));
	}

	if (IsTuple())
	{
		Verse::FAllocationContext Context = Verse::FAllocationContextPromise{};

		FUtf8String MangledNameString = GetFName().ToUtf8String();
		Verse::VUniqueString& MangledName = Verse::VUniqueString::New(Context, MangledNameString);
		Verse::VTupleType* TupleType = Verse::GlobalProgram->LookupTupleType(Context, MangledName);
		V_DIE_UNLESS_MSG(TupleType, "Expected TupleTypeMap to contain `%hs`", *MangledNameString);
		TupleType->AddUStruct(Context, GetPackage(), this);
	}
#endif
}

void UVerseStruct::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	Super::PreSave(ObjectSaveContext);

#if WITH_EDITOR
	// Note: We do this in PreSave rather than PreSaveRoot since Verse stores multiple generated types in the same package, and PreSaveRoot is only called for the main "asset" within each package
	if (ObjectSaveContext.IsCooking() && (ObjectSaveContext.GetSaveFlags() & SAVE_Optional))
	{
		if (!CachedCookedMetaDataPtr)
		{
			CachedCookedMetaDataPtr = CookedMetaDataUtil::NewCookedMetaData<UStructCookedMetaData>(this, "CookedStructMetaData");
		}

		CachedCookedMetaDataPtr->CacheMetaData(this);

		if (!CachedCookedMetaDataPtr->HasMetaData())
		{
			CookedMetaDataUtil::PurgeCookedMetaData<UStructCookedMetaData>(CachedCookedMetaDataPtr);
		}
	}
	else if (CachedCookedMetaDataPtr)
	{
		CookedMetaDataUtil::PurgeCookedMetaData<UStructCookedMetaData>(CachedCookedMetaDataPtr);
	}
#endif
}

uint32 UVerseStruct::GetStructTypeHash(const void* Src) const
{
	// If this is a C++ struct, call the C++ GetTypeHash function.
	if (UScriptStruct::ICppStructOps* TheCppStructOps = GetCppStructOps())
	{
		if (ensureMsgf(TheCppStructOps->HasGetTypeHash(), TEXT("Expected comparable C++/Verse struct %s to have C++ GetTypeHash function defined"), *GetName()))
		{
			return TheCppStructOps->GetStructTypeHash(Src);
		}
	}

	// Hash each field of the struct, and use HashCombineFast to reduce those hashes to a single hash for the whole struct.
	uint32 CumulativeHash = 0;
	for (TFieldIterator<FProperty> PropertyIt(this); PropertyIt; ++PropertyIt)
	{
		for (int32 ArrayIndex = 0; ArrayIndex < PropertyIt->ArrayDim; ArrayIndex++)
		{
			const uint32 PropertyHash = PropertyIt->GetValueTypeHash(PropertyIt->ContainerPtrToValuePtr<uint8>(Src, ArrayIndex));
			CumulativeHash = HashCombineFast(CumulativeHash, PropertyHash);
		}
	}
	return CumulativeHash;
}

void UVerseStruct::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

#if WITH_EDITOR
	// NOTE: (yiliang.siew) If this is an "internal compiler detail" struct instance, just add the AR tag so that we don't need to load
	// the whole asset in order to determine this.
	if (VerseClassFlags & VCLASS_InternalCodegen)
	{
		Context.AddTag(FAssetRegistryTag(Verse::InternalCodegenAssetRegistryTagName, TEXT("True"), FAssetRegistryTag::TT_Hidden));
	}
#endif
}

FString UVerseStruct::GetAuthoredNameForField(const FField* Field) const
{
#if WITH_EDITORONLY_DATA

	if (Field)
	{
		static const FName NAME_DisplayName("DisplayName");
		if (const FString* NativeDisplayName = Field->FindMetaData(NAME_DisplayName))
		{
			return *NativeDisplayName;
		}
	}

#endif

	return Super::GetAuthoredNameForField(Field);
}

void UVerseStruct::InvokeDefaultFactoryFunction(uint8* InStructData) const
{
	if (!verse::FExecutionContext::IsExecutionBlocked())
	{
		if (FactoryFunction && ModuleClass)
		{
			ModuleClass->ProcessEvent(FactoryFunction, InStructData);
		}
	}
}

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
void UVerseStruct::ResetUHTNative()
{
	Shape.Reset(0);
	Class.Reset();
}

void UVerseStruct::SetShape(Verse::FAllocationContext Context, Verse::VShape* InShape)
{
	V_DIE_UNLESS(Shape.CanDefQuickly());
	if (GUObjectArray.IsDisregardForGC(this))
	{
		InShape->AddRef(Context);
	}
	Shape.Set(Context, *InShape);
}

void UVerseStruct::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);
	UVerseStruct* This = static_cast<UVerseStruct*>(InThis);
	Collector.AddReferencedVerseValue(This->Shape);
}

void UVerseStruct::AssembleReferenceTokenStream(bool bForce /*= false*/)
{
	if (!ReferenceSchema.Get().IsEmpty() && !bForce)
	{
		return;
	}

	if (MinAlignment < sizeof(UObject*))
	{
		return;
	}

	UE::GC::FSchemaBuilder Schema(GetStructureSize());
	UE::GC::FPropertyStack DebugPath;
	FStructProperty DummyStructProperty(nullptr, NAME_None);
	DummyStructProperty.Struct = this;
	TArray<const FStructProperty*> EncounteredStructProps;
	// By going through FStructProperty::EmitReferenceInfo, we get proper handling of native ARO (ICppStructOps::AddStructReferencedObjects)
	DummyStructProperty.EmitReferenceInfo(Schema, 0, EncounteredStructProps, DebugPath);

	UE::GC::FSchemaView View(Schema.Build(), UE::GC::EOrigin::Other);
	ReferenceSchema.Set(View);
}
#endif
