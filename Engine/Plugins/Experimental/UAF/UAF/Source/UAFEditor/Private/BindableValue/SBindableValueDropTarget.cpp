// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/SBindableValueDropTarget.h"

#include "EditorUtils.h"
#include "UAFStyle.h"
#include "Settings/UAFEditorProjectSettings.h"
#include "Settings/UAFEditorUserSettings.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "PropertyBindingPath.h"
#include "BindingPropertyUtils.h"

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"
#include "Param/ParamType.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"

#include "SDropTarget.h"
#include "GraphEditorDragDropAction.h"
#include "Common/Outliner/OutlinerDragDropOps.h"
#include "Variables/Outliner/VariablesOutlinerEntryItem.h"
#include "Functions/Outliner/FunctionOutlinerEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/PropertyViewer/IFieldIterator.h"
#include "Framework/PropertyViewer/IFieldExpander.h"
#include "Widgets/PropertyViewer/SPropertyViewer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Layout/WidgetPath.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "DetailLayoutBuilder.h"
#include "Fonts/FontMeasure.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "SBindableValueDropTarget"

namespace UE::UAF::Editor
{

TOptional<SBindableValueDropTarget::FDropSource> SBindableValueDropTarget::ResolveDragSource(const TSharedPtr<FDragDropOperation>& InOperation)
{
	if (!InOperation.IsValid())
	{
		return {};
	}

 	// Reconstructs the drag payload from a variables/functions outliner op.
	if (InOperation->IsOfType<FVariableDragDropOp>())
	{
		const TSharedPtr<FVariableDragDropOp> VariableOp = StaticCastSharedPtr<FVariableDragDropOp>(InOperation);
		const TSharedPtr<FVariablesOutlinerEntryItem> Item = VariableOp->WeakItem.Pin();
		if (Item.IsValid())
		{
			FUAFPropertyBinding NewBinding;
			NewBinding.SourceType = EUAFBindingSourceType::Variable;

			if (UAnimNextVariableEntry* Entry = Item->WeakEntry.Get())
			{
				if (const UUAFRigVMAsset* OwningAsset = Entry->GetTypedOuter<UUAFRigVMAsset>())
				{
					NewBinding.SourceVariable = FAnimNextVariableReference::FromNameAndGuid(Entry->GetVariableName(), Entry->GetGuid(), OwningAsset);
					return FDropSource{ EUAFBindingSourceType::Variable, MoveTemp(NewBinding) };
				}
			}
			else if (const FProperty* Property = Item->PropertyPath.Get())
			{
				if (const UScriptStruct* OwnerStruct = Cast<UScriptStruct>(Property->GetOwnerStruct()))
				{
					NewBinding.SourceVariable = FAnimNextVariableReference::FromProperty(Property, OwnerStruct);
					return FDropSource{ EUAFBindingSourceType::Variable, MoveTemp(NewBinding) };
				}
			}
		}
	}
	else if (InOperation->IsOfType<FFunctionDragDropOp>())
	{
		const TSharedPtr<FFunctionDragDropOp> FunctionOp = StaticCastSharedPtr<FFunctionDragDropOp>(InOperation);
		const TSharedPtr<FFunctionsOutlinerEntryItem> Item = FunctionOp->WeakItem.Pin();
		if (Item.IsValid())
		{
			if (const URigVMLibraryNode* LibraryNode = Item->WeakLibraryNode.Get())
			{
				const FRigVMGraphFunctionHeader Header = LibraryNode->GetFunctionHeader();
				if (Header.IsValid())
				{
					const UUAFRigVMAsset* FunctionAsset = nullptr;
					if (const UUAFRigVMAssetEditorData* EditorData = Cast<UUAFRigVMAssetEditorData>(Header.LibraryPointer.GetAssetData().GetAsset()))
					{
						FunctionAsset = UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(EditorData);
					}

					FUAFPropertyBinding NewBinding;
					NewBinding.SourceType = EUAFBindingSourceType::Function;
					NewBinding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Header, FunctionAsset));

					return FDropSource{ EUAFBindingSourceType::Function, MoveTemp(NewBinding) };
				}
			}
		}
	}

	return {};
}

