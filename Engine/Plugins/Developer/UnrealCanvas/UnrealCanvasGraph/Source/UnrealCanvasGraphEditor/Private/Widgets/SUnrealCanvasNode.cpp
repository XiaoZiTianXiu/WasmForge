// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasNode.h"

#include "GraphEditorSettings.h"
#include "HAL/PlatformApplicationMisc.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "UnrealCanvasBoardGraph.h"
#include "UnrealCanvasBoardGraphNode.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasContainerDisplay.h"
#include "UnrealCanvasDisplaySource.h"
#include "UnrealCanvasFaceLayout.h"
#include "UnrealCanvasLiveMediaBudget.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasPinControlSpec.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasResultPresentation.h"
#include "UnrealCanvasRunLauncher.h"
#include "UnrealCanvasRunStateStore.h"
#include "SGraphPanel.h"
#include "SGraphPin.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "TutorialMetaData.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SErrorText.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SUnrealCanvasFace.h"
#include "Widgets/SUnrealCanvasParamControl.h"
#include "Widgets/SUnrealCanvasPassStrip.h"
#include "Widgets/SUnrealCanvasSubcanvasGrid.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasNode"

namespace UnrealCanvasNodeDefs
{
	/** Floor for a node that the document did not size. Small enough not to fight a real size,
	 *  large enough that a node cannot collapse to nothing while its preview is still loading --
	 *  a node that appears then jumps to full size reads as a glitch. */
	static const FVector2f MinSize(120.f, 60.f);

	/** Unreal Canvas's frame and container nodes are legitimately huge; the engine default of 400x400 would
	 *  silently refuse the size the document asks for. */
	static const FVector2f MaxSize(4096.f, 4096.f);

	/** How far in from each edge a drag resizes rather than selects. The engine's own 10px, kept
	 *  deliberately: a Unreal Canvas node is denser than a Blueprint one, and a wider band would swallow clicks
	 *  meant for a pin -- the pins sit at the left and right edges, which is exactly where two of these
	 *  four bands are. 10px at 1:1 is still a comfortable grab at the zoom levels a canvas is edited at. */
	static const FSlateRect ResizeBorder(10.f, 10.f, 10.f, 10.f);

	/** Longest edge a preview is asked to decode to when the node itself gives no size. A tile is a
	 *  couple of hundred pixels; decoding a 4K source into it is pure waste. */
	static constexpr int32 FallbackTileDim = 256;

	/** The web's progress bar is 3px, and it reads as a bar rather than a border at that height. */
	static constexpr float ProgressBarHeight = 3.f;

	/** The status message is the provider's own wording and can be a sentence. The web caps its chip at
	 *  120px and ellipsizes, with the full text on hover; a chip that grew to fit would push the timer
	 *  and the percentage off a narrow node. */
	static constexpr float StatusMessageMaxWidth = 120.f;
}

void SUnrealCanvasNode::Construct(const FArguments& InArgs, UUnrealCanvasBoardGraphNode* InNode)
{
	GraphNode = InNode;

	// Adopted BEFORE UpdateGraphNode, unlike SGraphNodeComment, because the body depends on it: the
	// size a node will be drawn at is what decides which mip its preview asks the cache for.
	SyncSizeFromNode();

	UpdateGraphNode();

	// Cache the desired size so the panel culls correctly on the first frame. Safe because
	// ComputeDesiredSize ignores the layout scale.
	CacheDesiredSize(1.0f);

	MouseZone = CRWZ_NotInWindow;
	bUserIsDragging = false;

	// Pushed, not polled: a run reports progress on its own schedule, and a node that re-read the store
	// every frame would do that work on every idle canvas as well.
	RunStateChangedHandle = FUnrealCanvasRunStateStore::Get().OnChanged().AddSP(this, &SUnrealCanvasNode::OnRunStateChanged);

	// Same reason, different store: the maximized view writes the pass this body is drawing, and the
	// overlay closing is not itself a rebuild -- so without this, picking Depth up close and coming
	// back left the tile on Beauty.
	ActivePassChangedHandle =
		FUnrealCanvasViewStateStore::Get().OnActivePassChanged().AddSP(this, &SUnrealCanvasNode::OnActivePassChanged);
}

SUnrealCanvasNode::~SUnrealCanvasNode()
{
	FUnrealCanvasRunStateStore::Get().OnChanged().Remove(RunStateChangedHandle);
	FUnrealCanvasViewStateStore::Get().OnActivePassChanged().Remove(ActivePassChangedHandle);
}

UUnrealCanvasBoardGraphNode* SUnrealCanvasNode::GetUnrealCanvasNode() const
{
	return Cast<UUnrealCanvasBoardGraphNode>(GraphNode);
}

FUnrealCanvasNodeRunState SUnrealCanvasNode::GetRunState() const
{
	const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	return Node ? Node->GetRunState() : FUnrealCanvasNodeRunState();
}

bool SUnrealCanvasNode::IsEffectivelyRunning() const
{
	const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	return Node && Node->IsEffectivelyRunning();
}

TSharedPtr<FUnrealCanvasBoardDoc> SUnrealCanvasNode::GetDocument() const
{
	const UUnrealCanvasBoardGraph* Graph = GraphNode ? Cast<UUnrealCanvasBoardGraph>(GraphNode->GetGraph()) : nullptr;
	return Graph ? Graph->GetDocument() : nullptr;
}

FString SUnrealCanvasNode::GetCanvasId() const
{
	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = GetDocument();
	return Doc.IsValid() ? Doc->GetContainer().GetCanvasId() : FString();
}

