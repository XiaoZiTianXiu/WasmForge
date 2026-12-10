// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphEditorUtils.h"

#include "Animation/AnimBlueprint.h"
#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_CustomProperty.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "AnimBlueprintExtension_PropertyAccess.h"
#include "AnimGraphNodeBinding_Base.h"
#include "AnimationGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "Features/IModularFeatures.h"
#include "IPropertyAccessEditor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/Char.h"

namespace
{
	// The default binding class is not exported, so it is found by name.
	UAnimGraphNodeBinding_Base* DefaultBindingOf(UAnimGraphNode_Base& Node)
	{
		UAnimGraphNodeBinding* Binding = Node.GetMutableBinding();
		for (const UStruct* Class = Binding != nullptr ? Binding->GetClass() : nullptr; Class != nullptr; Class = Class->GetSuperStruct())
		{
			if (Class->GetFName() == TEXT("AnimGraphNodeBinding_Base"))
			{
				return static_cast<UAnimGraphNodeBinding_Base*>(Binding);
			}
		}
		return nullptr;
	}

	bool IsToggleable(const FOptionalPinFromProperty& Optional, FName PinName)
	{
		return Optional.PropertyName == PinName && Optional.bCanToggleVisibility;
	}
}

bool FAnimGraphEditorUtils::CanFeedWithExpression(const UAnimGraphNode_Base& Node, FName PinName)
{
	if (const UEdGraphPin* Pin = Node.FindPin(PinName, EGPD_Input))
	{
		if (!Pin->bHidden && !UAnimationGraphSchema::IsPosePin(Pin->PinType) && Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec)
		{
			return true;
		}
	}
	else if (Node.ShowPinForProperties.ContainsByPredicate([PinName](const FOptionalPinFromProperty& Optional) { return IsToggleable(Optional, PinName); }))
	{
		return true;
	}
	// A node that links to a class also lets the properties of that class be shown as pins.
	if (const UAnimGraphNode_CustomProperty* Custom = Cast<UAnimGraphNode_CustomProperty>(&Node))
	{
		return Custom->CustomPinProperties.ContainsByPredicate([PinName](const FOptionalPinFromProperty& Optional) { return IsToggleable(Optional, PinName); });
	}
	return false;
}

UEdGraphPin* FAnimGraphEditorUtils::ShowExpressionInputPin(UAnimGraphNode_Base& Node, FName PinName)
{
	if (!CanFeedWithExpression(Node, PinName))
	{
		return nullptr;
	}
	if (UEdGraphPin* Pin = Node.FindPin(PinName, EGPD_Input))
	{
		return Pin;
	}
	if (UAnimGraphNode_CustomProperty* Custom = Cast<UAnimGraphNode_CustomProperty>(&Node))
	{
		const int32 CustomIndex = Custom->CustomPinProperties.IndexOfByPredicate([PinName](const FOptionalPinFromProperty& Optional) { return IsToggleable(Optional, PinName); });
		if (CustomIndex != INDEX_NONE)
		{
			Node.Modify();
			Custom->SetCustomPinVisibility(true, CustomIndex);
			return Node.FindPin(PinName, EGPD_Input);
		}
	}
	const int32 OptionalIndex = Node.ShowPinForProperties.IndexOfByPredicate([PinName](const FOptionalPinFromProperty& Optional) { return IsToggleable(Optional, PinName); });
	if (OptionalIndex == INDEX_NONE)
	{
		return nullptr;
	}
	Node.Modify();
	Node.SetPinVisibility(true, OptionalIndex);
	return Node.FindPin(PinName, EGPD_Input);
}

void FAnimGraphEditorUtils::GetExpressionParameterPins(const UAnimGraphNode_Base& Node, TArray<UEdGraphPin*>& OutPins)
{
	if (!Node.IsA<UAnimGraphNode_LinkedInputPose>())
	{
		return;
	}
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (Pin->Direction == EGPD_Output && !Pin->bHidden && !UAnimationGraphSchema::IsPosePin(Pin->PinType) && Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec)
		{
			OutPins.Add(Pin);
		}
	}
}

