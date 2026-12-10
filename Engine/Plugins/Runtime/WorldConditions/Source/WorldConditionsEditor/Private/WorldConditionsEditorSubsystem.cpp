// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldConditionsEditorSubsystem.h"
#include "Engine/DataTable.h"
#include "Kismet/KismetSystemLibrary.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"
#include "WorldConditionQuery.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldConditionsEditorSubsystem)

namespace UE::WorldConditions::Editor::Private
{

using FQueryVisitor = TFunctionRef<void(const FString& Path, UObject& Container, FWorldConditionQueryDefinition& Query)>;

void VisitStruct(const UStruct& Struct, void* Memory, const FString& Prefix, UObject& Container, UObject& Owner, TSet<const UObject*>& Visited, FQueryVisitor Visitor);

/** Whether a value of this property can hold a query, so plain values are skipped before their paths are built. */
bool CanHoldQueries(const FProperty& Property)
{
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
	{
		return CanHoldQueries(*ArrayProperty->Inner);
	}
	return Property.IsA<FStructProperty>() || Property.IsA<FObjectProperty>();
}

void VisitValue(const FProperty& Property, void* Value, const FString& Path, UObject& Container, UObject& Owner, TSet<const UObject*>& Visited, FQueryVisitor Visitor)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
	{
		if (StructProperty->Struct == FWorldConditionQueryDefinition::StaticStruct())
		{
			Visitor(Path, Container, *static_cast<FWorldConditionQueryDefinition*>(Value));
		}
		else if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
		{
			FInstancedStruct& Instanced = *static_cast<FInstancedStruct*>(Value);
			const UScriptStruct* ScriptStruct = Instanced.GetScriptStruct();
			if (ScriptStruct == FWorldConditionQueryDefinition::StaticStruct())
			{
				Visitor(Path, Container, Instanced.GetMutable<FWorldConditionQueryDefinition>());
			}
			else if (ScriptStruct != nullptr)
			{
				VisitStruct(*ScriptStruct, Instanced.GetMutableMemory(), Path, Container, Owner, Visited, Visitor);
			}
		}
		else if (StructProperty->Struct != nullptr)
		{
			VisitStruct(*StructProperty->Struct, Value, Path, Container, Owner, Visited, Visitor);
		}
	}
	else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
	{
		FScriptArrayHelper Helper(ArrayProperty, Value);
		for (int32 Index = 0; Index < Helper.Num(); Index++)
		{
			VisitValue(*ArrayProperty->Inner, Helper.GetRawPtr(Index), FString::Printf(TEXT("%s[%d]"), *Path, Index), Container, Owner, Visited, Visitor);
		}
	}
	else if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(&Property))
	{
		// Only follow sub-objects the owner holds by value (instanced), not references to other assets.
		UObject* Object = ObjectProperty->GetObjectPropertyValue(Value);
		if (Object != nullptr && ObjectProperty->HasAnyPropertyFlags(CPF_InstancedReference) && Object->IsIn(&Owner) && !Visited.Contains(Object))
		{
			Visited.Add(Object);
			VisitStruct(*Object->GetClass(), Object, Path, *Object, Owner, Visited, Visitor);
		}
	}
}

void VisitStruct(const UStruct& Struct, void* Memory, const FString& Prefix, UObject& Container, UObject& Owner, TSet<const UObject*>& Visited, FQueryVisitor Visitor)
{
	for (TFieldIterator<FProperty> PropertyIt(&Struct); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		if (!CanHoldQueries(*Property))
		{
			continue;
		}
		for (int32 ArrayIndex = 0; ArrayIndex < Property->ArrayDim; ArrayIndex++)
		{
			FString Path = Prefix.IsEmpty() ? Property->GetName() : FString::Printf(TEXT("%s.%s"), *Prefix, *Property->GetName());
			if (Property->ArrayDim > 1)
			{
				Path += FString::Printf(TEXT("[%d]"), ArrayIndex);
			}
			VisitValue(*Property, Property->ContainerPtrToValuePtr<void>(Memory, ArrayIndex), Path, Container, Owner, Visited, Visitor);
		}
	}
}

void VisitQueries(UObject& Owner, FQueryVisitor Visitor)
{
	TSet<const UObject*> Visited;
	Visited.Add(&Owner);
	VisitStruct(*Owner.GetClass(), &Owner, FString(), Owner, Owner, Visited, Visitor);

	// Rows are not reflected properties of the table. The details panel initializes a row's queries with the table as their outer.
	if (const UDataTable* Table = Cast<UDataTable>(&Owner))
	{
		if (const UScriptStruct* RowStruct = Table->GetRowStruct())
		{
			for (const TPair<FName, uint8*>& Row : Table->GetRowMap())
			{
				VisitStruct(*RowStruct, Row.Value, Row.Key.ToString(), Owner, Owner, Visited, Visitor);
			}
		}
	}
}

} // namespace UE::WorldConditions::Editor::Private

int32 UWorldConditionsEditorSubsystem::InitializeQueries(UObject* Owner) const
{
	if (Owner == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Pass the object that holds the queries; got None."));
		return 0;
	}

	int32 NumQueries = 0;
	UE::WorldConditions::Editor::Private::VisitQueries(*Owner, [&NumQueries](const FString&, UObject& Container, FWorldConditionQueryDefinition& Query)
		{
			Query.Initialize(&Container);
			NumQueries++;
		});

	// Tables that copy this table's rows (composite tables) rebuild them when notified, so they pick up the compiled queries.
	if (UDataTable* Table = Cast<UDataTable>(Owner); Table != nullptr && NumQueries > 0)
	{
		Table->HandleDataTableChanged();
	}
	return NumQueries;
}

TArray<FString> UWorldConditionsEditorSubsystem::ValidateQueries(UObject* Owner) const
{
	TArray<FString> Problems;
	if (Owner == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Pass the object that holds the queries; got None."));
		return Problems;
	}

	UE::WorldConditions::Editor::Private::VisitQueries(*Owner, [&Problems](const FString& Path, UObject&, FWorldConditionQueryDefinition& Query)
		{
			TArray<FText> Issues;
			Query.GetValidationIssues(Issues);
			for (const FText& Issue : Issues)
			{
				Problems.Add(FString::Printf(TEXT("%s: %s"), *Path, *Issue.ToString()));
			}
		});
	return Problems;
}
