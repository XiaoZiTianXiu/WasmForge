// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialGraphConnectionDrawingPolicy.h"

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "GraphEditorSettings.h"
#include "Layout/ArrangedWidget.h"
#include "MaterialGraph/MaterialGraph.h"
#include "MaterialGraph/MaterialGraphSchema.h"
#include "MaterialGraph/MaterialShaderValueTypeObject.h"
#include "MaterialGraphNode_Knot.h"
#include "Math/Color.h"
#include "SGraphPin.h"
#include "Shader/ShaderTypes.h"
#include "Templates/Casts.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "MaterialEditor/SGraphSubstrateMaterial.h"
#include "Widgets/SToolTip.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

class FSlateRect;

/////////////////////////////////////////////////////
// FMaterialGraphConnectionDrawingPolicy

FMaterialGraphConnectionDrawingPolicy::FMaterialGraphConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float ZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj)
	: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, ZoomFactor, InClippingRect, InDrawElements)
	, MaterialGraph(CastChecked<UMaterialGraph>(InGraphObj))
	, MaterialGraphSchema(CastChecked<UMaterialGraphSchema>(InGraphObj->GetSchema()))
{
	// Don't want to draw ending arrowheads
	ArrowImage = nullptr;
	ArrowRadius = FVector2f::ZeroVector;

	// Still need to be able to perceive the graph while dragging connectors, esp over comment boxes
	HoverDeemphasisDarkFraction = 0.4f;
}

bool FMaterialGraphConnectionDrawingPolicy::FindPinCenter(UEdGraphPin* Pin, FVector2f& OutCenter) const
{
	if (const TSharedPtr<SGraphPin>* pPinWidget = PinToPinWidgetMap.Find(Pin))
	{
		if (FArrangedWidget* pPinEntry = PinGeometries->Find((*pPinWidget).ToSharedRef()))
		{
			OutCenter = FGeometryHelper::CenterOf(pPinEntry->Geometry);
			return true;
		}
	}

	return false;
}

bool FMaterialGraphConnectionDrawingPolicy::GetAverageConnectedPosition(class UMaterialGraphNode_Knot* Knot, EEdGraphPinDirection Direction, FVector2f& OutPos) const
{
	FVector2f Result = FVector2f::ZeroVector;
	int32 ResultCount = 0;

	UEdGraphPin* Pin = (Direction == EGPD_Input) ? Knot->GetInputPin() : Knot->GetOutputPin();
	for (UEdGraphPin* LinkedPin : Pin->LinkedTo)
	{
		FVector2f CenterPoint;
		if (FindPinCenter(LinkedPin, /*out*/ CenterPoint))
		{
			Result += CenterPoint;
			ResultCount++;
		}
	}

	if (ResultCount > 0)
	{
		OutPos = Result * (1.0f / static_cast<float>(ResultCount));
		return true;
	}
	else
	{
		return false;
	}
}

bool FMaterialGraphConnectionDrawingPolicy::ShouldChangeTangentForKnot(UMaterialGraphNode_Knot* Knot)
{
	if (bool* pResult = KnotToReversedDirectionMap.Find(Knot))
	{
		return *pResult;
	}
	else
	{
		bool bPinReversed = false;

		FVector2f AverageLeftPin;
		FVector2f AverageRightPin;
		FVector2f CenterPin;
		bool bCenterValid = FindPinCenter(Knot->GetOutputPin(), /*out*/ CenterPin);
		bool bLeftValid = GetAverageConnectedPosition(Knot, EGPD_Input, /*out*/ AverageLeftPin);
		bool bRightValid = GetAverageConnectedPosition(Knot, EGPD_Output, /*out*/ AverageRightPin);

		if (bLeftValid && bRightValid)
		{
			bPinReversed = AverageRightPin.X < AverageLeftPin.X;
		}
		else if (bCenterValid)
		{
			if (bLeftValid)
			{
				bPinReversed = CenterPin.X < AverageLeftPin.X;
			}
			else if (bRightValid)
			{
				bPinReversed = AverageRightPin.X < CenterPin.X;
			}
		}

		KnotToReversedDirectionMap.Add(Knot, bPinReversed);

		return bPinReversed;
	}
}