void SUnrealCanvasNode::UpdateGraphNode()
{
	InputPins.Empty();
	OutputPins.Empty();

	LeftNodeBox.Reset();
	RightNodeBox.Reset();

	SetupErrorReporting();

	FGraphNodeMetaData TagMeta(TEXT("Graphnode"));
	PopulateMetaTag(&TagMeta);

	// ── Title ────────────────────────────────────────────────────────────────
	// Bound rather than baked: renaming a node writes the document, and a title that only
	// refreshed on a full graph rebuild would make the rename look like it did not take.
	//
	// SInlineEditableTextBlock and not a plain STextBlock, assigned to SGraphNode's OWN
	// `InlineEditableText`, because that field is what the engine's rename plumbing drives:
	// SGraphNode::RequestRename/ApplyRename call EnterEditingMode on it, and SGraphPanel does the same
	// when a freshly-created node asks to be named. Reusing the engine's member rather than holding our
	// own is what makes F2 and the context-menu entry work through the standard commands.
	//
	// `DoubleSelectDelay(0)` is the interaction decision, and it is the same one the user already made
	// for us. At the engine default of 0.5s, a single click on an already-selected node starts an edit
	// half a second later -- and the first piece of feedback on this editor was that a Delete button on
	// the node was "too easy to accidentally" hit. A title that goes editable because the pointer
	// happened to rest on a selected node is that mistake again. Zero disables the delayed path
	// outright (`SInlineEditableTextBlock::OnMouseButtonDown` returns Unhandled on its first check) and
	// switches double-click to the immediate branch, which is exactly the web's contract: double-click
	// the label to edit. F2 and the context-menu entry are the other two ways in.
	//
	// `.IsSelected` IS bound, and not just as convention. Unbound, `SupportsKeyboardFocus()` returns
	// true, so clicking a node's title would take keyboard focus away from SGraphPanel and quietly kill
	// every graph shortcut -- Delete, F, Ctrl+Z -- until the user clicked the background again.
	//
	// What is NOT used is `SGraphNode::OnNameTextCommited`: it only re-fires the widget's own
	// OnTextCommitted event and never calls UEdGraphNode::OnRenameNode, so a host that leaves it in
	// place gets an edit box that silently swallows what the user typed. Unreal Canvas owns the commit.
	//
	// Note the one behaviour this takes over: a double-click on the TITLE of a container node now
	// renames instead of entering its canvas. That matches the web, where the editable label and the
	// node are separate targets, and double-clicking the container's BODY still enters -- which is what
	// the tooltip says.
	const UUnrealCanvasBoardGraphNode* TitleNode = GetUnrealCanvasNode();
	const FName TitleTag(*FString::Printf(TEXT("UnrealCanvas.NodeTitle.%s"),
		TitleNode ? *TitleNode->GetUnrealCanvasNodeId() : TEXT("unknown")));

	TSharedRef<SWidget> TitleWidget =
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Graph.Node.ColorSpill"))
		.BorderBackgroundColor(this, &SGraphNode::GetNodeTitleColor)
		.Padding(FMargin(8.f, 4.f, 8.f, 4.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(InlineEditableText, SInlineEditableTextBlock)
					.Text_Lambda([this]()
					{
						return GraphNode ? GraphNode->GetNodeTitle(ENodeTitleType::FullTitle) : FText::GetEmpty();
					})
					.Style(FAppStyle::Get(), "Graph.Node.NodeTitleInlineEditableText")
					.ColorAndOpacity(FLinearColor::White)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					// Named through SUnrealCanvasNode and not SGraphNode: both are PROTECTED, and a
					// pointer-to-member of a protected base member can only be formed through the derived
					// class. Same functions, same virtual dispatch.
					.IsReadOnly(this, &SUnrealCanvasNode::IsNameReadOnly)
					.IsSelected(this, &SUnrealCanvasNode::IsSelectedExclusively)
					.DoubleSelectDelay(0.f)
					.OnVerifyTextChanged(this, &SUnrealCanvasNode::OnVerifyTitle)
					.OnTextCommitted(this, &SUnrealCanvasNode::OnTitleCommitted)
					.AddMetaData<FTagMetaData>(FTagMetaData(TitleTag))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					// In the title, where it cannot be covered by whatever the body turns out to be -- a
					// mesh viewport and a face both fill their space, and a Run button drawn under either
					// is a Run button that stops existing on exactly the nodes worth running.
					MakeActionStrip()
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				// The kind, always. It is what the manifest, the server logs and the agent tools all
				// call this node, so having it on screen is what makes a screenshot diagnosable.
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
					return Node ? FText::FromName(Node->GetUnrealCanvasKind()) : FText::GetEmpty();
				})
				.TextStyle(FAppStyle::Get(), "SmallText")
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				// Empty while idle, and empty means zero height -- the header of a canvas that is doing
				// nothing must look exactly as it did before this feature existed.
				SAssignNew(RunChipsHost, SBox)
			]
		];

	TitleBar = TitleWidget;

	// ── Content: input pins | body | output pins ─────────────────────────────
	// LeftNodeBox and RightNodeBox must exist before CreatePinWidgets runs: SGraphNode::AddPin puts
	// pin widgets straight into them, so a missing box is a crash rather than a layout problem.
	TSharedRef<SWidget> ContentArea =
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		[
			SAssignNew(LeftNodeBox, SVerticalBox)
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.Padding(2.f)
		[
			// A host rather than the body itself: what the body shows depends on the run state, and
			// swapping a host's content is a layout invalidation where rebuilding the node would
			// re-create every pin widget on the node -- many times over the course of one run.
			SAssignNew(BodyHost, SBox)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Top)
		[
			SAssignNew(RightNodeBox, SVerticalBox)
		];

	const UUnrealCanvasBoardGraphNode* UnrealCanvasNode = GetUnrealCanvasNode();
	const FName NodeTag(*FString::Printf(TEXT("UnrealCanvas.Node.%s"),
		UnrealCanvasNode ? *UnrealCanvasNode->GetUnrealCanvasNodeId() : TEXT("unknown")));

	GetOrAddSlot(ENodeZone::Center)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SOverlay)
			.AddMetaData<FGraphNodeMetaData>(TagMeta)
			// The harness locates a node by its Unreal Canvas id: "does node X show a thumbnail" is the
			// assertion this slice exists to make testable, and titles are not unique on a real canvas.
			.AddMetaData<FTagMetaData>(FTagMetaData(NodeTag))

			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image(this, &SGraphNode::GetNodeBodyBrush)
				.ColorAndOpacity(this, &SGraphNode::GetNodeBodyColor)
			]

			+ SOverlay::Slot()
			.Padding(Settings->GetNonPinNodeBodyPadding())
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					TitleWidget
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeErrorBanner()
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				[
					ContentArea
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					// Along the bottom edge of the node, which is where the web draws it -- far enough
					// from the header chips that a glance at a canvas reads "how many are working" from
					// the bars alone. Empty and zero-height while idle.
					SAssignNew(ProgressBarHost, SBox)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					// Hidden until something sets an error, so reporting a generation failure on a node
					// is a SetError call rather than a layout change.
					ErrorReporting->AsWidget()
				]
			]
		];

	CreatePinWidgets();

	RefreshBody();
	RebuildRunAffordances();
}

