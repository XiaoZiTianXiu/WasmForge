// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/UnrealCanvasFaceTileBuilder.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasBoardSaveQueue.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasPinControlSpec.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasRunLauncher.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SUnrealCanvasParamControl.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasFaceTileBuilder"

namespace UnrealCanvasFaceDefs
{
	/** Longest edge a tile's preview decodes to when the arrangement could not be solved -- the same
	 *  fallback the node body uses, for the same reason: a couple of hundred pixels is what a tile is. */
	static constexpr int32 FallbackTileDim = 256;

	/** Inner padding of a tile's frame. Small: a face is mostly tiles, and every pixel spent on chrome
	 *  is one the preview does not get. */
	static const FMargin TilePadding(3.f);
}

FUnrealCanvasFaceTileBuilder::FUnrealCanvasFaceTileBuilder(
	const FUnrealCanvasFace& InFace,
	FVector2f InBodySize,
	TSharedPtr<FUnrealCanvasBoardDoc> InParentDoc,
	FString InParentNodeId)
	: Face(InFace)
	, BodySize(InBodySize)
	, ParentDoc(MoveTemp(InParentDoc))
	, ParentNodeId(MoveTemp(InParentNodeId))
{
	if (Face.Layout.IsValid())
	{
		// Only to size the previews -- see BodySize. The arrangement is solved by the panel against the
		// geometry it is actually handed, which is the body rather than the node and is known only once
		// Slate lays it out.
		LeafBoxes = Face.SolveLeafBoxes(BodySize.X, BodySize.Y, UnrealCanvasFace::TileGap);
	}
}

TSharedRef<SWidget> FUnrealCanvasFaceTileBuilder::MakeLeafWidget(const FUnrealCanvasFaceTileRef& Ref) const
{
	if (Ref.Kind == EUnrealCanvasFaceRefKind::Preview)
	{
		return MakePreviewTile(Ref.Id);
	}

	if (Ref.Kind == EUnrealCanvasFaceRefKind::Trigger)
	{
		return MakeTriggerTile();
	}

	if (const FUnrealCanvasFaceTile* Tile = Face.FindPlacedTile(Ref.Id))
	{
		return MakeNodeTile(*Tile);
	}

	// A layout leaf pointing at an entry that is no longer placed: it still occupies its slot, at its
	// authored size, but has no tile to draw in it. That split is the web's too -- sizing reads every
	// exposed entry, content reads only the placed ones -- and the empty frame keeps the arrangement
	// honest rather than reflowing the whole face around a document inconsistency. (The web DOES prune,
	// but on liveness: an inner node severed by a model change, which is a runtime state, not this.)
	return SNew(SBorder)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceTileEmpty")))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(UnrealCanvasFaceDefs::TilePadding);
}

FString FUnrealCanvasFaceTileBuilder::DisplayNameFor(const FUnrealCanvasFaceTileRef& Ref) const
{
	if (Ref.Kind == EUnrealCanvasFaceRefKind::Trigger)
	{
		return TEXT("Generate");
	}

	if (Ref.Kind == EUnrealCanvasFaceRefKind::Preview)
	{
		return Ref.Id;
	}

	if (const FUnrealCanvasFaceTile* Tile = Face.FindPlacedTile(Ref.Id))
	{
		if (!Tile->Label.IsEmpty())
		{
			return Tile->Label;
		}
	}

	if (ChildDoc.IsValid())
	{
		if (const TSharedPtr<FJsonObject> InnerNode = ChildDoc->FindNodeById(Ref.Id))
		{
			FString InnerName;
			if (InnerNode->TryGetStringField(TEXT("name"), InnerName) && !InnerName.IsEmpty())
			{
				return InnerName;
			}
		}
	}

	return Ref.Id;
}

