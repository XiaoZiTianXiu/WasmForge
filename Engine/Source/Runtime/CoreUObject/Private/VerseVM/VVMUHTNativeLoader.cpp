// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VVMUHTNativeLoader.h"
#include "UObject/VerseValueProperty.h"

namespace UE::CoreUObject::Private
{

void CopyLoadedUHTNativeProperty(FField* ExistingField, FField* NewField)
{
	check(ExistingField->GetFName() == NewField->GetFName());
#if WITH_METADATA
	FField::CopyMetaData(NewField, ExistingField);
#endif
	FProperty* ExistingProperty = CastFieldChecked<FProperty>(ExistingField);
	FProperty* NewProperty = CastFieldChecked<FProperty>(NewField);
	ExistingProperty->ClearPropertyFlags(~EPropertyFlags(0));
	ExistingProperty->SetPropertyFlags(NewProperty->GetPropertyFlags());
}

void MergeLoadedProperties(UStruct* Type, const TArray<FField*>& LoadedProperties)
{
	// Collect the new properties
	TMap<FName, FField*> NewFields;
	for (FField* Field : LoadedProperties)
	{
		NewFields.Emplace(Field->GetFName(), Field);
	}

	// Patch the existing properties
	TArray<FField*> NewInner;
	TArray<FField*> ExistingInner;
	for (FField* Field = Type->ChildProperties; Field != nullptr; Field = Field->Next)
	{
		if (FField** NewFieldPtr = NewFields.Find(Field->GetFName()))
		{
			CopyLoadedUHTNativeProperty(Field, *NewFieldPtr);
			// Even though the FVRestValueProperty has an inner property, it might not appear in cooked data
			// and even if it does, we don't need to copy the property settings.
#if WITH_VERSE_VM
			if (!Field->IsA<FVRestValueProperty>())
#endif
			{
				NewInner.Empty();
				ExistingInner.Empty();
				CastFieldChecked<FProperty>(Field)->GetInnerFields(ExistingInner);
				CastFieldChecked<FProperty>(*NewFieldPtr)->GetInnerFields(NewInner);
				check(ExistingInner.Num() == NewInner.Num());
				for (int Index = 0; Index < ExistingInner.Num(); ++Index)
				{
					CopyLoadedUHTNativeProperty(ExistingInner[Index], NewInner[Index]);
				}
			}
		}
	}

	// Delete the new fields
	for (TPair<FName, FField*> Field : NewFields)
	{
		delete Field.Value;
	}
}

} // namespace UE::CoreUObject::Private