bool SUnrealCanvasNode::OnVerifyTitle(const FText& NewText, FText& OutError)
{
	if (NewText.ToString().TrimStartAndEnd().IsEmpty())
	{
		OutError = LOCTEXT("EmptyNodeName", "A node needs a name.");
		return false;
	}
	return true;
}

void SUnrealCanvasNode::OnTitleCommitted(const FText& NewText, ETextCommit::Type CommitType)
{
	if (CommitType == ETextCommit::OnCleared)
	{
		return;
	}

	UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	if (!Node)
	{
		return;
	}

	// Everything else -- the trim, the empty refusal, the no-op test, the transaction and the queued
	// PUT -- belongs to the node, because the details panel and any future rename surface have to make
	// exactly the same write. A widget that assembled its own version of that would be the second
	// implementation the day a second surface existed.
	Node->SetNameInDocument(NewText.ToString());
}

TSharedPtr<SWidget> SUnrealCanvasNode::MakeBodyWidget()
{
	EmptyBodyReason = FText::GetEmpty();
	BodyReport = FUnrealCanvasNodeBodyReport();

	const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	if (!Node)
	{
		return nullptr;
	}

	BodyReport.bResolved = true;

	const FString CanvasId = GetCanvasId();
	const FUnrealCanvasResultCache& Cache = FUnrealCanvasResultCache::Get();

	// ── A face, when the document gives this node one ────────────────────────
	// Ahead of the result path because a face IS this node's presentation: a workflow node's own
	// snapshot version carries no preview, so falling through to the result would draw "subgraph
	// result" over a node the author has already said exactly what to show.
	//
	// Asked of the document rather than of the kind. Faces live on workflow nodes today, but nothing
	// here needs to know that -- a node kind that grows a face renders one with no change.
	const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(Node->GetNodeJson());
	if (Face.IsValid())
	{
		// Not a registry factory, and named so rather than left blank: a face IS a drawn body, and a
		// sweep that counted it as "nothing drew" would report every workflow node on every canvas as
		// a display gap.
		BodyReport.Factory = TEXT("Face");

		return SNew(SBox)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeBody")))
			[
				SNew(SUnrealCanvasFace, Face)
				.BodySize(UserSize)
				.ParentDoc(GetDocument())
				.ParentNodeId(Node->GetUnrealCanvasNodeId())
				// A face's tiles are this node's body just as much as a single result is, so they rank
				// with it. Without this a workflow node's videos would sit permanently below every
				// plain node's on a canvas past the cap.
				.LiveMediaBonus(TAttribute<int32>::CreateSP(this, &SUnrealCanvasNode::GetLiveMediaBonus))
			];
	}

	// ── A node whose output is TYPED shows the editor for it ─────────────────
	// Behind the face and ahead of everything else. A value source's "result" IS the param this editor
	// writes, so drawing it through the result path made a Text Input unreadable and unwritable at
	// once (user, 2026-08-27). Ahead of the container walk rather than behind it because a value source
	// has no child canvas to resolve, and asking anyway would put a document fetch behind every
	// constant on the canvas.
	//
	// Capability, not kind -- see MakeOwnValueEditor for the test and why it is the same one the run
	// planner uses.
	if (TSharedPtr<SWidget> ValueEditor = MakeOwnValueEditor())
	{
		// Named rather than left blank for the same reason "Face" is: this IS a drawn body, and a
		// display-gap sweep that scored it as nothing would indict every text and constant node.
		BodyReport.Factory = TEXT("ValueEditor");

		return SNew(SBox)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeBody")))
			[
				ValueEditor.ToSharedRef()
			];
	}

	// ── A container shows what is INSIDE it ──────────────────────────────────
	// A subgraph or workflow node's own version is a snapshot, and a snapshot names a canvas rather
	// than a file -- so asking this node's result what to draw yields nothing, every time. The
	// deliverable is the result of whichever inner node feeds the child canvas's primary output, which
	// is the `displayNode` rule the whole product is built on. Measured before it was written: 59 of
	// the corpus's blank bodies said only "subgraph result".
	//
	// Ahead of the node's own result and behind the face, for the same reason the face is first: each
	// is a more specific statement of what this node shows than the one below it.
	FString ResultCanvasId = CanvasId;
	FString ResultNodeId = Node->GetUnrealCanvasNodeId();
	TSharedPtr<FJsonObject> ResultJson = Node->GetNodeJson();

	const UnrealCanvasDisplaySource::FTarget Inner =
		ResolveContainerBody(Node->GetNodeJson(), CanvasId, Node->GetUnrealCanvasNodeId());
	if (Inner.bViaContainer)
	{
		ResultJson = Inner.NodeJson;
		ResultCanvasId = Inner.CanvasId;
		ResultNodeId = Inner.NodeId;

		// Which canvas and node the body is speaking for. Recorded on both the drew and the blank path,
		// because "the container resolved but its producer has nothing" is a different finding from
		// "the container did not resolve", and only these two fields separate them.
		BodyReport.DisplayCanvasId = ResultCanvasId;
		BodyReport.DisplayNodeId = ResultNodeId;
	}
	else if (const FString ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(Node->GetNodeJson());
		!ChildCanvasId.IsEmpty())
	{
		// ── A container with no deliverable shows what is INSIDE it, as a grid ────
		// Nothing is wired into the child canvas's output port -- or there is no port. That is a final
		// answer about what this node PRODUCES and a useless thing to draw, because the node's own
		// version is a snapshot and a snapshot names a canvas rather than a file. The web draws a
		// recency-ranked summary of the child's most recent work instead, which is what a subgraph
		// mid-construction and every subcanvas actually look like.
		//
		// Exclusive with the branch above, matching the web: a WIRED container shows its producer's
		// result, empty state included, and priming six grid cells for a body that will never draw them
		// would be six result lookups spent on nothing.
		BodyReport.DisplayCanvasId = ChildCanvasId;

		const TSharedRef<SUnrealCanvasSubcanvasGrid> Grid =
			SNew(SUnrealCanvasSubcanvasGrid, ChildCanvasId)
			.BodySize(UserSize)
			.LiveMediaBonus(TAttribute<int32>::CreateSP(this, &SUnrealCanvasNode::GetLiveMediaBonus))
			// The grid resolves its own nesting, so it discovers documents this node has never heard of.
			// Routed back through the node because it is the node that owns the request set and the
			// rebuild -- the grid has no way to re-run its own construction.
			.OnCanvasNeeded(FUnrealCanvasOnCanvasNeeded::CreateSP(this, &SUnrealCanvasNode::RequestChildCanvas));

		// Named rather than left blank even when it drew nothing: "Empty subcanvas" IS a drawn body, and
		// a sweep that scored it as a display gap would indict every genuinely empty container.
		BodyReport.Factory = Grid->GetCellCount() > 0 ? TEXT("SubcanvasGrid") : TEXT("SubcanvasGridEmpty");

		return SNew(SBox)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeBody")))
			[
				Grid
			];
	}

	// Resolved against the canvas that HOLDS the node, not this node's canvas: the result cache is
	// keyed by (canvas, node, version), so the parent's id would miss every file while looking
	// entirely correct.
	FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(ResultJson, ResultCanvasId, Cache);

	// ── Which picture of several ─────────────────────────────────────────────
	// An Unreal Render lands Beauty, Depth and Normal in one version, and without this the body draws
	// the first one forever. Keyed on the RESOLVED node, so a container shows the pass chosen on the
	// producer inside it -- the same key the maximized view reads, which is what keeps a node tile and
	// its maximized view from showing different passes.
	const FUnrealCanvasViewKey ViewKey{ResultCanvasId, ResultNodeId};
	const FString ActivePass = FUnrealCanvasViewStateStore::Get().GetActivePass(ViewKey, ResultJson);
	Result.SelectPass(ActivePass);

	// Remembered so a change broadcast can be answered without re-doing the walk that produced it --
	// and so a body that resolved through a container answers for the node INSIDE, which is the node
	// whose pass actually changed.
	BodyViewKey = ViewKey;

	// Asked of the result rather than of its files: `SelectPass` above has already moved the chosen
	// file to the front, so `Files` no longer answers "which passes exist, in producer order".
	const TArray<FString> PassIds = Result.GetPassIds();

	FUnrealCanvasPreviewContext Context =
		FUnrealCanvasPreviewContext::FromNodeResult(Result, ResultCanvasId, ResultNodeId);

	// The destination size, not the source's. It is the one fact the node knows and the viewer does
	// not, and it is what lets the image factory pick a server-generated mip instead of decoding a
	// 4K original into a 200px hole.
	const float LongEdge = FMath::Max<float>(UserSize.X, UserSize.Y);
	Context.DesiredMaxDim = LongEdge > 0.f
		? FMath::RoundToInt(LongEdge)
		: UnrealCanvasNodeDefs::FallbackTileDim;

	// Answered per decision rather than captured now, so selecting this node promotes its viewer without
	// the tile being rebuilt. Weak by construction (CreateSP binds weakly), so the child widget holding
	// it cannot keep this node alive.
	Context.LiveMediaBonus = TAttribute<int32>::CreateSP(this, &SUnrealCanvasNode::GetLiveMediaBonus);

	// Both halves -- the viewer and, failing that, the reason there is none -- come from one shared
	// chain, so a tile and the maximized view of the same node can never give different accounts of
	// why a result is blank.
	const UnrealCanvasResultPresentation::FPresentation Presented =
		UnrealCanvasResultPresentation::Present(Context, Result);

	if (Presented.Widget.IsValid())
	{
		BodyReport.Factory = Presented.Factory.IsValid() ? Presented.Factory->GetFactoryName() : NAME_None;

		// One picture: nothing to pick, and the body is the widget it was before this existed.
		if (PassIds.Num() < 2)
		{
			return SNew(SBox)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeBody")))
				[
					Presented.Widget.ToSharedRef()
				];
		}

		return SNew(SBox)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeBody")))
			[
				SNew(SOverlay)

				+ SOverlay::Slot()
				[
					Presented.Widget.ToSharedRef()
				]

				// Over the bottom of the picture rather than beside it, matching the web: a node body is
				// small and the tabs must not take height away from the thing they are labelling.
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Bottom)
				.Padding(0.f, 0.f, 0.f, 3.f)
				[
					SNew(SUnrealCanvasPassStrip)
					.PassIds(PassIds)
					.ActivePass(ActivePass)
					.OnPassPicked(FUnrealCanvasOnPassPicked::CreateSP(this, &SUnrealCanvasNode::SetActivePass, ViewKey))
				]
			];
	}

	EmptyBodyReason = Presented.Reason;

	// Only on the empty path. These two say WHICH gap was hit -- a result type no factory claims, an
	// extension nothing decodes -- and on a canvas that renders fine they are the same two constants
	// repeated once per node.
	BodyReport.Reason = Presented.Reason;
	BodyReport.OutputType = Context.OutputType;
	BodyReport.Extension = Context.FileExtension;
	return nullptr;
}