void FMaterialGraphConnectionDrawingPolicy::DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, /*inout*/ FConnectionParams& Params)
{
	Params.AssociatedPin1 = OutputPin;
	Params.AssociatedPin2 = InputPin;
	Params.WireColor = MaterialGraphSchema->ActivePinColor;

	if (Substrate::IsSubstrateEnabled() && (FSubstrateWidget::HasOutputSubstrateType(OutputPin) || FSubstrateWidget::HasInputSubstrateType(InputPin) || FSubstrateWidget::HasInputSubstrateType(OutputPin)))
	{
		Params.WireColor = FSubstrateWidget::GetConnectionColor();
	}

	bool bInactivePin = false;
	bool bExecPin = false;

	// Have to consider both pins as the input will be an 'output' when previewing a connection
	if (OutputPin)
	{
		if (!MaterialGraph->IsInputActive(OutputPin))
		{
			bInactivePin = true;
		}

		if (OutputPin->PinType.PinCategory == UMaterialGraphSchema::PC_Exec)
		{
			bExecPin = true;
		}

		UEdGraphNode* OutputNode = OutputPin->GetOwningNode();
		if (UMaterialGraphNode_Knot* OutputKnotNode = Cast<UMaterialGraphNode_Knot>(OutputNode))
		{
			if (ShouldChangeTangentForKnot(OutputKnotNode))
			{
				Params.StartDirection = EGPD_Input;
			}
		}
		else if (!OutputNode->IsNodeEnabled() || OutputNode->IsDisplayAsDisabledForced() || OutputNode->IsNodeUnrelated())
		{
			bInactivePin = true;
		}
	}
	if (InputPin)
	{
		if (!MaterialGraph->IsInputActive(InputPin))
		{
			bInactivePin = true;
		}

		if (InputPin->PinType.PinCategory == UMaterialGraphSchema::PC_Exec)
		{
			bExecPin = true;
		}

		UEdGraphNode* InputNode = InputPin->GetOwningNode();
		if (UMaterialGraphNode_Knot* InputKnotNode = Cast<UMaterialGraphNode_Knot>(InputNode))
		{
			if (ShouldChangeTangentForKnot(InputKnotNode))
			{
				Params.EndDirection = EGPD_Output;
			}
		}
		else if (!InputNode->IsNodeEnabled() || InputNode->IsDisplayAsDisabledForced() || InputNode->IsNodeUnrelated())
		{
			bInactivePin = true;
		}
	}

	if (bInactivePin)
	{
		Params.WireColor = MaterialGraphSchema->InactivePinColor;
	}
	else if (bExecPin)
	{
		Params.WireColor = Settings->ExecutionPinTypeColor;
		Params.WireThickness = Settings->DefaultExecutionWireThickness;
	}
	else if (InputPin)
	{
		if (const UMaterialShaderValueTypeObject* ValueTypeObj = Cast<UMaterialShaderValueTypeObject>(InputPin->PinType.PinSubCategoryObject.Get()))
		{
			Params.WireColor = UMaterialGraphSchema::GetColorForConnectionType(ValueTypeObj->ValueType, ValueTypeObj->bIsHalf);
		}
	}

	ApplyWireThicknessFromColorAlpha(/*inout*/ Params, Settings->bMaterialGraphAlphaAsWireThickness);

	const bool bDeemphasizeUnhoveredPins = HoveredPins.Num() > 0;
	if (bDeemphasizeUnhoveredPins)
	{
		ApplyHoverDeemphasis(OutputPin, InputPin, /*inout*/ Params.WireThickness, /*inout*/ Params.WireColor);
	}
}

