// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigOverride.h"
#include "ControlRig.h"
#include "RigVMCore/RigVMMemoryCommon.h"
#include "ControlRigObjectVersion.h"

#if WITH_EDITOR
#include "PropertyPath.h"
#include "AssetToolsModule.h"
#include "Misc/TransactionObjectEvent.h"
#include "UObject/CoreRedirects.h"
#endif
#include "ControlRigAssetReference.h"
#include "ModularRigModel.h"
#include "Serialization/ArchiveSerializedPropertyChain.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigOverride)

namespace
{
	// An instanced property bag keeps its properties in separately allocated storage described by a
	// UPropertyBag built from whatever that instance holds - the static type names neither. So both the
	// path resolver and the memory walk have to step through the instance rather than add an offset.
	bool IsInstancedPropertyBagProperty(const FProperty* InProperty)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty);
		return StructProperty && StructProperty->Struct &&
			StructProperty->Struct->IsChildOf(FInstancedPropertyBag::StaticStruct());
	}

	// InOutMemory points at the bag on the way in and at its property storage on the way out. Returns
	// the bag's struct, or nullptr if the bag has no properties yet.
	const UStruct* StepIntoInstancedPropertyBag(const void*& InOutMemory)
	{
		const FInstancedPropertyBag* PropertyBag = static_cast<const FInstancedPropertyBag*>(InOutMemory);
		if (PropertyBag == nullptr)
		{
			return nullptr;
		}

		InOutMemory = PropertyBag->GetValue().GetMemory();
		return PropertyBag->GetPropertyBagStruct();
	}

	// Recovers the module reference owning a container part way through loading, by inverting the
	// arithmetic the serializer used to reach the container. A container has no other route back to its
	// owning instance mid-serialize.
	const FRigModuleReference* FindOwningModuleReference(const FArchive& Ar, const FControlRigOverrideContainer* InContainer)
	{
		const FArchiveSerializedPropertyChain* Chain = Ar.GetSerializedPropertyChain();
		if (Chain == nullptr || Chain->GetNumProperties() == 0)
		{
			return nullptr;
		}

		const FProperty* ContainerProperty = Chain->GetPropertyFromStack(0);
		if (ContainerProperty == nullptr ||
			ContainerProperty->GetOwnerStruct() != FRigModuleReference::StaticStruct() ||
			ContainerProperty->GetFName() != GET_MEMBER_NAME_CHECKED(FRigModuleReference, ConfigOverrides))
		{
			return nullptr;
		}

		const uint8* ContainerAddress = reinterpret_cast<const uint8*>(InContainer);
		return reinterpret_cast<const FRigModuleReference*>(ContainerAddress - ContainerProperty->GetOffset_ForInternal());
	}

	// Supplies the variables struct of the module owning a container, for overrides recorded against that
	// module's property bag.
	const UStruct* LoadModuleVariablesStruct(const FArchive& Ar, const FControlRigOverrideContainer* InContainer)
	{
		const FRigModuleReference* Module = FindOwningModuleReference(Ar, InContainer);
		if (Module == nullptr)
		{
			return nullptr;
		}

		// Forced because loading a package counts as async loading, where the unforced fallback declines to load.
		constexpr bool bForceLoad = true;
		const FControlRigAssetStrongReference Asset = Module->GetModuleAsset(bForceLoad);
		if (UObject* AssetObject = Asset.Get())
		{
			// Mid-serialize the import is only guaranteed to exist - under a nested load Serialize and
			// PostLoad can both still be pending, leaving the property bag unpopulated.
			AssetObject->ConditionalPreload();
			AssetObject->ConditionalPostLoad();
		}

		return Asset.GetVariablesStruct();
	}
}

TAutoConsoleVariable<bool> CVarControlRigEnableOverrides(TEXT("ControlRig.Overrides"), false, TEXT("Enables overrides for use in Control Rig"),
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* InVariable)
{
	for (TObjectIterator<UControlRigOverrideAsset> It(RF_ClassDefaultObject, EInternalObjectFlags::Garbage); It; ++It)
	{
		UControlRigOverrideAsset* Override = *It;
		if(IsValid(Override))
		{
			Override->BroadcastChanged();
		}
	}
}));

////////////////////////////////////////////////////////////////////////////////
// FControlRigOverrideValue
////////////////////////////////////////////////////////////////////////////////

FControlRigOverrideValue::FControlRigOverrideValue(const FString& InPath, const UStruct* InOwnerStruct, const void* InSubjectPtr, const FName& InSubjectKey)
	: SubjectKey(InSubjectKey)
	, Hash(0)
	, DataPropertyHash(0)
{
	ensure(InOwnerStruct);
	ensureMsgf(InPath.Contains(TEXT(".")) == false, TEXT("Paths for overrides should use the -> separator."));

	// The subject doubles as the owner memory: it is the memory the path is about to be walked against.
	if(SetPropertiesFromPath(InPath, InOwnerStruct, InSubjectPtr))
	{
		if(InSubjectPtr)
		{
			(void)SetFromSubject(InSubjectPtr);
		}
	}
}

FControlRigOverrideValue::FControlRigOverrideValue(const FString& InPath, const UStruct* InOwnerStruct, const void* InOwnerMemory, const FString& InValueAsString, const FName& InSubjectKey, const FControlRigOverrideValueErrorPipe::TReportFunction& InReportFunction)
	: SubjectKey(InSubjectKey)
	, Hash(0)
	, DataPropertyHash(0)
{
	if(SetPropertiesFromPath(InPath, InOwnerStruct, InOwnerMemory))
	{
		SetFromString(InValueAsString, InReportFunction);
	}
}

FControlRigOverrideValue::FControlRigOverrideValue(const FControlRigOverrideValue& InOther)
{
	*this = InOther;
}

FControlRigOverrideValue::~FControlRigOverrideValue()
{
	Reset();
}

FControlRigOverrideValue& FControlRigOverrideValue::operator=(const FControlRigOverrideValue& InOther)
{
	Reset();
	Path = InOther.Path;
	SubjectKey = InOther.SubjectKey;
	CachedStringValue = InOther.CachedStringValue;
	Properties = InOther.Properties;
	OwnerObject = InOther.OwnerObject;
	Hash = InOther.Hash;

	if(GetLeafProperty() && InOther.IsDataValid())
	{
		if(const void* OtherDataPtr = InOther.GetData())
		{
			void* DataPtr = AllocateDataIfRequired();
			check(DataPtr);
			CopyValue(DataPtr, OtherDataPtr);
		}
	}

	return *this;
}

// Remaps pre-RigHierarchyTopology override paths that were rooted on the deprecated FRigControlSettings field.
// Topology fields (DisplayName, bShapeVisible) move to FControlSettingsTopology via TopologyControlSettings.
// Shape data fields (ShapeName, ShapeColor, ShapeTransform) move to FRigControlShapeData and the owner struct is updated.
static void MigrateDeprecatedSettingsPath(TOptional<FString>& InOutPath, UStruct*& InOutOwnerStruct)
{
	if (!InOutPath.IsSet() || InOutOwnerStruct != FRigControlElement::StaticStruct())
	{
		return;
	}

	FString& Path = InOutPath.GetValue();

	static const FString OldDisplayName     = TEXT("Settings->DisplayName");
	static const FString OldShapeVisible    = TEXT("Settings->bShapeVisible");
	static const FString OldShapeName       = TEXT("Settings->ShapeName");
	static const FString OldShapeColor      = TEXT("Settings->ShapeColor");
	static const FString OldShapeTransform  = TEXT("Settings->ShapeTransform");
	static const FString OldSettingsPrefix  = TEXT("Settings->");

	if (Path == OldDisplayName)
	{
		Path = TEXT("TopologyControlSettings->DisplayName");
	}
	else if (Path == OldShapeVisible)
	{
		Path = TEXT("TopologyControlSettings->bShapeVisible");
	}
	else if (Path == OldShapeName)
	{
		Path = TEXT("ShapeName");
		InOutOwnerStruct = FRigControlShapeData::StaticStruct();
	}
	else if (Path == OldShapeColor)
	{
		Path = TEXT("ShapeColor");
		InOutOwnerStruct = FRigControlShapeData::StaticStruct();
	}
	else if (Path.StartsWith(OldShapeTransform))
	{
		// Handles "Settings->ShapeTransform" and "Settings->ShapeTransform->Rotation"
		Path.RightChopInline(OldSettingsPrefix.Len());
		InOutOwnerStruct = FRigControlShapeData::StaticStruct();
	}
}

bool FControlRigOverrideValue::Serialize(FArchive& Ar)
{
	static const auto NoLegacyBagOwner = []() -> const UStruct* { return nullptr; };
	static const auto NoOwningModule = []() -> FString { return FString(); };
	return Serialize(Ar, NoLegacyBagOwner, NoOwningModule);
}

