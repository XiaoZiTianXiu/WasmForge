// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasFaceEdits.h"
#include "UnrealCanvasFaceLayout.h"
#include "UnrealCanvasServerClient.h"
#include "Widgets/UnrealCanvasFaceTileBuilder.h"
#include "Widgets/SCompoundWidget.h"

class FUnrealCanvasBoardDoc;
class SBox;
class SUnrealCanvasFacePanel;
class SVerticalBox;
struct FUnrealCanvasFaceDrop;
template <typename T> class SComboBox;

/** One workflow node offered in the designer's node picker. */
struct FUnrealCanvasFaceNodeChoice
{
	FString NodeId;
	FString Label;

	/** The node's authored box, which seeds the stage. Zero when the document does not say. */
	FVector2f NodeSize = FVector2f::ZeroVector;
};

/**
 * A face designer, built to answer one question: does authoring a workflow face in bespoke Slate cost
 * enough to be worth reaching for UMG instead?
 *
 * It is a MOCK in exactly one respect -- it does not write back. Everything else is the real thing:
 * real canvases off the server, the real face model, the real tiles (`FUnrealCanvasFaceTileBuilder`, the
 * same builder the node body uses, so what is arranged here is what the node draws), and the real
 * edit operations (`UnrealCanvasFaceEdits`, ported from the web designer's own and held to the corpus gate
 * against it). The layout it produces is shown as the JSON that would be stored, which is the honest
 * form of "no save path yet": the artifact is visible and checkable without pretending a round trip
 * exists.
 *
 * What is deliberately NOT here, because none of it changes the UMG-vs-bespoke answer: the per-tile
 * gear popover (`exposedNodes` semantics -- role, trigger, labels, fixed px), which is where the
 * remaining authoring surface lives and which is *worse* under UMG, not better, since it is gated on
 * the inner node's output type; and writing `gridPosition` for a newly-placed entry, which is
 * membership bookkeeping rather than layout.
 *
 * Undo here is a layout stack rather than `FScopedTransaction`. The real editor gets transactions for
 * free from EdGraph and should use them; a stack is what a widget with no document to dirty can
 * honestly offer, and it keeps the mock from implying an ownership model it does not have.
 */
class SUnrealCanvasFaceDesigner : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasFaceDesigner) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget interface
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	//~ End SWidget interface

private:
	using FCanvasPtr = TSharedPtr<FUnrealCanvasBoardListItem>;
	using FNodeChoicePtr = TSharedPtr<FUnrealCanvasFaceNodeChoice>;

	// ── Sources ──────────────────────────────────────────────────────────────
	void RefreshCanvasList();
	void OnCanvasChosen(FCanvasPtr Canvas, ESelectInfo::Type SelectInfo);
	void OnFaceNodeChosen(FNodeChoicePtr Choice, ESelectInfo::Type SelectInfo);

	/** Fills the node picker with every node in the open document that HAS a face -- asked of the
	 *  document, never of the node kind, same as the node body does it. */
	void CollectFaceNodes();

	void LoadFace(const FNodeChoicePtr& Choice);

	// ── Rebuilds ─────────────────────────────────────────────────────────────

	/** Tiles and grips for the current layout. Structural: call this when the SHAPE changed. */
	void RebuildStage();

	/** The chips for every leaf the face owns but does not currently place. */
	void RebuildPalette();

	/** The stored form of the current layout, for the readout. */
	void RefreshJson();

	/** One tile on the stage, wrapped in its designer chrome. */
	TSharedRef<SWidget> MakeStageTile(const FUnrealCanvasFaceTileRef& Ref);

	FText LabelFor(const FUnrealCanvasFaceTileRef& Ref) const;

	// ── Edits ────────────────────────────────────────────────────────────────

	/**
	 * Adopts a layout and records it. `bRebuildStage` is false only when the leaves and seams are
	 * unchanged and the widgets can simply reflow -- a divider drag, where a rebuild would destroy the
	 * grip that is holding mouse capture.
	 */
	void ApplyLayout(const TSharedPtr<FUnrealCanvasFaceLayoutNode>& NewLayout, bool bRebuildStage);

	void HandleDrop(const FUnrealCanvasFaceDrop& Drop);
	void HandleRemove(const FUnrealCanvasFaceTileRef& Ref);

	void HandleGripBegin(int32 DividerIndex, const FVector2f& AbsolutePos);
	void HandleGripMove(int32 DividerIndex, const FVector2f& AbsolutePos);
	void HandleGripEnd(int32 DividerIndex);

	// ── History ──────────────────────────────────────────────────────────────
	bool CanUndo() const { return HistoryCursor > 0; }
	bool CanRedo() const { return History.IsValidIndex(HistoryCursor + 1); }
	void Undo();
	void Redo();
	void Revert();
	void GoToHistory(int32 Cursor);

	// ── State ────────────────────────────────────────────────────────────────
	TArray<FCanvasPtr> Canvases;
	TSharedPtr<SComboBox<FCanvasPtr>> CanvasPicker;
	FCanvasPtr ChosenCanvas;

	TSharedPtr<FUnrealCanvasBoardDoc> ParentDoc;

	TArray<FNodeChoicePtr> FaceNodes;
	TSharedPtr<SComboBox<FNodeChoicePtr>> NodePicker;
	FNodeChoicePtr ChosenNode;

	FUnrealCanvasFace Face;
	TSharedPtr<FUnrealCanvasFaceTileBuilder> Tiles;

	/** The box the face is authored into. Seeded from the node's own width/height and then editable,
	 *  because "how does this look at the size it will be" is the question a face designer exists to
	 *  answer, and because reflow-on-resize is the property worth demonstrating. */
	FVector2f StageSize = FVector2f(320.f, 240.f);

	TSharedPtr<SBox> StageBox;
	TSharedPtr<SBox> StageHost;
	TSharedPtr<SUnrealCanvasFacePanel> StagePanel;
	TSharedPtr<SVerticalBox> PaletteBox;

	/** Layouts, oldest first; History[0] is the document's own. Immutable trees, so a step costs the
	 *  nodes that actually changed and nothing else -- see UnrealCanvasFaceEdits. */
	TArray<TSharedPtr<FUnrealCanvasFaceLayoutNode>> History;
	int32 HistoryCursor = INDEX_NONE;

	/** A divider drag in flight. Captured at the start and not re-read: re-measuring each move would
	 *  compound the min-share clamp and the pointer would drift off the grip. */
	struct FGripDrag
	{
		bool bActive = false;
		TArray<int32> Path;
		int32 ChildIndex = 0;
		EUnrealCanvasFaceAxis Axis = EUnrealCanvasFaceAxis::Row;
		TArray<float> Weights;
		float SplitExtent = 0.f;
		FVector2f StartLocal = FVector2f::ZeroVector;
		TSharedPtr<FUnrealCanvasFaceLayoutNode> BaseLayout;
		TSharedPtr<FUnrealCanvasFaceLayoutNode> Preview;
	};
	FGripDrag Grip;

	bool bBusy = false;

	FText StatusText;

	/** Leaves, seams, and how many of those seams are draggable -- the numbers a harness can assert on
	 *  without screenshotting, and the numbers that say whether an edit did what it looked like. */
	FText FaceSummary;

	FText LayoutJson;
};