// Maps the pin's resolved shader value type (and the analyzer's half/full decision, when present) to a short
// HLSL-style type name such as "float3", "half3", "double", "int4".  Returns an empty FText for non-primitive
// types (Struct / Object / Any / Void), matrices, and the polymorphic Numeric* types, or the legacy translator
// which lacks value type classification.
static FText GetPinPrimitiveTypeShortName(const UEdGraphPin* Pin)
{
	if (!Pin)
	{
		return FText::GetEmpty();
	}

	using namespace UE::Shader;

	const UMaterialShaderValueTypeObject* ValueTypeObj = Cast<UMaterialShaderValueTypeObject>(Pin->PinType.PinSubCategoryObject.Get());
	if (!ValueTypeObj)
	{
		return FText::GetEmpty();
	}

	const FValueTypeDescription& TypeDesc = GetValueTypeDescription(ValueTypeObj->ValueType);

	// Restrict to scalar/vector primitive shapes (1-4 components). Skip matrices, structs, objects, void.
	if (TypeDesc.NumComponents < 1 || TypeDesc.NumComponents > 4)
	{
		return FText::GetEmpty();
	}

	const TCHAR* BaseName = nullptr;
	switch (TypeDesc.ComponentType)
	{
		case EValueComponentType::Float:
			BaseName = ValueTypeObj->bIsHalf ? TEXT("half") : TEXT("float");
			break;
		case EValueComponentType::Double:
			BaseName = TEXT("double");
			break;
		case EValueComponentType::Int:
			BaseName = TEXT("int");
			break;
		case EValueComponentType::Bool:
			BaseName = TEXT("bool");
			break;
		default:
			// Void / Numeric (polymorphic) don't have a concrete short label to show.
			return FText::GetEmpty();
	}

	if (TypeDesc.NumComponents == 1)
	{
		// Surround type name in parentheses.
		return FText::FromString(FString::Printf(TEXT("(%s)"), BaseName));
	}
	return FText::FromString(FString::Printf(TEXT("(%s%d)"), BaseName, TypeDesc.NumComponents));
}

