// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassEntityConfigEditorSubsystem.h"

#include "Kismet/KismetSystemLibrary.h"
#include "Mass/EntityElementTypes.h"
#include "MassAssortedFragmentsTrait.h"
#include "Misc/StringOutputDevice.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassEntityConfigEditorSubsystem)

#define LOCTEXT_NAMESPACE "MassEntityConfigEditorSubsystem"

namespace UE::MassGameplayEditor::Private
{
	void RaiseScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
		}
	}

	// The trait's Fragments or Tags array (both protected), or null with a raised error when Trait is not an Assorted Fragments trait
	TArray<FInstancedStruct>* GetAssortedElements(const UMassEntityTraitBase* Trait, const bool bTags, const TCHAR* FunctionName, FArrayProperty** OutProperty = nullptr)
	{
		const UMassAssortedFragmentsTrait* AssortedTrait = Cast<UMassAssortedFragmentsTrait>(Trait);
		if (AssortedTrait == nullptr)
		{
			RaiseScriptError(FString::Printf(TEXT("%s: needs an Assorted Fragments trait; got %s"), FunctionName, *GetPathNameSafe(Trait)));
			return nullptr;
		}
		FArrayProperty* Property = FindFProperty<FArrayProperty>(UMassAssortedFragmentsTrait::StaticClass(), bTags ? TEXT("Tags") : TEXT("Fragments"));
		check(Property);
		if (OutProperty)
		{
			*OutProperty = Property;
		}
		return Property->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(const_cast<UMassAssortedFragmentsTrait*>(AssortedTrait));
	}

	// As the pickers offer them (BaseStruct with ExcludeBaseStruct): a child of BaseType, not BaseType itself
	bool IsElementType(const UScriptStruct* Type, const UScriptStruct* BaseType)
	{
		return Type && Type != BaseType && Type->IsChildOf(BaseType);
	}

	int32 FindElement(const TArray<FInstancedStruct>& Elements, const UScriptStruct* Type)
	{
		// An unset entry has no struct either, so a null type matches nothing
		if (Type == nullptr)
		{
			return INDEX_NONE;
		}
		return Elements.IndexOfByPredicate([Type](const FInstancedStruct& Element)
		{
			return Element.GetScriptStruct() == Type;
		});
	}

	// Records an edit of an Assorted Fragments trait array for undo and notifies the trait, as a Details panel edit does
	class FScopedAssortedEdit
	{
	public:
		FScopedAssortedEdit(UMassEntityTraitBase& InTrait, FArrayProperty& InProperty, const FText& Description)
			: Transaction(Description)
			, Trait(InTrait)
			, Property(InProperty)
		{
			Trait.SetFlags(RF_Transactional);
			Trait.Modify();
			Trait.PreEditChange(&Property);
		}

		~FScopedAssortedEdit()
		{
			FPropertyChangedEvent ChangedEvent(&Property, EPropertyChangeType::ValueSet);
			Trait.PostEditChangeProperty(ChangedEvent);
		}

	private:
		FScopedTransaction Transaction;
		UMassEntityTraitBase& Trait;
		FArrayProperty& Property;
	};

	// The text form is "(Field=Value,...)". The struct import skips a field it doesn't know without reporting it, so check
	// the top-level field names first; returns false and raises for text that isn't parenthesized or names an unknown field.
	// A top-level field of a struct's text form: "Field=Value" or "Field[Index]=Value"
	struct FTextField
	{
		const FProperty* Property = nullptr;
		FString IndexText;
		FString Value;
	};

	// Splits ValuesText into its top-level fields; returns false and raises when the text isn't parenthesized, names a field
	// the struct lacks (the import would skip it silently), or indexes past the end of a dynamic array in Data (the import
	// would grow the array to that index)
	bool ParseTopLevelFields(const UScriptStruct& Type, const void* Data, const FString& ValuesText, const TCHAR* FunctionName, TArray<FTextField>& OutFields)
	{
		const FString Text = ValuesText.TrimStartAndEnd();
		if (!Text.StartsWith(TEXT("(")) || !Text.EndsWith(TEXT(")")))
		{
			RaiseScriptError(FString::Printf(TEXT("%s: '%s' is not in the struct's text form, e.g. \"(%s=...)\""), FunctionName, *ValuesText,
				Type.PropertyLink ? *Type.PropertyLink->GetName() : TEXT("Field")));
			return false;
		}

		TArray<FString> Fields;
		FString Field;
		int32 Depth = 0;
		bool bInQuotes = false;
		bool bEscaped = false;
		for (const TCHAR Char : Text.Mid(1, Text.Len() - 2))
		{
			if (bInQuotes && bEscaped)
			{
				bEscaped = false;
			}
			else if (bInQuotes && Char == TEXT('\\'))
			{
				bEscaped = true;
			}
			else if (Char == TEXT('"'))
			{
				bInQuotes = !bInQuotes;
			}
			else if (!bInQuotes && (Char == TEXT('(') || Char == TEXT('[')))
			{
				++Depth;
			}
			else if (!bInQuotes && (Char == TEXT(')') || Char == TEXT(']')))
			{
				--Depth;
			}
			else if (!bInQuotes && Depth == 0 && Char == TEXT(','))
			{
				Fields.Add(MoveTemp(Field));
				Field.Reset();
				continue;
			}
			Field.AppendChar(Char);
		}
		Fields.Add(MoveTemp(Field));

		for (const FString& Entry : Fields)
		{
			int32 EqualsIndex = INDEX_NONE;
			if (!Entry.FindChar(TEXT('='), EqualsIndex))
			{
				continue;
			}
			FTextField TextField;
			FString Name = Entry.Left(EqualsIndex).TrimStartAndEnd();
			int32 BracketIndex = INDEX_NONE;
			if (Name.FindChar(TEXT('['), BracketIndex))
			{
				TextField.IndexText = Name.Mid(BracketIndex + 1);
				TextField.IndexText.RemoveFromEnd(TEXT("]"));
				TextField.IndexText.TrimStartAndEndInline();
				Name.LeftInline(BracketIndex);
			}
			TextField.Property = FindFProperty<FProperty>(&Type, *Name);
			if (TextField.Property == nullptr)
			{
				RaiseScriptError(FString::Printf(TEXT("%s: %s has no field '%s'"), FunctionName, *Type.GetName(), *Name));
				return false;
			}
			const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(TextField.Property);
			if (ArrayProperty && TextField.IndexText.IsNumeric())
			{
				const FScriptArrayHelper Array(ArrayProperty, ArrayProperty->ContainerPtrToValuePtr<void>(Data));
				const int32 Index = FCString::Atoi(*TextField.IndexText);
				if (Index > Array.Num())
				{
					RaiseScriptError(FString::Printf(TEXT("%s: %s[%d] is past the end of %s's %d elements (%s[%d] adds the next one)"),
						FunctionName, *Name, Index, *Name, Array.Num(), *Name, Array.Num()));
					return false;
				}
			}
			TextField.Value = Entry.Mid(EqualsIndex + 1).TrimStartAndEnd();
			OutFields.Add(MoveTemp(TextField));
		}
		return true;
	}

	// The import sets an object reference it can't resolve to None without reporting it, so check each top-level one the text names
	bool AreObjectReferencesResolved(const TArray<FTextField>& Fields, const void* Data, const TCHAR* FunctionName)
	{
		for (const FTextField& TextField : Fields)
		{
			const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(TextField.Property);
			if (ObjectProperty == nullptr || TextField.Value.StartsWith(TEXT("(")) || (!TextField.IndexText.IsEmpty() && !TextField.IndexText.IsNumeric()))
			{
				continue;
			}
			const int32 Index = TextField.IndexText.IsEmpty() ? 0 : FCString::Atoi(*TextField.IndexText);
			FString Path = TextField.Value;
			if (Path.Len() >= 2 && Path.StartsWith(TEXT("\"")) && Path.EndsWith(TEXT("\"")))
			{
				Path.MidInline(1, Path.Len() - 2);
			}
			if (Index >= 0 && Index < ObjectProperty->ArrayDim && !Path.IsEmpty() && Path != TEXT("None")
				&& ObjectProperty->GetObjectPropertyValue_InContainer(Data, Index) == nullptr)
			{
				RaiseScriptError(FString::Printf(TEXT("%s: no object '%s' exists to set %s to (None clears it)"), FunctionName, *Path, *ObjectProperty->GetName()));
				return false;
			}
		}
		return true;
	}

	// Imports ValuesText into Element; returns false and raises when the text doesn't parse as Element's struct
	bool ImportElementText(FInstancedStruct& Element, const FString& ValuesText, const TCHAR* FunctionName)
	{
		const UScriptStruct* Type = Element.GetScriptStruct();
		TArray<FTextField> Fields;
		if (!ParseTopLevelFields(*Type, Element.GetMemory(), ValuesText, FunctionName, Fields))
		{
			return false;
		}
		const FString Text = ValuesText.TrimStartAndEnd();
		FStringOutputDevice Errors;
		const TCHAR* End = Type->ImportText(*Text, Element.GetMutableMemory(), /*OwnerObject=*/nullptr, PPF_None, &Errors, Type->GetName());
		// The import stops after the first closing parenthesis, so anything left over is not part of this value
		if (End == nullptr || !Errors.IsEmpty() || !FStringView(End).TrimStartAndEnd().IsEmpty())
		{
			RaiseScriptError(FString::Printf(TEXT("%s: '%s' is not a valid %s value%s%s"), FunctionName, *ValuesText, *Type->GetName(),
				Errors.IsEmpty() ? TEXT("") : TEXT(": "), *Errors));
			return false;
		}
		return AreObjectReferencesResolved(Fields, Element.GetMemory(), FunctionName);
	}
}

