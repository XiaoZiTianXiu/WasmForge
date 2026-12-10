// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetLibraryImpl.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Components/ActorComponent.h"
#include "Components/ChildActorComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GameFramework/Actor.h"
#include "JsonObjectConverter.h"
#include "JsonObjectStructInterface.h"
#include "Misc/AssertionMacros.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/OverridableManager.h"
#include "UObject/OverrideEventHelper.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/PropertyOptional.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

#include "Kismet/KismetSystemLibrary.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/ToolsetPropertyListing.h"

namespace UE::ToolsetRegistry::Internal
{

// Forward declarations — ImportPropertyWithNotify and ImportStructFieldsWithNotify are mutually recursive.
bool ImportPropertyWithNotify(
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	void* PropertyMemory,
	FPropertyImportContext Ctx);

bool ImportStructFieldsWithNotify(
	const TSharedPtr<FJsonObject>& NewJsonObj,
	const UStruct* Struct,
	void* StructMemory,
	FPropertyImportContext Ctx);

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

TUniquePtr<FPropertyAccessChangeNotify> BuildNotify(
	const FPropertyImportContext& Context,
	EPropertyChangeType::Type ChangeType,
	const TMap<FString, int32>& ElementIndices)
{
	check(!Context.Chain.IsEmpty() && Context.Object);
#if WITH_EDITOR
	TUniquePtr<FPropertyAccessChangeNotify> Notify = MakeUnique<FPropertyAccessChangeNotify>();
	Notify->ChangeType = ChangeType;
	Notify->ChangedObject = Context.Object;
	Notify->NotifyMode = EPropertyAccessChangeNotifyMode::Always;
	Notify->ElementIndicesMap = ElementIndices;

	for (FProperty* P : Context.Chain)
	{
		Notify->ChangedPropertyChain.AddTail(P);
	}

	// Head = outermost UObject member; tail = innermost active property.
	Notify->ChangedPropertyChain.SetActiveMemberPropertyNode(Context.Chain[0]);
	Notify->ChangedPropertyChain.SetActivePropertyNode(Context.Chain.Last());
	return Notify;
#else
	return nullptr;
#endif
}

enum class EScratchCopy
{
	// The whole value, every element of a static C-array included.
	CompleteValue,
	// The one element of a static C-array at the source address.
	SingleElement
};

// A copy of a property value that JSON is converted into before the live value sees it.
class FScratchPropertyValue
{
public:
	FScratchPropertyValue(const FProperty* InProperty, const void* Source, EScratchCopy InCopy)
		: Property(InProperty)
		, bIsSingleElement(InCopy == EScratchCopy::SingleElement)
		, Value(InProperty->AllocateAndInitializeValue())
	{
		Copy(Value, Source);
	}

	~FScratchPropertyValue()
	{
		Property->DestroyAndFreeValue(Value);
	}

	UE_NONCOPYABLE(FScratchPropertyValue);

	void* Get() const
	{
		return Value;
	}

	bool IsIdenticalTo(const void* Other) const
	{
		return bIsSingleElement
			? PropertyAccessUtil::IsSinglePropertyIdentical(Property, Value, Property, Other)
			: PropertyAccessUtil::IsCompletePropertyIdentical(Property, Value, Property, Other);
	}

	void CopyTo(void* Dest) const
	{
		Copy(Dest, Value);
	}

	// Discards what was converted into the copy, so the next conversion starts from Source again.
	void ResetFrom(const void* Source)
	{
		Copy(Value, Source);
	}

private:
	void Copy(void* Dest, const void* Source) const
	{
		if (bIsSingleElement)
		{
			Property->CopySingleValue(Dest, Source);
		}
		else
		{
			Property->CopyCompleteValue(Dest, Source);
		}
	}

	const FProperty* Property;
	bool bIsSingleElement;
	void* Value;
};

// The change notification of the object holding a sub-object whose fields are being edited, sent only when a field changes:
// the pre-change on the first such field, outermost owner first, and the post-change when the scope ends.
class FDeferredOwnerNotifyScope
{
public:
	FDeferredOwnerNotifyScope(TUniquePtr<FPropertyAccessChangeNotify> InNotify, FDeferredOwnerNotifyScope* InOuter)
		: Notify(MoveTemp(InNotify))
		, Outer(InOuter)
	{
	}

	~FDeferredOwnerNotifyScope()
	{
		if (bPreSent)
		{
			PropertyAccessUtil::EmitPostChangeNotify(Notify.Get(), false);
		}
	}

	UE_NONCOPYABLE(FDeferredOwnerNotifyScope);

	void EmitPre()
	{
		if (bPreSent)
		{
			return;
		}
		if (Outer)
		{
			Outer->EmitPre();
		}
		PropertyAccessUtil::EmitPreChangeNotify(Notify.Get(), false);
		bPreSent = true;
	}

private:
	TUniquePtr<FPropertyAccessChangeNotify> Notify;
	FDeferredOwnerNotifyScope* Outer;
	bool bPreSent = false;
};

// Sends Notify's pre-change, after those of the owners of the sub-object being edited, if any.
void EmitPreChangeNotifyWithOwners(const FPropertyImportContext& Ctx, const FPropertyAccessChangeNotify* Notify)
{
	if (Ctx.OwnerNotify)
	{
		Ctx.OwnerNotify->EmitPre();
	}
	PropertyAccessUtil::EmitPreChangeNotify(Notify, false);
}

// Result of a structural diff between two container snapshots.
// Pure means the change can be applied as a clean sequence of adds (Delta > 0) or
// removes (Delta < 0) — no element mutations alongside the size change. Mixed
// means the change cannot be classified that way and must be rejected.
struct FContainerDiff
{
	enum class EKind { Pure, Mixed };
	EKind Kind = EKind::Mixed;
	// Populated for array diffs: positions in NewArray (when growing) or OldArray (when shrinking).
	TArray<int32> Indices;
	// Populated for map diffs: keys added (when growing) or removed (when shrinking).
	TArray<FString> Keys;
};

// Diffs OldArray vs NewArray. Sign of Delta selects direction:
//   Delta > 0: returns inserted positions in NewArray. Pure iff OldArray is a subsequence of NewArray.
//   Delta < 0: returns removed positions in OldArray. Pure iff NewArray is a subsequence of OldArray.
//   Delta == 0: returns Pure with empty Indices iff every element matches; Mixed otherwise.
FContainerDiff DiffArray(
	const TArray<TSharedPtr<FJsonValue>>& OldArray,
	const TArray<TSharedPtr<FJsonValue>>& NewArray)
{
	FContainerDiff Result;
	const int32 Delta = NewArray.Num() - OldArray.Num();

	if (Delta >= 0)
	{
		// Greedy subsequence match: walk both arrays, advancing OldIdx on equal pairs.
		TArray<int32> Inserted;
		int32 OldIdx = 0;
		for (int32 NewIdx = 0; NewIdx < NewArray.Num(); ++NewIdx)
		{
			if (OldIdx < OldArray.Num() &&
				NewArray[NewIdx].IsValid() && OldArray[OldIdx].IsValid() &&
				FJsonValue::CompareEqual(*NewArray[NewIdx], *OldArray[OldIdx]))
			{
				++OldIdx;
			}
			else
			{
				Inserted.Add(NewIdx);
			}
		}
		if (OldIdx == OldArray.Num() && Inserted.Num() == Delta)
		{
			Result.Kind = FContainerDiff::EKind::Pure;
			Result.Indices = MoveTemp(Inserted);
		}
		return Result;
	}

	// Delta < 0: pure-remove check (NewArray must be a subsequence of OldArray).
	TArray<int32> Removed;
	int32 NewIdx = 0;
	for (int32 OldIdx = 0; OldIdx < OldArray.Num(); ++OldIdx)
	{
		if (NewIdx < NewArray.Num() &&
			OldArray[OldIdx].IsValid() && NewArray[NewIdx].IsValid() &&
			FJsonValue::CompareEqual(*OldArray[OldIdx], *NewArray[NewIdx]))
		{
			++NewIdx;
		}
		else
		{
			Removed.Add(OldIdx);
		}
	}
	if (NewIdx == NewArray.Num() && Removed.Num() == -Delta)
	{
		Result.Kind = FContainerDiff::EKind::Pure;
		Result.Indices = MoveTemp(Removed);
	}
	return Result;
}

// Diffs OldObj vs NewObj. Sign of Delta selects direction:
//   Delta > 0: returns added keys. Pure iff no keys were removed.
//   Delta < 0: returns removed keys. Pure iff no keys were added.
//   Delta == 0: returns Pure with empty Keys iff the key sets match; Mixed otherwise.
FContainerDiff DiffMap(const FJsonObject& OldObj, const FJsonObject& NewObj)
{
	FContainerDiff Result;

	TArray<FString> Added;
	for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : NewObj.Values)
	{
		if (!OldObj.HasField(Pair.Key.ToView()))
		{
			Added.Add(FString(Pair.Key.ToView()));
		}
	}
	TArray<FString> Removed;
	for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : OldObj.Values)
	{
		if (!NewObj.HasField(Pair.Key.ToView()))
		{
			Removed.Add(FString(Pair.Key.ToView()));
		}
	}

	const int32 Delta = NewObj.Values.Num() - OldObj.Values.Num();
	if (Delta > 0 && Removed.IsEmpty())
	{
		Result.Kind = FContainerDiff::EKind::Pure;
		Result.Keys = MoveTemp(Added);
	}
	else if (Delta < 0 && Added.IsEmpty())
	{
		Result.Kind = FContainerDiff::EKind::Pure;
		Result.Keys = MoveTemp(Removed);
	}
	else if (Delta == 0 && Added.IsEmpty() && Removed.IsEmpty())
	{
		Result.Kind = FContainerDiff::EKind::Pure;
	}
	return Result;
}