TSharedPtr<IToolTip> FMaterialGraphConnectionDrawingPolicy::GetConnectionToolTip(const SGraphPanel& GraphPanel,	const FGraphSplineOverlapResult& OverlapData) const
{
	TSharedPtr<SGraphPin> Pin1Widget;
	TSharedPtr<SGraphPin> Pin2Widget;
	OverlapData.GetPinWidgets(GraphPanel, Pin1Widget, Pin2Widget);

	if (!Pin1Widget || !Pin2Widget)
	{
		return FConnectionDrawingPolicy::GetConnectionToolTip(GraphPanel, OverlapData);
	}

	FText LeftNodeTitle, LeftPinName;
	FText RightNodeTitle, RightPinName;
	GetPinTooltipInfo(Pin1Widget, LeftNodeTitle, LeftPinName);
	GetPinTooltipInfo(Pin2Widget, RightNodeTitle, RightPinName);

	const FText LeftNodeTitleWithArrow = FText::Format(NSLOCTEXT("Unreal", "PinConnectionTooltipLeftNodeTitle", "<< {0}"), LeftNodeTitle);
	const FText RightPinNameWithArrow = FText::Format(NSLOCTEXT("Unreal", "PinConnectionTooltipRightPinName", "{0} >>"), RightPinName);

	// Only display the type label on the output side to reduce clutter, as the type is generally the same on both ends.
	const UEdGraphPin* Pin1Obj = Pin1Widget->GetPinObj();
	const UEdGraphPin* Pin2Obj = Pin2Widget->GetPinObj();
	const FText LeftTypeName  = (Pin1Obj && Pin1Obj->Direction == EGPD_Output) ? GetPinPrimitiveTypeShortName(Pin1Obj) : FText::GetEmpty();
	const FText RightTypeName = (Pin2Obj && Pin2Obj->Direction == EGPD_Output) ? GetPinPrimitiveTypeShortName(Pin2Obj) : FText::GetEmpty();

	// User-configurable from Editor Preferences -> Content Editors -> Graph Editor -> Pin Colors -> Material Tooltip Type Name Color.
	const FSlateColor TypeNameColor(GetDefault<UGraphEditorSettings>()->MaterialTooltipTypeNameColor);

	// Each box is a small vertical stack: node title row on top, then a pin name + type row underneath.  This is done to
	// allow the type label to right justify on the same row as the pin name, without needing to add an additional row or
	// increase the overall width of the tooltip box, usually keeping the box the same size despite including more info.
	// (A previous version used two 2-line text boxes, but that didn't allow independent justification or color for the type).
	return SNew(SToolTip)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			// HAlign_Fill is set on both per-pin slots so each side inherits the outer SVerticalBox's full width
			// (= max of both children's desired widths).  This is required so right justification occurs against the
			// entire width of the two boxes, instead of the width of each individual box.
			.HAlign(HAlign_Fill)
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 5.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
						.Margin(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						.Justification(ETextJustify::Left)
						.Text(LeftNodeTitleWithArrow)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
							.Margin(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							.Justification(ETextJustify::Left)
							.Text(LeftPinName)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.HAlign(HAlign_Right)
					// Zero out the gap padding when there's no type name.
					.Padding(FMargin(LeftTypeName.IsEmpty() ? 0.0f : 10.0f, 0.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
							.Justification(ETextJustify::Right)
							.ColorAndOpacity(TypeNameColor)
							.Text(LeftTypeName)
					]
				]
			]
			+ SVerticalBox::Slot()
			.HAlign(HAlign_Fill)
			.AutoHeight()
			.Padding(0.0f, 5.0f, 0.0f, 0.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
						.Margin(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
						.Justification(ETextJustify::Right)
						.Text(RightNodeTitle)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					// Mirror of the left side: the type label sits on the outer edge (away from the
					// connection-direction arrow), and the pin name aligns with the node title above it
					// via a FillWidth Right-aligned slot.
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					// Zero out the gap padding when there's no type name.
					.Padding(FMargin(0.0f, 0.0f, RightTypeName.IsEmpty() ? 0.0f : 10.0f, 0.0f))
					[
						SNew(STextBlock)
							.Justification(ETextJustify::Left)
							.ColorAndOpacity(TypeNameColor)
							.Text(RightTypeName)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.HAlign(HAlign_Right)
					[
						SNew(STextBlock)
							.Margin(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
							.Justification(ETextJustify::Right)
							.Text(RightPinNameWithArrow)
					]
				]
			]
		];
}

void FMaterialGraphConnectionDrawingPolicy::GetPinTooltipInfo(const TSharedPtr<SGraphPin>& PinWidget, FText& OutNodeTitle, FText& OutPinName) const
{
	const UEdGraphPin* PinObj = PinWidget->GetPinObj();
	const UEdGraphNode* EdNode = PinObj->GetOwningNode();
	 
	FString NodeTitle = EdNode->GetNodeTitle(ENodeTitleType::ListView).ToString();
	NodeTitle.RemoveFromStart(TEXT("Material Expression "));
	
	if (EdNode->GetCanRenameNode())
	{
		FText NodeEditableName = EdNode->GetNodeTitle(ENodeTitleType::EditableTitle);
		NodeTitle = NodeTitle + TEXT(" (") + NodeEditableName.ToString() + TEXT(")");
	}

	OutNodeTitle = FText::FromString(NodeTitle);
	OutPinName = PinObj->GetDisplayName().IsEmptyOrWhitespace() ? FText::FromName(PinObj->PinName) : PinObj->GetDisplayName();
}

FConnectionDrawingPolicy* FMaterialEditorGraphPinConnectionFactory::CreateConnectionPolicy(const UEdGraphSchema* Schema, int32 InBackLayerID, int32 InFrontLayerID, float ZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj) const
{
	if (Schema->IsA(UMaterialGraphSchema::StaticClass()))
	{
		return new FMaterialGraphConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, ZoomFactor, InClippingRect, InDrawElements, InGraphObj);
	}
	return nullptr;
}