bool SBindableValueDropTarget::IsSourceCompatible(const FDropSource& InSource, bool& bOutNeedsSubProperty, const UScriptStruct*& OutSubPropertyStruct) const
{
	bOutNeedsSubProperty = false;
	OutSubPropertyStruct = nullptr;

	// Function: compatible only when it's a bindable single-output source whose return type fits the target
	if (InSource.SourceType == EUAFBindingSourceType::Function)
	{
		const FRigVMGraphFunctionHeader Header = UncookedOnly::FUtils::ResolveFunctionHeader(InSource.Binding.FunctionCall.GetFunction());
		return UncookedOnly::BindingPropertyUtils::Validation::CanFunctionBindToType(Header, TargetType);
	}
	
	if (InSource.SourceType == EUAFBindingSourceType::Variable)
	{
		const FAnimNextParamType SourceValueType = UncookedOnly::BindingPropertyUtils::Validation::GetBindingValueType(InSource.Binding);

		// Directly compatible variable -> bind the whole value
		if (SourceValueType.IsValid())
		{
			if (BindableStruct == FBindableEnum::StaticStruct())
			{
				// FBindableEnum accepts any enum variable regardless of UEnum class
				if (SourceValueType.GetValueType() == EPropertyBagPropertyType::Enum)
				{
					return true;
				}
			}
			// No target restriction (e.g. a polymorphic bindable before a type is resolved) -> accept.
			else if (!TargetType.IsValid() || FParamUtils::GetCompatibility(TargetType, SourceValueType).IsCompatibleWithDataLoss())
			{
				return true;
			}
		}

		// Whole type doesn't match: a struct variable with a compatible leaf is droppable via a sub-property chooser (e.g. dropping a Vector onto a float bindable -> pick Vector.X).
		const UScriptStruct* VariableStruct = SourceValueType.GetValueType() == EPropertyBagPropertyType::Struct ? Cast<UScriptStruct>(SourceValueType.GetValueTypeObject()) : nullptr;
		if (VariableStruct != nullptr && TargetType.IsValid() && FUtils::FindCompatibleStructProperty(VariableStruct, [this](const FAnimNextParamType& InLeafType)
		{
			return FParamUtils::GetCompatibility(TargetType, InLeafType).IsCompatibleWithDataLoss();
		}))
		{
			bOutNeedsSubProperty = true;
			OutSubPropertyStruct = VariableStruct;
			return true;
		}
	}

	return false;
}

void SBindableValueDropTarget::Construct(const FArguments& InArgs)
{
	TargetType = InArgs._TargetType;
	BindableStruct = InArgs._BindableStruct;
	UsingAsset = InArgs._UsingAsset;
	OnBindingDropped = InArgs._OnBindingDropped;

	ChildSlot
	[
		SNew(SDropTarget)
		.OnIsRecognized_Lambda([](TSharedPtr<FDragDropOperation> InOperation) -> bool
		{
			return InOperation.IsValid() && (InOperation->IsOfType<FVariableDragDropOp>() || InOperation->IsOfType<FFunctionDragDropOp>());
		})
		.OnAllowDrop(this, &SBindableValueDropTarget::CanDrop)
		.OnDragEnter(this, &SBindableValueDropTarget::HandleDragEnter)
		.OnDragLeave_Lambda([](const FDragDropEvent& InEvent)
		{
			// Restore the op's default cursor decorator
			if (const TSharedPtr<FGraphEditorDragDropAction> GraphOp = InEvent.GetOperationAs<FGraphEditorDragDropAction>())
			{
				GraphOp->HoverTargetChanged();
			}
		})
		.OnDropped(this, &SBindableValueDropTarget::HandleDropped)
		[
			InArgs._Content.Widget
		]
	];
}

bool SBindableValueDropTarget::CanDrop(TSharedPtr<FDragDropOperation> InOperation) const
{
	const TOptional<FDropSource> Source = ResolveDragSource(InOperation);
	if (!Source)
	{
		return false;
	}

	bool bNeedsSubProperty = false;
	const UScriptStruct* SubPropertyStruct = nullptr;
	return IsSourceCompatible(*Source, bNeedsSubProperty, SubPropertyStruct);
}