// The key a map entry has in the map's JSON form, as PropertyToJsonData writes it. It can differ from the key's
// export text - an FGuid key is written with hyphens, an enum or name key in camelCase - so entries are matched
// to JSON keys by this rather than by export text.
FString MapKeyToJsonKey(const FMapProperty* MapProp, const void* KeyPtr)
{
	FString KeyString;
	const TSharedPtr<FJsonValue> KeyJson = ToolsetJson::PropertyToJsonData(MapProp->KeyProp, KeyPtr);
	if (!KeyJson.IsValid() || !KeyJson->TryGetString(KeyString))
	{
		MapProp->KeyProp->ExportTextItem_Direct(KeyString, KeyPtr, nullptr, nullptr, PPF_None);
	}
	if (MapProp->KeyProp->IsA<FEnumProperty>() || MapProp->KeyProp->IsA<FNameProperty>())
	{
		FJsonObjectConverter::StandardizeCaseInPlace(KeyString);
	}
	return KeyString;
}

// Returns the logical index of the map entry whose JSON key (see MapKeyToJsonKey) matches KeyString,
// or INDEX_NONE if not found.
int32 FindMapLogicalIndexByKeyString(
	const FMapProperty* MapProp, void* MapMemory, const FString& KeyString)
{
	FScriptMapHelper Helper(MapProp, MapMemory);
	for (FScriptMapHelper::FIterator It(Helper); It; ++It)
	{
		if (MapKeyToJsonKey(MapProp, Helper.GetKeyPtr(It)) == KeyString)
		{
			return It.GetLogicalIndex();
		}
	}
	return INDEX_NONE;
}

// Returns false for struct types that use a custom JSON format not mapping field-name → FProperty.
bool ShouldRecurseIntoStruct(const FStructProperty* StructProp)
{
	const UScriptStruct* Struct = StructProp->Struct;
	// IJsonObjectStructConverter implementors manage their own JSON format.
	if (FJsonObjectStructInterfaceRegistry::HasStructConverterRegistered(Struct))
	{
		return false;
	}
	// FInstancedStruct and FInstancedPropertyBag use type-discriminator JSON formats.
	const FName StructName = Struct->GetFName();
	if (StructName == FName(TEXT("InstancedStruct")) || StructName == FName(TEXT("InstancedPropertyBag")))
	{
		return false;
	}
	// Also skip if ToolsetJson has a registered converter for this property —
	// it owns the import format and field-by-field recursion would bypass it.
	if (ToolsetJson::HasCustomImporter(StructProp))
	{
		return false;
	}
	return true;
}

// Returns true if any JSON key in JsonObj names a property on Struct, by FName or wire key.
bool JsonHasMatchingStructField(
	const TSharedPtr<FJsonObject>& JsonObj,
	const UScriptStruct* Struct)
{
	for (const TPair<FSharedString, TSharedPtr<FJsonValue>>& Pair : JsonObj->Values)
	{
		if (PropertyListing::FindPropertyByName(Struct, Pair.Key.ToView()))
		{
			return true;
		}
	}
	return false;
}

// Returns a pointer to the LogicalIndex-th valid element in an Array or Set container.
void* GetContainerElementPtr(FProperty* ContainerProp, void* ContainerMemory, int32 LogicalIndex)
{
	if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(ContainerProp))
	{
		return FScriptArrayHelper(ArrayProp, ContainerMemory).GetRawPtr(LogicalIndex);
	}
	if (const FSetProperty* SetProp = CastField<FSetProperty>(ContainerProp))
	{
		return FScriptSetHelper(SetProp, ContainerMemory).FindNthElementPtr(LogicalIndex);
	}
	checkNoEntry(); // GetContainerElementPtr only supports Array and Set containers.
	return nullptr;
}

// Maps converter-collected diagnostics (relative paths) into the import context's error
// channels, prepending Ctx.PropertyPath to produce absolute dotted paths consistent with
// the hand-recursed paths. UnmatchedKey -> OutUnmatchedKeys, TypeMismatch -> OutConversionFailures,
// OutOfBounds -> a script error and OutConversionFailures.
void MapDiagnosticsIntoChannels(
	const FPropertyImportContext& Ctx,
	const TArray<FJsonImportDiagnostic>& Diagnostics)
{
	for (const FJsonImportDiagnostic& Diagnostic : Diagnostics)
	{
		// An element's path starts with its index, which follows the property it indexes without a dot.
		const FString AbsPath = Diagnostic.Path.IsEmpty()
			? Ctx.PropertyPath
			: Ctx.PropertyPath + (Diagnostic.Path.StartsWith(TEXT("[")) ? TEXT("") : TEXT(".")) + Diagnostic.Path;
		if (Diagnostic.Kind == EJsonImportDiagnosticKind::UnmatchedKey)
		{
			if (Ctx.OutUnmatchedKeys)
			{
				Ctx.OutUnmatchedKeys->Add(FUnmatchedKey{ AbsPath, Diagnostic.Struct });
			}
		}
		else if (Diagnostic.Kind == EJsonImportDiagnosticKind::OutOfBounds)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetObjectProperties: '%s' %s."), *AbsPath, *Diagnostic.Message));
			if (Ctx.OutConversionFailures)
			{
				Ctx.OutConversionFailures->Add(FConversionFailure{ AbsPath, Diagnostic.Property });
			}
		}
		else // TypeMismatch
		{
			if (Ctx.OutConversionFailures)
			{
				Ctx.OutConversionFailures->Add(FConversionFailure{ AbsPath, Diagnostic.Property });
			}
		}
	}
}