TSharedRef<SWidget> FUnrealCanvasFaceTileBuilder::MakeTriggerTile() const
{
	// Captured by value rather than through `this`. A tile outlives nothing in particular -- the host
	// rebuilds the face whenever the child document changes -- and the three facts a run needs are
	// fixed for the life of this builder, so there is no reason for the widget to hold a pointer back
	// into it.
	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = ParentDoc;
	const FString NodeId = ParentNodeId;
	const FString CanvasId = Doc.IsValid() ? Doc->GetContainer().GetCanvasId() : FString();

	const bool bCanRun = bRunEnabled && Doc.IsValid() && !CanvasId.IsEmpty() && !NodeId.IsEmpty();

	auto IsRunning = [CanvasId, NodeId]()
	{
		return FUnrealCanvasRunLauncher::IsRunning(CanvasId, NodeId);
	};

	// Disabled rather than absent when there is nothing to run: the face's proportions come from the
	// document, and dropping the button would silently change the layout the author saw.
	return SNew(SButton)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceTrigger")))
		// The editor's primary-action style rather than a hand-mixed colour, and the two agree exactly:
		// EStyleColor::Primary is #0070E0, which is the web's own TRIGGER_BUTTON_COLOR. Going through the
		// style means the button also follows a user's theme and its disabled/hovered/pressed states,
		// which a flat tint would have had to reinvent -- and the identity colour for the trigger ROLE
		// (the emerald on the designer's strip and palette) is deliberately left alone: one says "this is
		// the button", the other says "this is a trigger tile".
		.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.IsEnabled(bCanRun)
		.ToolTipText_Lambda([bCanRun, IsRunning]()
		{
			if (!bCanRun)
			{
				return LOCTEXT("TriggerNotHosted", "This face is being laid out, not run.");
			}
			return IsRunning()
				? LOCTEXT("TriggerStopTip", "Stop this workflow's run")
				: LOCTEXT("TriggerRunTip", "Run this workflow");
		})
		.OnClicked_Lambda([Doc, CanvasId, NodeId, IsRunning]()
		{
			// The node's own Run button, aimed at the workflow node rather than at anything inside it: a
			// face is a view OF the container, so Generate means "run this container". Everything about
			// recursing into the child canvas is the chain's business -- see FUnrealCanvasRunChain -- which is
			// why this button needs to know nothing the node's button does not.
			if (IsRunning())
			{
				FUnrealCanvasRunLauncher::Cancel(CanvasId, NodeId);
			}
			else if (Doc.IsValid())
			{
				FUnrealCanvasRunLauncher::RunChain(
					Doc.ToSharedRef(), CanvasId, { NodeId }, FUnrealCanvasRunLauncher::ResolveCanvasPath(CanvasId));
			}

			return FReply::Handled();
		})
		[
			// The button's own TextStyle only reaches text the button builds from `.Text()`; a content
			// widget has to name it, or a primary button gets ordinary button text on a saturated blue.
			SNew(STextBlock)
			.TextStyle(FAppStyle::Get(), "PrimaryButtonText")
			.Text_Lambda([IsRunning]()
			{
				return IsRunning() ? LOCTEXT("TriggerStopLabel", "Stop") : LOCTEXT("TriggerLabel", "Generate");
			})
			.ColorAndOpacity(FLinearColor::White)
		];
}

TSharedRef<SWidget> FUnrealCanvasFaceTileBuilder::MakeNodeTile(const FUnrealCanvasFaceTile& Tile) const
{
	const TSharedPtr<FJsonObject> InnerNode = ChildDoc.IsValid() ? ChildDoc->FindNodeById(Tile.NodeId) : nullptr;

	FString InnerName;
	if (InnerNode.IsValid())
	{
		InnerNode->TryGetStringField(TEXT("name"), InnerName);
	}

	const FText Label = FText::FromString(Tile.Label.IsEmpty() ? InnerName : Tile.Label);

	// An input tile is the one place a face is not a view: the user is meant to change the value here,
	// so a control replaces the preview outright rather than sitting over it. Only where there IS a
	// control -- a media input's content is acquired, not typed, so it keeps its picture.
	TSharedPtr<SWidget> Content = MakeInputControl(Tile, InnerNode);

	if (!Content.IsValid() && InnerNode.IsValid())
	{
		const FUnrealCanvasNodeResult Result =
			FUnrealCanvasNodeResult::Resolve(InnerNode, Face.ChildCanvasId, FUnrealCanvasResultCache::Get());

		FUnrealCanvasPreviewContext Context =
			FUnrealCanvasPreviewContext::FromNodeResult(Result, Face.ChildCanvasId, Tile.NodeId);
		Context.DesiredMaxDim = DesiredDimFor(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Node, Tile.NodeId });
		Context.LiveMediaBonus = LiveMediaBonus;

		Content = FUnrealCanvasPreviewWidgetRegistry::Get().MakePreview(Context);
	}

	TSharedRef<SVerticalBox> Inner = SNew(SVerticalBox);

	// An INPUT tile is labelled inline at the top: the label is what tells the user what to put in it,
	// so it is part of the control rather than a caption.
	if (Tile.bInputRole && !Tile.bHideLabel && !Label.IsEmpty())
	{
		Inner->AddSlot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 2.f)
		[
			SNew(STextBlock)
			.Text(Label)
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}

	if (Content.IsValid())
	{
		Inner->AddSlot()
		.FillHeight(1.f)
		[
			Content.ToSharedRef()
		];
	}
	else
	{
		// A VIEWER tile names its node only when there is nothing to draw -- the picture is the label
		// once there is one, and a caption over every tile turns a working face into a wall of text.
		Inner->AddSlot()
		.FillHeight(1.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceTileEmpty")))
			.Text(Label)
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Justification(ETextJustify::Center)
		];
	}

	return SNew(SBorder)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceTile")))
		// Keyed by the inner node's id so the harness can assert on ONE tile. Titles repeat across a
		// face; ids do not.
		.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.FaceTile.%s"), *Tile.NodeId)))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(UnrealCanvasFaceDefs::TilePadding)
		[
			Inner
		];
}