void SBindableValueDropTarget::HandleDragEnter(const FDragDropEvent& InEvent) const
{
	const TSharedPtr<FGraphEditorDragDropAction> GraphOp = InEvent.GetOperationAs<FGraphEditorDragDropAction>();
	if (!GraphOp.IsValid())
	{
		return;
	}
	
	const TOptional<FDropSource> ResolvedSource = ResolveDragSource(InEvent.GetOperation());
	if (!ResolvedSource)
	{
		return;
	}
	const FDropSource& Source = *ResolvedSource;

	bool bNeedsSubProperty = false;
	const UScriptStruct* SubPropertyStruct = nullptr;
	const bool bCompatible = IsSourceCompatible(Source, bNeedsSubProperty, SubPropertyStruct);

	const FText SourceLabel = [this, &Source]() -> FText
	{
		FText SourceName;
		const UObject* SourceAsset = nullptr;
		FText LabelFormat;
		if (Source.SourceType == EUAFBindingSourceType::Function)
		{
			FString FunctionName = Source.Binding.FunctionCall.GetFunction().GetEventName().ToString();
			FunctionName.RemoveFromStart(InternalFunctionPrefix);
			SourceName = FText::FromString(FunctionName);
			SourceAsset = Source.Binding.FunctionCall.GetObject();
			LabelFormat = LOCTEXT("DropSourceFunction", "function '{0}'");
		}
		else
		{
			SourceName = FText::FromName(Source.Binding.SourceVariable.GetName());
			SourceAsset = Source.Binding.SourceVariable.GetObject();
			LabelFormat = LOCTEXT("DropSourceVariable", "variable '{0}'");
		}

		// Qualify a cross-asset source as "OwningAsset::Name" so it shows its owning asset.
		const UUAFRigVMAsset* UsingAssetPtr = UsingAsset.Get();
		const bool bIsCrossAssetReference = (SourceAsset != nullptr && SourceAsset != UsingAssetPtr);
		const FText QualifiedName = bIsCrossAssetReference ? FText::Format(LOCTEXT("DropSourceQualifiedName", "{0}::{1}"), FText::FromString(SourceAsset->GetName()), SourceName) : SourceName;
		return FText::Format(LabelFormat, QualifiedName);
	}();

	GraphOp->SetDropTargetValid(bCompatible);
	if (!bCompatible)
	{
		GraphOp->SetSimpleFeedbackMessage(
			FAppStyle::GetBrush(TEXT("Graph.ConnectorFeedback.Error")),
			FLinearColor::White,
			FText::Format(LOCTEXT("DropIncompatibleSource", "{0} is not a compatible binding source for this property"), SourceLabel));
		return;
	}

	// Sub-property drop: the whole type doesn't match but a leaf does, so the drop opens a chooser.
	const FText BindLabel = bNeedsSubProperty
		? FText::Format(LOCTEXT("DropBindSubProperty", "Bind to a sub-property of {0}"), SourceLabel)
		: FText::Format(LOCTEXT("DropBindTo", "Bind to {0}"), SourceLabel);

	// True when InSourceType only fits InTargetType via data loss (e.g. float -> bool) - the coercion case. Ignores the
	// project-level coercion-warning exclusions; those are applied explicitly below.
	auto IsLossyCoercion = [](const FAnimNextParamType& InTargetType, const FAnimNextParamType& InSourceType)
	{
		return InTargetType.IsValid() && InSourceType.IsValid() && FParamUtils::GetCompatibility(InTargetType, InSourceType).Compatibility == EParamCompatibility::Incompatible_DataLoss;
	};

	// Lossy coercion (e.g. float -> bool), honoring the project-level coercion-warning exclusions. Not meaningful for
	// FBindableEnum (any-enum match) or the sub-property case (the leaf type isn't chosen yet).
	const FAnimNextParamType SourceValueType = UncookedOnly::BindingPropertyUtils::Validation::GetBindingValueType(Source.Binding);
	const bool bLossyCoercion = !bNeedsSubProperty
		&& BindableStruct != FBindableEnum::StaticStruct()
		&& IsLossyCoercion(TargetType, SourceValueType)
		&& !GetDefault<UUAFEditorProjectSettings>()->IsCoercionWarningExcluded(TargetType.GetValueType(), SourceValueType.GetValueType());

	if (bLossyCoercion)
	{
		GraphOp->SetSimpleFeedbackMessage(
			FUAFStyle::Get().GetBrush("BindableValue.CoercionFeedback"),
			GetDefault<UUAFEditorUserSettings>()->GetCoercionGlyphColor(SourceValueType),
			FText::Format(LOCTEXT("DropBindCoerced", "{0} - Converts {1} to {2} (possible data loss)"), BindLabel, FUtils::GetFriendlyTypeName(SourceValueType), FUtils::GetFriendlyTypeName(TargetType)));
	}
	else
	{
		GraphOp->SetSimpleFeedbackMessage(
			FAppStyle::GetBrush(TEXT("Graph.ConnectorFeedback.OK")),
			FLinearColor::White,
			BindLabel);
	}
}