enum class EJsonConversion
{
	Failed,
	Unchanged,
	Changed
};

// True when a JSON object has any field besides the "refPath" selector.
bool JsonObjectHasFields(const TSharedPtr<FJsonValue>& Json)
{
	const TSharedPtr<FJsonObject>* Object = nullptr;
	return Json.IsValid() && Json->TryGetObject(Object) && (*Object)->Values.Num() > ((*Object)->HasField(TEXT("refPath")) ? 1 : 0);
}

// Candidate when it is a live object inside Owner other than a class, else null.
UObject* AsSubObjectOf(UObject* Candidate, const UObject* Owner)
{
	return Owner && IsValid(Candidate) && !Candidate->IsA<UClass>() && Candidate->IsIn(Owner) ? Candidate : nullptr;
}

// True when Json, at any depth, gives fields to a "refPath" naming an existing sub-object of Owner.
bool JsonEditsExistingSubObject(const TSharedPtr<FJsonValue>& Json, const UObject* Owner, FString& OutRefPath)
{
	if (!Json.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (Json->TryGetObject(Object))
	{
		FString RefPath;
		if (JsonObjectHasFields(Json) && (*Object)->TryGetStringField(TEXT("refPath"), RefPath) &&
			AsSubObjectOf(FSoftObjectPath(RefPath).ResolveObject(), Owner))
		{
			OutRefPath = RefPath;
			return true;
		}
		for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
		{
			if (JsonEditsExistingSubObject(Pair.Value, Owner, OutRefPath))
			{
				return true;
			}
		}
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
	if (Json->TryGetArray(Array))
	{
		for (const TSharedPtr<FJsonValue>& Element : *Array)
		{
			if (JsonEditsExistingSubObject(Element, Owner, OutRefPath))
			{
				return true;
			}
		}
	}
	return false;
}

// True when the struct type, or for an FInstancedStruct the struct it currently holds, has instanced sub-object fields at any depth.
bool StructTypeHoldsInstancedSubObjects(const FStructProperty* StructProp, const void* StructMemory)
{
	if (StructProp->ContainsInstancedObjectProperty())
	{
		return true;
	}
	if (StructProp->Struct == FInstancedStruct::StaticStruct())
	{
		const UScriptStruct* HeldStruct = static_cast<const FInstancedStruct*>(StructMemory)->GetScriptStruct();
		return HeldStruct && (HeldStruct->StructFlags & STRUCT_HasInstancedReference);
	}
	return false;
}

// Refuses, with a script error: the JSON shapes that make the reference converter write into an existing sub-object.
bool RefusesInPlaceSubObjectWrite(const FPropertyImportContext& Ctx, const TSharedPtr<FJsonValue>& NewJson, const FProperty* Property, const void* PropertyMemory)
{
	FString RefPath;
	if (JsonEditsExistingSubObject(NewJson, Ctx.Object, RefPath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties: '%s' names %s, which already exists and which this write cannot edit in place. Give only its \"refPath\" to reference it, or set its fields through the property that holds it."),
			*Ctx.PropertyPath, *RefPath));
		return true;
	}

	// The converter fills a slot by writing into the live object it already holds when the class matches.
	const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
	if (Property->ArrayDim > 1 && Property->ContainsInstancedObjectProperty() && NewJson->TryGetArray(Elements) &&
		Algo::AnyOf(*Elements, &JsonObjectHasFields))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties: '%s' holds instanced sub-objects, which this write cannot edit in place as one value. Give only a \"refPath\" per element, or set an element's fields through '%s[index]'."),
			*Ctx.PropertyPath, *Ctx.PropertyPath));
		return true;
	}

	const FStructProperty* StructProp = CastField<FStructProperty>(Property);
	if (StructProp && !ShouldRecurseIntoStruct(StructProp) && JsonObjectHasFields(NewJson) &&
		StructTypeHoldsInstancedSubObjects(StructProp, PropertyMemory))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties: '%s' is written as one value and holds instanced sub-objects, which this write cannot edit in place. Editing them through this value is not supported."),
			*Ctx.PropertyPath));
		return true;
	}
	return false;
}

FString JsonKindName(const FJsonValue& Value)
{
	switch (Value.Type)
	{
	case EJson::Null:
		return TEXT("null");
	case EJson::String:
		return TEXT("a string");
	case EJson::Number:
		return FString::Printf(TEXT("the number %s"), *FString::SanitizeFloat(Value.AsNumber()));
	case EJson::Boolean:
		return TEXT("a boolean");
	case EJson::Array:
		return TEXT("an array");
	case EJson::Object:
		return TEXT("an object");
	default:
		return TEXT("nothing");
	}
}

// The engine importer coerces these silently instead of refusing them.
bool LeafShapeFits(const FProperty& Property, const FJsonValue& Value, FString& OutExpected)
{
	FString StringValue;
	const bool bIsString = Value.Type == EJson::String && Value.TryGetString(StringValue);

	if (Property.IsA<FBoolProperty>())
	{
		const bool bIsBoolString = bIsString && (StringValue.Equals(TEXT("true"), ESearchCase::IgnoreCase) || StringValue.Equals(TEXT("false"), ESearchCase::IgnoreCase));

		OutExpected = TEXT("a boolean");

		return Value.Type == EJson::Boolean || bIsBoolString;
	}

	const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property);
	if (Property.IsA<FEnumProperty>() || (ByteProperty && ByteProperty->Enum))
	{
		return true;
	}

	if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&Property))
	{
		OutExpected = NumericProperty->IsInteger() ? TEXT("an integer") : TEXT("a number");

		if (Value.Type != EJson::Number && !(bIsString && StringValue.IsNumeric()))
		{
			return false;
		}

		if (!NumericProperty->IsInteger())
		{
			return true;
		}

		OutExpected = FString::Printf(TEXT("an integer %s can hold"), *Property.GetCPPType());

		// The importer parses an integer string exactly and refuses one the property cannot hold.
		if (bIsString)
		{
			return true;
		}

		const double Number = Value.AsNumber();

		// The importer writes a number the property cannot hold as a different integer instead of refusing it.
		if (Number != FMath::TruncToDouble(Number) || Number < static_cast<double>(TNumericLimits<int64>::Min()) || Number >= static_cast<double>(TNumericLimits<int64>::Max()))
		{
			return false;
		}

		// The int64 overload of CanHoldValue wraps a negative number into a uint64.
		if (Property.IsA<FUInt64Property>())
		{
			return Number >= 0.0;
		}

		// CanHoldValue(double) casts before comparing, which is undefined out of range.
		return NumericProperty->CanHoldValue(static_cast<int64>(Number));
	}

	if (Property.IsA<FStrProperty>() || Property.IsA<FNameProperty>())
	{
		OutExpected = TEXT("a string");
		return bIsString || Value.Type == EJson::Number;
	}

	return true;
}

bool FindLeafShapeMismatch(const FProperty& Property, const TSharedPtr<FJsonValue>& Value, const FString& Path, FString& OutProblem)
{
	if (!Value.IsValid() || Value->Type == EJson::Null)
	{
		return false;
	}

	const FProperty* Inner = nullptr;
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
	{
		Inner = ArrayProperty->Inner;
	}
	else if (const FSetProperty* SetProperty = CastField<FSetProperty>(&Property))
	{
		Inner = SetProperty->ElementProp;
	}
	else if (Property.ArrayDim > 1 && Value->Type == EJson::Array)
	{
		Inner = &Property;
	}

	if (Inner)
	{
		const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
		if (!Value->TryGetArray(Elements))
		{
			return false;
		}

		for (int32 Index = 0; Index < Elements->Num(); ++Index)
		{
			if (FindLeafShapeMismatch(*Inner, (*Elements)[Index], FString::Printf(TEXT("%s[%d]"), *Path, Index), OutProblem))
			{
				return true;
			}
		}

		return false;
	}

	FString Expected;
	if (LeafShapeFits(Property, *Value, Expected))
	{
		return false;
	}

	OutProblem = FString::Printf(TEXT("'%s' expects %s, got %s"), *Path, *Expected, *JsonKindName(*Value));
	return true;
}