TSharedPtr<SWidget> SUnrealCanvasNode::MakeOwnValueEditor()
{
	UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	if (!Node)
	{
		return nullptr;
	}

	// A generator's body is its result. Refused ahead of the capability test rather than left to it --
	// see the header.
	if (FUnrealCanvasRunLauncher::IsRunnableNode(Node->GetNodeJson(), Node->GetUnrealCanvasKind()))
	{
		return nullptr;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = GetDocument();
	const FUnrealCanvasPinControlContext Context = FUnrealCanvasPinControlContext::FromCaches();
	if (!Doc.IsValid() || !Context.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<FJsonObject> NodeJson = Node->GetNodeJson();
	FString OutPinId, OutPinName, ValueKey;
	FName OutDataType;
	if (!UnrealCanvasPinControlSpec::FindOutputPin(NodeJson, OutPinId, OutPinName, OutDataType)
		|| !UnrealCanvasPinControlSpec::ResolveValueParamKey(
			Context, NodeJson, Node->GetUnrealCanvasKind(), OutDataType, ValueKey))
	{
		return nullptr;
	}

	// Resolved through the pins this node FEEDS, which is what turns a bare string into the right
	// control: wired into a generator's `prompt` it inherits that schema's placeholder and rows, into
	// a model pin it becomes that category's picker -- re-keyed onto the key this node stores.
	const FUnrealCanvasPinControl Control = UnrealCanvasPinControlSpec::Resolve(
		Context, *Doc, Node->GetUnrealCanvasNodeId(), OutPinId, OutDataType);
	const FUnrealCanvasParamSpec Spec =
		UnrealCanvasPinControlSpec::ResolveEditorSpec(Context, NodeJson, Control, ValueKey, OutDataType);

	if (Spec.Type == EUnrealCanvasParamType::Unknown)
	{
		// No control this build can draw. Falling through to the result path is the honest answer --
		// SUnrealCanvasParamControl would render "unrecognised type", which reads as a broken document.
		return nullptr;
	}

	FUnrealCanvasParamBinding Binding;

	// Reads the document every build AND every paint, never a captured value: an undo, a collab write
	// or a commit from the details panel all change this string with nothing to tell the widget.
	TWeakObjectPtr<UUnrealCanvasBoardGraphNode> WeakNode(Node);
	Binding.Get = [WeakNode, ValueKey]() -> TSharedPtr<FJsonValue>
	{
		const UUnrealCanvasBoardGraphNode* Live = WeakNode.Get();
		if (!Live)
		{
			return nullptr;
		}
		const TSharedPtr<FJsonObject> Params = Live->GetParams();
		return Params.IsValid() ? Params->TryGetField(ValueKey) : nullptr;
	};

	const bool bEditable = Doc->CanSave();
	if (bEditable)
	{
		const FText TransactionLabel = FText::Format(
			LOCTEXT("NodeValueTransaction", "Set {0}"), FText::FromString(ValueKey));

		Binding.Set = [WeakNode, ValueKey, TransactionLabel](const TSharedPtr<FJsonValue>& Value)
		{
			UUnrealCanvasBoardGraphNode* Live = WeakNode.Get();
			// A real transaction with a params snapshot behind it -- the thing the face tile builder's
			// write path cannot do, because the node it edits lives in another document with no UObject.
			return Live && Live->SetParamInDocument(ValueKey, Value, TransactionLabel);
		};
	}

	return SNew(SBox)
		.Padding(4.f)
		[
			SNew(SUnrealCanvasParamControl)
			.AddMetaData<FTagMetaData>(FTagMetaData(
				*FString::Printf(TEXT("UnrealCanvas.NodeValue.%s"), *Node->GetUnrealCanvasNodeId())))
			.Spec(Spec)
			.Binding(Binding)
			.bEditable(bEditable)
		];
}

UnrealCanvasDisplaySource::FTarget SUnrealCanvasNode::ResolveContainerBody(
	const TSharedPtr<FJsonObject>& NodeJson,
	const FString& CanvasId,
	const FString& NodeId)
{
	// The walk reads documents; it never fetches one, because it runs inside a body build and a body
	// build must not block a frame on HTTP. Anything missing comes back as a canvas id to ask for.
	const UnrealCanvasDisplaySource::FTarget Target =
		UnrealCanvasDisplaySource::ResolveTarget(NodeJson, CanvasId, NodeId);

	// Requested whether or not anything resolved. The pending id is what the walk stopped on, and the
	// fallback id is a historical canvas that might beat what it did find -- asking for both is what
	// turns nesting into one document per rebuild instead of a dead end.
	RequestChildCanvas(Target.PendingCanvasId);
	RequestChildCanvas(Target.FallbackCanvasId);

	return Target;
}

void SUnrealCanvasNode::SetActivePass(const FString& PassId, FUnrealCanvasViewKey Key)
{
	// Write only. The redraw comes back through the store's broadcast, so this body takes the same
	// path as a pass picked in the maximized view -- one route, and no way for the two to drift.
	FUnrealCanvasViewStateStore::Get().SetActivePass(Key, PassId);
}

void SUnrealCanvasNode::OnActivePassChanged(const FUnrealCanvasViewKey& Key)
{
	if (!(Key == BodyViewKey))
	{
		return;
	}

	// The body, not the whole node: the pins and the title bar have no opinion about which pass is on
	// screen, and rebuilding them would re-create every pin widget to swap one picture.
	RefreshBody();
}

void SUnrealCanvasNode::RequestChildCanvas(const FString& CanvasId)
{
	if (CanvasId.IsEmpty() || RequestedCanvasIds.Contains(CanvasId))
	{
		return;
	}

	// Recorded BEFORE the request, not after: FUnrealCanvasBoardDocCache may call back inline, and a
	// callback that rebuilt the body and came back here would ask for the same document a second time.
	RequestedCanvasIds.Add(CanvasId);

	FUnrealCanvasBoardDocCache::Get().Request(CanvasId,
		[WeakSelf = TWeakPtr<SUnrealCanvasNode>(StaticCastSharedRef<SUnrealCanvasNode>(AsShared()))](TSharedPtr<FUnrealCanvasBoardDoc>)
		{
			// The document is in the cache by now; the body rebuild is what reads it. Rebuilt
			// unconditionally rather than only on success, because a failure changes nothing the body
			// shows and the guard against re-asking is the request set, not this branch.
			if (const TSharedPtr<SUnrealCanvasNode> Self = WeakSelf.Pin())
			{
				Self->RefreshBody();
			}
		});
}

int32 SUnrealCanvasNode::GetLiveMediaBonus() const
{
	const TSharedPtr<SGraphPanel> Panel = GetOwnerPanel();
	if (!Panel.IsValid() || !GraphNode)
	{
		return 0;
	}

	// The whole selection, not IsSelectedExclusively: box-selecting three results to compare them is a
	// statement about all three, and dropping two of them back to the bottom of the pool the moment the
	// third joins would be the opposite of what the gesture asked for.
	return Panel->SelectionManager.IsNodeSelected(GraphNode) ? UnrealCanvasLiveMedia::SelectedBonus : 0;
}

bool SUnrealCanvasNode::IsRunnable() const
{
	const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	return Node && FUnrealCanvasRunLauncher::IsRunnableNode(Node->GetNodeJson(), Node->GetUnrealCanvasKind());
}

TArray<FString> SUnrealCanvasNode::ResolveCanvasPath() const
{
	// The rule lives in the launcher, because the face's Generate button needs the same answer from a
	// widget that is not a node.
	return FUnrealCanvasRunLauncher::ResolveCanvasPath(GetCanvasId());
}

FUnrealCanvasNodeActionContext SUnrealCanvasNode::MakeActionContext() const
{
	FUnrealCanvasNodeActionContext Context;

	UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	if (!Node)
	{
		return Context;
	}

	Context.Doc = GetDocument();
	Context.CanvasId = GetCanvasId();
	Context.NodeId = Node->GetUnrealCanvasNodeId();
	Context.NodeJson = Node->GetNodeJson();
	Context.CanvasPath = ResolveCanvasPath();

	// Forwarded, not re-implemented: the view owns maximize, and it published whether it can do it when
	// it built this graph. Left unbound when the host did not offer it, which is what makes the
	// corresponding button absent rather than broken.
	if (const UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(Node->GetGraph()))
	{
		const FUnrealCanvasGraphHostOps& Ops = Graph->GetHostOps();

		// Captured raw, and safe: the delegate is owned by the graph, the node is owned by the same
		// graph, and the context is consumed within the click that made it.
		if (Ops.Maximize.IsBound())
		{
			Context.Maximize = FSimpleDelegate::CreateLambda([Op = Ops.Maximize, Node]() { Op.ExecuteIfBound(*Node); });
		}
	}

	return Context;
}

TSharedRef<SWidget> SUnrealCanvasNode::MakeActionStrip()
{
	const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	const FString NodeId = Node ? Node->GetUnrealCanvasNodeId() : TEXT("unknown");

	return UnrealCanvasNodeActions::BuildStrip(
		[this]() { return MakeActionContext(); },
		// The node's own id as the surface, so every button on a forty-node canvas is individually
		// nameable -- `UnrealCanvas.NodeAction.<node>.run`. A shared surface name would make forty Run buttons
		// answer to one query, which is exactly the ambiguity a driver cannot recover from.
		NodeId,
		// Room, asked per paint. Hover OR selected, because both are ways of saying "this one": hover is
		// the pointer's answer and selection is the keyboard's, and a strip that vanished when the mouse
		// left would be unusable from a selection made by box-select.
		TAttribute<bool>::CreateLambda([this]()
		{
			const TSharedPtr<SGraphPanel> Panel = GetOwnerPanel();
			return IsHovered() || (Panel.IsValid() && GraphNode && Panel->SelectionManager.IsNodeSelected(GraphNode));
		}));
}

TSharedRef<SWidget> SUnrealCanvasNode::MakeErrorBanner()
{
	const auto ErrorText = [this]()
	{
		const FUnrealCanvasNodeRunState State = GetRunState();
		return State.IsError() ? FText::FromString(State.ErrorMessage) : FText::GetEmpty();
	};

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.35f, 0.10f, 0.10f, 0.85f))
		.Padding(FMargin(6.f, 3.f))
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeErrorBanner")))
		.Visibility_Lambda([this]()
		{
			// The message, not the status. A node can be Error with nothing to say -- and a red strip
			// with no words in it tells the user only that something is wrong somewhere, which the chip
			// already did.
			const FUnrealCanvasNodeRunState State = GetRunState();
			return State.IsError() && !State.ErrorMessage.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda(ErrorText)
				.ToolTipText_Lambda(ErrorText)
				.TextStyle(FAppStyle::Get(), "SmallText")
				.ColorAndOpacity(FLinearColor::White)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeErrorText")))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				// Copy, because a provider error is the thing the user will paste into a ticket or a
				// search box, and a node is far too narrow to read a stack-trace-shaped message off.
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(4.f, 0.f))
				.ToolTipText(LOCTEXT("CopyErrorTip", "Copy this message"))
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeErrorCopy")))
				.OnClicked_Lambda([this]()
				{
					FPlatformApplicationMisc::ClipboardCopy(*GetRunState().ErrorMessage);
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CopyGlyph", "⎘"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(4.f, 0.f))
				.ToolTipText(LOCTEXT("DismissErrorTip", "Dismiss"))
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeErrorDismiss")))
				// Only a LIVE error can be dismissed. An error the document records is part of the
				// document, and clearing it means writing the canvas -- which this editor does not do. A
				// button that silently did nothing on half the errors it appears over would be worse
				// than no button, so it is absent there instead.
				.Visibility_Lambda([this]()
				{
					const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
					return Node && FUnrealCanvasRunStateStore::Get().Find(FUnrealCanvasRunKey{ GetCanvasId(), Node->GetUnrealCanvasNodeId() })
						? EVisibility::Visible
						: EVisibility::Collapsed;
				})
				.OnClicked_Lambda([this]()
				{
					if (const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode())
					{
						FUnrealCanvasRunStateStore::Get().Clear(FUnrealCanvasRunKey{ GetCanvasId(), Node->GetUnrealCanvasNodeId() });
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DismissGlyph", "✕"))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
		];
}

TSharedRef<SWidget> SUnrealCanvasNode::MakeErrorBodyWidget(const FUnrealCanvasNodeRunState& State) const
{
	return SNew(SVerticalBox)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeErrorBody")))
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ErrorGlyph", "⚠"))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 20))
			.ColorAndOpacity(FLinearColor(0.92f, 0.42f, 0.36f))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ProcessFailed", "Process Failed"))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FLinearColor(0.92f, 0.42f, 0.36f))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Center)
		.Padding(4.f, 2.f, 4.f, 0.f)
		[
			// The provider's own words, which are the only part of this that tells the user what to do
			// differently. Wrapped rather than ellipsized because the node is usually wide enough, and
			// the whole message is on the tooltip either way.
			SNew(STextBlock)
			.Text(FText::FromString(State.ErrorMessage))
			.ToolTipText(FText::FromString(State.ErrorMessage))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Justification(ETextJustify::Center)
			.Visibility(State.ErrorMessage.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
		];
}

void SUnrealCanvasNode::RefreshBody()
{
	if (!BodyHost.IsValid())
	{
		return;
	}

	// A container body asks the document cache for its child canvas, and the cache documents that a
	// document already in hand calls back INLINE -- so a rebuild can land inside the rebuild that asked
	// for it. The inner one would set the content and the outer one would then set it again from a
	// build that started before the document arrived, quietly winning with the staler answer. Dropped
	// rather than queued: the outer build is about to read the same cache the inner one just filled.
	if (bBuildingBody)
	{
		return;
	}
	TGuardValue<bool> Guard(bBuildingBody, true);

	const FUnrealCanvasNodeRunState State = GetRunState();
	const bool bRunning = IsEffectivelyRunning();

	bBodyBuiltForRunning = bRunning;
	BodyBuiltForStatus = State.Status;

	// A result, whatever else is true. A node that failed on its latest attempt but produced something
	// earlier keeps showing what it produced -- the failure is already announced by the header chip,
	// and blanking a good image to say "Process Failed" loses the more useful of the two facts. Same
	// order the web uses: the failure body is gated on there being no preview, no mesh and no video.
	if (const TSharedPtr<SWidget> Body = MakeBodyWidget())
	{
		BodyHost->SetContent(Body.ToSharedRef());
		return;
	}

	// Not while running: a node that is retrying after a failure is working, and "Process Failed" over
	// a live progress bar contradicts itself.
	if (State.IsError() && !bRunning)
	{
		// Recorded here rather than left blank, because a failure notice IS something the body drew: a
		// sweep counting blank bodies as display gaps would otherwise indict every node that simply
		// failed, which is a working UI reporting a working result.
		BodyReport.Factory = TEXT("Error");
		BodyHost->SetContent(MakeErrorBodyWidget(State));
		return;
	}

	if (!EmptyBodyReason.IsEmpty())
	{
		BodyHost->SetContent(
			SNew(STextBlock)
			.Text(EmptyBodyReason)
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Justification(ETextJustify::Center)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeBodyEmpty"))));
		return;
	}

	BodyHost->SetContent(SNullWidget::NullWidget);
}

void SUnrealCanvasNode::RebuildRunAffordances()
{
	if (!RunChipsHost.IsValid() || !ProgressBarHost.IsValid())
	{
		return;
	}

	if (!IsEffectivelyRunning())
	{
		// Emptied rather than hidden, so the throbber's and the marquee's animation timers stop with the
		// run instead of lingering on every node of every canvas that has ever been busy.
		RunChipsHost->SetContent(SNullWidget::NullWidget);
		ProgressBarHost->SetContent(SNullWidget::NullWidget);
		return;
	}

	TSharedRef<SHorizontalBox> Chips = SNew(SHorizontalBox);

	Chips->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 2.f, 4.f, 0.f)
		[
			SNew(SCircularThrobber)
			.Radius(7.f)
			.NumPieces(6)
			.Period(0.75f)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeThrobber")))
		];

	Chips->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 2.f, 6.f, 0.f)
		[
			// Live-only. Bound rather than stamped: this is the one readout on the node that
			// changes with nothing else changing, and it is also what tells the user a stalled run is
			// still a run.
			SNew(STextBlock)
			.Text_Lambda([this]()
			{
				const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
				const double StartedAt = Node ? Node->GetEffectiveRunStartedAtMs() : 0.0;
				return StartedAt > 0.0
					? FText::FromString(FUnrealCanvasNodeRunState::FormatElapsed(FUnrealCanvasNodeRunState::NowMs() - StartedAt))
					: FText::GetEmpty();
			})
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeTimer")))
		];

	Chips->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 2.f, 6.f, 0.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return FText::FromString(GetRunState().ProgressText()); })
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FLinearColor::White)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeProgress")))
		];

	Chips->AddSlot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		.Padding(0.f, 2.f, 0.f, 0.f)
		[
			SNew(SBox)
			.MaxDesiredWidth(UnrealCanvasNodeDefs::StatusMessageMaxWidth)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return FText::FromString(GetRunState().StatusMessage); })
				.ToolTipText_Lambda([this]() { return FText::FromString(GetRunState().StatusMessage); })
				.TextStyle(FAppStyle::Get(), "SmallText")
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeStatusMessage")))
			]
		];

	RunChipsHost->SetContent(Chips);

	ProgressBarHost->SetContent(
		SNew(SBox)
		.HeightOverride(UnrealCanvasNodeDefs::ProgressBarHeight)
		[
			// An unset Percent is the engine's marquee, which is what an indeterminate run should show
			// and is the same distinction the web draws with its shimmer. Bound, because a provider can
			// start indeterminate and begin reporting a percentage part-way through a run.
			SNew(SProgressBar)
			.Percent_Lambda([this]() { return GetRunState().Progress; })
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.NodeProgressBar")))
		]);
}

