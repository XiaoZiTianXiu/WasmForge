// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyGraphView/StateTreeHierarchyGraphSchema.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphNode_State.h"
#include "EdGraph/EdGraphPin.h"
#include "ConnectionDrawingPolicy.h"
#include "Rendering/DrawElements.h"
#include "StateTreeEditorStyle.h"

#define LOCTEXT_NAMESPACE "StateTreeHierarchyGraphSchema"

namespace UE::StateTree::Editor::GraphView::Private
{

static TAutoConsoleVariable<bool> CVarStateTreeHierarchyGraphUseOrthogonalConnections(
	TEXT("StateTree.Editor.HierarchyGraph.UseOrthogonalConnections"),
	true,
	TEXT("When true, hierarchy graph transitions are drawn as orthogonal lines. When false, the default bezier spline policy is used."));

// Outward edge normal (a screen-space direction) for a transition pin, derived from its node-local location.
// Returns zero if the pin's node/edge can't be determined.
FVector2f GetTransitionPinEdgeNormal(const UEdGraphPin* Pin)
{
	if (Pin)
	{
		if (const UHierarchyGraphNode_State* Node = Cast<UHierarchyGraphNode_State>(Pin->GetOwningNode()))
		{
			const FIntPoint Location = Node->GetTransitionPinLocation(Pin->PersistentGuid, Pin->Direction);
			if (Location.X >= Node->NodeWidth) // right edge
			{
				return FVector2f(1.0f, 0.0f);
			}
			if (Location.X <= 0) // left edge
			{
				return FVector2f(-1.0f, 0.0f);
			}
			if (Location.Y <= 0) // top edge
			{
				return FVector2f(0.0f, -1.0f);
			}
			if (Location.Y >= Node->NodeHeight) // bottom edge
			{
				return FVector2f(0.0f, 1.0f);
			}
		}
	}
	return FVector2f::ZeroVector;
}

// Draws transition connections as orthogonal "grid" lines: each end leaves/enters perpendicular to its pin's edge,
// with a right-angle jog in between, and an arrowhead at the target pin. Replaces the default bezier spline.
class FHierarchyGraphConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
private:
	using Super = FConnectionDrawingPolicy;

public:
	FHierarchyGraphConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements)
		: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements)
	{
	}

	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, /*inout*/ FConnectionParams& Params) override
	{
		Super::DetermineWiringStyle(OutputPin, InputPin, Params);

		const static FLinearColor TransitionColor = FStateTreeEditorStyle::Get().GetColor("Colors.StateTransition");
		Params.WireColor = TransitionColor;
	}

	virtual void DrawSplineWithArrow(const FGeometry& StartGeom, const FGeometry& EndGeom, const FConnectionParams& Params) override
	{
		DrawOrthogonalConnection(FGeometryHelper::CenterOf(StartGeom), FGeometryHelper::CenterOf(EndGeom), Params);
	}

private:
	// Draws a straight segment using the engine's draw-space spline path (equal endpoint tangents == straight line),
	// which keeps the absolute-coordinate handling identical to the default policy.
	void DrawStraightSegment(const FVector2f& A, const FVector2f& B, const FConnectionParams& Params)
	{
		const FVector2f Tangent = B - A;
		FSlateDrawElement::MakeDrawSpaceSpline(
			DrawElementsList,
			WireLayerID,
			A, Tangent,
			B, Tangent,
			Params.WireThickness,
			ESlateDrawEffect::None,
			Params.WireColor);
	}

	void DrawOrthogonalConnection(const FVector2f& StartPoint, const FVector2f& EndPoint, const FConnectionParams& Params)
	{
		const FVector2f SourceNormal = Private::GetTransitionPinEdgeNormal(Params.AssociatedPin1);
		const FVector2f TargetNormal = Private::GetTransitionPinEdgeNormal(Params.AssociatedPin2);
		const float StubLength = 4.0f * ZoomFactor;

		TArray<FVector2f, TInlineAllocator<6>> Points;
		Points.Add(StartPoint);

		if (SourceNormal.IsZero() || TargetNormal.IsZero())
		{
			// Fallback when an edge can't be determined: a simple horizontal-vertical-horizontal route.
			const float MidX = (StartPoint.X + EndPoint.X) * 0.5f;
			Points.Add(FVector2f(MidX, StartPoint.Y));
			Points.Add(FVector2f(MidX, EndPoint.Y));
		}
		else
		{
			// Exit/enter perpendicular to each pin, then jog along the free axis at the midpoint.
			const FVector2f StartStub = StartPoint + SourceNormal * StubLength;
			const FVector2f EndStub = EndPoint + TargetNormal * StubLength;
			Points.Add(StartStub);
			if (!FMath::IsNearlyZero(SourceNormal.X))
			{
				const float MidX = (StartStub.X + EndStub.X) * 0.5f;
				Points.Add(FVector2f(MidX, StartStub.Y));
				Points.Add(FVector2f(MidX, EndStub.Y));
			}
			else
			{
				const float MidY = (StartStub.Y + EndStub.Y) * 0.5f;
				Points.Add(FVector2f(StartStub.X, MidY));
				Points.Add(FVector2f(EndStub.X, MidY));
			}
			Points.Add(EndStub);
		}

		Points.Add(EndPoint);

		for (int32 Index = 0; Index + 1 < Points.Num(); ++Index)
		{
			DrawStraightSegment(Points[Index], Points[Index + 1], Params);
		}

		// Arrowhead at the target pin, oriented along the final (entering) segment.
		if (ArrowImage != nullptr && Points.Num() >= 2)
		{
			const FVector2f ArrowDirection = (Points.Last() - Points.Last(1)).GetSafeNormal();
			const double AngleInRadians = FMath::Atan2(ArrowDirection.Y, ArrowDirection.X);
			const FVector2f ArrowDrawPos = EndPoint - ArrowRadius;
			FSlateDrawElement::MakeRotatedBox(
				DrawElementsList,
				ArrowLayerID,
				FPaintGeometry(ArrowDrawPos, ArrowImage->ImageSize * ZoomFactor, ZoomFactor),
				ArrowImage,
				ESlateDrawEffect::None,
				static_cast<float>(AngleInRadians),
				TOptional<FVector2f>(),
				FSlateDrawElement::RelativeToElement,
				Params.WireColor);
		}
	}
};

} //namespace UE::StateTree::Editor::GraphView::Private

namespace UE::StateTree::Editor::GraphView
{

FLinearColor UHierarchyGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	if (PinType.PinCategory == PC_Link)
	{
		return FLinearColor(0.0f, 0.5f, 1.0f);
	}
	else if (PinType.PinCategory == PC_Transition)
	{
		const static FLinearColor TransitionColor = FStateTreeEditorStyle::Get().GetColor("Colors.StateTransition");
		return TransitionColor;
	}
	return Super::GetPinTypeColor(PinType);
}

const FPinConnectionResponse UHierarchyGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	// Links and transition are readonly; manual editing is not allowed.
	return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("ConnectionsNotEditable", "Connections are managed automatically and cannot be edited."));
}

FConnectionDrawingPolicy* UHierarchyGraphSchema::CreateConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj) const
{
	const bool bUseStraighLineDrawingPolicy = Private::CVarStateTreeHierarchyGraphUseOrthogonalConnections.GetValueOnGameThread();
	return bUseStraighLineDrawingPolicy
		? new Private::FHierarchyGraphConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements)
		: Super::CreateConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements, InGraphObj);
}

} //namespace UE::StateTree::Editor::GraphView

#undef LOCTEXT_NAMESPACE