// Converts NewJson into Scratch, a copy of the value at PropertyMemory, so a refused conversion never reaches the live value.
// A hard converter failure (no diagnostic emitted) is recorded under FailurePath.
EJsonConversion ConvertJsonAside(
	const FPropertyImportContext& Ctx,
	const FString& FailurePath,
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	const void* PropertyMemory,
	FScratchPropertyValue& Scratch)
{
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;
	if (RefusesInPlaceSubObjectWrite(Ctx, NewJson, Property, PropertyMemory))
	{
		return EJsonConversion::Failed;
	}

	FString ShapeProblem;
	if (FindLeafShapeMismatch(*Property, NewJson, FailurePath, ShapeProblem))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetObjectProperties: %s."), *ShapeProblem));

		if (Ctx.OutConversionFailures)
		{
			Ctx.OutConversionFailures->Add(FConversionFailure{ FailurePath, Property });
		}

		return EJsonConversion::Failed;
	}

	// The converter outers every sub-object it creates to Ctx.Object, so the ones new since this snapshot are its.
	const bool bMayCreateSubObjects = Property->ContainsInstancedObjectProperty() && Ctx.Object;
	TSet<UObject*> SubObjectsBefore;
	if (bMayCreateSubObjects)
	{
		ForEachObjectWithOuter(Ctx.Object, [&SubObjectsBefore](UObject* SubObject) { SubObjectsBefore.Add(SubObject); }, EGetObjectsFlags::None);
	}

	TArray<FJsonImportDiagnostic> Diagnostics;
	bool bConverted = JsonDataToProperty(NewJson, Property, Scratch.Get(), Ctx.Object, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds);

	// A value that leaves the live one as it is breaks no bound of this request's making, so a live value outside its
	// bounds can be written back, as when a caller reads an object, edits another field and sends the whole of it again.
	if (!bConverted && !Diagnostics.IsEmpty() && Algo::AllOf(Diagnostics, [](const FJsonImportDiagnostic& Diagnostic) { return Diagnostic.Kind == EJsonImportDiagnosticKind::OutOfBounds; }))
	{
		Scratch.ResetFrom(PropertyMemory);
		TArray<FJsonImportDiagnostic> UnboundedDiagnostics;
		if (JsonDataToProperty(NewJson, Property, Scratch.Get(), Ctx.Object, &UnboundedDiagnostics) && UnboundedDiagnostics.IsEmpty() && Scratch.IsIdenticalTo(PropertyMemory))
		{
			Diagnostics.Reset();
			bConverted = true;
		}
	}

	MapDiagnosticsIntoChannels(Ctx, Diagnostics);
	if (!bConverted && Diagnostics.IsEmpty() && Ctx.OutConversionFailures)
	{
		Ctx.OutConversionFailures->Add(FConversionFailure{ FailurePath, Property });
	}

	const EJsonConversion Result = !bConverted || !Diagnostics.IsEmpty() ? EJsonConversion::Failed : Scratch.IsIdenticalTo(PropertyMemory) ? EJsonConversion::Unchanged : EJsonConversion::Changed;
	if (bMayCreateSubObjects && Result != EJsonConversion::Changed)
	{
		ForEachObjectWithOuter(Ctx.Object, [&SubObjectsBefore](UObject* SubObject)
		{
			if (!SubObjectsBefore.Contains(SubObject))
			{
				SubObject->MarkAsGarbage();
			}
		}, EGetObjectsFlags::None);
	}
	return Result;
}

// Records an override on a value a write leaves as it is, when Context asks for it.
void RecordUnchangedValueOverride(const FPropertyImportContext& Context, EPropertyChangeType::Type ChangeType, const TMap<FString, int32>& Indices)
{
	if (!EnumHasAnyFlags(Context.Flags, ESetObjectPropertiesFlags::OverrideUnchangedValues) || !Context.Object ||
		!FOverridableManager::Get().IsEnabled(Context.Object))
	{
		return;
	}
	// Sent as the change event the editor's Override action sends, so the engine shapes the property path from the chain.
	const TUniquePtr<FPropertyAccessChangeNotify> Notify = BuildNotify(Context, ChangeType, Indices);

	TArray<TMap<FPropertyChangeEventContainerKey, int32>> ArrayIndicesPerObject;
	TMap<FPropertyChangeEventContainerKey, int32>& ArrayIndices = ArrayIndicesPerObject.AddDefaulted_GetRef();
	for (const FProperty* Property : Context.Chain)
	{
		if (const int32* Index = Indices.Find(Property->GetName()))
		{
			ArrayIndices.Add(FPropertyChangeEventContainerKey(Property), *Index);
		}
	}

	FPropertyChangedEvent Event(Context.Chain.Last(), ChangeType, { Context.Object });
	Event.SetArrayIndexPerObject(ArrayIndicesPerObject);
	Event.ObjectIteratorIndex = 0;
	// A value already recorded whole has nothing to record, as the editor's disabled Override action says of it.
	if (FOverridableManager::Get().GetOverriddenPropertyOperation(Context.Object, Event, Notify->ChangedPropertyChain) ==
		EOverriddenPropertyOperation::Replace)
	{
		return;
	}
	Context.Object->Modify();
	UE::SendOverridePropertyEvent(Context.Object, Event, Notify->ChangedPropertyChain);
}

// Emits Pre, copies Scratch into the live value and emits Post, the owners of an edited sub-object notified first.
void ApplyScratchWithNotify(
	const FPropertyImportContext& Ctx,
	EPropertyChangeType::Type ChangeType,
	const TMap<FString, int32>& Indices,
	const FScratchPropertyValue& Scratch,
	void* PropertyMemory)
{
	const TUniquePtr<FPropertyAccessChangeNotify> Notify = BuildNotify(Ctx, ChangeType, Indices);
	EmitPreChangeNotifyWithOwners(Ctx, Notify.Get());
	Scratch.CopyTo(PropertyMemory);
	PropertyAccessUtil::EmitPostChangeNotify(Notify.Get(), false);
}

// Reads the live container back as JSON into OutWorking.
// False, with a conversion failure recorded, when it has no JSON form of that shape.
template <typename TContainerJson>
bool ReadBackContainerJson(
	const FPropertyImportContext& Ctx,
	FProperty* Property,
	const void* PropertyMemory,
	bool (FJsonValue::*TryGetContainer)(const TContainerJson*&) const,
	TContainerJson& OutWorking)
{
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;
	const TSharedPtr<FJsonValue> CurrentJson = PropertyToJsonData(Property, PropertyMemory);
	const TContainerJson* Current = nullptr;
	if (CurrentJson.IsValid())
	{
		((*CurrentJson).*TryGetContainer)(Current);
	}
	if (!Current)
	{
		ensureMsgf(false, TEXT("SetObjectProperties: the live value of '%s' did not export as its JSON container type."), *Ctx.PropertyPath);
		if (Ctx.OutConversionFailures)
		{
			Ctx.OutConversionFailures->Add(FConversionFailure{ Ctx.PropertyPath, Property });
		}
		return false;
	}
	OutWorking = *Current;
	return true;
}