void SUnrealCanvasNode::OnRunStateChanged()
{
	const FUnrealCanvasNodeRunState State = GetRunState();
	const bool bRunning = IsEffectivelyRunning();

	// The chips are attribute-bound, so a percentage or a phase change needs nothing from here. Only
	// the transitions matter: whether the affordances should exist at all, and whether the body's
	// account of this node has changed.
	if (bRunning != bBodyBuiltForRunning || State.Status != BodyBuiltForStatus)
	{
		RefreshBody();
		RebuildRunAffordances();
	}
}

FReply SUnrealCanvasNode::OnPreviewMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// A node body is mostly viewer, and a viewer you can interact with has to consume the press it
	// acts on -- a video toggles play, an image starts a pan. Slate then routes the release to that
	// widget, so `SNodePanel` never sees the click and never selects the node. On a real canvas that
	// means most of most nodes stops selecting them, and which part still works depends on what the
	// node last produced.
	//
	// Tunnelling fixes it at the one place that knows about both halves. This runs on the way DOWN,
	// before any descendant sees the event, so the node is selected whatever the body then decides
	// to do with the press.
	//
	// The two branches are not symmetric, and the asymmetry is the point:
	//
	//  * With ctrl or shift held, this is unambiguously a SELECTION gesture -- nobody ctrl-clicks a
	//    video to play it -- so mirror the panel's own up-time rule (shift adds, ctrl toggles) and
	//    consume the press. Consuming it is what makes the gesture correct rather than merely
	//    present: leaving it to bubble would let the panel apply the same toggle a second time on
	//    release and cancel this one out. It also makes ctrl-click work over a body that swallows
	//    presses, where today it does nothing at all.
	//
	//  * With no modifier, the body's own gesture has to survive, so mirror `StartDraggingNode` --
	//    what the panel itself calls on press -- and return Unhandled. That only selects a node that
	//    is not already selected, so pressing one node of a multi-selection does not collapse it
	//    before anything has moved, and the panel repeating `SelectSingleNode` on release is
	//    idempotent for the same node.
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !GraphNode)
	{
		return FReply::Unhandled();
	}

	const TSharedPtr<SGraphPanel> Panel = GetOwnerPanel();
	if (!Panel.IsValid())
	{
		return FReply::Unhandled();
	}

	if (MouseEvent.IsControlDown() || MouseEvent.IsShiftDown())
	{
		Panel->SelectionManager.ClickedOnNode(GraphNode, MouseEvent);
		return FReply::Handled();
	}

	Panel->SelectionManager.StartDraggingNode(GraphNode, MouseEvent);
	return FReply::Unhandled();
}