TSharedPtr<SWidget> FUnrealCanvasFaceTileBuilder::MakeInputControl(
	const FUnrealCanvasFaceTile& Tile, const TSharedPtr<FJsonObject>& InnerNode) const
{
	if (!Tile.bInputRole || !ChildDoc.IsValid() || !ChildDoc->IsLoaded() || !InnerNode.IsValid())
	{
		return nullptr;
	}

	FString PinId;
	FString PinName;
	FName PinDataType;
	if (!UnrealCanvasPinControlSpec::FindOutputPin(InnerNode, PinId, PinName, PinDataType))
	{
		return nullptr;
	}

	FString KindString;
	InnerNode->TryGetStringField(TEXT("kind"), KindString);

	const FUnrealCanvasPinControlContext Context = FUnrealCanvasPinControlContext::FromCaches();

	// The one question that decides whether this tile is an editor at all, and it is asked of the
	// SOURCE node rather than of the tile: a media input answers no and keeps its preview.
	FString Key;
	if (!UnrealCanvasPinControlSpec::ResolveValueParamKey(Context, InnerNode, FName(*KindString), PinDataType, Key))
	{
		return nullptr;
	}

	const FUnrealCanvasPinControl Control =
		UnrealCanvasPinControlSpec::Resolve(Context, *ChildDoc, Tile.NodeId, PinId, PinDataType);

	FUnrealCanvasParamSpec Spec =
		UnrealCanvasPinControlSpec::ResolveEditorSpec(Context, InnerNode, Control, Key, PinDataType);

	// Presentation the FACE authored, applied here rather than in the resolver: TileSettings is a fact
	// about this tile, and the same source node shown on another face may be drawn differently.
	if (!Tile.HintText.IsEmpty())
	{
		Spec.Placeholder = Tile.HintText;
	}

	if (Tile.Control.Equals(TEXT("slider"), ESearchCase::IgnoreCase) && Spec.Type == EUnrealCanvasParamType::Number)
	{
		// The web's fallbacks, kept exactly (BasicInputControl in WorkflowCell.tsx): a slider with no
		// authored range is 0..10 for an int and 0..1 for a float, because a slider MUST have both ends
		// and an unbounded one would be a spinner wearing a track.
		Spec.Type = EUnrealCanvasParamType::Slider;
		Spec.RawType = TEXT("slider");
		Spec.Min = Tile.Min.IsSet() ? Tile.Min : (Spec.Min.IsSet() ? Spec.Min : TOptional<double>(0.0));
		Spec.Max = Tile.Max.IsSet() ? Tile.Max : (Spec.Max.IsSet() ? Spec.Max : TOptional<double>(Spec.bInteger ? 10.0 : 1.0));
		Spec.Step = Tile.Step.IsSet() ? Tile.Step : (Spec.Step.IsSet() ? Spec.Step : TOptional<double>(Spec.bInteger ? 1.0 : 0.01));
	}
	else
	{
		// Bounds still travel for a non-slider tile: an author who narrowed a count's range meant it
		// whichever control the number ends up in.
		if (Tile.Min.IsSet()) { Spec.Min = Tile.Min; }
		if (Tile.Max.IsSet()) { Spec.Max = Tile.Max; }
		if (Tile.Step.IsSet()) { Spec.Step = Tile.Step; }
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = ChildDoc;
	const FString NodeId = Tile.NodeId;
	const TSharedPtr<FJsonObject> Node = InnerNode;

	FUnrealCanvasParamBinding Binding;

	Binding.Get = [Node, Key]() -> TSharedPtr<FJsonValue>
	{
		// Read through the node object the document handed out rather than re-finding it: the control
		// outlives nothing (the host rebuilds the face on every document change) and the object IS the
		// document's, so a write made anywhere is visible here.
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (!Node.IsValid() || !Node->TryGetObjectField(TEXT("params"), Params) || !Params)
		{
			return nullptr;
		}

		return (*Params)->TryGetField(Key);
	};

	Binding.Set = [Doc, NodeId, Key, Edited = OnEdited](const TSharedPtr<FJsonValue>& Value)
	{
		if (!Doc.IsValid() || !Doc->IsLoaded() || !Doc->CanSave())
		{
			return false;
		}

		if (!UnrealCanvasBoardEdits::SetNodeParam(*Doc, NodeId, Key, Value))
		{
			return false;
		}

		// The child canvas is a document in its own right, so it saves itself. No transaction: the node
		// being edited lives in another document and has no UObject to Modify(), which is a known
		// regression against the details panel's undo.
		FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());

		Edited.ExecuteIfBound();
		return true;
	};

	return SNew(SUnrealCanvasParamControl)
		.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.FaceInput.%s"), *Tile.NodeId)))
		.Spec(Spec)
		.Binding(Binding)
		// Disabled rather than absent on a lossily-loaded canvas: a face that silently swaps its
		// dropdowns for labels teaches the user the dropdowns were never there.
		.bEditable(ChildDoc->CanSave());
}