// The live sub-object an instanced property's JSON edits, when the reference converter would write into one rather than create or clear.
// Null for a sub-object outside Owner, which the converter refuses or replaces but never writes into.
UObject* FindInstancedSubObjectToEdit(
	const TSharedPtr<FJsonValue>& NewJson,
	const FProperty* Property,
	const void* PropertyMemory,
	const UObject* Owner)
{
	const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property);
	if (!ObjectProperty || !ObjectProperty->HasAnyPropertyFlags(CPF_PersistentInstance) || !Owner ||
		!NewJson.IsValid() || NewJson->Type != EJson::Object)
	{
		return nullptr;
	}

	UObject* Existing = ObjectProperty->GetObjectPropertyValue(PropertyMemory);
	const TSharedPtr<FJsonObject>& JsonObj = NewJson->AsObject();
	if (!JsonObj->HasField(TEXT("refPath")))
	{
		return Existing && Existing->IsIn(Owner) ? Existing : nullptr;
	}

	FString RefPath;
	if (!JsonObj->TryGetStringField(TEXT("refPath"), RefPath))
	{
		return nullptr;
	}
	UObject* Resolved = FSoftObjectPath(RefPath).ResolveObject();
	if (const UClass* RefClass = Cast<UClass>(Resolved))
	{
		return Existing && Existing->GetClass() == RefClass && Existing->IsIn(Owner) ? Existing : nullptr;
	}
	UObject* Target = AsSubObjectOf(Resolved, Owner);
	return Target && Target->IsA(ObjectProperty->PropertyClass) ? Target : nullptr;
}

// Writes NewJson's fields on SubObject as on an object of its own, so each is checked and notified there,
// with the owner notified once around them for the holding property. Points the property at SubObject when NewJson named another one.
bool ImportSubObjectFields(
	const TSharedPtr<FJsonValue>& NewJson,
	const FObjectProperty* ObjectProperty,
	void* PropertyMemory,
	UObject* SubObject,
	const FPropertyImportContext& Ctx,
	const TMap<FString, int32>& Indices)
{
	const TSharedRef<FJsonObject> Fields = MakeShared<FJsonObject>();
	Fields->Values = NewJson->AsObject()->Values;
	Fields->Values.Remove(TEXT("refPath"));

	FDeferredOwnerNotifyScope OwnerNotify(BuildNotify(Ctx, EPropertyChangeType::ValueSet, Indices), Ctx.OwnerNotify);

	FPropertyImportContext SubObjectCtx = Ctx;
	SubObjectCtx.Object = SubObject;
	SubObjectCtx.Chain.Reset();
	SubObjectCtx.ElementIndices.Reset();
	SubObjectCtx.OwnerNotify = &OwnerNotify;
	const bool bAllOk = ImportStructFieldsWithNotify(Fields, SubObject->GetClass(), SubObject, SubObjectCtx);

	if (ObjectProperty->GetObjectPropertyValue(PropertyMemory) != SubObject)
	{
		OwnerNotify.EmitPre();
		ObjectProperty->SetObjectPropertyValue(PropertyMemory, SubObject);
	}
	else if (Fields->Values.IsEmpty() && NewJson->AsObject()->HasField(TEXT("refPath")))
	{
		// A bare reference to the sub-object the property already holds is an unchanged value of the property itself, where
		// an empty payload names no value at all. Its record pins the sub-object whole, as the editor's Override does on that row.
		RecordUnchangedValueOverride(Ctx, EPropertyChangeType::ValueSet, Indices);
	}
	return bAllOk;
}

// Applies NewJson only when it converts and differs from the live value, so a refused or unchanged value neither lands nor
// notifies, though an unchanged one is still recorded as an override when the context asks for it.
// An existing instanced sub-object that NewJson edits is written field by field as its own object instead.
bool EmitNotifyAndApplyJson(
	const FPropertyImportContext& Ctx,
	EPropertyChangeType::Type ChangeType,
	const TMap<FString, int32>& Indices,
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	void* PropertyMemory)
{
	// A set option is edited through the property it holds, so a sub-object inside one is found like a direct one.
	FProperty* HeldProperty = Property;
	void* HeldMemory = PropertyMemory;
	if (const FOptionalProperty* OptionalProperty = CastField<FOptionalProperty>(Property);
		OptionalProperty && OptionalProperty->IsSet(PropertyMemory))
	{
		HeldProperty = OptionalProperty->GetValueProperty();
		HeldMemory = OptionalProperty->GetValuePointerForReadOrReplace(PropertyMemory);
	}
	if (UObject* SubObject = FindInstancedSubObjectToEdit(NewJson, HeldProperty, HeldMemory, Ctx.Object))
	{
		return ImportSubObjectFields(NewJson, CastFieldChecked<FObjectProperty>(HeldProperty), HeldMemory, SubObject, Ctx, Indices);
	}

	// Any value but a JSON array written to a static C-array covers the one element at PropertyMemory,
	// since a JSON array fills it from its base and a bracketed key naming one element is refused a JSON array before the import starts.
	const bool bWritesOneElement = Property->ArrayDim > 1 && !(NewJson.IsValid() && NewJson->Type == EJson::Array);
	FScratchPropertyValue Scratch(Property, PropertyMemory, bWritesOneElement ? EScratchCopy::SingleElement : EScratchCopy::CompleteValue);
	switch (ConvertJsonAside(Ctx, Ctx.PropertyPath, NewJson, Property, PropertyMemory, Scratch))
	{
	case EJsonConversion::Failed:    return false;
	case EJsonConversion::Unchanged: RecordUnchangedValueOverride(Ctx, ChangeType, Indices); return true;
	case EJsonConversion::Changed:   break;
	}
	ApplyScratchWithNotify(Ctx, ChangeType, Indices, Scratch, PropertyMemory);
	return true;
}

// Emits ValueSet Pre/Post around a JsonDataToProperty call. Used as the default fallback path.
bool EmitValueSet(
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	return EmitNotifyAndApplyJson(
		Ctx, EPropertyChangeType::ValueSet, Ctx.ElementIndices,
		NewJson, Property, PropertyMemory);
}

// Emits the appropriate per-element notification for a single container element at
// LogicalIndex. Skips when Old == New. Recurses into struct fields when the element is a
// struct whose JSON is an object; otherwise emits ValueSet for the element in place.
//
// MapKeyString is the JSON key when ContainerProp is a map (empty otherwise). Used to
// stamp "[KeyString]" into the path for error reporting; ElementIndices still receives the
// logical iteration index so the change-notification framework gets the form it expects.
bool HandleContainerElement(
	const TSharedPtr<FJsonValue>& NewElem,
	const TSharedPtr<FJsonValue>& OldElem,
	FProperty* ContainerProp,
	FProperty* ElemProp,
	void* ElemMem,
	int32 LogicalIndex,
	const FString& MapKeyString,
	const FPropertyImportContext& Ctx)
{
	// An equal element is skipped unless it must be pinned and the container tracks overrides per element, as one holding
	// instanced sub-objects does. A plain container records any changed sibling as an override of the whole container.
	const bool bPinsElements = EnumHasAnyFlags(Ctx.Flags, ESetObjectPropertiesFlags::OverrideUnchangedValues) &&
		ContainerProp->ContainsInstancedObjectProperty();
	if (OldElem.IsValid() && NewElem.IsValid() && FJsonValue::CompareEqual(*OldElem, *NewElem) && !bPinsElements)
	{
		return true;
	}

	if (const FStructProperty* ElemStructProp = CastField<FStructProperty>(ElemProp))
	{
		const TSharedPtr<FJsonObject>* ElemJsonObj = nullptr;
		if (NewElem.IsValid() && NewElem->TryGetObject(ElemJsonObj) && ShouldRecurseIntoStruct(ElemStructProp)
			&& JsonHasMatchingStructField(*ElemJsonObj, ElemStructProp->Struct))
		{
			FPropertyImportContext ElemCtx = Ctx;
			ElemCtx.ElementIndices.Add(ContainerProp->GetName(), LogicalIndex);
			ElemCtx.PropertyPath += MapKeyString.IsEmpty()
				? FString::Printf(TEXT("[%d]"), LogicalIndex)
				: FString::Printf(TEXT("[%s]"), *MapKeyString);
			return ImportStructFieldsWithNotify(*ElemJsonObj, ElemStructProp->Struct, ElemMem, ElemCtx);
		}
		// Struct element with custom importer, JSON naming none of its fields, or non-object JSON:
		// fall through to ValueSet so FJsonObjectConverter handles it.
	}

	// Stamp the element locator into the path so a failed leaf write reports e.g. "Items[2]"
	// rather than just the container's path. Mirrors the struct-recursion branch above.
	FPropertyImportContext ElemCtx = Ctx;
	ElemCtx.PropertyPath += MapKeyString.IsEmpty()
		? FString::Printf(TEXT("[%d]"), LogicalIndex)
		: FString::Printf(TEXT("[%s]"), *MapKeyString);
	TMap<FString, int32> Indices = Ctx.ElementIndices;
	Indices.Add(ContainerProp->GetName(), LogicalIndex);
	return EmitNotifyAndApplyJson(
		ElemCtx, EPropertyChangeType::ValueSet, Indices,
		NewElem, ElemProp, ElemMem);
}