bool FControlRigOverrideValue::Serialize(FArchive& Ar, TFunctionRef<const UStruct*()> InResolveLegacyBagOwner, TFunctionRef<FString()> InGetOwningModuleName)
{
	// What the path is rooted on: usually a UStruct, but an instance when the path steps through a
	// property bag, whose layout only that instance knows. Saving needs nothing more than this; loading
	// also needs it as a type plus memory, derived in the loading branch below.
	UObject* Owner = nullptr;
	bool bStoresOnlyPathAndLeafProperty = true;
	
	if(Ar.IsLoading())
	{
		Reset();
		bStoresOnlyPathAndLeafProperty = Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::OverridesStorePathAndLeafPropertyOnly;
	}
	else
	{
		Owner = const_cast<UObject*>(OwnerObject.Get());
		if (Owner == nullptr)
		{
			// Values with no recorded owner, or whose owner has been collected, serialize as before.
			if (const FProperty* RootProperty = GetRootProperty())
			{
				Owner = RootProperty->GetOwnerStruct();
			}
		}
	}

	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << SubjectKey;

	bool bEncounteredError = false;

	// The owner is null in precisely the cases worth chasing, which leaves a log naming no asset at all.
	// Lead with the package the archive is loading so the rig holding the override can be found.
	auto BuildContext = [&Ar, &Owner]() -> FString
	{
		FString Context;
		if (const FLinker* Linker = Ar.GetLinker())
		{
			if (Linker->LinkerRoot)
			{
				Context = FString::Printf(TEXT("[%s] "), *Linker->LinkerRoot->GetName());
			}
		}
		if (Context.IsEmpty())
		{
			Context = FString::Printf(TEXT("[%s] "), *Ar.GetArchiveName());
		}
		if (Owner)
		{
			Context += FString::Printf(TEXT("[%s] "), *Owner->GetPathName());
		}
		return Context;
	};

	auto ReportError = [&BuildContext, &bEncounteredError](const FString& InPath, const FString& InMessage)
	{
		UE_LOGF(LogControlRig, Error, "%lsError when loading override for path '%ls': '%ls'", *BuildContext(), *InPath, *InMessage);
		bEncounteredError = true;
	};

	// An override the container is about to drop. Reported at Warning, not Error: the record is already
	// unusable in content that predates the owner being promoted to an import, so this is pre-existing
	// content debt rather than a fault in the load. Erroring here fails a cook on data that was silently
	// discarded long before anything reported it.
	//
	// Names the module and rig, and separates an owner that never resolved from a path missing on it.
	auto ReportDroppedOverride = [&BuildContext, &InGetOwningModuleName, &bEncounteredError](const FString& InPath, const FString& InReason)
	{
		const FString Message = FString::Printf(TEXT("%lsDropped override '%ls'%ls: %ls."),
			*BuildContext(), *InPath, *InGetOwningModuleName(), *InReason);

		// Warning where someone can act on it, Display in a cook where nobody can: the content is already
		// unusable either way, and a cook must not be gated on debt it has no means of repairing.
		if (IsRunningCookCommandlet())
		{
			UE_LOGF(LogControlRig, Display, "%ls", *Message);
		}
		else
		{
			UE_LOGF(LogControlRig, Warning, "%ls", *Message);
		}

		bEncounteredError = true;
	};

	if(Ar.IsLoading())
	{
		// Resolving a path needs the owner as a type, plus - when the type cannot describe the whole path
		// - the memory to read the rest of it from.
		UStruct* OwnerStruct = nullptr;
		const void* OwnerMemory = nullptr;

		// Kept for the drop diagnostic: once resolution fails there is no object left to name.
		FString RecordedOwnerPath;

		auto DeriveOwnerStructAndMemory = [&Owner, &OwnerStruct, &OwnerMemory]()
		{
			// A UStruct owner is the type itself and has no memory to walk; anything else is an instance, so it
			// supplies the memory and its class supplies the type. Re-run whenever Owner changes.
			OwnerStruct = Cast<UStruct>(Owner);
			OwnerMemory = OwnerStruct ? nullptr : Owner;
			if (OwnerStruct == nullptr && Owner)
			{
				OwnerStruct = Owner->GetClass();
			}
		};

		TOptional<FString> TempPath;

		if (bStoresOnlyPathAndLeafProperty)
		{
			FSoftObjectPath OwnerStructPath;

			// Owners that were transient at save time (e.g. the runtime-generated UPropertyBag backing the
			// FRigVMPropertyBag 'Variables' property on URigVMRuntimeAsset - a modular rig module's config
			// variables) are stored as a plain path string rather than as an FSoftObjectPath, to avoid
			// recording a /Engine/Transient reference (see the saving branch below). Reconstruct the
			// FSoftObjectPath locally (not from a serialized object reference) and resolve it in-memory, so
			// resolution behaves exactly as before.
			bool bOwnerStructIsTransient = false;
			if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::OverridesStoreTransientOwnerStructByName)
			{
				Ar << bOwnerStructIsTransient;
			}

			if (bOwnerStructIsTransient)
			{
				FString OwnerStructPathString;
				Ar << OwnerStructPathString;
				OwnerStructPath = FSoftObjectPath(OwnerStructPathString);
			}
			else
			{
				Ar << OwnerStructPath;
			}

			OwnerStructPath.FixupCoreRedirects();
			RecordedOwnerPath = OwnerStructPath.ToString();
			// Deliberately resolve without loading. Only a rig asset's own exports get their override
			// owners promoted to imports, so a rig embedded in another asset reaches here with its module
			// still on disk and this returns null - see the drop report below. Loading it here is not the
			// answer: that is the synchronous-load-from-Serialize pattern UE-381080 removed.
			Owner = OwnerStructPath.ResolveObject();

			// An owner instance may exist but not be serialized yet (uncooked packages have no preload
			// dependencies), leaving its property bag empty so the path cannot resolve.
			if (Owner && !Owner->IsA<UStruct>() && Owner->HasAnyFlags(RF_NeedLoad))
			{
				Ar.Preload(Owner);
			}

			// A transient owner is a rig module's property bag: it cannot be loaded, and its name embeds a
			// hash of the variable layout, so it stops resolving the moment a variable changes. Fall back
			// to whatever bag the module holds now and match the path against it by name. Deliberately
			// limited to that case - a non-transient owner is on disk, and loading it here is UE-381080.
			if (Owner == nullptr &&
				(bOwnerStructIsTransient || OwnerStructPath.GetLongPackageFName() == GetTransientPackage()->GetFName()))
			{
				Owner = const_cast<UStruct*>(InResolveLegacyBagOwner());
				if (Owner)
				{
					// The names can match and still be different objects: a bag is re-interned per session
					// under a name derived from the same descriptors.
					UE_LOGF(LogControlRig, Verbose, "Recovered an override against the module's current variables ('%ls'); the owner recorded with it ('%ls') could not be resolved.",
						*Owner->GetPathName(), *RecordedOwnerPath);
				}
			}

			DeriveOwnerStructAndMemory();
			Ar << TempPath;

			if(!OwnerStruct || !SetPropertiesFromPath(TempPath.Get(FString()), OwnerStruct, OwnerMemory))
			{
				Reset();
			}
		}
		else
		{
			int32 NumPropertiesToLoad = 0;
			Ar << NumPropertiesToLoad;

			int32 NumValidProperties = 0;
			
			TArray<FPropertyInfo> TempProperties;
			TempProperties.Reserve(NumPropertiesToLoad);

			for (int32 Index = 0; Index < NumPropertiesToLoad; Index++)
			{
				FPropertyInfo Info;
				Ar << Info.Property;
				Ar << Info.ArrayIndex;
				if (Info.Property.IsValid())
				{
					if (Index == 0)
					{
						Owner = Info.Property.Get()->GetOwnerStruct();
						DeriveOwnerStructAndMemory();
					}
					TempProperties.Add(Info);
					NumValidProperties++;
				}
			}

			TempPath = GetPathFromProperties(TempProperties);

			if (NumValidProperties != NumPropertiesToLoad)
			{
				Reset();
				ReportError(TempPath.Get(TEXT("Unknown path")), TEXT("Unexpected number of properties on path."));
			}

		}

		SerializedPath = TempPath;

		if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RigHierarchyTopology)
		{
			MigrateDeprecatedSettingsPath(TempPath, OwnerStruct);
		}

		// The container drops a value that does not resolve. Say so rather than discarding it in silence:
		// quietly vanishing overrides are the symptom this whole path exists to prevent. An owner that
		// never resolved is worth separating from a path that genuinely does not fit the owner - the first
		// is a load-order problem, the second is stale data.
		if(!OwnerStruct)
		{
			Reset();
			const FString OwnerDescription = RecordedOwnerPath.IsEmpty() ? FString(TEXT("<unrecorded>")) : RecordedOwnerPath;
			// Reason phrase first, paths last: it keeps the phrase adjacent to the override path so a test
			// can assert both in one contiguous match.
			ReportDroppedOverride(TempPath.Get(TEXT("Unknown path")),
				FString::Printf(TEXT("owner could not be resolved - it is not loaded at this point in serialization. Recorded owner: '%ls'"), *OwnerDescription));
		}
		else if(!SetPropertiesFromPath(TempPath.Get(FString()), OwnerStruct, OwnerMemory))
		{
			Reset();
			ReportDroppedOverride(TempPath.Get(TEXT("Unknown path")),
				FString::Printf(TEXT("path is not valid for its owner struct. Owner: '%ls'"), *OwnerStruct->GetPathName()));
		}
	}
	else
	{
		// A transient owner is written as a plain string rather than an FSoftObjectPath. Overrides
		// written today are rooted on real on-disk owners, but older ones are rooted on the
		// runtime-generated UPropertyBag in /Engine/Transient: recording that as an FSoftObjectPath both
		// fails exposed-content validation in UEFN and is meaningless to persist, since the bag is
		// re-interned by descriptor hash every session. A plain string is not harvested as a package
		// reference and is re-resolved in-memory on load.
		bool bOwnerStructIsTransient = Owner && (Owner->HasAnyFlags(RF_Transient) || Owner->IsInPackage(GetTransientPackage()));
		Ar << bOwnerStructIsTransient;
		if (bOwnerStructIsTransient && Owner)
		{
			// Owner is guaranteed non-null here (bOwnerStructIsTransient requires it above).
			FString OwnerStructPathString = Owner->GetPathName();
			Ar << OwnerStructPathString;
		}
		else
		{
			FSoftObjectPath OwnerStructPath = Owner;
			Ar << OwnerStructPath;
		}
		Ar << Path;
	}

	const int64 ArchivePositionBeforeData = Ar.Tell();

	int64 OffsetForData = 0;
	Ar << OffsetForData;
	
	if(Ar.IsLoading())
	{
		// previously the data skip offset was stored as an int32, we need to convert it over
		if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::OverridesStoreDatSkipOffsetAsInt64)
		{
			const int64 ArchivePositionCurrent = Ar.Tell();
			Ar.Seek(ArchivePositionBeforeData);
			int32 OffsetForDataAsInt32 = 0;
			Ar << OffsetForDataAsInt32;
			OffsetForData = OffsetForDataAsInt32;
			Ar.Seek(ArchivePositionCurrent);
		}
		
		ensure(OffsetForData > 0);
		bool bSkipData = true;
		
		if (!bEncounteredError)
		{
			if (const FProperty* LeafProperty = GetLeafProperty())
			{
				uint32 PropertyHash = 0;
				bool bIsUsingPotentiallyInvalidHash = false;

				if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::OverridesStoreLeafPropertyHashOnly)
				{
					Ar << PropertyHash;
				}
				else
				{
					bIsUsingPotentiallyInvalidHash = true;

					if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::OverridesStoreTOCDataForProperties)
					{
						int32 PropertySize = 0;
						Ar << PropertySize;
						Ar << PropertyHash;
					}
				}

				if (bIsUsingPotentiallyInvalidHash)
				{
					// update this to the new way of representing hashes / value addressing 
					DataPropertyHash = PropertyHash = GetPropertyHash(); 
				}

				if (GetPropertyHash() == PropertyHash)
				{
					void* DataPtr = AllocateDataIfRequired();
					LeafProperty->SerializeItem(FStructuredArchiveFromArchive(Ar).GetSlot(), DataPtr);

					FString ValueAsString;
					LeafProperty->ExportTextItem_Direct(ValueAsString, DataPtr, DataPtr, nullptr, PPF_None, nullptr);
					CachedStringValue = ValueAsString;

					bSkipData = false;
				}
				else
				{
					DataPropertyHash = 0;
					DataArray.Reset();
					const FString Error = FString::Printf(TEXT("The property type doesn't match. GetPropertyHash(%d), serialized PropertyHash(%d)"), GetPropertyHash(), PropertyHash);
					ReportError(Path.Get(TEXT("Unknown path")), Error);
				}
			}
		}

		if (bSkipData)
		{
			// we can't deserialize the data - skip it
			Ar.Seek(ArchivePositionBeforeData + OffsetForData);
		}

		UpdateHash();
	}
	else
	{
		if(const FProperty* LeafProperty = GetLeafProperty())
		{
			// Allocate first so DataPropertyHash is computed before we serialize it.
			// Capturing DataPropertyHash before this call would write 0 for un-initialized
			// overrides, causing a hash mismatch on load and silently skipping the payload.
			void *DataPtr = AllocateDataIfRequired();
			uint32 PropertyHash = DataPropertyHash;
			Ar << PropertyHash;

			LeafProperty->SerializeItem(FStructuredArchiveFromArchive(Ar).GetSlot(), DataPtr, nullptr);
		}
		
		const int64 ArchivePositionAfterData = Ar.Tell();
		int64 DataToSkip = ArchivePositionAfterData - ArchivePositionBeforeData;
		Ar.Seek(ArchivePositionBeforeData);
		Ar << DataToSkip;
		Ar.Seek(ArchivePositionAfterData);

		// The on-disk payload only stores the owner as a soft path (above). During reference collection
		// emit it as a hard reference instead, so the save harvester records it as a hard import and the
		// inline ResolveObject() above finds it already loaded. Reference collectors don't persist data,
		// so the serialized format is unchanged.
		if (Ar.IsObjectReferenceCollector() && Owner)
		{
			// Only harvest a real on-disk object. A transient or non-public owner is written soft-only
			// above and must not become an import-table entry: that fails VerifyImportInner on load.
			const bool bOwnerIsTransient =
				Owner->HasAnyFlags(RF_Transient) || Owner->IsInPackage(GetTransientPackage());

			if (!bOwnerIsTransient &&
				Owner->HasAnyFlags(RF_Public))
			{
				Ar << Owner;
			}
		}
	}

	return true;
}