void UMassEntityConfigEditorSubsystem::AddAssortedFragment(UMassEntityTraitBase* Trait, UScriptStruct* FragmentType, const FString& ValuesText)
{
	using namespace UE::MassGameplayEditor::Private;

	FArrayProperty* Property = nullptr;
	TArray<FInstancedStruct>* Fragments = GetAssortedElements(Trait, /*bTags=*/false, TEXT("AddAssortedFragment"), &Property);
	if (Fragments == nullptr)
	{
		return;
	}
	check(Trait); // GetAssortedElements only returns elements for a valid trait
	if (!IsElementType(FragmentType, FMassFragment::StaticStruct()))
	{
		RaiseScriptError(FString::Printf(TEXT("AddAssortedFragment: needs a fragment struct (a child of FMassFragment); got %s"), *GetPathNameSafe(FragmentType)));
		return;
	}
	if (FindElement(*Fragments, FragmentType) != INDEX_NONE)
	{
		RaiseScriptError(FString::Printf(TEXT("AddAssortedFragment: %s already adds %s"), *Trait->GetName(), *FragmentType->GetName()));
		return;
	}

	FInstancedStruct Fragment;
	Fragment.InitializeAs(FragmentType);
	if (!ValuesText.IsEmpty() && !ImportElementText(Fragment, ValuesText, TEXT("AddAssortedFragment")))
	{
		return;
	}
	const FScopedAssortedEdit Edit(*Trait, *Property, LOCTEXT("AddAssortedFragment", "Add Mass assorted fragment"));
	Fragments->Add(MoveTemp(Fragment));
}