// Handles the delta==0 array/set case: recurses into changed elements to find nested
// container size changes, emitting element-level notifications.
bool HandleArrayElementRecursion(
	const TArray<TSharedPtr<FJsonValue>>& NewArray,
	const TArray<TSharedPtr<FJsonValue>>& OldArray,
	FProperty* ContainerProp,
	void* ContainerMemory,
	const FPropertyImportContext& Ctx)
{
	FProperty* ElemProp = ContainerProp->IsA<FArrayProperty>()
		? CastField<FArrayProperty>(ContainerProp)->Inner
		: CastField<FSetProperty>(ContainerProp)->ElementProp;

	bool bAllOk = true;
	for (int32 i = 0; i < OldArray.Num(); ++i)
	{
		void* ElemMem = GetContainerElementPtr(ContainerProp, ContainerMemory, i);
		if (!HandleContainerElement(NewArray[i], OldArray[i], ContainerProp, ElemProp, ElemMem,
				i, FString(), Ctx))
		{
			bAllOk = false;
		}
	}
	return bAllOk;
}

// Emits an ArrayClear notification and writes the (empty) new state into the property.
// Used for both empty-array and empty-map clears.
bool HandleContainerClear(
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	return EmitNotifyAndApplyJson(
		Ctx, EPropertyChangeType::ArrayClear, Ctx.ElementIndices,
		NewJson, Property, PropertyMemory);
}

// Applies pure-add insertions incrementally, emitting one ArrayAdd per element.
// Working mirrors the live array, read back before each step rather than taken from the caller's JSON, so an element
// added by an earlier step is re-imported as the reference to the sub-object that step created, not created again.
bool HandleArrayAdds(
	const TArray<TSharedPtr<FJsonValue>>& NewArray,
	const TArray<int32>& InsertedIndices,
	FProperty* Property,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	TArray<TSharedPtr<FJsonValue>> Working;
	if (!ReadBackContainerJson(Ctx, Property, PropertyMemory, &FJsonValue::TryGetArray, Working))
	{
		return false;
	}

	const int32 OldNum = Working.Num();
	bool bAllOk = true;
	int32 ProcessedCount = 0;
	for (const int32 Idx : InsertedIndices)
	{
		// An element that was refused, or that a set already held, is missing from Working, so the ones after it land
		// that many positions earlier than NewArray places them.
		const int32 MissingCount = OldNum + ProcessedCount - Working.Num();
		const int32 WorkingIdx = FMath::Min(Idx - MissingCount, Working.Num());
		++ProcessedCount;
		Working.Insert(NewArray[Idx], WorkingIdx);

		// The converter resizes the copy in place and keeps whatever its slots hold, so without an empty slot the inserted
		// element would convert onto the live element it displaces, and a same-class "refPath" would reuse that object.
		FScratchPropertyValue Scratch(Property, PropertyMemory, EScratchCopy::CompleteValue);
		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper(ArrayProp, Scratch.Get()).InsertValues(WorkingIdx, 1);
		}
		// Failures are reported at the caller's index, which earlier refused elements may have shifted away from WorkingIdx.
		const EJsonConversion Conversion = ConvertJsonAside(Ctx, Ctx.PropertyPath + FString::Printf(TEXT("[%d]"), Idx),
			MakeShared<FJsonValueArray>(Working), Property, PropertyMemory, Scratch);
		if (Conversion == EJsonConversion::Failed)
		{
			Working.RemoveAt(WorkingIdx);
			bAllOk = false;
			continue;
		}
		if (Conversion == EJsonConversion::Changed)
		{
			TMap<FString, int32> Indices = Ctx.ElementIndices;
			Indices.Add(Property->GetName(), WorkingIdx);
			ApplyScratchWithNotify(Ctx, EPropertyChangeType::ArrayAdd, Indices, Scratch, PropertyMemory);
		}
		if (!ReadBackContainerJson(Ctx, Property, PropertyMemory, &FJsonValue::TryGetArray, Working))
		{
			return false;
		}
	}
	return bAllOk;
}

// Applies pure-remove deletions incrementally, emitting one ArrayRemove per element.
// Processes highest index first so lower indices are never shifted by earlier removals.
bool HandleArrayRemoves(
	const TArray<TSharedPtr<FJsonValue>>& OldArray,
	const TArray<int32>& RemovedIndices,
	FProperty* Property,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	TArray<TSharedPtr<FJsonValue>> Working = OldArray;
	for (int32 k = RemovedIndices.Num() - 1; k >= 0; --k)
	{
		const int32 Idx = RemovedIndices[k];
		Working.RemoveAt(Idx);
		TMap<FString, int32> Indices = Ctx.ElementIndices;
		Indices.Add(Property->GetName(), Idx);
		if (!EmitNotifyAndApplyJson(
				Ctx, EPropertyChangeType::ArrayRemove, Indices,
				MakeShared<FJsonValueArray>(Working), Property, PropertyMemory))
		{
			return false;
		}
	}
	return true;
}

// Dispatches array/set size changes to clear / adds / removes after a pure-vs-mixed diff.
//
// FSet handling caveat: TSet iteration order is unspecified, so the pure-add / pure-remove
// detection assumes the incoming JSON array is ordered to match the live set's iteration
// order. When the orders disagree, DiffArray returns Mixed and the operation is rejected.
// Callers that need order-independent set updates should pass ESetObjectPropertiesFlags::BypassContainerCheck,
// which skips the diff entirely and emits a single ValueSet for the property, unless the
// set holds instanced sub-objects, which the bypass does not cover.
bool HandleArraySizeChange(
	const TSharedPtr<FJsonValue>& NewJson,
	const TArray<TSharedPtr<FJsonValue>>& NewArray,
	const TArray<TSharedPtr<FJsonValue>>& OldArray,
	FProperty* Property,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	if (NewArray.Num() == 0)
	{
		return HandleContainerClear(NewJson, Property, PropertyMemory, Ctx);
	}

	const FContainerDiff Diff = DiffArray(OldArray, NewArray);
	const bool bGrowing = NewArray.Num() > OldArray.Num();
	if (Diff.Kind != FContainerDiff::EKind::Pure)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties: property '%s' - Array%s: elements changed alongside "
				 "the size change; %s are ambiguous. A size change is applied only as a pure insertion or a pure "
				 "deletion (%d -> %d elements here). To replace the whole array, set it to [] first and then set the full new list."),
			*PropertyListing::ToWireKey(Property),
			bGrowing ? TEXT("Add") : TEXT("Remove"),
			bGrowing ? TEXT("insertion points") : TEXT("removed elements"),
			OldArray.Num(), NewArray.Num()));
		return false;
	}

	return bGrowing
		? HandleArrayAdds(NewArray, Diff.Indices, Property, PropertyMemory, Ctx)
		: HandleArrayRemoves(OldArray, Diff.Indices, Property, PropertyMemory, Ctx);
}

