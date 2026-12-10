// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/Graph/MovieGraphOperatorNodeCustomization.h"

#include "Algo/RemoveIf.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EdGraphSchema_K2.h"
#include "Graph/MovieEdGraphNode.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/Nodes/MovieGraphComparisonNodes.h"
#include "Graph/Nodes/MovieGraphOperatorNode.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "PropertyBagDetails.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "SPinTypeSelector.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MoviePipelineEditor"

namespace UE::MovieRenderPipelineEditor::OperatorNodeCustomization::Private
{
	/** Adds a Data Type picker that only offers the types the comparison node supports. */
	void AddDataTypeRow(IDetailLayoutBuilder& InDetailBuilder, UMovieGraphComparisonNode* InComparisonNode)
	{
		const TWeakObjectPtr<UMovieGraphComparisonNode> WeakNode(InComparisonNode);
		const TSharedRef<IPropertyUtilities> PropertyUtilities = InDetailBuilder.GetPropertyUtilities();

		auto GetFilteredTypeTree = [WeakNode](TArray<TSharedPtr<UEdGraphSchema_K2::FPinTypeTreeInfo>>& TypeTree, ETypeTreeFilter TypeTreeFilter)
		{
			const UMovieGraphComparisonNode* Node = WeakNode.Get();
			if (!Node)
			{
				TypeTree.Reset();
				return;
			}

			GetDefault<UPropertyBagSchema>()->GetVariableTypeTree(TypeTree, TypeTreeFilter);

			constexpr bool bForceLoadSubCategoryObject = false;
			auto IsTypeAllowed = [Node](const TSharedPtr<UEdGraphSchema_K2::FPinTypeTreeInfo>& InTypeInfo)
			{
				if (!InTypeInfo.IsValid())
				{
					return false;
				}

				// An enum asset that isn't loaded yet has no subcategory object, so its pin type would otherwise look like a plain Byte
				const FEdGraphPinType& PinType = InTypeInfo->GetPinType(bForceLoadSubCategoryObject);
				if (!PinType.PinSubCategoryObject.IsValid() && InTypeInfo->GetCachedAssetData().IsValid())
				{
					const bool bIsEnumCategory = (PinType.PinCategory == UEdGraphSchema_K2::PC_Byte) || (PinType.PinCategory == UEdGraphSchema_K2::PC_Enum);
					return bIsEnumCategory && Node->IsDataTypeSupported(EMovieGraphValueType::Enum);
				}

				return Node->IsDataTypeSupported(UMoviePipelineEdGraphNodeBase::GetValueTypeFromPinType(PinType));
			};

			// Enums are listed as children of the Enum category; keep the category if the type is allowed, and filter its children
			TypeTree.SetNum(Algo::StableRemoveIf(TypeTree, [&IsTypeAllowed](const TSharedPtr<UEdGraphSchema_K2::FPinTypeTreeInfo>& InTypeInfo) { return !IsTypeAllowed(InTypeInfo); }));
			for (const TSharedPtr<UEdGraphSchema_K2::FPinTypeTreeInfo>& TypeInfo : TypeTree)
			{
				TypeInfo->Children.SetNum(Algo::StableRemoveIf(TypeInfo->Children, [&IsTypeAllowed](const TSharedPtr<UEdGraphSchema_K2::FPinTypeTreeInfo>& InChild) { return !IsTypeAllowed(InChild); }));
			}
		};

		IDetailCategoryBuilder& ComparisonCategory = InDetailBuilder.EditCategory("Comparison", LOCTEXT("ComparisonCategory", "Comparison"), ECategoryPriority::Important);
		ComparisonCategory.AddCustomRow(LOCTEXT("DataTypeFilterString", "Data Type"))
		.NameContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("DataType", "Data Type"))
			.ToolTipText(LOCTEXT("DataType_Tooltip", "The type of the values being compared. Changing it converts the values set on the node where possible (otherwise resets them) and breaks connections that no longer match."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		.ValueContent()
		[
			SNew(SBox)
			.Padding(5, 0, 0, 0)
			[
				SNew(SPinTypeSelector, FGetPinTypeTree::CreateLambda(GetFilteredTypeTree))
				.TargetPinType_Lambda([WeakNode]()
				{
					// The SPinTypeSelector popup might outlive this details view, so the node could be invalid
					const UMovieGraphComparisonNode* Node = WeakNode.Get();
					if (!Node)
					{
						return FEdGraphPinType();
					}

					constexpr bool bIsBranch = false;
					constexpr bool bIsWildcard = false;
					return UMoviePipelineEdGraphNodeBase::GetPinType(Node->GetDataType(), bIsBranch, bIsWildcard, Node->GetDataTypeObject());
				})
				.OnPinTypeChanged_Lambda([WeakNode, PropertyUtilities](const FEdGraphPinType& InPinType)
				{
					if (UMovieGraphComparisonNode* Node = WeakNode.Get())
					{
						const FScopedTransaction Transaction(LOCTEXT("SetComparisonDataType_Transaction", "Set Comparison Data Type"));
						Node->SetDataType(UMoviePipelineEdGraphNodeBase::GetValueTypeFromPinType(InPinType), InPinType.PinSubCategoryObject.Get());

						// The operand rows are rebuilt for the new type
						PropertyUtilities->ForceRefresh();
					}
				})
				.Schema(GetDefault<UPropertyBagSchema>())
				.bAllowArrays(false)
				.TypeTreeFilter(ETypeTreeFilter::None)
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
		];
	}
}

TSharedRef<IDetailCustomization> FMovieGraphOperatorNodeCustomization::MakeInstance()
{
	return MakeShared<FMovieGraphOperatorNodeCustomization>();
}

void FMovieGraphOperatorNodeCustomization::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	CustomizeDetails(*DetailBuilder);
}

void FMovieGraphOperatorNodeCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	using namespace UE::MovieRenderPipelineEditor::OperatorNodeCustomization::Private;