FVector2D SUnrealCanvasNode::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	// Per-axis rather than wholesale: a node the document sized on one axis only honours that axis
	// and still fits its content on the other, instead of being forced to a made-up number.
	const FVector2D ContentSize = SGraphNodeResizable::ComputeDesiredSize(LayoutScaleMultiplier);

	const double DesiredX = UserSize.X > 0.f ? static_cast<double>(UserSize.X) : ContentSize.X;
	const double DesiredY = UserSize.Y > 0.f ? static_cast<double>(UserSize.Y) : ContentSize.Y;

	return FVector2D(
		FMath::Max(DesiredX, static_cast<double>(UnrealCanvasNodeDefs::MinSize.X)),
		FMath::Max(DesiredY, static_cast<double>(UnrealCanvasNodeDefs::MinSize.Y)));
}

float SUnrealCanvasNode::GetTitleBarHeight() const
{
	return TitleBar.IsValid() ? TitleBar->GetDesiredSize().Y : 0.f;
}

FVector2f SUnrealCanvasNode::GetNodeMinimumSize2f() const
{
	return UnrealCanvasNodeDefs::MinSize;
}

FVector2f SUnrealCanvasNode::GetNodeMaximumSize2f() const
{
	return UnrealCanvasNodeDefs::MaxSize;
}

