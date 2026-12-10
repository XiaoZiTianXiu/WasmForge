// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugReflection.h"

#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "LiveDebugExpression.h"
#include "LiveDebugValue.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace UE::LiveDebugView
{

namespace Private
{

/** Array elements listed per array when expanding at depth 2 and beyond. */
constexpr int32 MaxArrayElementsDescribed = 8;

/** False when GetCPPType would assert: cooked builds can leave an object property's class (or a container's inner one) null. */
bool HasResolvedTypes(const FProperty& Property)
{
	if (const FClassProperty* ClassProperty = CastField<FClassProperty>(&Property))
	{
		return ClassProperty->PropertyClass != nullptr && ClassProperty->MetaClass != nullptr;
	}
	if (const FSoftClassProperty* SoftClassProperty = CastField<FSoftClassProperty>(&Property))
	{
		return SoftClassProperty->PropertyClass != nullptr && SoftClassProperty->MetaClass != nullptr;
	}
	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
	{
		return ObjectProperty->PropertyClass != nullptr;
	}
	if (const FInterfaceProperty* InterfaceProperty = CastField<FInterfaceProperty>(&Property))
	{
		return InterfaceProperty->InterfaceClass != nullptr;
	}
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
	{
		return StructProperty->Struct != nullptr;
	}
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
	{
		return ArrayProperty->Inner != nullptr && HasResolvedTypes(*ArrayProperty->Inner);
	}
	if (const FSetProperty* SetProperty = CastField<FSetProperty>(&Property))
	{
		return SetProperty->ElementProp != nullptr && HasResolvedTypes(*SetProperty->ElementProp);
	}
	if (const FMapProperty* MapProperty = CastField<FMapProperty>(&Property))
	{
		return MapProperty->KeyProp != nullptr && MapProperty->ValueProp != nullptr && HasResolvedTypes(*MapProperty->KeyProp) && HasResolvedTypes(*MapProperty->ValueProp);
	}
	return true;
}

/** The C++ type for display, or the property kind (e.g. "ObjectProperty") when its class wasn't resolved. */
FString GetTypeName(const FProperty& Property)
{
	return HasResolvedTypes(Property) ? Property.GetCPPType() : Property.GetClass()->GetName();
}

/** A [key] as the expression lexer reads it: bare when it lexes as one identifier, else a quoted string. */
FString MakeIndexKey(const FString& Name)
{
	constexpr int32 MaxKeyIdentifierLength = 256;
	bool bIsIdentifier = !Name.IsEmpty() && Name.Len() <= MaxKeyIdentifierLength && (FChar::IsAlpha(Name[0]) || Name[0] == TEXT('_'));
	for (int32 Index = 1; bIsIdentifier && Index < Name.Len(); ++Index)
	{
		bIsIdentifier = FChar::IsAlnum(Name[Index]) || Name[Index] == TEXT('_');
	}
	if (bIsIdentifier)
	{
		return Name;
	}
	return TEXT("\"") + Name.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")) + TEXT("\"");
}

class FObjectDescriber
{
public:
	explicit FObjectDescriber(const FDescribeOptions& InOptions)
		: Options(InOptions)
	{
	}

	void DescribeObjectAt(UObject* Object, const FString& Prefix, int32 DepthRemaining)
	{
		// Pending-kill and garbage objects are never walked or called into.
		if (!IsValid(Object) || DepthRemaining <= 0 || IsFull())
		{
			return;
		}
		if (const FString* FirstPrefix = Visited.Find(Object))
		{
			AddAliasEntry(Object, Prefix, *FirstPrefix);
			return;
		}
		// Caps the objects one describe walks, so deep or wide object graphs can't make a single request expensive.
		if (Visited.Num() >= Options.MaxVisitedObjects)
		{
			bVisitLimitReached = true;
			return;
		}
		Visited.Add(Object, Prefix);

		UClass* Class = Object->GetClass();

		for (TFieldIterator<FProperty> It(Class); It && !IsFull(); ++It)
		{
			const FProperty* Property = *It;
			if (!ShouldInclude(Property->GetOwnerClass()) || Property->HasAnyPropertyFlags(CPF_Deprecated))
			{
				continue;
			}
			if (CastField<FMulticastDelegateProperty>(Property) != nullptr || CastField<FDelegateProperty>(Property) != nullptr)
			{
				continue;
			}
			if (!IsAddressableName(Property->GetName()))
			{
				AddUnaddressableEntry(Prefix + Property->GetName(), TEXT("property"), GetTypeName(*Property));
				continue;
			}
			DescribeProperty(Property, Property->ContainerPtrToValuePtr<void>(Object), Prefix + Property->GetName(), DepthRemaining);
		}

		for (TFieldIterator<UFunction> It(Class); It && !IsFull(); ++It)
		{
			UFunction* Function = *It;
			if (!ShouldInclude(Function->GetOwnerClass()) || !IsCallableFunction(Function))
			{
				continue;
			}
			const FString Path = Prefix + Function->GetName() + TEXT("()");
			if (!MatchesFilter(Path))
			{
				continue;
			}

			const FProperty* ReturnProperty = Function->GetReturnProperty();
			if (!IsAddressableName(Function->GetName()))
			{
				AddUnaddressableEntry(Path, TEXT("function"), GetTypeName(*ReturnProperty));
				continue;
			}
			TSharedRef<FJsonObject> Entry = MakeEntry(Path, TEXT("function"), GetTypeName(*ReturnProperty));
			if (!HasResolvedTypes(*ReturnProperty))
			{
				Entry->SetStringField(TEXT("value_note"), UnresolvedTypeNote);
			}
			else if (Options.bCallFunctions)
			{
				FStructOnScope Parameters(Function);
				Object->ProcessEvent(Function, Parameters.GetStructMemory());
				Entry->SetField(TEXT("value"), FValue::FromProperty(ReturnProperty, ReturnProperty->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()), /*bDetach*/ true).ToJson());
			}
			Paths.Add(MakeShared<FJsonValueObject>(Entry));
		}

		if (const AActor* Actor = Cast<AActor>(Object))
		{
			for (UActorComponent* Component : Actor->GetComponents())
			{
				if (!IsValid(Component) || IsFull())
				{
					continue;
				}
				const FString ComponentPath = Prefix + FString::Printf(TEXT("Components[%s]"), *MakeIndexKey(Component->GetName()));
				// A component already walked through a property gets one entry here, not a second alias entry.
				const FString* FirstPrefix = Visited.Find(Component);
				if (MatchesFilter(ComponentPath) || MatchesFilter(Component->GetClass()->GetName()))
				{
					TSharedRef<FJsonObject> Entry = MakeEntry(ComponentPath, TEXT("component"), Component->GetClass()->GetName());
					if (FirstPrefix != nullptr)
					{
						Entry->SetStringField(TEXT("value_note"), FString::Printf(TEXT("also at %s, where its paths are listed"), FirstPrefix->IsEmpty() ? TEXT("the described object") : *FirstPrefix->LeftChop(1)));
					}
					Paths.Add(MakeShared<FJsonValueObject>(Entry));
					if (FirstPrefix != nullptr)
					{
						continue;
					}
				}
				DescribeObjectAt(Component, ComponentPath + TEXT("."), DepthRemaining - 1);
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> Paths;

	bool IsFull() const
	{
		return Paths.Num() >= Options.MaxEntries;
	}

	/** Some paths were left out: the entry limit, the visited-object limit or the per-array element limit was reached. */
	bool IsTruncated() const
	{
		return IsFull() || bVisitLimitReached || bArrayElementLimitReached;
	}

private:
	static constexpr const TCHAR* UnresolvedTypeNote = TEXT("unresolved type (cooked metadata); value not read");

	void DescribeProperty(const FProperty* Property, const void* PropertyValue, const FString& Path, int32 DepthRemaining)
	{
		if (Property->ArrayDim <= 1)
		{
			DescribeElement(Property, PropertyValue, Path, TEXT("property"), DepthRemaining);
			return;
		}

		const FString Type = FString::Printf(TEXT("%s[%d]"), *GetTypeName(*Property), Property->ArrayDim);
		if (!HasResolvedTypes(*Property))
		{
			AddUnresolvedEntry(Path, TEXT("property"), Type);
			return;
		}

		// A fixed-size C array: the whole array, then each element as Path[i].
		const FValue Value = FValue::FromProperty(Property, PropertyValue, /*bDetach*/ false);
		AddEntry(Path, TEXT("property"), Type, Value);
		const FPropertyRef& Ref = *Value.TryGetPropertyRef();
		bArrayElementLimitReached |= Ref.GetStaticArrayNum() > MaxArrayElementsDescribed;
		for (int32 Index = 0; Index < Ref.GetStaticArrayNum() && Index < MaxArrayElementsDescribed && !IsFull(); ++Index)
		{
			DescribeElement(Property, Ref.GetStaticArrayElement(Index), FString::Printf(TEXT("%s[%d]"), *Path, Index), TEXT("element"), DepthRemaining);
		}
	}

	/** One value: lists it, then at depth 2+ expands structs, vector and rotator components, referenced world objects and dynamic arrays. */
	void DescribeElement(const FProperty* Property, const void* ElementValue, const FString& Path, const TCHAR* Kind, int32 DepthRemaining)
	{
		if (!HasResolvedTypes(*Property))
		{
			AddUnresolvedEntry(Path, Kind, GetTypeName(*Property));
			return;
		}

		const FValue Value = FValue::FromElement(Property, ElementValue, /*bDetach*/ false);
		AddEntry(Path, Kind, GetTypeName(*Property), Value);

		if (DepthRemaining <= 1)
		{
			return;
		}

		if (const FVector* Vector = Value.TryGetVector())
		{
			AddEntry(Path + TEXT(".X"), TEXT("member"), TEXT("double"), FValue::MakeNumber(Vector->X));
			AddEntry(Path + TEXT(".Y"), TEXT("member"), TEXT("double"), FValue::MakeNumber(Vector->Y));
			AddEntry(Path + TEXT(".Z"), TEXT("member"), TEXT("double"), FValue::MakeNumber(Vector->Z));
		}
		else if (const FRotator* Rotator = Value.TryGetRotator())
		{
			AddEntry(Path + TEXT(".Pitch"), TEXT("member"), TEXT("double"), FValue::MakeNumber(Rotator->Pitch));
			AddEntry(Path + TEXT(".Yaw"), TEXT("member"), TEXT("double"), FValue::MakeNumber(Rotator->Yaw));
			AddEntry(Path + TEXT(".Roll"), TEXT("member"), TEXT("double"), FValue::MakeNumber(Rotator->Roll));
		}
		else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property); StructProperty && StructProperty->Struct && Value.GetType() == EValueType::PropertyRef)
		{
			DescribeStructMembers(StructProperty, ElementValue, Path, DepthRemaining - 1);
		}
		else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			DescribeArrayElements(ArrayProperty, ElementValue, Path, DepthRemaining - 1);
		}
		else if (UObject* Referenced = Value.GetObject(); Referenced != nullptr && IsWorldInstance(Referenced))
		{
			DescribeObjectAt(Referenced, Path + TEXT("."), DepthRemaining - 1);
		}
	}

	void DescribeStructMembers(const FStructProperty* StructProperty, const void* StructValue, const FString& Path, int32 DepthRemaining)
	{
		for (TFieldIterator<FProperty> It(StructProperty->Struct); It && !IsFull(); ++It)
		{
			DescribeProperty(*It, It->ContainerPtrToValuePtr<void>(StructValue), Path + TEXT(".") + It->GetName(), DepthRemaining);
		}
	}

	/**
	 * Object arrays list up to MaxArrayElementsDescribed elements as Path[ClassName] (Path[i] when another element is
	 * also of that class), each expanded like an object reference. Other arrays expand Path[0] as an example element.
	 */
	void DescribeArrayElements(const FArrayProperty* ArrayProperty, const void* ArrayValue, const FString& Path, int32 DepthRemaining)
	{
		FScriptArrayHelper ArrayHelper(ArrayProperty, ArrayValue);
		if (ArrayHelper.Num() == 0)
		{
			return;
		}

		if (const FObjectPropertyBase* ObjectInner = CastField<FObjectPropertyBase>(ArrayProperty->Inner))
		{
			// `X.Components[Class]` on an actor is a component lookup, so a property named Components is only indexed by number.
			const bool bAllowClassKeys = !ArrayProperty->GetName().Equals(TEXT("Components"), ESearchCase::IgnoreCase);
			const int32 Count = FMath::Min(ArrayHelper.Num(), MaxArrayElementsDescribed);
			bArrayElementLimitReached |= ArrayHelper.Num() > MaxArrayElementsDescribed;
			for (int32 Index = 0; Index < Count && !IsFull(); ++Index)
			{
				UObject* Element = ObjectInner->GetObjectPropertyValue(ArrayHelper.GetRawPtr(Index));
				if (!IsValid(Element))
				{
					// An unloaded soft reference still reads as its asset path by index.
					const FSoftObjectProperty* SoftInner = CastField<FSoftObjectProperty>(ObjectInner);
					if (SoftInner != nullptr && !SoftInner->GetPropertyValue(ArrayHelper.GetRawPtr(Index)).IsNull())
					{
						AddEntry(FString::Printf(TEXT("%s[%d]"), *Path, Index), TEXT("element"), GetTypeName(*ObjectInner), FValue::FromElement(ObjectInner, ArrayHelper.GetRawPtr(Index), /*bDetach*/ false));
					}
					continue;
				}
				const FString ElementPath = bAllowClassKeys && IsOnlyElementOfClass(ObjectInner, ArrayHelper, Index, Element->GetClass())
					? FString::Printf(TEXT("%s[%s]"), *Path, *MakeIndexKey(Element->GetClass()->GetName()))
					: FString::Printf(TEXT("%s[%d]"), *Path, Index);
				AddEntry(ElementPath, TEXT("element"), Element->GetClass()->GetName(), FValue::MakeObject(Element));
				if (IsWorldInstance(Element))
				{
					DescribeObjectAt(Element, ElementPath + TEXT("."), DepthRemaining);
				}
			}
		}
		else
		{
			// DescribeElement subtracts the level it expands, so pass this level back in.
			DescribeElement(ArrayProperty->Inner, ArrayHelper.GetRawPtr(0), Path + TEXT("[0]"), TEXT("element"), DepthRemaining + 1);
		}
	}

	/** A [Key] resolves by object name, then by class, so the class name names Index only when no other element matches it either way. */
	static bool IsOnlyElementOfClass(const FObjectPropertyBase* ObjectInner, FScriptArrayHelper& ArrayHelper, int32 Index, const UClass* Class)
	{
		const FString Key = Class->GetName();
		for (int32 OtherIndex = 0; OtherIndex < ArrayHelper.Num(); ++OtherIndex)
		{
			const UObject* Other = ObjectInner->GetObjectPropertyValue(ArrayHelper.GetRawPtr(OtherIndex));
			if (OtherIndex != Index && Other != nullptr && (Other->GetName().Equals(Key, ESearchCase::IgnoreCase) || IsClassOrSubclassNamed(Other->GetClass(), Key)))
			{
				return false;
			}
		}
		return true;
	}

	void AddEntry(const FString& Path, const TCHAR* Kind, const FString& Type, const FValue& Value)
	{
		if (MatchesFilter(Path) && !IsFull())
		{
			TSharedRef<FJsonObject> Entry = MakeEntry(Path, Kind, Type);
			// ToJson reads a property reference in place, so fixed-size arrays stay JSON arrays rather than display text.
			Entry->SetField(TEXT("value"), Value.ToJson());
			Paths.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	/** Exporting a value through unresolved metadata can dereference its missing class or struct, so these list no value. */
	void AddUnresolvedEntry(const FString& Path, const TCHAR* Kind, const FString& Type)
	{
		if (MatchesFilter(Path) && !IsFull())
		{
			TSharedRef<FJsonObject> Entry = MakeEntry(Path, Kind, Type);
			Entry->SetStringField(TEXT("value_note"), UnresolvedTypeNote);
			Paths.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	/** Members whose names don't lex as one identifier (e.g. Blueprint variables with spaces) can't be read by expressions. */
	static bool IsAddressableName(const FString& Name)
	{
		return MakeIndexKey(Name) == Name;
	}

	void AddUnaddressableEntry(const FString& Path, const TCHAR* Kind, const FString& TypeName)
	{
		if (MatchesFilter(Path) && !IsFull())
		{
			TSharedRef<FJsonObject> Entry = MakeEntry(Path, Kind, TypeName);
			Entry->SetStringField(TEXT("value_note"), TEXT("not readable from expressions: the name isn't an identifier"));
			Paths.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	/** An object reached again through another path: its members are listed once, under the first path. */
	void AddAliasEntry(const UObject* Object, const FString& Prefix, const FString& FirstPrefix)
	{
		const FString Path = Prefix.LeftChop(1);
		const bool bFilterIsBelowPath = !Options.Filter.IsEmpty() && Options.Filter.StartsWith(Prefix, ESearchCase::IgnoreCase);
		if ((MatchesFilter(Path) || bFilterIsBelowPath) && !IsFull())
		{
			const FString FirstPath = FirstPrefix.IsEmpty() ? FString(TEXT("the described object")) : FirstPrefix.LeftChop(1);
			TSharedRef<FJsonObject> Entry = MakeEntry(Path, TEXT("alias"), Object->GetClass()->GetName());
			Entry->SetStringField(TEXT("value_note"), FString::Printf(TEXT("also at %s, where its paths are listed"), *FirstPath));
			Paths.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	/** Classes, assets and other objects outside the world are not expanded. */
	static bool IsWorldInstance(const UObject* Object)
	{
		return !Object->IsA<UClass>() && Object->GetTypedOuter<UWorld>() != nullptr;
	}

	bool ShouldInclude(const UClass* OwnerClass) const
	{
		if (Options.bIncludeEngineBase || OwnerClass == nullptr)
		{
			return true;
		}
		return OwnerClass != UObject::StaticClass()
			&& OwnerClass != AActor::StaticClass()
			&& OwnerClass != UActorComponent::StaticClass()
			&& OwnerClass != USceneComponent::StaticClass();
	}

	bool MatchesFilter(const FString& Path) const
	{
		return Options.Filter.IsEmpty() || Path.Contains(Options.Filter, ESearchCase::IgnoreCase);
	}

	static TSharedRef<FJsonObject> MakeEntry(const FString& Path, const TCHAR* Kind, const FString& Type)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("path"), Path);
		Entry->SetStringField(TEXT("kind"), Kind);
		Entry->SetStringField(TEXT("type"), Type);
		return Entry;
	}

	const FDescribeOptions& Options;
	/** Each walked object with the prefix it was first walked under. */
	TMap<const UObject*, FString> Visited;
	bool bVisitLimitReached = false;
	bool bArrayElementLimitReached = false;
};

} // namespace Private

TSharedRef<FJsonObject> DescribeObject(UObject* Object, const FDescribeOptions& Options)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	if (Object == nullptr)
	{
		Result->SetBoolField(TEXT("ok"), false);
		return Result;
	}

	TArray<TSharedPtr<FJsonValue>> ClassChain;
	for (const UClass* Class = Object->GetClass(); Class != nullptr; Class = Class->GetSuperClass())
	{
		ClassChain.Add(MakeShared<FJsonValueString>(Class->GetName()));
		if (Class == AActor::StaticClass() || Class == UActorComponent::StaticClass())
		{
			break;
		}
	}

	Private::FObjectDescriber Describer(Options);
	Describer.DescribeObjectAt(Object, FString(), FMath::Clamp(Options.Depth, 1, 4));

	Result->SetBoolField(TEXT("ok"), true);
	Result->SetStringField(TEXT("object"), Object->GetName());
	Result->SetStringField(TEXT("class"), Object->GetClass()->GetName());
	Result->SetArrayField(TEXT("class_chain"), ClassChain);
	Result->SetBoolField(TEXT("truncated"), Describer.IsTruncated());
	Result->SetArrayField(TEXT("paths"), Describer.Paths);
	return Result;
}

AActor* FindActorByName(UWorld* World, const FString& Name)
{
	if (World == nullptr || Name.IsEmpty())
	{
		return nullptr;
	}

	AActor* PartialMatch = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const FString ActorName = It->GetName();
		if (ActorName.Equals(Name, ESearchCase::IgnoreCase))
		{
			return *It;
		}
		if (PartialMatch == nullptr && ActorName.Contains(Name, ESearchCase::IgnoreCase))
		{
			PartialMatch = *It;
		}
	}
	return PartialMatch;
}

} // namespace UE::LiveDebugView