bool FControlRigOverrideValue::IsValid() const
{
	const bool bIsSet = Path.IsSet() && CachedStringValue.IsSet() && (GetData() != nullptr);
	if (!bIsSet || !IsDataValid())
	{
		return false;
	}
	for (const FPropertyInfo& PropertyInfo : Properties)
	{
		if (!PropertyInfo.Property.IsValid())
		{
			return false;
		}
	}
	return true;
}

bool FControlRigOverrideValue::IsDataValid() const
{
	if(GetLeafProperty())
	{
		return IsDataValid(DataArray, DataPropertyHash);
	}
	return false;
}

bool FControlRigOverrideValue::IsDataValid(const TArray<uint8, TAlignedHeapAllocator<16>>& InDataArray, const uint32& InOutPropertyHash) const
{
	if (const FProperty* LeafProperty = GetLeafProperty())
	{
		if (InDataArray.Num() == LeafProperty->GetSize())
		{
			if (GetPropertyHash() == InOutPropertyHash)
			{
				return true;
			}
		}
	}
	return false;
}

uint32 FControlRigOverrideValue::GetPropertyHash() const
{
	uint32 PropertyHash = GetTypeHash(GetSerializedPath());
	if (const FProperty* LeafProperty = GetLeafProperty())
	{
		PropertyHash = HashCombine(PropertyHash, GetPropertyHash(LeafProperty));
	}
	return PropertyHash;
}

#define UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(PropertyType) \
if (InProperty->IsA<PropertyType>()) \
{ \
	static const FString PropertyString = TEXT(#PropertyType); \
	static const uint32 PropertyHash = GetTypeHash(PropertyString); \
	return PropertyHash; \
}

uint32 FControlRigOverrideValue::GetPropertyHash(const FProperty* InProperty) const
{
	if (InProperty == nullptr)
	{
		return 0;
	}
	
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FBoolProperty);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FUInt16Property);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FUInt32Property);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FUInt64Property);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FInt8Property);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FInt16Property);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FIntProperty);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FInt64Property);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FFloatProperty);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FDoubleProperty);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FNameProperty);
	UE_CONTROLRIGOVERRIDE_PROPERTYHASHCASE(FStrProperty);
	
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(InProperty))
	{
		static const FString PropertyString = TEXT("ByteProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		if (const UEnum* Enum = ByteProperty->Enum)
		{
			return HashCombine(PropertyHash, GetTypeHash(Enum->GetName()));
		}
		return PropertyHash;
	}
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty))
	{
		static const FString PropertyString = TEXT("EnumProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		if (const UEnum* Enum = EnumProperty->GetEnum())
		{
			return HashCombine(PropertyHash, GetTypeHash(Enum->GetName()));
		}
		return PropertyHash;
	}
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(InProperty))
	{
		static const FString PropertyString = TEXT("ArrayProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		return HashCombine(PropertyHash, GetPropertyHash(ArrayProperty->Inner));
	}
	if (const FSetProperty* SetProperty = CastField<FSetProperty>(InProperty))
	{
		static const FString PropertyString = TEXT("SetProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		return HashCombine(PropertyHash, GetPropertyHash(SetProperty->ElementProp));
	}
	if (const FMapProperty* MapProperty = CastField<FMapProperty>(InProperty))
	{
		static const FString PropertyString = TEXT("MapProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		return HashCombine(PropertyHash,
			GetPropertyHash(MapProperty->KeyProp),
			GetPropertyHash(MapProperty->ValueProp));
	}
	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(InProperty))
	{
		static const FString PropertyString = TEXT("ObjectProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		if (const UClass* Class = ObjectProperty->PropertyClass)
		{
			return HashCombine(PropertyHash, GetTypeHash(Class->GetName()));
		}
		return PropertyHash;
	}
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
	{
		static const FString PropertyString = TEXT("StructProperty");
		static const uint32 PropertyHash = GetTypeHash(PropertyString);
		if (const UStruct* Struct = StructProperty->Struct)
		{
			return HashCombine(PropertyHash, GetTypeHash(Struct->GetName()));
		}
		return PropertyHash;
	}

	return 0;
}

void FControlRigOverrideValue::Reset()
{
	FreeDataIfRequired();
	CachedStringValue.Reset();
	Properties.Reset();
	OwnerObject.Reset();
	Hash = 0;
	SerializedPath.Reset();
}

const FName& FControlRigOverrideValue::GetSubjectKey() const
{
	static const FName InvalidName = FName(NAME_None);
	return SubjectKey.Get(InvalidName);
}

const FString& FControlRigOverrideValue::GetPath() const
{
	static const FString EmptyPath;
	return Path.Get(EmptyPath);
}

const FString& FControlRigOverrideValue::GetSerializedPath() const
{
	if (SerializedPath.IsSet())
	{
		return SerializedPath.GetValue();
	}
	return GetPath(); 
}

uint8* FControlRigOverrideValue::SubjectPtrToValuePtr(const void* InSubjectPtr, bool bResizeArrays) const
{
	return PropertiesToValuePtr(Properties, InSubjectPtr, bResizeArrays);
}

uint8* FControlRigOverrideValue::PropertiesToValuePtr(const TArray<FPropertyInfo>& InProperties, const void* InSubjectPtr, bool bResizeArrays)
{
	if(InProperties.IsEmpty())
	{
		return nullptr;
	}

	if(InSubjectPtr == nullptr)
	{
		return nullptr;
	}

	void* ValuePtr = const_cast<void*>(InSubjectPtr);

	const int32 NumProperties = InProperties.Num();
	for (int32 Index = 0; Index < NumProperties; Index++)
	{
		const FPropertyInfo& Info = InProperties[Index];
		const FProperty* Property = Info.Property.Get();
		if (!Property)
		{
			return nullptr;
		}

		const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
		if(ArrayProperty == nullptr)
		{
			ArrayProperty = CastField<FArrayProperty>(Property->GetOwnerProperty());
		}

		if(Info.ArrayIndex != INDEX_NONE)
		{
			check(ArrayProperty);
			
			ValuePtr = ArrayProperty->ContainerPtrToValuePtr<void*>(ValuePtr);

			FScriptArrayHelper ArrayHelper(ArrayProperty, ValuePtr);
			if(ArrayHelper.Num() <= Info.ArrayIndex)
			{
				if(bResizeArrays)
				{
					ArrayHelper.Resize(Info.ArrayIndex + 1);
				}
				else
				{
					return nullptr;
				}
			}
			
			ValuePtr = ArrayHelper.GetRawPtr(Info.ArrayIndex);
			continue;
		}
		
		if(ArrayProperty)
		{
			Property = ArrayProperty;
		}

		ValuePtr = Property->ContainerPtrToValuePtr<void*>(ValuePtr);

		// The bag's properties live in its own allocation, not inline, so the next step starts there.
		// Only step in when there is a next step: a path may legitimately end on the bag itself.
		if(Index + 1 < NumProperties && IsInstancedPropertyBagProperty(Property))
		{
			const void* BagMemory = ValuePtr;
			StepIntoInstancedPropertyBag(BagMemory);
			if(BagMemory == nullptr)
			{
				return nullptr;
			}
			ValuePtr = const_cast<void*>(BagMemory);
		}
	}

	return static_cast<uint8*>(ValuePtr);
}

bool FControlRigOverrideValue::PropertiesCrossInstancedPropertyBag(const TArray<FPropertyInfo>& InProperties)
{
	const int32 NumProperties = InProperties.Num();
	for (int32 Index = 0; Index + 1 < NumProperties; Index++)
	{
		if(IsInstancedPropertyBagProperty(InProperties[Index].Property.Get()))
		{
			return true;
		}
	}
	return false;
}

bool FControlRigOverrideValue::PropertiesLeaveSubjectMemory(const TArray<FPropertyInfo>& InProperties)
{
	for (const FPropertyInfo& Info : InProperties)
	{
		if(Info.ArrayIndex != INDEX_NONE)
		{
			return true;
		}
	}
	return PropertiesCrossInstancedPropertyBag(InProperties);
}

const FProperty* FControlRigOverrideValue::GetRootProperty() const
{
	if(Properties.IsEmpty())
	{
		return nullptr;
	}
	return Properties[0].Property.Get();
}

FProperty* FControlRigOverrideValue::FindProperty(const UStruct* InStruct, const FString& InNameOrDisplayName)
{
	bool bWasRedirected = false;
	return FindProperty(InStruct, InNameOrDisplayName, bWasRedirected);
}

FProperty* FControlRigOverrideValue::FindProperty(const UStruct* InStruct, const FString& InNameOrDisplayName, bool& bWasRedirected)
{
	if(InStruct == nullptr)
	{
		return  nullptr;
	}

	if(InNameOrDisplayName.IsEmpty())
	{
		return nullptr;
	}

	FName PropertyName = *InNameOrDisplayName;
	const FCoreRedirectObjectName OldObjectName(PropertyName, InStruct->GetFName(), *InStruct->GetOutermost()->GetPathName());
	const FCoreRedirectObjectName NewObjectName = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Property, OldObjectName);
	if (NewObjectName.IsValid() && OldObjectName != NewObjectName)
	{
		PropertyName = NewObjectName.ObjectName;
		bWasRedirected = true;
	}
	
	if(FProperty* Property = InStruct->FindPropertyByName(PropertyName))
	{
		return Property;
	}

#if WITH_EDITORONLY_DATA
	const FText DisplayName = FText::FromString(InNameOrDisplayName);
	for (TFieldIterator<FProperty> PropertyIt(InStruct); PropertyIt; ++PropertyIt)
	{
		if(FProperty* PropertyOnStruct = *PropertyIt)
		{
			if(PropertyOnStruct->GetDisplayNameText().EqualToCaseIgnored(DisplayName))
			{
				return PropertyOnStruct;
			}
		}
	}
#endif

	return nullptr;	
}