FSlateRect SUnrealCanvasNode::GetHitTestingBorder() const
{
	// Zero means FindMouseZone can only ever answer "title bar" or "inside", so no resize gesture can
	// start and no resize cursor is offered. See the header for why the gate is here as well as in the
	// base class's own OnMouseButtonDown.
	if (!IsEditable.Get())
	{
		return FSlateRect(0.f, 0.f, 0.f, 0.f);
	}

	return UnrealCanvasNodeDefs::ResizeBorder;
}

FReply SUnrealCanvasNode::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// Before Super, which copies UserSize into StoredUserSize and DragSize: a widget whose cache had gone
	// stale would resize from a size that is not on screen and jump on the first pixel.
	SyncSizeFromNode();

	FReply Reply = SGraphNodeResizable::OnMouseButtonDown(MyGeometry, MouseEvent);

	if (bUserIsDragging && !ResizeTransactionPtr.IsValid())
	{
		// The base class's own handle, deliberately, so there is still exactly one transaction per gesture
		// and its own mouse-up closes it -- this only moves the opening earlier, to before the first snap
		// step is applied. See the header.
		//
		// A click on the border that never moves costs nothing: ResizeNode refuses a size that did not
		// change, and a transaction whose records hold no changes is popped off the undo buffer by
		// UTransBuffer::End rather than left there as a step that undoes nothing.
		ResizeTransactionPtr =
			MakeShared<FScopedTransaction>(LOCTEXT("ResizeUnrealCanvasNode", "Resize Unreal Canvas Node"));
	}

	return Reply;
}