void UMassEntityConfigEditorSubsystem::AddAssortedTag(UMassEntityTraitBase* Trait, UScriptStruct* TagType)
{
	using namespace UE::MassGameplayEditor::Private;

	FArrayProperty* Property = nullptr;
	TArray<FInstancedStruct>* Tags = GetAssortedElements(Trait, /*bTags=*/true, TEXT("AddAssortedTag"), &Property);
	if (Tags == nullptr)
	{
		return;
	}
	check(Trait); // GetAssortedElements only returns elements for a valid trait
	if (!IsElementType(TagType, FMassTag::StaticStruct()))
	{
		RaiseScriptError(FString::Printf(TEXT("AddAssortedTag: needs a tag struct (a child of FMassTag); got %s"), *GetPathNameSafe(TagType)));
		return;
	}
	if (FindElement(*Tags, TagType) != INDEX_NONE)
	{
		RaiseScriptError(FString::Printf(TEXT("AddAssortedTag: %s already adds %s"), *Trait->GetName(), *TagType->GetName()));
		return;
	}

	const FScopedAssortedEdit Edit(*Trait, *Property, LOCTEXT("AddAssortedTag", "Add Mass assorted tag"));
	Tags->Emplace_GetRef().InitializeAs(TagType);
}

void UMassEntityConfigEditorSubsystem::RemoveAssortedElement(UMassEntityTraitBase* Trait, UScriptStruct* Type)
{
	using namespace UE::MassGameplayEditor::Private;

	for (const bool bTags : { false, true })
	{
		FArrayProperty* Property = nullptr;
		TArray<FInstancedStruct>* Elements = GetAssortedElements(Trait, bTags, TEXT("RemoveAssortedElement"), &Property);
		if (Elements == nullptr)
		{
			return;
		}
		const int32 Index = FindElement(*Elements, Type);
		if (Index != INDEX_NONE)
		{
			const FScopedAssortedEdit Edit(*Trait, *Property, LOCTEXT("RemoveAssortedElement", "Remove Mass assorted element"));
			Elements->RemoveAt(Index);
			return;
		}
	}
	RaiseScriptError(FString::Printf(TEXT("RemoveAssortedElement: %s does not add %s"), *Trait->GetName(), *GetPathNameSafe(Type)));
}