bool FAnimGraphEditorUtils::GetPropertyBinding(const UAnimGraphNode_Base& Node, FName PinName, FAnimGraphNodePropertyBinding& OutBinding)
{
	UAnimGraphNodeBinding_Base* Binding = DefaultBindingOf(const_cast<UAnimGraphNode_Base&>(Node));
	FName BindingName;
	FProperty* PinProperty = nullptr;
	int32 OptionalPinIndex = INDEX_NONE;
	if (Binding == nullptr || !Node.GetPinBindingInfo(PinName, BindingName, PinProperty, OptionalPinIndex))
	{
		return false;
	}
	if (const FAnimGraphNodePropertyBinding* Found = Binding->PropertyBindings.Find(BindingName))
	{
		OutBinding = *Found;
		return true;
	}
	return false;
}

bool FAnimGraphEditorUtils::ClearPropertyBinding(UAnimGraphNode_Base& Node, FName PinName)
{
	UAnimGraphNodeBinding_Base* Binding = DefaultBindingOf(Node);
	FName BindingName;
	FProperty* PinProperty = nullptr;
	int32 OptionalPinIndex = INDEX_NONE;
	if (Binding == nullptr || !Node.GetPinBindingInfo(PinName, BindingName, PinProperty, OptionalPinIndex) || !Binding->PropertyBindings.Contains(BindingName))
	{
		return false;
	}
	// A binding made by NewObject is not transactional, and Modify records nothing for it
	Binding->SetFlags(RF_Transactional);
	Binding->Modify();
	Binding->PropertyBindings.Remove(BindingName);
	if (Node.HasValidBlueprint())
	{
		FBlueprintEditorUtils::MarkBlueprintAsModified(Node.GetBlueprint());
	}
	return true;
}