uint32 GetTypeHash(const FControlRigOverrideValue& InOverride)
{
	return InOverride.Hash;
}

void FControlRigOverrideValue::AddStructReferencedObjects(FReferenceCollector& Collector) const
{
	if (UObject* Owner = const_cast<UObject*>(OwnerObject.Get()))
	{
		// Same guard as Serialize()'s reference-collector branch: only hand the collector a real, public
		// on-disk object, so a transient or private owner never becomes an import-table entry.
		const bool bOwnerIsTransient =
			Owner->HasAnyFlags(RF_Transient) || Owner->IsInPackage(GetTransientPackage());

		if (!bOwnerIsTransient && Owner->HasAnyFlags(RF_Public))
		{
			TObjectPtr<UObject> OwnerObj = Owner;
			Collector.AddReferencedObject(OwnerObj);
		}
	}
	
	if (const FProperty* LeafProperty = GetLeafProperty())
	{
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(LeafProperty))
		{
			if (const FObjectProperty* ObjProperty = CastField<FObjectProperty>(ArrayProperty->Inner))
			{
				if (const void* DataPtr = GetData())
				{
					FScriptArrayHelper ArrayHelper(ArrayProperty, DataPtr);
					for (int32 Index = 0; Index < ArrayHelper.Num(); Index++)
					{
						if (const void* ElementData = ArrayHelper.GetRawPtr(Index))
						{
							if (TObjectPtr<UObject> ObjPtr = ObjProperty->GetObjectPtrPropertyValue(ElementData))
							{
								Collector.AddReferencedObject(ObjPtr);
							}
						}
					}
				}
			}
			else if (const FStructProperty* StructProperty = CastField<FStructProperty>(ArrayProperty->Inner))
			{
				if (const void* DataPtr = GetData())
				{
					FScriptArrayHelper ArrayHelper(ArrayProperty, DataPtr);
					for (int32 Index = 0; Index < ArrayHelper.Num(); Index++)
					{
						UScriptStruct* Struct = StructProperty->Struct;
						void* StructData = ArrayHelper.GetRawPtr(Index);
						Collector.AddPropertyReferencesWithStructARO(Struct, StructData);
					}
				}
			}
		}
		else
		{
			if (const FObjectProperty* ObjProperty = CastField<FObjectProperty>(LeafProperty))
			{
				if (const void* DataPtr = GetData())
				{
					if (TObjectPtr<UObject> ObjPtr = ObjProperty->GetObjectPtrPropertyValue(DataPtr))
					{
						Collector.AddReferencedObject(ObjPtr);
					}
				}
			}
			else if (const FStructProperty* StructProperty = CastField<FStructProperty>(LeafProperty))
			{
				if (const void* DataPtr = GetData())
				{
					Collector.AddPropertyReferencesWithStructARO(StructProperty->Struct, const_cast<void*>(DataPtr));
				}
			}
		}
	}
}

void FControlRigOverrideValue::GetPreloadDependencies(TArray<UObject*>& OutDeps)
{
	if (UObject* Owner = const_cast<UObject*>(OwnerObject.Get()))
	{
		// Same gate as Serialize()'s collector branch: a transient or private owner is resolved in-memory
		// on load rather than preloaded through the linker.
		const bool bOwnerIsTransient =
			Owner->HasAnyFlags(RF_Transient) || Owner->IsInPackage(GetTransientPackage());

		if (!bOwnerIsTransient && Owner->HasAnyFlags(RF_Public))
		{
			OutDeps.Add(Owner);
		}
	}
}

const FProperty* FControlRigOverrideValue::GetLeafProperty() const
{
	FProperty* LeafProperty = const_cast<FControlRigOverrideValue*>(this)->GetLeafProperty();
	return const_cast<FProperty*>(LeafProperty);
}

FProperty* FControlRigOverrideValue::GetLeafProperty()
{
	return GetLeafProperty(Properties);
}

FProperty* FControlRigOverrideValue::GetLeafProperty(const TArray<FPropertyInfo>& InProperties)
{
	if(InProperties.IsEmpty())
	{
		return nullptr;
	}

	if(FProperty* LeafProperty = InProperties.Last().Property.Get())
	{
		const int32& ArrayIndex = InProperties.Last().ArrayIndex;
		if(ArrayIndex != INDEX_NONE)
		{
			if(FArrayProperty* ArrayProperty = CastField<FArrayProperty>(LeafProperty))
			{
				LeafProperty = ArrayProperty->Inner;
			}
		}
		else
		{
			if(FArrayProperty* ArrayProperty = CastField<FArrayProperty>(LeafProperty->GetOwnerProperty()))
			{
				LeafProperty = ArrayProperty;
			}
		}

		return LeafProperty;
	}

	return nullptr;
}

int32 FControlRigOverrideValue::GetNumProperties() const
{
	return Properties.Num();
}

const FProperty* FControlRigOverrideValue::GetProperty(int32 InIndex) const
{
	if(Properties[InIndex].Property.IsValid())
	{
		return Properties[InIndex].Property.Get();
	}
	return nullptr;
}

int32 FControlRigOverrideValue::GetArrayIndex(int32 InIndex) const
{
	return Properties[InIndex].ArrayIndex;
}

bool FControlRigOverrideValue::ContainsProperty(const FProperty* InProperty) const
{
	for(int32 Index = 0; Index < Properties.Num(); Index++)
	{
		if(Properties[Index].Property.IsValid())
		{
			if(Properties[Index].Property.Get() == InProperty)
			{
				return true;
			}
		}
	}
	return false;
}

void* FControlRigOverrideValue::GetData()
{
	if(DataArray.IsEmpty())
	{
		return nullptr;
	}
	return DataArray.GetData();
}

const void* FControlRigOverrideValue::GetData() const
{
	if(DataArray.IsEmpty())
	{
		return nullptr;
	}
	return DataArray.GetData();
}

