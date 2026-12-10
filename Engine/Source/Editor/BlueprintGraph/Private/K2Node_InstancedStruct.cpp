// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "K2Node_InstancedStruct.h"
#include "EdGraphSchema_K2.h"
#include "BlueprintNodeSpawner.h"
#include "BlueprintActionDatabaseRegistrar.h"
#include "Kismet/BlueprintInstancedStructLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(K2Node_InstancedStruct)

#define LOCTEXT_NAMESPACE "InstancedStruct"

void UK2Node_InstancedStruct::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	Super::GetMenuActions(ActionRegistrar);
	UClass* Action = GetClass();
	if (ActionRegistrar.IsOpenForRegistration(Action))
	{
		auto CustomizeLambda = [](UEdGraphNode* NewNode, bool bIsTemplateNode, const FName FunctionName)
		{
			UK2Node_InstancedStruct* Node = CastChecked<UK2Node_InstancedStruct>(NewNode);
			UFunction* Function = UBlueprintInstancedStructLibrary::StaticClass()->FindFunctionByName(FunctionName);
			check(Function);
			Node->SetFromFunction(Function);
		};
		
		// MakeInstancedStruct()
		UBlueprintNodeSpawner* MakeNodeSpawner = UBlueprintNodeSpawner::Create(GetClass());
		check(MakeNodeSpawner != nullptr);
		MakeNodeSpawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateStatic(CustomizeLambda, GET_FUNCTION_NAME_CHECKED(UBlueprintInstancedStructLibrary, MakeInstancedStruct));
		ActionRegistrar.AddBlueprintAction(Action, MakeNodeSpawner);

		// SetInstancedStructValue()
		UBlueprintNodeSpawner* SetNodeSpawner = UBlueprintNodeSpawner::Create(GetClass());
		check(SetNodeSpawner != nullptr);
		SetNodeSpawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateStatic(CustomizeLambda, GET_FUNCTION_NAME_CHECKED(UBlueprintInstancedStructLibrary, SetInstancedStructValue));
		ActionRegistrar.AddBlueprintAction(Action, SetNodeSpawner);

		// GetInstancedStructValue()
		UBlueprintNodeSpawner* GetNodeSpawner = UBlueprintNodeSpawner::Create(GetClass());
		check(GetNodeSpawner != nullptr);
		GetNodeSpawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateStatic(CustomizeLambda, GET_FUNCTION_NAME_CHECKED(UBlueprintInstancedStructLibrary, GetInstancedStructValue));
		ActionRegistrar.AddBlueprintAction(Action, GetNodeSpawner);
	}
}

bool UK2Node_InstancedStruct::IsConnectionDisallowed(const UEdGraphPin* MyPin, const UEdGraphPin* OtherPin, FString& OutReason) const
{
	const UEdGraphPin* ValuePin = FindPinChecked(FName(TEXT("Value")));

	if (MyPin == ValuePin && MyPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Wildcard)
	{
		if (OtherPin->PinType.PinCategory != UEdGraphSchema_K2::PC_Struct)
		{
			OutReason = TEXT("Value must be a struct.");
			return true;
		}
	}

	return false;
}

namespace
{
	// The library functions the palette places an instanced-struct node for; the node's identity names one of them.
	TConstArrayView<FName> InstancedStructFunctionNames()
	{
		static const FName Functions[] = {
			GET_FUNCTION_NAME_CHECKED(UBlueprintInstancedStructLibrary, MakeInstancedStruct),
			GET_FUNCTION_NAME_CHECKED(UBlueprintInstancedStructLibrary, SetInstancedStructValue),
			GET_FUNCTION_NAME_CHECKED(UBlueprintInstancedStructLibrary, GetInstancedStructValue),
		};
		return Functions;
	}

	const UFunction* FindInstancedStructFunction(const FString& Name)
	{
		for (const FName Function : InstancedStructFunctionNames())
		{
			if (Name.Equals(Function.ToString(), ESearchCase::CaseSensitive))
			{
				return UBlueprintInstancedStructLibrary::StaticClass()->FindFunctionByName(Function);
			}
		}
		return nullptr;
	}

	FString UnknownInstancedStructMessage(const FString& Identity)
	{
		TArray<FString> Names;
		for (const FName Function : InstancedStructFunctionNames())
		{
			Names.Add(Function.ToString());
		}
		return FString::Printf(TEXT("\"%s\" names no instanced-struct node; they call one of: %s."), *Identity, *FString::Join(Names, TEXT(", ")));
	}
}

FString UK2Node_InstancedStruct::GetReferenceFamilyWord() const
{
	return TEXT("InstancedStruct");
}

bool UK2Node_InstancedStruct::HasReferenceValue() const
{
	return true;
}

FString UK2Node_InstancedStruct::GetReferenceValue() const
{
	const FString Name = FunctionReference.GetMemberName().ToString();
	return FindInstancedStructFunction(Name) ? Name : FString();
}

FString UK2Node_InstancedStruct::ResolveReferenceValue(const FString& Value, IK2Node_ReferenceIdentityInterface* NodeToConfigure, FString& OutError) const
{
	const UFunction* Function = FindInstancedStructFunction(Value);
	if (!Function)
	{
		OutError = UnknownInstancedStructMessage(GetReferenceFamily() + Value);
		return FString();
	}
	if (UK2Node_InstancedStruct* Node = Cast<UK2Node_InstancedStruct>(NodeToConfigure))
	{
		Node->SetFromFunction(Function);
	}
	return Value;
}

#undef LOCTEXT_NAMESPACE