FReply SBindableValueDropTarget::HandleDropped(const FGeometry&, const FDragDropEvent& InEvent)
{
	const TOptional<FDropSource> ResolvedSource = ResolveDragSource(InEvent.GetOperation());

	bool bNeedsSubProperty = false;
	const UScriptStruct* SubPropertyStruct = nullptr;
	if (!ResolvedSource || !IsSourceCompatible(*ResolvedSource, bNeedsSubProperty, SubPropertyStruct))
	{
		return FReply::Unhandled();
	}
	
	const FDropSource& Source = *ResolvedSource;

	// A struct variable with only a compatible leaf: pop the (recursive) sub-property chooser instead of binding directly.
	if (bNeedsSubProperty)
	{
		ShowSubPropertyChooser(SubPropertyStruct, Source.Binding.SourceVariable, InEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}

	OnBindingDropped.ExecuteIfBound(Source.Binding);
	return FReply::Handled();
}

bool SBindableValueDropTarget::IsPropertyCompatibleWithTargetType(const FProperty* InProperty, const FAnimNextParamType& InTargetType)
{
	if (InProperty == nullptr)
	{
		return false;
	}
	
	const FAnimNextParamType LeafType = FAnimNextParamType::FromProperty(InProperty);
	return LeafType.IsValid() && FParamUtils::GetCompatibility(InTargetType, LeafType).IsCompatibleWithDataLoss();
}

void SBindableValueDropTarget::ShowSubPropertyChooser(const UScriptStruct* InSubPropertyStruct, const FAnimNextVariableReference& InDroppedVariable, const FVector2D& InScreenPosition)
{
	const FAnimNextParamType LocalTargetType = TargetType;
	const FAnimNextVariableReference DroppedVariable = InDroppedVariable;
	const FOnBindingDropped LocalOnBindingDropped = OnBindingDropped;

	// Custom struct field iterator for the sub-property (recursively) filters out incompatible leaf properties
	class FBindableSubPropertyFieldIterator : public PropertyViewer::IFieldIterator
	{
	public:
		explicit FBindableSubPropertyFieldIterator(const FAnimNextParamType& InTargetType) : TargetType(InTargetType) {}

		virtual TArray<FFieldVariant> GetFields(const UStruct* InStruct, const FName, const UStruct*) const override
		{
			TArray<FFieldVariant> Result;
			if (InStruct == nullptr)
			{
				return Result;
			}
			
			for (TFieldIterator<FProperty> It(InStruct); It; ++It)
			{
				FProperty* Property = *It;
				if (IsPropertyCompatibleWithTargetType(Property, TargetType))
				{
					Result.Emplace(Property);
					continue;
				}
				
				if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
				{
					if (FUtils::FindCompatibleStructProperty(StructProp->Struct, [this](const FAnimNextParamType& InLeafType)
					{
						return FParamUtils::GetCompatibility(TargetType, InLeafType).IsCompatibleWithDataLoss();
					}))
					{
						Result.Emplace(Property);
					}
				}
			}
			return Result;
		}
	
	private:
		FAnimNextParamType TargetType;
	};

	const TSharedRef<FBindableSubPropertyFieldIterator> FieldIterator = MakeShared<FBindableSubPropertyFieldIterator>(LocalTargetType);
	const TSharedRef<PropertyViewer::FFieldExpander_Default> FieldExpander = MakeShared<PropertyViewer::FFieldExpander_Default>();
	FieldExpander->SetExpandScriptStruct(true);

	const TSharedRef<PropertyViewer::SPropertyViewer> PropertyViewer =
		SNew(PropertyViewer::SPropertyViewer)
			.bShowSearchBox(true)
			.bSanitizeName(true)
			.FieldIterator(&FieldIterator.Get())
			.FieldExpander(&FieldExpander.Get())
			.OverrideIconColorSettings(FUtils::GetPinTypeFieldColorSettings())
			// Add trailing icon for sub-properties that would require type coercion for the target bindable-value
			.OnGetPostSlot_Lambda([LocalTargetType](PropertyViewer::SPropertyViewer::FHandle, TArrayView<const FFieldVariant> FieldPath) -> TSharedPtr<SWidget>
			{
				if (FieldPath.Num() == 0 || !LocalTargetType.IsValid())
				{
					return nullptr;
				}
				
				const FProperty* LeafProperty = FieldPath.Last().Get<FProperty>();
				if (LeafProperty == nullptr)
				{
					return nullptr;
				}
				
				// Trailing convert icon only when the leaf fits the target via data loss.
				auto IsLossyCoercion = [](const FAnimNextParamType& InTargetType, const FAnimNextParamType& InSourceType)
				{
					return InTargetType.IsValid() && InSourceType.IsValid() && FParamUtils::GetCompatibility(InTargetType, InSourceType).Compatibility == EParamCompatibility::Incompatible_DataLoss;
				};
				
				const FAnimNextParamType LeafType = FAnimNextParamType::FromProperty(LeafProperty);
				// Only a genuine data-loss coercion the project hasn't excluded from warnings (mirrors HandleDragEnter's
				// whole-value feedback, so e.g. a float <-> double exclusion suppresses the glyph here too).
				if (!IsLossyCoercion(LocalTargetType, LeafType)
					|| GetDefault<UUAFEditorProjectSettings>()->IsCoercionWarningExcluded(LocalTargetType.GetValueType(), LeafType.GetValueType()))
				{
					return nullptr;
				}

				return SNew(SBox)
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.f, 0.f, 6.f, 0.f))
					.ToolTipText(FText::Format(LOCTEXT("SubPropCoerceTooltip", "Converts {0} to {1} (possible data loss)"),
						FUtils::GetFriendlyTypeName(LeafType), FUtils::GetFriendlyTypeName(LocalTargetType)))
					[
						SNew(SImage)
						.DesiredSizeOverride(FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->GetMaxCharacterHeight(IDetailLayoutBuilder::GetDetailFont())))
						.Image(FAppStyle::GetBrush(TEXT("Icons.Convert")))
						.ColorAndOpacity(FSlateColor::UseForeground())
					];
			})
			.OnSelectionChanged_Lambda(
				// FieldIterator/FieldExpander are captured only to keep them alive for the menu's lifetime (SPropertyViewer holds raw pointers to them).
				[LocalOnBindingDropped, DroppedVariable, LocalTargetType, FieldIterator, FieldExpander]
				(PropertyViewer::SPropertyViewer::FHandle, TArrayView<const FFieldVariant> FieldPath, ESelectInfo::Type)
			{
				if (FieldPath.Num() == 0)
				{
					return;
				}
				// Only a compatible leaf binds; selecting an intermediate struct node is ignored (expand further).
				const FProperty* LeafProperty = FieldPath.Last().Get<FProperty>();
				if (!IsPropertyCompatibleWithTargetType(LeafProperty, LocalTargetType))
				{
					return;
				}

				FUAFPropertyBinding NewBinding;
				NewBinding.SourceType = EUAFBindingSourceType::SubProperty;
				NewBinding.SourceVariable = DroppedVariable;
				for (const FFieldVariant& Field : FieldPath)
				{
					if (const FProperty* Segment = Field.Get<FProperty>())
					{
						NewBinding.SubPropertyPath.AddPathSegment(Segment->GetFName());
					}
				}
				
				LocalOnBindingDropped.ExecuteIfBound(NewBinding);
				FSlateApplication::Get().DismissAllMenus();
			});

	const UUAFRigVMAsset* SourceOwningAsset = Cast<UUAFRigVMAsset>(DroppedVariable.GetObject());
	const FText DroppedVariableName = FText::FromName(DroppedVariable.GetName());
	// Qualify a cross-asset source as "OwningAsset::Name" so it shows its owning asset.
	const FText ContainerLabel = (SourceOwningAsset != nullptr && SourceOwningAsset != UsingAsset.Get())
		? FText::Format(LOCTEXT("DropSourceQualifiedName", "{0}::{1}"), FText::FromString(SourceOwningAsset->GetName()), DroppedVariableName)
		: DroppedVariableName;
	PropertyViewer->AddContainer(InSubPropertyStruct, ContainerLabel);

	const TSharedRef<SWidget> Chooser =
		SNew(SBox)
		.WidthOverride(360.f)
		.HeightOverride(400.f)
		[
			PropertyViewer
		];

	FSlateApplication::Get().PushMenu(AsShared(), FWidgetPath(), Chooser, InScreenPosition, FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu));
}

}

#undef LOCTEXT_NAMESPACE