bool FControlRigOverrideValue::ParsePath(const FString& InPath, const UStruct* InOwnerStruct, const void* InOwnerMemory, TArray<FPropertyInfo>& OutProperties, bool& bOutWasRedirected)
{
	OutProperties.Reset();

	if (InPath.IsEmpty() || InOwnerStruct == nullptr)
	{
		return false;
	}

	FString PropertyNameString;
	FString ArrayIndexString;
	bool bIsParsingPropertyName = true;
	const UStruct* OwnerStruct = InOwnerStruct;
	const void* OwnerMemory = InOwnerMemory;

	auto ProcessPropertyName = [&OutProperties, &PropertyNameString, &OwnerStruct, &OwnerMemory, &bOutWasRedirected]() -> bool
	{
		FString StringToProcess;
		Swap(StringToProcess, PropertyNameString);
		if(!StringToProcess.IsEmpty())
		{
			if(FProperty* Property = FindProperty(OwnerStruct, StringToProcess, bOutWasRedirected))
			{
				FProperty* PropertyForPath = Property;

				const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
				if(ArrayProperty)
				{
					Property = ArrayProperty->Inner;

					if(OutProperties.IsEmpty())
					{
						PropertyForPath = Property;
					}
				}

				// Advance the memory cursor alongside the type cursor, so a later step onto a property bag
				// has an instance to read the layout from. Array elements are not followed: the index is
				// parsed after this point, so the element address is not known yet.
				if(const FStructProperty* StructProperty = ArrayProperty ? nullptr : CastField<FStructProperty>(Property))
				{
					if(OwnerMemory)
					{
						OwnerMemory = StructProperty->ContainerPtrToValuePtr<void>(OwnerMemory);
					}

					if(IsInstancedPropertyBagProperty(StructProperty))
					{
						OwnerStruct = OwnerMemory ? StepIntoInstancedPropertyBag(OwnerMemory) : nullptr;
					}
					else
					{
						OwnerStruct = StructProperty->Struct;
					}
				}
				else
				{
					OwnerMemory = nullptr;

					if(const FStructProperty* ArrayElementStruct = CastField<FStructProperty>(Property))
					{
						OwnerStruct = ArrayElementStruct->Struct;
					}
				}

				OutProperties.Add({PropertyForPath, INDEX_NONE});

				return true;
			}
		}
		return false;
	};

	auto ProcessArrayIndex = [&OutProperties, &ArrayIndexString]() -> bool
	{
		FString StringToProcess;
		Swap(StringToProcess, ArrayIndexString);
		if(!StringToProcess.IsEmpty())
		{
			OutProperties.Last().ArrayIndex = FCString::Atoi(*StringToProcess);
			return true;
		}
		return false;
	};

	// Parse the provided Property path. Path may look like
	// Settings[2]->Color->R resulting in three segments, the
	// first one with an array index != INDEX_NONE
	int32 CharIndex = 0;
	while(CharIndex < InPath.Len())
	{
		// potentially start parsing an array index
		if(InPath[CharIndex] == TEXT('['))
		{
			if(!ProcessPropertyName())
			{
				return false;
			}
			bIsParsingPropertyName = false;
			CharIndex++;
			continue;;
		}
		
		// potentially end parsing an array index
		if(InPath[CharIndex] == TEXT(']'))
		{
			if(!ProcessArrayIndex())
			{
				return false;
			}
			CharIndex++;
			continue;;
		}

		// given a path separator parse the property name and store it.
		// if bIsParsingPropertyName == false we already processed the property name
		// and have been parsing an array index
		if(InPath.Mid(CharIndex, PathSeparatorLength).Equals(PathSeparator, ESearchCase::CaseSensitive))
		{
			if(bIsParsingPropertyName)
			{
				if(!ProcessPropertyName())
				{
					return false;
				}
			}
			bIsParsingPropertyName = true;
			CharIndex += PathSeparatorLength;
			continue;
		}

		if(bIsParsingPropertyName)
		{
			PropertyNameString += InPath[CharIndex];
		}
		else
		{
			ArrayIndexString += InPath[CharIndex];
		}
		CharIndex++;
	}

	if(!PropertyNameString.IsEmpty() && !ProcessPropertyName())
	{
		return false;
	}
	if(!ArrayIndexString.IsEmpty() && !ProcessArrayIndex())
	{
		return false;
	}

	return true;
}

bool FControlRigOverrideValue::SetPropertiesFromPath(const FString& InPath, const UStruct* InOwnerStruct, const void* InOwnerMemory)
{
	if (InPath.IsEmpty() || InOwnerStruct == nullptr)
	{
		Path.Reset();
		SerializedPath.Reset();
		return false;
	}

	Path = InPath;

	bool bWasDirected = false;
	if (!ParsePath(InPath, InOwnerStruct, InOwnerMemory, Properties, bWasDirected))
	{
		Reset();
		return false;
	}

	if (bWasDirected)
	{
		Path = GetPathFromProperties();
	}

	// Remember what the path is rooted on so serialization can find that root again. Only a path that
	// steps through a property bag needs the instance; anything the type can describe keeps the struct.
	OwnerObject = InOwnerStruct;
	if (InOwnerMemory && InOwnerStruct->IsA<UClass>() && PropertiesCrossInstancedPropertyBag(Properties))
	{
		OwnerObject = static_cast<const UObject*>(InOwnerMemory);
	}

	return true;
}

FString FControlRigOverrideValue::GetPathFromProperties() const
{
	return GetPathFromProperties(Properties);
}

FString FControlRigOverrideValue::GetPathFromProperties(const TArray<FPropertyInfo>& InProperties)
{
	// rebuild path from properties
	TStringBuilder<256> PathBuilder;
	bool bFirstProperty = true;

	const int32 NumProperties = InProperties.Num();
	for(int32 Index = 0; Index < NumProperties; Index++)
	{
		if(const FProperty* Property = InProperties[Index].Property.Get())
		{
			if(!bFirstProperty)
			{
				PathBuilder.Append(FControlRigOverrideValue::PathSeparator);
			}
			else
			{
				bFirstProperty = false;
			}
			PathBuilder.Append(Property->GetName());
			if(InProperties[Index].ArrayIndex != INDEX_NONE)
			{
				PathBuilder.Appendf(TEXT("[%d]"),  InProperties[Index].ArrayIndex);
			}
		}
		else
		{
			PathBuilder.Reset();
			break;
		}
	}

	if (PathBuilder.Len() > 0)
	{
		return FString(PathBuilder);
	}

	return FString();
}

void* FControlRigOverrideValue::AllocateDataIfRequired()
{
	return AllocateDataIfRequired(DataArray, DataPropertyHash);
}

void FControlRigOverrideValue::FreeDataIfRequired()
{
	FreeDataIfRequired(DataArray, DataPropertyHash);
}

void* FControlRigOverrideValue::AllocateDataIfRequired(TArray<uint8, TAlignedHeapAllocator<16>>& InOutDataArray, uint32& InOutPropertyHash) const
{
	if(const FProperty* LeafProperty = GetLeafProperty())
	{
		if(InOutDataArray.IsEmpty() || !IsDataValid(InOutDataArray, InOutPropertyHash))
		{
			InOutDataArray.Reset();
			InOutDataArray.AddZeroed(LeafProperty->GetSize());
			InOutPropertyHash = GetPropertyHash();
			LeafProperty->InitializeValue(InOutDataArray.GetData());
		}
	}
	return InOutDataArray.GetData();
}

void FControlRigOverrideValue::FreeDataIfRequired(TArray<uint8, TAlignedHeapAllocator<16>>& InOutDataArray, uint32& InOutPropertyHash) const
{
	if(IsDataValid())
	{
		if(void* DataPtr = InOutDataArray.GetData())
		{
			if(const FProperty* LeafProperty = GetLeafProperty())
			{
				if(const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(LeafProperty))
				{
					FScriptArrayHelper ArrayHelper(ArrayProperty, DataPtr);
					ArrayHelper.DestroyContainer_Unsafe();
				}
				else
				{
					LeafProperty->DestroyValue(DataPtr);
				}
			}
		}
	}
	InOutDataArray.Reset();
	InOutPropertyHash = 0;
}

void FControlRigOverrideValue::CopyValue(void* InDestPtr, const void* InSourcePtr) const
{
	check(InDestPtr && InSourcePtr);
	
	const FProperty* LeafProperty = GetLeafProperty();
	check(LeafProperty);

	if(const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(LeafProperty))
	{
		FScriptArrayHelper SourceArray(ArrayProperty, InSourcePtr);
		FScriptArrayHelper DestArray(ArrayProperty, InDestPtr);
		DestArray.Resize(SourceArray.Num());

		for(int32 Index = 0; Index < SourceArray.Num(); Index++)
		{
			const void* SourceElement = SourceArray.GetRawPtr(Index);
			void* DestElement = DestArray.GetRawPtr(Index);
			if(SourceElement && DestElement)
			{
				ArrayProperty->Inner->CopyCompleteValue(DestElement, SourceElement);
			}
		}
	}
	else
	{
		LeafProperty->CopyCompleteValue(InDestPtr, InSourcePtr);
	}
}

void FControlRigOverrideValue::UpdateHash()
{
	Hash = GetTypeHash(SubjectKey);
	if(IsValid())
	{
		for(const FPropertyInfo& PropertyInfo : Properties)
		{
			Hash = HashCombine(Hash, GetTypeHash(PropertyInfo.Property));
			Hash = HashCombine(Hash, GetTypeHash(PropertyInfo.ArrayIndex));
		}
		Hash = HashCombine(Hash, GetTypeHash(CachedStringValue));
	}
}

const FString& FControlRigOverrideValue::ToString() const
{
	static const FString EmptyPath;
	return CachedStringValue.Get(EmptyPath);
}