FReply SUnrealCanvasNode::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const bool bWasResizing = bUserIsDragging;

	// Super first: it does the final rounding of UserSize, applies it through ResizeNode, and closes the
	// transaction. Only then is there a size worth writing down.
	FReply Reply = SGraphNodeResizable::OnMouseButtonUp(MyGeometry, MouseEvent);

	if (!bWasResizing || bUserIsDragging)
	{
		return Reply;
	}

	if (UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode())
	{
		Node->CommitSizeToDocument();

		// And the position, which is not redundant: dragging the LEFT or TOP border moves the node as well
		// as resizing it, and SGraphNodeResizable performs that move by calling `SGraphNode::MoveTo`
		// *qualified* -- which skips this class's override, so the one place that normally commits a
		// position never hears about it. Without this, a left-edge resize saves the new width against the
		// old X and the node walks across the canvas on reload.
		Node->CommitPositionToDocument();
	}

	return Reply;
}

void SUnrealCanvasNode::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SGraphNodeResizable::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Not while dragging: mid-gesture the widget's UserSize is the truth and the node object is following
	// it, so re-reading the node would be harmless but pointless -- and the moment either rounds
	// differently from the other it would be a fight.
	if (!bUserIsDragging)
	{
		SyncSizeFromNode();
	}
}

void SUnrealCanvasNode::SyncSizeFromNode()
{
	const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode();
	if (!Node)
	{
		return;
	}

	const FVector2f NodeSize = Node->GetSize();
	if (UserSize == NodeSize)
	{
		return;
	}

	UserSize = NodeSize;

	// Prepass, because the size a node draws at IS its desired size -- ComputeDesiredSize reads UserSize,
	// and without this an undo would change the data and leave the picture alone.
	Invalidate(EInvalidateWidgetReason::Prepass);
}

void SUnrealCanvasNode::MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty)
{
	SGraphNodeResizable::MoveTo(NewPosition, NodeFilter, bMarkDirty);

	if (!bMarkDirty)
	{
		return;
	}

	if (UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode())
	{
		// No-op when the rounded position is unchanged, which is why this can be called unconditionally
		// -- including on the nodes a multi-select drag swept along but did not actually move.
		Node->CommitPositionToDocument();
	}
}

TSharedPtr<SGraphPin> SUnrealCanvasNode::CreatePinWidget(UEdGraphPin* Pin) const
{
	TSharedPtr<SGraphPin> PinWidget = SGraphNodeResizable::CreatePinWidget(Pin);

	// The node id as well as the pin id, because pin ids are only unique within a node: `image` is the
	// input of most of the generators on a canvas, so a tag naming only the pin would match a dozen
	// widgets and a harness would wire an arbitrary one of them.
	if (PinWidget.IsValid() && Pin)
	{
		if (const UUnrealCanvasBoardGraphNode* Node = GetUnrealCanvasNode())
		{
			PinWidget->AddMetadata(MakeShared<FTagMetaData>(FName(
				*FString::Printf(TEXT("UnrealCanvas.Pin.%s.%s"), *Node->GetUnrealCanvasNodeId(), *Pin->PinName.ToString()))));
		}
	}

	return PinWidget;
}

#undef LOCTEXT_NAMESPACE