	// The operand containers are instanced objects; editing them as a raw array would allow clearing or replacing them
	const TSharedRef<IPropertyHandle> OperandsHandle = DetailBuilder.GetProperty(UMovieGraphOperatorNode::GetOperandsPropertyName(), UMovieGraphOperatorNode::StaticClass());
	DetailBuilder.HideProperty(OperandsHandle);

	const TArray<TWeakObjectPtr<UMovieGraphOperatorNode>> OperatorNodes = DetailBuilder.GetObjectsOfTypeBeingCustomized<UMovieGraphOperatorNode>();
	if ((OperatorNodes.Num() != 1) || !OperatorNodes[0].IsValid())
	{
		// Operand counts and comparison types can differ between nodes; these rows require one selected operator.
		return;
	}

	UMovieGraphOperatorNode* OperatorNode = OperatorNodes[0].Get();
	if (UMovieGraphComparisonNode* ComparisonNode = Cast<UMovieGraphComparisonNode>(OperatorNode))
	{
		AddDataTypeRow(DetailBuilder, ComparisonNode);
	}

	const TSharedPtr<IPropertyHandleArray> OperandsArrayHandle = OperandsHandle->AsArray();
	uint32 NumOperands = 0;
	if (!OperandsArrayHandle.IsValid() || (OperandsArrayHandle->GetNumElements(NumOperands) != FPropertyAccess::Success))
	{
		return;
	}

	// The Add Input and Remove Input actions change the operands without going through this details view, so rebuild the rows when the count changes
	if (OperatorNode->HasVariableNumOperands())
	{
		const TWeakPtr<IPropertyUtilities> WeakPropertyUtilities = DetailBuilder.GetPropertyUtilities();
		OperatorNode->OnNodeChangedDelegate.AddSPLambda(this, [WeakPropertyUtilities, NumOperands](const UMovieGraphNode* InChangedNode)
		{
			const UMovieGraphOperatorNode* ChangedOperatorNode = Cast<UMovieGraphOperatorNode>(InChangedNode);
			const TSharedPtr<IPropertyUtilities> PropertyUtilities = WeakPropertyUtilities.Pin();
			if (ChangedOperatorNode && PropertyUtilities && (ChangedOperatorNode->GetNumOperands() != static_cast<int32>(NumOperands)))
			{
				PropertyUtilities->RequestForceRefresh();
			}
		});
	}

	IDetailCategoryBuilder& InputsCategory = DetailBuilder.EditCategory("Inputs", LOCTEXT("InputsCategory", "Inputs"), ECategoryPriority::Important);
	const TWeakObjectPtr<UMovieGraphOperatorNode> WeakNode(OperatorNode);

	for (uint32 OperandIndex = 0; OperandIndex < NumOperands; ++OperandIndex)
	{
		const TSharedRef<IPropertyHandle> OperandHandle = OperandsArrayHandle->GetElement(OperandIndex);
		// These nested members are protected, so property handles must use their reflected names rather than GET_MEMBER_NAME_CHECKED.
		const TSharedPtr<IPropertyHandle> ContainerHandle = OperandHandle->GetChildHandle("MultiValueContainer");
		const TSharedPtr<IPropertyHandle> ValuesHandle = ContainerHandle.IsValid() ? ContainerHandle->GetChildHandle("Values") : nullptr;
		if (!ValuesHandle.IsValid())
		{
			continue;
		}

		// A connected input gets its value from the connection, so the value set on the node isn't used
		const FName PinName = OperatorNode->GetOperandPinName(static_cast<int32>(OperandIndex));
		IDetailPropertyRow& OperandRow = InputsCategory.AddProperty(ValuesHandle);
		OperandRow.ShouldAutoExpand(true);
		OperandRow.IsEnabled(TAttribute<bool>::CreateLambda([WeakNode, PinName]()
		{
			const UMovieGraphOperatorNode* Node = WeakNode.Get();
			const UMovieGraphPin* Pin = Node ? Node->GetInputPin(PinName, EMovieGraphPinQueryRequirement::BuiltIn) : nullptr;
			return !Pin || !Pin->IsConnected();
		}));
	}
}

#undef LOCTEXT_NAMESPACE