TArray<UScriptStruct*> UMassEntityConfigEditorSubsystem::GetAssortedFragmentTypes(UMassEntityTraitBase* Trait) const
{
	using namespace UE::MassGameplayEditor::Private;

	TArray<UScriptStruct*> Types;
	if (const TArray<FInstancedStruct>* Fragments = GetAssortedElements(Trait, /*bTags=*/false, TEXT("GetAssortedFragmentTypes")))
	{
		for (const FInstancedStruct& Fragment : *Fragments)
		{
			Types.Add(const_cast<UScriptStruct*>(Fragment.GetScriptStruct()));
		}
	}
	return Types;
}

TArray<UScriptStruct*> UMassEntityConfigEditorSubsystem::GetAssortedTagTypes(UMassEntityTraitBase* Trait) const
{
	using namespace UE::MassGameplayEditor::Private;

	TArray<UScriptStruct*> Types;
	if (const TArray<FInstancedStruct>* Tags = GetAssortedElements(Trait, /*bTags=*/true, TEXT("GetAssortedTagTypes")))
	{
		for (const FInstancedStruct& Tag : *Tags)
		{
			Types.Add(const_cast<UScriptStruct*>(Tag.GetScriptStruct()));
		}
	}
	return Types;
}

FString UMassEntityConfigEditorSubsystem::GetAssortedFragmentText(UMassEntityTraitBase* Trait, UScriptStruct* FragmentType) const
{
	using namespace UE::MassGameplayEditor::Private;

	const TArray<FInstancedStruct>* Fragments = GetAssortedElements(Trait, /*bTags=*/false, TEXT("GetAssortedFragmentText"));
	if (Fragments == nullptr)
	{
		return FString();
	}
	const int32 Index = FindElement(*Fragments, FragmentType);
	if (Index == INDEX_NONE)
	{
		RaiseScriptError(FString::Printf(TEXT("GetAssortedFragmentText: %s does not add %s"), *Trait->GetName(), *GetPathNameSafe(FragmentType)));
		return FString();
	}

	FString Text;
	const FInstancedStruct& Fragment = (*Fragments)[Index];
	Fragment.GetScriptStruct()->ExportText(Text, Fragment.GetMemory(), /*Defaults=*/nullptr, /*OwnerObject=*/nullptr, PPF_None, /*ExportRootScope=*/nullptr);
	return Text;
}

void UMassEntityConfigEditorSubsystem::SetAssortedFragmentText(UMassEntityTraitBase* Trait, UScriptStruct* FragmentType, const FString& ValuesText)
{
	using namespace UE::MassGameplayEditor::Private;

	FArrayProperty* Property = nullptr;
	TArray<FInstancedStruct>* Fragments = GetAssortedElements(Trait, /*bTags=*/false, TEXT("SetAssortedFragmentText"), &Property);
	if (Fragments == nullptr)
	{
		return;
	}
	const int32 Index = FindElement(*Fragments, FragmentType);
	if (Index == INDEX_NONE)
	{
		RaiseScriptError(FString::Printf(TEXT("SetAssortedFragmentText: %s does not add %s"), *Trait->GetName(), *GetPathNameSafe(FragmentType)));
		return;
	}

	// Parse into a copy first, so a bad value changes nothing
	FInstancedStruct Fragment = (*Fragments)[Index];
	if (!ImportElementText(Fragment, ValuesText, TEXT("SetAssortedFragmentText")))
	{
		return;
	}
	const FScopedAssortedEdit Edit(*Trait, *Property, LOCTEXT("SetAssortedFragmentText", "Set Mass assorted fragment values"));
	(*Fragments)[Index] = MoveTemp(Fragment);
}

#undef LOCTEXT_NAMESPACE