// Does what OnAddBinding in MakePropertyBindingWidget does (keep the two in step), for a path given as text.
bool FAnimGraphEditorUtils::SetPropertyBinding(UAnimGraphNode_Base& Node, FName PinName, const TArray<FString>& Path, FName ContextId, FString& OutError)
{
	UAnimGraphNodeBinding_Base* Binding = DefaultBindingOf(Node);
	if (Binding == nullptr)
	{
		OutError = TEXT("this node has no binding support");
		return false;
	}
	if (Path.IsEmpty())
	{
		OutError = FString::Printf(TEXT("the path to bind '%s' to is empty"), *PinName.ToString());
		return false;
	}
	// The path resolver asserts on an index that is open or empty, so a segment may only end in one whole-number index such as Items[2].
	for (const FString& Segment : Path)
	{
		int32 Open = INDEX_NONE;
		bool bWellFormed = true;
		if (Segment.FindChar(TEXT('['), Open))
		{
			const FString Index = Segment.Mid(Open + 1, Segment.Len() - Open - 2);
			bWellFormed = Open > 0 && Segment.EndsWith(TEXT("]")) && !Index.IsEmpty();
			for (const TCHAR Character : Index)
			{
				bWellFormed &= FChar::IsDigit(Character);
			}
		}
		else
		{
			bWellFormed = !Segment.Contains(TEXT("]"));
		}
		if (!bWellFormed)
		{
			OutError = FString::Printf(TEXT("'%s' is not a valid path: an index is a whole number in brackets, such as Items[2]"), *FString::Join(Path, TEXT(".")));
			return false;
		}
	}
	// The compiler runs a binding with an unknown context at the game thread before the event graph, which is not what the text said.
	if (!ContextId.IsNone() && ContextId != UAnimBlueprintExtension_PropertyAccess::ContextId_UnBatched_ThreadSafe
		&& ContextId != UAnimBlueprintExtension_PropertyAccess::ContextId_Batched_WorkerThreadPreEventGraph
		&& ContextId != UAnimBlueprintExtension_PropertyAccess::ContextId_Batched_WorkerThreadPostEventGraph
		&& ContextId != UAnimBlueprintExtension_PropertyAccess::ContextId_Batched_GameThreadPreEventGraph
		&& ContextId != UAnimBlueprintExtension_PropertyAccess::ContextId_Batched_GameThreadPostEventGraph)
	{
		OutError = FString::Printf(TEXT("'%s' is not a call site for a binding"), *ContextId.ToString());
		return false;
	}
	FName BindingName;
	FProperty* PinProperty = nullptr;
	int32 OptionalPinIndex = INDEX_NONE;
	if (!CanFeedWithExpression(Node, PinName) || !Node.GetPinBindingInfo(PinName, BindingName, PinProperty, OptionalPinIndex))
	{
		OutError = FString::Printf(TEXT("'%s' is not a pin that can be bound"), *PinName.ToString());
		return false;
	}
	FProperty* Property = PinProperty;
	int32 ArrayIndex = INDEX_NONE;
	bool bIsArray = false;
	const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(PinProperty);
	if (ArrayProperty != nullptr && Node.GetFNodeType()->IsChildOf(PinProperty->GetOwner<UStruct>()))
	{
		// A numbered pin shows one element of the array, an unnumbered one shows the array
		if (PinName.GetNumber() > 0)
		{
			ArrayIndex = PinName.GetNumber() - 1;
			Property = ArrayProperty->Inner;
		}
		else
		{
			bIsArray = true;
		}
	}

	if (!Node.HasValidBlueprint() || !IModularFeatures::Get().IsModularFeatureAvailable("PropertyAccessEditor"))
	{
		OutError = TEXT("the node is not in an Animation Blueprint, so it cannot be bound");
		return false;
	}
	UBlueprint* Blueprint = Node.GetBlueprint();
	if (Blueprint->SkeletonGeneratedClass == nullptr)
	{
		OutError = TEXT("the Animation Blueprint has no skeleton class yet, so a path cannot be resolved; compile it first");
		return false;
	}
	const FString PathText = FString::Join(Path, TEXT("."));
	const FString TargetText = PinName.ToString();

	IPropertyAccessEditor& PropertyAccessEditor = IModularFeatures::Get().GetModularFeature<IPropertyAccessEditor>("PropertyAccessEditor");

	// The path ends in a property, an array element or a function whose return value is read
	bool bIsFunction = false;
	const UFunction* LeafFunction = nullptr;
	IPropertyAccessEditor::FResolvePropertyAccessArgs ResolveArgs;
	// The runtime turns an index into a byte offset without a bounds check, so only a fixed-size array may take one here, and only inside its size.
	bool bIndexOutOfRange = false;
	ResolveArgs.PropertyFunction = [&bIsFunction, &bIndexOutOfRange](int32 InSegmentIndex, FProperty* InProperty, int32 InStaticArrayIndex)
	{
		bIsFunction = false;
		bIndexOutOfRange |= InStaticArrayIndex != INDEX_NONE && (InStaticArrayIndex < 0 || InStaticArrayIndex >= InProperty->ArrayDim);
	};
	ResolveArgs.ArrayFunction = [&bIsFunction](int32 InSegmentIndex, FArrayProperty* InProperty, int32 InArrayIndex)
	{
		bIsFunction = false;
	};
	// A function earlier in the path runs too, so it must be pure as well.
	const UFunction* ImpureFunction = nullptr;
	ResolveArgs.FunctionFunction = [&bIsFunction, &LeafFunction, &ImpureFunction](int32 InSegmentIndex, UFunction* InFunction, FProperty* InReturnProperty)
	{
		bIsFunction = true;
		LeafFunction = InFunction;
		if (ImpureFunction == nullptr && !InFunction->HasAnyFunctionFlags(FUNC_BlueprintPure))
		{
			ImpureFunction = InFunction;
		}
	};
	const FPropertyAccessResolveResult Resolved = PropertyAccessEditor.ResolvePropertyAccess(Blueprint->SkeletonGeneratedClass, Path, ResolveArgs);

	// Read the leaf as RecalculateBindingType does, so what is stored and what is checked agree
	FProperty* LeafProperty = nullptr;
	int32 LeafArrayIndex = INDEX_NONE;
	const FPropertyAccessResolveResult Leaf = PropertyAccessEditor.ResolvePropertyAccess(Blueprint->SkeletonGeneratedClass, Path, LeafProperty, LeafArrayIndex);
	if (Resolved.Result != EPropertyAccessResolveResult::Succeeded || Leaf.Result != EPropertyAccessResolveResult::Succeeded || LeafProperty == nullptr)
	{
		OutError = FString::Printf(TEXT("'%s' is not a property or function of this Animation Blueprint"), *PathText);
		return false;
	}
	if (bIndexOutOfRange)
	{
		OutError = FString::Printf(TEXT("'%s' indexes a property that is not an array, or past the end of a fixed-size array"), *PathText);
		return false;
	}
	if (ImpureFunction != nullptr || (bIsFunction && LeafFunction == nullptr))
	{
		OutError = FString::Printf(TEXT("'%s' is a function that is not pure, so it cannot be bound"), *PathText);
		return false;
	}
	if (Property == nullptr || PropertyAccessEditor.GetPropertyCompatibility(LeafProperty, Property) == EPropertyAccessCompatibility::Incompatible)
	{
		OutError = FString::Printf(TEXT("'%s' cannot be bound to '%s': the types are not compatible"), *PathText, *TargetText);
		return false;
	}
	// Show a hidden pin first
	UEdGraphPin* Pin = ShowExpressionInputPin(Node, PinName);
	if (Pin == nullptr)
	{
		OutError = FString::Printf(TEXT("the pin '%s' is not shown and cannot be shown"), *TargetText);
		return false;
	}

	Node.Modify();
	// A binding made by NewObject is not transactional, and Modify records nothing for it
	Binding->SetFlags(RF_Transactional);
	Binding->Modify();

	// As OnAddBinding in MakePropertyBindingWidget does (keep the two in step): reset an object property, unwire the pin and drop a binding of the same array at another granularity
	if (Property->GetOwner<UStruct>() && Node.GetFNodeType()->IsChildOf(Property->GetOwner<UStruct>()) && Property->IsA<FObjectPropertyBase>())
	{
		Property->InitializeValue(Property->ContainerPtrToValuePtr<void>(Node.GetFNode()));
	}
	Pin->BreakAllPinLinks();
	// Replacing a binding keeps the choice made in the panel to update it only while its node is active.
	const FAnimGraphNodePropertyBinding* Previous = Binding->PropertyBindings.Find(BindingName);
	const bool bOnlyUpdateWhenActive = Previous != nullptr && Previous->bOnlyUpdateWhenActive;
	if (bIsArray || ArrayIndex != INDEX_NONE)
	{
		const FName ComparisonName(BindingName, 0);
		for (auto Iter = Binding->PropertyBindings.CreateIterator(); Iter; ++Iter)
		{
			const bool bSameArray = ComparisonName == FName(Iter.Key(), 0);
			if (bIsArray ? bSameArray : (bSameArray && ComparisonName == Iter.Key()))
			{
				Iter.RemoveCurrent();
			}
		}
	}

	FAnimGraphNodePropertyBinding PropertyBinding;
	PropertyBinding.PropertyName = BindingName;
	PropertyBinding.ArrayIndex = ArrayIndex;
	PropertyBinding.PropertyPath = Path;
	PropertyBinding.PathAsText = PropertyAccessEditor.MakeTextPath(Path, Blueprint->SkeletonGeneratedClass);
	PropertyBinding.ContextId = ContextId;
	PropertyBinding.Type = bIsFunction ? EAnimGraphNodePropertyBindingType::Function : EAnimGraphNodePropertyBindingType::Property;
	PropertyBinding.bIsBound = true;
	PropertyBinding.bOnlyUpdateWhenActive = bOnlyUpdateWhenActive;
	Binding->PropertyBindings.Add(BindingName, PropertyBinding);
	// Reconstructing the node works out the pin types of the binding, as it does for a binding made in the panel
	Node.ReconstructNode();
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	return true;
}