// Recurses into kept map entries (keys present in both Old and New). For each kept key
// whose value changed, emits a per-value notification via HandleContainerElement (struct
// recursion or ValueSet on the value in place). Mirrors HandleArrayElementRecursion.
bool HandleMapElementRecursion(
	const FJsonObject& NewJsonObj,
	const FJsonObject& OldJsonObj,
	FMapProperty* MapProp,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	FProperty* ValueProp = MapProp->ValueProp;
	FScriptMapHelper Helper(MapProp, PropertyMemory);

	bool bAllOk = true;
	for (FScriptMapHelper::FIterator It(Helper); It; ++It)
	{
		const FString ThisKey = MapKeyToJsonKey(MapProp, Helper.GetKeyPtr(It));

		const TSharedPtr<FJsonValue> NewValue = NewJsonObj.TryGetField(ThisKey);
		const TSharedPtr<FJsonValue> OldValue = OldJsonObj.TryGetField(ThisKey);
		if (!NewValue || !OldValue)
		{
			// Key is being added or removed — handled by the structural-change path.
			continue;
		}

		if (!HandleContainerElement(NewValue, OldValue, MapProp, ValueProp,
			Helper.GetValuePtr(It), It.GetLogicalIndex(), ThisKey, Ctx))
		{
			bAllOk = false;
		}
	}
	return bAllOk;
}

// Applies pure-add map insertions: updates kept-key values first (so the live map matches
// NewJsonObj for all kept keys), then applies each new entry one at a time. The per-iteration
// ArrayAdd is the one notification site that cannot use EmitNotifyAndApplyJson because the
// new entry's logical index — and therefore the Post-emission's ElementIndices — is only
// knowable after the import.
bool HandleMapAdds(
	const FJsonObject& NewJsonObj,
	const FJsonObject& OldJsonObj,
	const TArray<FString>& AddedKeys,
	FMapProperty* MapProp,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	bool bAllOk = HandleMapElementRecursion(NewJsonObj, OldJsonObj, MapProp, PropertyMemory, Ctx);

	// Working mirrors the live map, read back before each step rather than taken from the caller's JSON,
	// so a refused kept value is not re-imported and a sub-object entry kept or added earlier keeps its "refPath" instead of a new object.
	TSharedPtr<FJsonObject> Working;
	if (!ReadBackContainerJson(Ctx, MapProp, PropertyMemory, &FJsonValue::TryGetObject, Working))
	{
		return false;
	}

	for (const FString& AddedKey : AddedKeys)
	{
		Working->SetField(AddedKey, NewJsonObj.TryGetField(AddedKey));
		FScratchPropertyValue Scratch(MapProp, PropertyMemory, EScratchCopy::CompleteValue);
		const EJsonConversion Conversion = ConvertJsonAside(Ctx, Ctx.PropertyPath + FString::Printf(TEXT("[%s]"), *AddedKey),
			MakeShared<FJsonValueObject>(Working), MapProp, PropertyMemory, Scratch);
		if (Conversion == EJsonConversion::Failed)
		{
			Working->RemoveField(AddedKey);
			bAllOk = false;
			continue;
		}
		if (Conversion == EJsonConversion::Unchanged)
		{
			continue;
		}

		// Pre: entry doesn't exist yet so no index is known; emit without element index.
		TUniquePtr<FPropertyAccessChangeNotify> PreNotify =
			BuildNotify(Ctx, EPropertyChangeType::ArrayAdd, Ctx.ElementIndices);
		EmitPreChangeNotifyWithOwners(Ctx, PreNotify.Get());
		Scratch.CopyTo(PropertyMemory);
		// Post: find logical index of the new entry in the post-import map.
		const int32 LogicalIdx =
			FindMapLogicalIndexByKeyString(MapProp, PropertyMemory, AddedKey);
		ensureMsgf(LogicalIdx != INDEX_NONE,
			TEXT("SetObjectProperties: added key '%s' not found in map '%s' after import."),
			*AddedKey, *MapProp->GetName());
		TMap<FString, int32> PostIndices = Ctx.ElementIndices;
		if (LogicalIdx != INDEX_NONE)
		{
			PostIndices.Add(MapProp->GetName(), LogicalIdx);
		}
		TUniquePtr<FPropertyAccessChangeNotify> PostNotify =
			BuildNotify(Ctx, EPropertyChangeType::ArrayAdd, PostIndices);
		PropertyAccessUtil::EmitPostChangeNotify(PostNotify.Get(), false);

		if (!ReadBackContainerJson(Ctx, MapProp, PropertyMemory, &FJsonValue::TryGetObject, Working))
		{
			return false;
		}
	}
	return bAllOk;
}

// Applies pure-remove map deletions one at a time, then updates remaining-key values
// via per-element recursion.
bool HandleMapRemoves(
	const FJsonObject& NewJsonObj,
	const FJsonObject& OldJsonObj,
	const TArray<FString>& RemovedKeys,
	FMapProperty* MapProp,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	TSharedPtr<FJsonObject> Working = MakeShared<FJsonObject>();
	Working->Values = OldJsonObj.Values;
	for (const FString& RemovedKey : RemovedKeys)
	{
		// Find logical index BEFORE removal (entry still exists at this point).
		const int32 LogicalIdx =
			FindMapLogicalIndexByKeyString(MapProp, PropertyMemory, RemovedKey);
		TMap<FString, int32> Indices = Ctx.ElementIndices;
		if (LogicalIdx != INDEX_NONE)
		{
			Indices.Add(MapProp->GetName(), LogicalIdx);
		}
		Working->RemoveField(RemovedKey);
		if (!EmitNotifyAndApplyJson(
				Ctx, EPropertyChangeType::ArrayRemove, Indices,
				MakeShared<FJsonValueObject>(Working), MapProp, PropertyMemory))
		{
			return false;
		}
	}

	// After removes, update remaining-entry values via per-element recursion.
	return HandleMapElementRecursion(NewJsonObj, OldJsonObj, MapProp, PropertyMemory, Ctx);
}

// Dispatches map changes to recursion / clear / adds / removes after a pure-vs-mixed diff.
// Kept-key value changes are emitted before adds and after removes; structural changes
// are applied incrementally.
bool HandleMapChange(
	const TSharedPtr<FJsonValue>& NewJson,
	const FJsonObject& NewJsonObj,
	const FJsonObject& OldJsonObj,
	FMapProperty* MapProp,
	void* PropertyMemory,
	const FPropertyImportContext& Ctx)
{
	const int32 Delta = NewJsonObj.Values.Num() - OldJsonObj.Values.Num();
	const FContainerDiff Diff = DiffMap(OldJsonObj, NewJsonObj);

	if (Delta == 0)
	{
		if (Diff.Kind != FContainerDiff::EKind::Pure)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetObjectProperties: property '%s' — keys swapped without size change; "
					 "changes are ambiguous."),
				*PropertyListing::ToWireKey(MapProp)));
			return false;
		}
		return HandleMapElementRecursion(NewJsonObj, OldJsonObj, MapProp, PropertyMemory, Ctx);
	}

	if (Delta > 0)
	{
		if (Diff.Kind != FContainerDiff::EKind::Pure)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetObjectProperties: property '%s' — MapAdd: keys removed alongside "
					 "the size increase; changes are ambiguous."),
				*PropertyListing::ToWireKey(MapProp)));
			return false;
		}
		return HandleMapAdds(NewJsonObj, OldJsonObj, Diff.Keys, MapProp, PropertyMemory, Ctx);
	}

	// Delta < 0.
	if (NewJsonObj.Values.Num() == 0)
	{
		return HandleContainerClear(NewJson, MapProp, PropertyMemory, Ctx);
	}
	if (Diff.Kind != FContainerDiff::EKind::Pure)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties: property '%s' — MapRemove: keys added alongside "
				 "the size decrease; changes are ambiguous."),
			*PropertyListing::ToWireKey(MapProp)));
		return false;
	}
	return HandleMapRemoves(NewJsonObj, OldJsonObj, Diff.Keys, MapProp, PropertyMemory, Ctx);
}