bool FControlRigOverrideValue::SetFromString(const FString& InValue, const FControlRigOverrideValueErrorPipe::TReportFunction& InReportFunction)
{
	if(InValue != CachedStringValue.Get(FString()))
	{
		if(const FProperty* LeafProperty = GetLeafProperty())
		{
			TArray<uint8, TAlignedHeapAllocator<16>> TempDataArray;
			uint32 TempPropertyHash = 0;
			void* TempDataPtr = AllocateDataIfRequired(TempDataArray, TempPropertyHash); 

			// first try to import the string value using the property.
			// we need to react to any message coming in from the import since missing parentheses for
			// example are reported at verbosity level Log.
			FControlRigOverrideValueErrorPipe ErrorPipe(ELogVerbosity::Log, InReportFunction);
			LeafProperty->ImportText_Direct(*InValue, TempDataPtr, nullptr, PPF_None, &ErrorPipe);
			if(ErrorPipe.GetNumErrors() == 0)
			{
				FreeDataIfRequired(DataArray, DataPropertyHash);
				Swap(DataArray, TempDataArray);
				Swap(DataPropertyHash, TempPropertyHash);
				
				CachedStringValue = InValue;
				UpdateHash();
				return true;
			}
			FreeDataIfRequired(TempDataArray, TempPropertyHash);

			// we've hit a problem when importing the value
			if(const FStructProperty* StructProperty = CastField<FStructProperty>(LeafProperty))
			{
				// potentially we have a default value for a math type here.
				const UStruct* Struct = StructProperty->Struct;

				if(Struct == TBaseStructure<FVector2D>::Get())
				{
					FString ValueString = InValue;
					for(int32 TryIndex = 0; TryIndex < 2; TryIndex++)
					{
						if(InitFromLegacyString<FVector2D>(ValueString, FVector2D::ZeroVector))
						{
							return true;
						}

						// potentially we have the value as "1.000,2.000"
						if(TryIndex == 0)
						{
							TArray<FString> Parts;
							if(RigVMStringUtils::SplitString(ValueString, TEXT(","), Parts))
							{
								if(Parts.Num() == 2)
								{
									ValueString = FString::Printf(TEXT("(X=%s,Y=%s)"), *Parts[0], *Parts[1]);
									continue;
								}
							}
						}
						
						break;
					}
				}

				if(Struct == TBaseStructure<FVector>::Get())
				{
					FString ValueString = InValue;
					for(int32 TryIndex = 0; TryIndex < 2; TryIndex++)
					{
						if(InitFromLegacyString<FVector>(ValueString, FVector::ZeroVector))
						{
							return true;
						}
					
						// potentially we have the value as "1.000,2.000,3.000"
						if(TryIndex == 0)
						{
							TArray<FString> Parts;
							if(RigVMStringUtils::SplitString(ValueString, TEXT(","), Parts))
							{
								if(Parts.Num() == 3)
								{
									ValueString = FString::Printf(TEXT("(X=%s,Y=%s,Z=%s)"), *Parts[0], *Parts[1], *Parts[2]);
									continue;
								}
							}
						}
						
						break;
					}
				}

				if(Struct == TBaseStructure<FRotator>::Get())
				{
					FString ValueString = InValue;
					for(int32 TryIndex = 0; TryIndex < 2; TryIndex++)
					{
						if(InitFromLegacyString<FRotator>(ValueString, FRotator::ZeroRotator))
						{
							return true;
						}

						// potentially we have the value as "1.000,2.000,3.000"
						if(TryIndex == 0)
						{
							TArray<FString> Parts;
							if(RigVMStringUtils::SplitString(ValueString, TEXT(","), Parts))
							{
								if(Parts.Num() == 3)
								{
									ValueString = FString::Printf(TEXT("(P=%s,Y=%s,R=%s)"), *Parts[0], *Parts[1], *Parts[2]);
									continue;
								}
							}
						}
						
						break;
					}
				}

				if(Struct == TBaseStructure<FQuat>::Get())
				{
					if(InitFromLegacyString<FQuat>(InValue, FQuat::Identity))
					{
						return true;
					}
				}

				if(Struct == TBaseStructure<FTransform>::Get())
				{
					if(InitFromLegacyString<FTransform>(InValue, FTransform::Identity))
					{
						return true;
					}
				}
			}

			if(SubjectKey.IsSet())
			{
				UE_LOGF(LogControlRig, Warning, "Unable to import default value '%ls' for override '%ls' on subject '%ls'.", *InValue, *GetPath(), *SubjectKey.GetValue().ToString());
			}
			else
			{
				UE_LOGF(LogControlRig, Warning, "Unable to import default value '%ls' for override '%ls'", *InValue, *GetPath());
			}
		}
	}
	return false;
}

bool FControlRigOverrideValue::operator==(const FControlRigOverrideValue& InOtherValue) const
{
	if(Hash != InOtherValue.Hash)
	{
		return false;
	}
	return IdenticalValue(InOtherValue.GetData());
}

bool FControlRigOverrideValue::Identical(const FControlRigOverrideValue& InOtherValue) const
{
	return *this == InOtherValue;
}

bool FControlRigOverrideValue::IdenticalValue(const void* InValuePtr) const
{
	if(!IsValid() || (InValuePtr == nullptr))
	{
		return false;
	}

	// IsValid checks the validity of the data pointer and leaf property
	const FProperty* LeafProperty = GetLeafProperty();
	check(LeafProperty);
	return LeafProperty->Identical(GetData(), InValuePtr);
}

bool FControlRigOverrideValue::IdenticalValueInSubject(const void* InSubjectPtr) const
{
	return IdenticalValue(SubjectPtrToValuePtr(InSubjectPtr, false));
}

TArray<FControlRigOverrideValue::FPropertyInfo> FControlRigOverrideValue::GetPropertiesForSubject(const void* InSubjectPtr, const UStruct* InSubjectStruct) const
{
	const FProperty* RootProperty = GetRootProperty();
	if(RootProperty == nullptr)
	{
		return {};
	}

	// No subject struct means the caller is not asking to be checked against one.
	if(InSubjectStruct == nullptr)
	{
		return Properties;
	}

	const UStruct* RootOwnerStruct = RootProperty->GetOwnerStruct();
	if(RootOwnerStruct == InSubjectStruct || (RootOwnerStruct && InSubjectStruct->IsChildOf(RootOwnerStruct)))
	{
		return Properties;
	}

	TArray<FPropertyInfo> RebasedProperties;
	bool bWasRedirected = false;
	if(!ParsePath(GetPath(), InSubjectStruct, InSubjectPtr, RebasedProperties, bWasRedirected))
	{
		return {};
	}

	// Resolving on the subject only proves the path exists there. Require a matching leaf type before
	// letting this override's bytes near it.
	if(GetPropertyHash(GetLeafProperty(RebasedProperties)) != GetPropertyHash(GetLeafProperty()))
	{
		return {};
	}

	return RebasedProperties;
}

bool FControlRigOverrideValue::CopyToSubject(void* InSubjectPtr, const UStruct* InSubjectStruct) const
{
	const TArray<FPropertyInfo> PropertiesForSubject = GetPropertiesForSubject(InSubjectPtr, InSubjectStruct);
	if(PropertiesForSubject.IsEmpty())
	{
		return false;
	}

	if(const void* SourcePtr = GetData())
	{
		if(void* DestPtr = PropertiesToValuePtr(PropertiesForSubject, InSubjectPtr, true))
		{
			// Cached override offsets may have been authored against a larger class layout than the
			// partially-loaded module class present here, so the computed dest can overrun the subject
			// and stomp the heap in CopyValue. Reject struct-relative dests that run past the struct.
			// (A dest in a heap array element or a property bag's storage legitimately lands outside.)
			if(InSubjectStruct != nullptr)
			{
				const bool bDestIsStructRelative = !PropertiesLeaveSubjectMemory(PropertiesForSubject);

				if(bDestIsStructRelative)
				{
					if(const FProperty* LeafProperty = GetLeafProperty())
					{
						const int64 Offset = static_cast<const uint8*>(DestPtr) - static_cast<const uint8*>(InSubjectPtr);
						const int64 StructSize = InSubjectStruct->GetStructureSize();
						const int64 LeafSize = LeafProperty->GetSize();
						if(Offset < 0 || Offset + LeafSize > StructSize)
						{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
							UE_LOGF(LogControlRig, Warning,
								"FControlRigOverrideValue::CopyToSubject skipped out-of-bounds copy: path=%ls struct=%ls structSize=%lld offset=%lld leafSize=%lld",
								*GetPath(), *InSubjectStruct->GetName(), StructSize, Offset, LeafSize);
#endif
							return false;
						}
					}
				}
			}

			CopyValue(DestPtr, SourcePtr);
			return true;
		}
	}

	return false;
}

bool FControlRigOverrideValue::SetFromSubject(const void* InSubjectPtr, const UStruct* InSubjectStruct)
{
	const TArray<FPropertyInfo> PropertiesForSubject = GetPropertiesForSubject(InSubjectPtr, InSubjectStruct);
	if(PropertiesForSubject.IsEmpty())
	{
		return false;
	}
	
	if(const FProperty* LeafProperty = GetLeafProperty())
	{
		void* DestPtr = AllocateDataIfRequired();
		if(InSubjectPtr && DestPtr)
		{
			if(const void* SourcePtr = PropertiesToValuePtr(PropertiesForSubject, InSubjectPtr, false))
			{
				FString ValueAsString;
				CopyValue(DestPtr, SourcePtr);
				LeafProperty->ExportTextItem_Direct(ValueAsString, DestPtr, DestPtr, nullptr, PPF_None, nullptr);
				CachedStringValue = ValueAsString;
				UpdateHash();
				return true;
			}
		}
	}

	return false;
}

////////////////////////////////////////////////////////////////////////////////
// FControlRigOverrideContainer
////////////////////////////////////////////////////////////////////////////////

void FControlRigOverrideContainer::Reset()
{
	Values.Reset();
	HashIndexLookup.Reset();
	SubjectIndexLookup.Reset();
	InvalidateCache();
}

void FControlRigOverrideContainer::Empty()
{
	Values.Empty();
	HashIndexLookup.Empty();
	SubjectIndexLookup.Reset();
	InvalidateCache();
}

void FControlRigOverrideContainer::Reserve(int32 InNum)
{
	Values.Reserve(InNum);
	HashIndexLookup.Reserve(InNum);
}

bool FControlRigOverrideContainer::UsesKeyForSubject() const
{
	return bUsesKeyForSubject;
}