TSharedRef<SWidget> FUnrealCanvasFaceTileBuilder::MakePreviewTile(const FString& PinId) const
{
	FString SourceCanvasId;
	const TSharedPtr<FJsonObject> Source = FindUpstreamNode(PinId, SourceCanvasId);

	TSharedPtr<SWidget> Content;
	if (Source.IsValid())
	{
		const FUnrealCanvasNodeResult Result =
			FUnrealCanvasNodeResult::Resolve(Source, SourceCanvasId, FUnrealCanvasResultCache::Get());

		FString SourceNodeId;
		Source->TryGetStringField(TEXT("id"), SourceNodeId);

		FUnrealCanvasPreviewContext Context =
			FUnrealCanvasPreviewContext::FromNodeResult(Result, SourceCanvasId, SourceNodeId);
		Context.DesiredMaxDim = DesiredDimFor(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Preview, PinId });
		Context.LiveMediaBonus = LiveMediaBonus;

		Content = FUnrealCanvasPreviewWidgetRegistry::Get().MakePreview(Context);
	}

	return SNew(SBorder)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceTile")))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(UnrealCanvasFaceDefs::TilePadding)
		[
			Content.IsValid()
				? Content.ToSharedRef()
				: StaticCastSharedRef<SWidget>(
					SNew(STextBlock)
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceTileEmpty")))
					.Text(LOCTEXT("NoInputWired", "nothing wired in"))
					.TextStyle(FAppStyle::Get(), "SmallText")
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Justification(ETextJustify::Center))
		];
}

int32 FUnrealCanvasFaceTileBuilder::DesiredDimFor(const FUnrealCanvasFaceTileRef& Ref) const
{
	if (const FVector2f* Box = LeafBoxes.Find(Ref.Key()))
	{
		// The solved box, scale-to-fit included, rather than the authored size: on a face scaled up the
		// authored number hands the tile a mip too small and makes a sharp source look soft.
		const float LongEdge = FMath::Max(Box->X, Box->Y);
		if (LongEdge > 0.f)
		{
			return FMath::RoundToInt(LongEdge);
		}
	}

	return UnrealCanvasFaceDefs::FallbackTileDim;
}

TSharedPtr<FJsonObject> FUnrealCanvasFaceTileBuilder::FindUpstreamNode(const FString& PinId, FString& OutSourceCanvasId) const
{
	OutSourceCanvasId.Reset();

	// An input preview shows what is wired INTO the workflow node, which lives one level up -- in the
	// parent canvas, not the child the tiles come from.
	if (!ParentDoc.IsValid() || !ParentDoc->IsLoaded() || ParentNodeId.IsEmpty())
	{
		return nullptr;
	}

	const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
	if (!ParentDoc->GetRoot()->TryGetArrayField(TEXT("edges"), Edges) || !Edges)
	{
		return nullptr;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Edges)
	{
		const TSharedPtr<FJsonObject>* Edge = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Edge) || !Edge)
		{
			continue;
		}

		FString TargetNodeId;
		FString TargetPinId;
		(*Edge)->TryGetStringField(TEXT("targetNodeId"), TargetNodeId);
		(*Edge)->TryGetStringField(TEXT("targetPinId"), TargetPinId);

		if (!TargetNodeId.Equals(ParentNodeId, ESearchCase::CaseSensitive)
			|| !TargetPinId.Equals(PinId, ESearchCase::CaseSensitive))
		{
			continue;
		}

		FString SourceNodeId;
		(*Edge)->TryGetStringField(TEXT("sourceNodeId"), SourceNodeId);

		if (const TSharedPtr<FJsonObject> Source = ParentDoc->FindNodeById(SourceNodeId))
		{
			OutSourceCanvasId = ParentDoc->GetContainer().GetCanvasId();
			return Source;
		}
	}

	return nullptr;
}

#undef LOCTEXT_NAMESPACE