// Builds the dotted path for an unmatched JSON key encountered inside a nested struct.
// Uses Ctx.PropertyPath which has been grown at each Chain.Add() and container descent -
// so the returned path correctly distinguishes map keys from indices and is immune to
// property-name collisions across chain depths (the same field name appearing at
// multiple struct levels is no longer ambiguous).
FString BuildUnmatchedKeyPath(const FPropertyImportContext& Ctx, FStringView LeafKey)
{
	if (Ctx.PropertyPath.IsEmpty())
	{
		return FString(LeafKey);
	}
	return Ctx.PropertyPath + TEXT(".") + FString(LeafKey);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

// Dispatches each field of a JSON object into the struct, adding the field to the chain
// and recursing through ImportPropertyWithNotify for correct container notifications.
bool ImportStructFieldsWithNotify(
	const TSharedPtr<FJsonObject>& NewJsonObj,
	const UStruct* Struct,
	void* StructMemory,
	FPropertyImportContext Ctx) // by value — each frame owns its own copy
{
	bool bAllOk = true;
	for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : NewJsonObj->Values)
	{
		FProperty* FieldProp = PropertyListing::FindPropertyByName(Struct, Pair.Key.ToView());
		if (!FieldProp)
		{
			if (Ctx.OutUnmatchedKeys)
			{
				Ctx.OutUnmatchedKeys->Add(FUnmatchedKey{ BuildUnmatchedKeyPath(Ctx, Pair.Key.ToView()), Struct });
			}
			bAllOk = false;
			continue;
		}

		void* FieldMem = FieldProp->ContainerPtrToValuePtr<void>(StructMemory);
		FPropertyImportContext FieldCtx = Ctx;
		FieldCtx.Chain.Add(FieldProp);
		// Grow the dotted path as we descend a level. Container-element descents
		// in HandleContainerElement extend this further with "[Index]" / "[KeyString]".
		if (!FieldCtx.PropertyPath.IsEmpty())
		{
			FieldCtx.PropertyPath += TEXT(".");
		}
		FieldCtx.PropertyPath += PropertyListing::ToWireKey(FieldProp);

		if (!ImportPropertyWithNotify(Pair.Value, FieldProp, FieldMem, FieldCtx))
		{
			bAllOk = false;
		}
	}
	return bAllOk;
}

// Main dispatch: routes each property through its type-appropriate notification path.
// Struct, Array/Set, and Map containers are handled recursively; everything else emits ValueSet.
// FObjectProperty and special struct types (FInstancedStruct, IJsonObjectStructConverter
// implementors) fall through to ValueSet.
bool ImportPropertyWithNotify(
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	void* PropertyMemory,
	FPropertyImportContext Ctx) // by value — each frame owns its own copy
{
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	if (!NewJson.IsValid())
	{
		return false;
	}

	// A value holding instanced sub-objects is still walked, so an existing sub-object is edited field by field.
	if (EnumHasAnyFlags(Ctx.Flags, ESetObjectPropertiesFlags::BypassContainerCheck) && !Property->ContainsInstancedObjectProperty())
	{
		return EmitValueSet(NewJson, Property, PropertyMemory, Ctx);
	}

	if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
	{
		const TSharedPtr<FJsonObject>* JsonObj = nullptr;
		if (NewJson->TryGetObject(JsonObj) && ShouldRecurseIntoStruct(StructProp)
			&& JsonHasMatchingStructField(*JsonObj, StructProp->Struct))
		{
			return ImportStructFieldsWithNotify(*JsonObj, StructProp->Struct, PropertyMemory, Ctx);
		}
		// Struct with custom importer, or JSON naming none of its fields: falls through to ValueSet below.
	}
	else if (Property->IsA<FArrayProperty>() || Property->IsA<FSetProperty>())
	{
		const TArray<TSharedPtr<FJsonValue>>* NewArray = nullptr;
		if (NewJson->TryGetArray(NewArray))
		{
			TSharedPtr<FJsonValue> OldJsonValue = PropertyToJsonData(Property, PropertyMemory);
			const TArray<TSharedPtr<FJsonValue>>* OldArray = nullptr;
			if (OldJsonValue.IsValid() && OldJsonValue->TryGetArray(OldArray))
			{
				// An unchanged container is pinned whole: an override on a plain container covers every element, and the
				// element recursion skips an equal element of one. Unspecified, as the editor's Override action sends,
				// makes the manager override the sub-objects of an instanced container with it, where ValueSet records
				// the container node alone.
				if (FJsonValue::CompareEqual(*OldJsonValue, *NewJson))
				{
					RecordUnchangedValueOverride(Ctx, EPropertyChangeType::Unspecified, Ctx.ElementIndices);
					return true;
				}
				const int32 Delta = NewArray->Num() - OldArray->Num();
				if (Delta == 0)
				{
					return HandleArrayElementRecursion(*NewArray, *OldArray, Property, PropertyMemory, Ctx);
				}
				return HandleArraySizeChange(NewJson, *NewArray, *OldArray, Property, PropertyMemory, Ctx);
			}
			// Old array failed to serialize — fall through to ValueSet.
		}
		// JSON is not an array — fall through to ValueSet.
	}
	else if (FMapProperty* MapProp = CastField<FMapProperty>(Property))
	{
		const TSharedPtr<FJsonObject>* NewJsonObj = nullptr;
		if (NewJson->TryGetObject(NewJsonObj))
		{
			TSharedPtr<FJsonValue> OldJsonValue = PropertyToJsonData(Property, PropertyMemory);
			const TSharedPtr<FJsonObject>* OldJsonObj = nullptr;
			if (OldJsonValue.IsValid() && OldJsonValue->TryGetObject(OldJsonObj))
			{
				if (FJsonValue::CompareEqual(*OldJsonValue, *NewJson))
				{
					RecordUnchangedValueOverride(Ctx, EPropertyChangeType::Unspecified, Ctx.ElementIndices);
					return true;
				}
				return HandleMapChange(NewJson, **NewJsonObj, **OldJsonObj, MapProp, PropertyMemory, Ctx);
			}
			// Old map failed to serialize — fall through to ValueSet.
		}
		// JSON is not an object — fall through to ValueSet.
	}

	return EmitValueSet(NewJson, Property, PropertyMemory, Ctx);
}

bool IsPerInstanceChildActorEditingBlocked(const UObject* Object)
{
	if (UChildActorComponent::ExperimentalAllowPerInstanceChildActorProperties())
	{
		return false;
	}

	const AActor* Actor = Cast<AActor>(Object);
	if (!Actor)
	{
		if (const UActorComponent* Component = Cast<UActorComponent>(Object))
		{
			Actor = Component->GetOwner();
		}
	}

	return Actor && Actor->IsChildActor();
}

}  // namespace UE::ToolsetRegistry::Internal