void FControlRigOverrideContainer::SetUsesKeyForSubject(bool InUsesKeyForSubject)
{
	bUsesKeyForSubject = InUsesKeyForSubject;
	RebuildLookup();
	InvalidateCache();
}

int32 FControlRigOverrideContainer::Add(const FControlRigOverrideValue& InValue)
{
	if(!InValue.IsValid())
	{
		return INDEX_NONE;
	}
	
	const FString& Path = InValue.GetPath();
	if(!Path.IsEmpty())
	{
		if(!Contains(Path, InValue.GetSubjectKey()))
		{
			// don't allow to add overrides for child paths of
			// existing parent paths
			if(ContainsParentPathOf(Path, InValue.GetSubjectKey()))
			{
				return INDEX_NONE;
			}
			
			// remove child paths when adding parent overrides
			if(ContainsChildPathOf(Path, InValue.GetSubjectKey()))
			{
				TArray<int32> IndicesToRemove;
				for(int32 Index = 0; Index < Values.Num(); Index++)
				{
					const FString& ChildPath = Values[Index].GetPath();
					if(IsChildPathOf(ChildPath, Path))
					{
						IndicesToRemove.Add(Index);
					}
				}

				if(!IndicesToRemove.IsEmpty())
				{
					// remove in reverse
					for(int32 Index = IndicesToRemove.Num() - 1; Index >= 0; Index--)
					{
						Values.RemoveAt(IndicesToRemove[Index]);
					}
					RebuildLookup();
				}
			}
			
			const int32 Index = Values.Add(InValue);
			const uint32 Hash = GetLookupHash(Path, InValue.GetSubjectKey());
			HashIndexLookup.Add(Hash, Index);
			SubjectIndexLookup.FindOrAdd(InValue.GetSubjectKey()).Add(Index);

			InvalidateCache();
			return Index;
		}
	}
	return INDEX_NONE;
}

const FControlRigOverrideValue* FControlRigOverrideContainer::FindOrAdd(const FControlRigOverrideValue& InValue)
{
	const FString& Path = InValue.GetPath();
	if(!Path.IsEmpty())
	{
		if(FControlRigOverrideValue* ExistingValue = Find(Path, InValue.GetSubjectKey()))
		{
			*ExistingValue = InValue;
			return ExistingValue;
		}

		const int32 NewIndex = Add(InValue);
		if(IsValidIndex(NewIndex))
		{
			return &Values[NewIndex];
		}
	}
	return nullptr;
}

bool FControlRigOverrideContainer::Remove(const FControlRigOverrideValue& InValue)
{
	return Remove(InValue.GetPath(), InValue.GetSubjectKey());
}

bool FControlRigOverrideContainer::Remove(const FString& InPath, const FName& InSubjectKey)
{
	const int32 Index = GetIndex(InPath, InSubjectKey);
	if(IsValidIndex(Index))
	{
		Values.RemoveAt(Index);
		RebuildLookup();
		InvalidateCache();
		return true;
	}
	return false;
}

bool FControlRigOverrideContainer::RemoveAll(const FName& InSubjectKey)
{
	if(IsEmpty())
	{
		return false;
	}
	if(!InSubjectKey.IsNone())
	{
		if(const TArray<int32>* IndicesPtr = GetIndicesForSubject(InSubjectKey))
		{
			for(int32 Index = IndicesPtr->Num() - 1; Index >= 0; Index--)
			{
				Values.RemoveAt(IndicesPtr->operator[](Index));
			}
			RebuildLookup();
			InvalidateCache();
			return true;
		}
		return false;
	}
	else
	{
		Reset();
	}
	return true;
}

int32 FControlRigOverrideContainer::GetIndex(const FString& InPath, const FName& InSubjectKey) const
{
	const uint32 Hash = GetLookupHash(InPath, InSubjectKey);
	if(const int32* Index = HashIndexLookup.Find(Hash))
	{
		return *Index;
	}
	return INDEX_NONE;
}

const TArray<int32>* FControlRigOverrideContainer::GetIndicesForSubject(const FName& InSubjectKey) const
{
	return SubjectIndexLookup.Find(InSubjectKey);
}

const FControlRigOverrideValue* FControlRigOverrideContainer::Find(const FString& InPath, const FName& InSubjectKey) const
{
	const int32 Index = GetIndex(InPath, InSubjectKey);
	if(IsValidIndex(Index))
	{
		return &Values[Index];
	}
	return nullptr;
}

FControlRigOverrideValue* FControlRigOverrideContainer::Find(const FString& InPath, const FName& InSubjectKey)
{
	const int32 Index = GetIndex(InPath, InSubjectKey);
	if(IsValidIndex(Index))
	{
		return &Values[Index];
	}
	return nullptr;
}

const FControlRigOverrideValue& FControlRigOverrideContainer::FindChecked(const FString& InPath, const FName& InSubjectKey) const
{
	const int32 Index = GetIndex(InPath, InSubjectKey);
	check(IsValidIndex(Index));
	return Values[Index];
}

FControlRigOverrideValue& FControlRigOverrideContainer::FindChecked(const FString& InPath, const FName& InSubjectKey)
{
	const int32 Index = GetIndex(InPath, InSubjectKey);
	check(IsValidIndex(Index));
	return Values[Index];
}

TArray<FName> FControlRigOverrideContainer::GenerateSubjectArray() const
{
	TArray<FName> Keys;
	SubjectIndexLookup.GenerateKeyArray(Keys);
	return Keys;
}

bool FControlRigOverrideContainer::Contains(const FString& InPath, const FName& InSubjectKey) const
{
	return IsValidIndex(GetIndex(InPath, InSubjectKey));
}

bool FControlRigOverrideContainer::ContainsParentPathOf(const FString& InChildPath, const FName& InSubjectKey) const
{
	if(InChildPath.IsEmpty())
	{
		return false;
	}

	const uint32 Hash = GetLookupHash(InChildPath, InSubjectKey);
	if(const bool* CachedResult = ContainsParentPathCache.Find(Hash))
	{
		return *CachedResult;
	}

	const FString ParentPath = GetParentPath(InChildPath);
	const bool bResult = !ParentPath.IsEmpty() && (Contains(ParentPath, InSubjectKey) || ContainsParentPathOf(ParentPath, InSubjectKey));
	ContainsParentPathCache.Add(Hash, bResult);
	return bResult;
}

bool FControlRigOverrideContainer::ContainsChildPathOf(const FString& InParentPath, const FName& InSubjectKey) const
{
	if(InParentPath.IsEmpty())
	{
		return false;
	}
	
	const uint32 Hash = GetLookupHash(InParentPath, InSubjectKey);
	if(const bool* CachedResult = ContainsChildPathCache.Find(Hash))
	{
		return *CachedResult;
	}

	for(const FControlRigOverrideValue& Value : Values)
	{
		if(bUsesKeyForSubject)
		{
			if(Value.GetSubjectKey() != InSubjectKey)
			{
				continue;
			}
		}
		const FString& Path = Value.GetPath();
		if(IsChildPathOf(Path, InParentPath))
		{
			ContainsChildPathCache.Add(Hash, true);
			return true;
		}
	}

	ContainsChildPathCache.Add(Hash, false);
	return false;
}

bool FControlRigOverrideContainer::ContainsAnyPathForSubject(const FName& InSubjectKey) const
{
	return SubjectIndexLookup.Contains(InSubjectKey);
}

bool FControlRigOverrideContainer::ContainsPathForAnySubject(const FString& InPath) const
{
	for(const FControlRigOverrideValue& Override : Values)
	{
		if(Override.GetPath() == InPath)
		{
			return true;
		}
	}
	return false;
}

bool FControlRigOverrideContainer::Contains(const FControlRigOverrideValue& InOverrideValue) const
{
	return Contains(InOverrideValue.GetPath(), InOverrideValue.GetSubjectKey());
}

bool FControlRigOverrideContainer::ContainsParentPathOf(const FControlRigOverrideValue& InOverrideValue) const
{
	return ContainsParentPathOf(InOverrideValue.GetPath(), InOverrideValue.GetSubjectKey());
}

bool FControlRigOverrideContainer::ContainsChildPathOf(const FControlRigOverrideValue& InOverrideValue) const
{
	return ContainsChildPathOf(InOverrideValue.GetPath(), InOverrideValue.GetSubjectKey());
}

void FControlRigOverrideContainer::CopyToSubject(void* InSubjectPtr, const UStruct* InSubjectStruct, const FName& InSubjectKey) const
{
	for(const FControlRigOverrideValue& Override : Values)
	{
		if(bUsesKeyForSubject)
		{
			if(Override.GetSubjectKey() != InSubjectKey)
			{
				continue;
			}
		}
		(void)Override.CopyToSubject(InSubjectPtr, InSubjectStruct);
	}
}

void FControlRigOverrideContainer::SetFromSubject(const void* InSubjectPtr, const UStruct* InSubjectStruct, const FName& InSubjectKey)
{
	for(FControlRigOverrideValue& Override : Values)
	{
		if(bUsesKeyForSubject)
		{
			if(Override.GetSubjectKey() != InSubjectKey)
			{
				continue;
			}
		}
		(void)Override.SetFromSubject(InSubjectPtr, InSubjectStruct);
	}
}

bool FControlRigOverrideContainer::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if (!Ar.IsLoading())
	{
		Values.RemoveAll([](const FControlRigOverrideValue& Value) -> bool {
			return !Value.IsValid();
		});
	}
		
	Ar << bUsesKeyForSubject;

	const bool bStoresOnlyPathAndLeafProperty = Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::OverridesStorePathAndLeafPropertyOnly;
	if (!bStoresOnlyPathAndLeafProperty)
	{
		Ar << Values;
	}
	else
	{
		int32 NumValues = Values.Num();
		Ar << NumValues;
		
		if (Ar.IsLoading())
		{
			Values.Reset();
			Values.AddDefaulted(NumValues);
		}
		
		// Resolved on first use, and only by an override recorded against the module's property bag, so a
		// container without one never looks the module up or loads it. A failed resolve is cached too,
		// otherwise a container whose module will not load retries the forced load once per value.
		const UStruct* LegacyBagOwner = nullptr;
		bool bLegacyBagOwnerResolved = false;
		auto ResolveLegacyBagOwner = [&Ar, this, &LegacyBagOwner, &bLegacyBagOwnerResolved]() -> const UStruct*
		{
			if (!bLegacyBagOwnerResolved)
			{
				bLegacyBagOwnerResolved = true;
				LegacyBagOwner = LoadModuleVariablesStruct(Ar, this);
			}
			return LegacyBagOwner;
		};

		// Names the module and rig holding a value that has to be dropped; the value records neither.
		// Called only on that path, and unlike the resolver above never loads anything.
		auto GetOwningModuleName = [&Ar, this]() -> FString
		{
			const FRigModuleReference* Module = FindOwningModuleReference(Ar, this);
			if (Module == nullptr)
			{
				return FString();
			}

			FString Description = FString::Printf(TEXT(" on module '%ls'"), *Module->GetName());
			if (const FModularRigModel* Model = Module->GetModel())
			{
				// The rig the model belongs to. Not set until FModularRigModel::PatchModelsOnLoad has run,
				// which is after this, so an embedded rig is named only once it has a host.
				if (const UObject* ModelHost = Model->GetOuter())
				{
					Description += FString::Printf(TEXT(" of modular rig '%ls'"), *ModelHost->GetPathName());
				}
			}
			// Worth contrasting with the owner struct in the message: an override left behind by a module
			// upgrade names the old asset while the module names the new one. This and the model above
			// are both set by PatchModelsOnLoad, which runs later, so on load they are often unknown.
			const FString ModuleAssetPath = Module->GetModuleAssetPath().ToString();
			Description += ModuleAssetPath.IsEmpty()
				? FString(TEXT(" (module asset not resolved yet)"))
				: FString::Printf(TEXT(" (module asset '%ls')"), *ModuleAssetPath);
			return Description;
		};

		for (int32 Index = 0; Index < NumValues; ++Index)
		{
			Values[Index].Serialize(Ar, ResolveLegacyBagOwner, GetOwningModuleName);
		}
	}
	
	if(Ar.IsLoading())
	{
		Values.RemoveAll([](const FControlRigOverrideValue& Value) -> bool {
			return !Value.IsValid();
		});

		RebuildLookup();
		InvalidateCache();
	}
	return true;
}

void FControlRigOverrideContainer::RebuildLookup()
{
	HashIndexLookup.Reset();
	HashIndexLookup.Reserve(Values.Num());
	SubjectIndexLookup.Reset();

	for(int32 Index = 0; Index < Values.Num(); Index++)
	{
		if(Values[Index].IsValid())
		{
			const FString& Path = Values[Index].GetPath();
			if(!Path.IsEmpty())
			{
				const uint32 Hash = GetLookupHash(Path, Values[Index].GetSubjectKey());
				HashIndexLookup.Add(Hash, Index);
				SubjectIndexLookup.FindOrAdd(Values[Index].GetSubjectKey()).Add(Index);
			}
		}
	}
}

void FControlRigOverrideContainer::InvalidateCache() const
{
	ContainsParentPathCache.Reset();
	ContainsChildPathCache.Reset();
}

#if WITH_EDITOR
void UControlRigOverrideAsset::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	UObject::PostTransacted(TransactionEvent);

	if(TransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo)
	{
		for (TObjectIterator<UControlRig> It(RF_ClassDefaultObject, EInternalObjectFlags::Garbage); It; ++It)
		{
			UControlRig* ControlRig = *It;
			if(IsValid(ControlRig))
			{
				if(ControlRig->IsLinkedToOverrideAsset(this))
				{
					ControlRig->RequestConstruction();
				}
			}
		}

	}
}
#endif

UControlRigOverrideAsset* UControlRigOverrideAsset::CreateOverrideAsset(const FString& InLongName)
{
	UControlRigOverrideAsset* Asset = nullptr;
#if WITH_EDITOR
	const FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	FString UniquePackageName;
	FString UniqueAssetName;
	AssetToolsModule.Get().CreateUniqueAssetName(InLongName, TEXT(""), UniquePackageName, UniqueAssetName);
	if (UniquePackageName.EndsWith(UniqueAssetName))
	{
		UniquePackageName = UniquePackageName.LeftChop(UniqueAssetName.Len() + 1);
	}
	Asset = Cast<UControlRigOverrideAsset>(AssetToolsModule.Get().CreateAsset(*UniqueAssetName, *UniquePackageName, UControlRigOverrideAsset::StaticClass(), nullptr));
	check(Asset);
#endif
	return Asset;
}

UControlRigOverrideAsset* UControlRigOverrideAsset::CreateOverrideAssetInDeveloperFolder(const UControlRig* InSubject)
{
	UControlRigOverrideAsset* Asset = nullptr;
#if WITH_EDITOR
	FString DeveloperPathWithoutSlash = FPackageName::FilenameToLongPackageName(FPaths::GameUserDeveloperDir()).LeftChop(1);
	FString ShortName = InSubject ? InSubject->GetAssetReference().Get()->GetOutermost()->GetName() : TEXT("Default");
	ShortName = FPaths::GetBaseFilename(ShortName) + TEXT("_Override");
	const FString LongName = FPaths::Combine(DeveloperPathWithoutSlash, TEXT("Overrides"), ShortName);
	Asset = CreateOverrideAsset(LongName);
#endif
	return Asset;
}

void UControlRigOverrideAsset::BroadcastChanged()
{
	OverrideChangedDelegate.Broadcast(this);
}

void FControlRigOverrideContainer::AddStructReferencedObjects(FReferenceCollector& Collector)
{
	for(const FControlRigOverrideValue& Override : Values)
	{
		if(const FProperty* RootProperty = Override.GetRootProperty())
		{
			if(UClass* Class = RootProperty->GetOwnerClass())
			{
				TWeakObjectPtr<UClass> WeakClass(Class);
				Collector.AddReferencedObject(WeakClass);
			}
			else if(UStruct* Struct = RootProperty->GetOwnerStruct())
			{
				TWeakObjectPtr<UStruct> WeakStruct(Struct);
				Collector.AddReferencedObject(WeakStruct);
			}

			Override.AddStructReferencedObjects(Collector);
		}
	}
}

void FControlRigOverrideContainer::GetPreloadDependencies(TArray<UObject*>& OutDeps)
{
	for(FControlRigOverrideValue& Override : Values)
	{
		Override.GetPreloadDependencies(OutDeps);
	}
}

bool FControlRigOverrideContainer::Identical(const FControlRigOverrideContainer* Other, uint32 PortFlags) const
{
	if(Other == nullptr)
	{
		return false;
	}
	if(Num() != Other->Num())
	{
		return false;
	}
	for(int32 Index = 0; Index < Num(); Index++)
	{
		const FControlRigOverrideValue& Value = operator[](Index);
		const FControlRigOverrideValue& OtherValue = Other->operator[](Index);
		if(!Value.Identical(OtherValue))
		{
			return false;
		}
	}
	return true;
}

FString FControlRigOverrideContainer::GetParentPath(const FString& InChildPath)
{
	int32 LastSeparatorIndex = InChildPath.Find(FControlRigOverrideValue::PathSeparator, ESearchCase::CaseSensitive, ESearchDir::FromEnd);

	int32 LastArrayIndex = INDEX_NONE;
	if(InChildPath.FindLastChar(FControlRigOverrideValue::ArraySeparator, LastArrayIndex))
	{
		LastSeparatorIndex = FMath::Max(LastSeparatorIndex, LastArrayIndex);
	}

	if(LastSeparatorIndex != INDEX_NONE)
	{
		return InChildPath.Left(LastSeparatorIndex);
	}

	return FString();
}

bool FControlRigOverrideContainer::IsChildPathOf(const FString& InChildPath, const FString& InParentPath)
{
	if(!InChildPath.IsEmpty())
	{
		// this is true for both cases of child paths - one being separated by -> and the other being separated by [
		if(InChildPath.Len() > InParentPath.Len() + FControlRigOverrideValue::PathSeparatorLength)
		{
			const FStringView ChildPathView(InChildPath);
			if(ChildPathView.StartsWith(InParentPath))
			{
				if(ChildPathView[InParentPath.Len()] == FControlRigOverrideValue::ArraySeparator)
				{
					return true;
				}
				if(ChildPathView.Mid(InParentPath.Len(), FControlRigOverrideValue::PathSeparatorLength) == FControlRigOverrideValue::PathSeparator)
				{
					return true;
				}
			}
		}
	}
	return false;
}

#if WITH_EDITOR
TSharedPtr<FPropertyPath> FControlRigOverrideValue::ToPropertyPath() const
{
	if(Properties.IsEmpty())
	{
		return nullptr;
	}
	
	TSharedPtr<FPropertyPath> PropertyPath = FPropertyPath::CreateEmpty();

	// Start after the last hop into a property bag: details panels address a rig's variables directly,
	// so the step an override takes to reach them from the asset has no counterpart there.
	int32 FirstIndex = 0;
	for(int32 Index = 0; Index + 1 < Properties.Num(); Index++)
	{
		if(IsInstancedPropertyBagProperty(Properties[Index].Property.Get()))
		{
			FirstIndex = Index + 1;
		}
	}

	for(int32 Index = FirstIndex; Index < Properties.Num(); Index++)
	{
		PropertyPath->AddProperty({Properties[Index].Property, Properties[Index].ArrayIndex});
	}

	return PropertyPath;
}
#endif

uint32 GetTypeHash(const FControlRigOverrideContainer& InContainer)
{
	uint32 Hash = GetTypeHash(InContainer.bUsesKeyForSubject);
	for(const FControlRigOverrideValue& Override : InContainer.Values)
	{
		Hash = HashCombine(Hash, GetTypeHash(Override));
	}
	return Hash;
}
