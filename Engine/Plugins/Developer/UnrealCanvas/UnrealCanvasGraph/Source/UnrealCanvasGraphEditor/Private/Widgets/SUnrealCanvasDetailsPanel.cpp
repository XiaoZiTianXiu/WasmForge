// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasDetailsPanel.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasDebugState.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasPinControlSpec.h"
#include "UnrealCanvasServiceRegistryCache.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/UnrealCanvasPanelRows.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SUnrealCanvasParamControl.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasDetailsPanel"

/** Named, not anonymous: UnrealCanvasGraphEditor builds with unity on, and two anonymous namespaces in one
 *  merged translation unit collide on the first name they happen to share. */
namespace UnrealCanvasDetailsPanelLocal
{
	// The display vocabulary is UnrealCanvasParamDisplay's, not this file's, and that is the point: the
	// param CONTROL renders the same values in its read-only fallbacks, and the moment those were two
	// implementations the panel and the widget it hosts could disagree about what a param says. Pulled
	// in by name rather than with a blanket `using namespace` so it is obvious at the call sites below
	// which vocabulary they are speaking.
	using UnrealCanvasParamDisplay::WarningColor;
	using UnrealCanvasParamDisplay::Truncate;
	using UnrealCanvasParamDisplay::JsonValueToString;
	using UnrealCanvasParamDisplay::FormatParamValue;

	/** The kind definition for the selection, or null when the manifest has not landed or does not
	 *  name the kind. */
	const FUnrealCanvasNodeKind* FindKind(const FUnrealCanvasNodeSelected& Selection)
	{
		if (Selection.Kind.IsNone() || !FUnrealCanvasManifestCache::Get().IsLoaded())
		{
			return nullptr;
		}
		return FUnrealCanvasManifestCache::Get().GetManifest().FindKind(Selection.Kind);
	}

	/**
	 * What this selection lets a user change, and why -- one function, so the row on screen and the
	 * line on the debug channel cannot drift into saying different things.
	 *
	 * Three distinct conditions, and telling them apart is the whole value of it: a lossy document
	 * cannot be written at all (and would refuse a run's result too), an unbound commit means this
	 * selection has no write path for a structural reason, and the normal case is fully editable.
	 *
	 * The editable line spends its words on the model, because that is the one edit here with a
	 * consequence a user cannot see coming: it rewrites the node's input pins. Saying so is also what
	 * makes a KEPT wired pin read as the promise it is rather than as a reconciler that missed one.
	 */
	FText EditingNote(const FUnrealCanvasNodeSelected& Selection, bool& bOutIsWarning)
	{
		bOutIsWarning = true;

		if (Selection.Doc.IsValid() && !Selection.Doc->CanSave())
		{
			return FText::Format(
				LOCTEXT("ReadOnlyLossy", "This canvas cannot be saved at all: {0}\nNothing here can be edited, and a run could not record a result on it."),
				Selection.Doc->GetLossyLoadReason());
		}
		if (!Selection.CommitParam.IsBound())
		{
			return LOCTEXT("ReadOnlyNoCommit", "Read-only: this selection has no write path to the document.");
		}

		bOutIsWarning = false;
		return LOCTEXT("EditingParams",
			"Edits save automatically. Changing the model re-derives this node's input pins; a wired pin the new model does not declare is kept.");
	}

	TSharedPtr<FJsonObject> GetParams(const FUnrealCanvasNodeSelected& Selection)
	{
		if (!Selection.NodeJson.IsValid())
		{
			return nullptr;
		}
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (Selection.NodeJson->TryGetObjectField(TEXT("params"), Params) && Params)
		{
			return *Params;
		}
		return nullptr;
	}

	/** The model id this node dispatches on, read from the param key the KIND names. Never guessed:
	 *  image and mesh kinds store it under `modelId`, video and audio under `model`. */
	FString ResolveModelId(const FUnrealCanvasNodeSelected& Selection, const FUnrealCanvasNodeKind* KindDef)
	{
		if (!KindDef || KindDef->ModelParamKey.IsEmpty())
		{
			return FString();
		}

		const TSharedPtr<FJsonObject> Params = GetParams(Selection);
		FString ModelId;
		if (Params.IsValid())
		{
			Params->TryGetStringField(KindDef->ModelParamKey, ModelId);
		}

		if (ModelId.IsEmpty() && KindDef->DefaultParams.IsValid())
		{
			// An unset model is not "no model": the node runs on the kind's factory default, which is
			// what the web's picker shows selected on a freshly created node.
			KindDef->DefaultParams->TryGetStringField(KindDef->ModelParamKey, ModelId);
		}

		return ModelId;
	}

	FText DescribeLifecycle(const FUnrealCanvasLifecycleEntry& Entry, const FString& Replacement)
	{
		FText Status;
		switch (Entry.Status)
		{
		case EUnrealCanvasLifecycleStatus::Deprecated: Status = LOCTEXT("LifecycleDeprecated", "deprecated"); break;
		case EUnrealCanvasLifecycleStatus::Retired:    Status = LOCTEXT("LifecycleRetired", "retired"); break;
		default:                                 Status = LOCTEXT("LifecycleActive", "active"); break;
		}

		if (!Entry.RetiresAt.IsEmpty())
		{
			Status = FText::Format(LOCTEXT("LifecycleRetiresAt", "{0} — retires {1}"),
				Status, FText::FromString(Entry.RetiresAt));
		}
		if (!Entry.Reason.IsEmpty())
		{
			Status = FText::Format(LOCTEXT("LifecycleReason", "{0} ({1})"), Status, FText::FromString(Entry.Reason));
		}
		if (!Replacement.IsEmpty())
		{
			Status = FText::Format(LOCTEXT("LifecycleReplacement", "{0} — replaced by {1}"),
				Status, FText::FromString(Replacement));
		}
		return Status;
	}
}

void SUnrealCanvasDetailsPanel::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(8.f)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.DetailsPanel")))
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SAssignNew(Content, SVerticalBox)
			]
		]
	];

	Rebuild();
	FetchRegistry();
}

void SUnrealCanvasDetailsPanel::FetchRegistry()
{
	TWeakPtr<SUnrealCanvasDetailsPanel> WeakSelf = SharedThis(this);

	FUnrealCanvasServiceRegistryCache::Get().EnsureLoaded(
		[WeakSelf](bool bSuccess, const FText& Error)
		{
			TSharedPtr<SUnrealCanvasDetailsPanel> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			Self->bRegistryPending = false;
			Self->RegistryError = bSuccess ? FText::GetEmpty() : Error;

			if (!bSuccess)
			{
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
					"[UnrealCanvasGraphEditor] Service registry unavailable; node params will show unlabelled: %ls",
					*Error.ToString());
			}

			// Rebuild unconditionally: a node selected before the registry landed is currently being
			// described as if it had no schema, and that description is now wrong either way.
			Self->Rebuild();
		});
}

void SUnrealCanvasDetailsPanel::SetSelection(const FUnrealCanvasNodeSelected& InSelection)
{
	Selection = InSelection;
	Rebuild();
}

TSet<FString> SUnrealCanvasDetailsPanel::BuildConnectedPinNames() const
{
	TSet<FString> Names;
	for (const FUnrealCanvasSelectedPin& Pin : Selection.Pins)
	{
		// Outputs are excluded: `anyPinConnected` asks what is feeding this node, and a node whose
		// result is consumed downstream has not thereby gained an input.
		if (Pin.bOutput || Pin.LinkCount <= 0)
		{
			continue;
		}

		Names.Add(Pin.Name);

		const FString Root = UnrealCanvasParamSpec::VariadicFamilyRoot(Pin.Name);
		if (!Root.IsEmpty())
		{
			Names.Add(Root);
		}
	}
	return Names;
}

void SUnrealCanvasDetailsPanel::Rebuild()
{
	if (!Content.IsValid())
	{
		return;
	}

	Content->ClearChildren();

	if (Selection.SelectionCount != 1 || !Selection.NodeJson.IsValid())
	{
		// The two empty states are worded differently on purpose: "nothing selected" is an
		// instruction, "3 selected" is a statement about this panel's scope.
		const FText Empty = (Selection.SelectionCount > 1)
			? FText::Format(LOCTEXT("MultiSelected",
				"{0} nodes selected — the details panel describes one node at a time."),
				FText::AsNumber(Selection.SelectionCount))
			: LOCTEXT("NothingSelected", "Select a node to see its details.");

		Content->AddSlot()
			.AutoHeight()
			.Padding(0.f, 4.f)
			[
				SNew(STextBlock)
				.Text(Empty)
				.AutoWrapText(true)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Details.Empty")))
			];

		// Published on this path too, and cleared first. A channel that only spoke when there was
		// something to describe would leave the last node's params as the current answer for as long as
		// nothing is selected -- stale and confident, which is the one failure mode a debug channel
		// must not have.
		RenderedSpecs.Reset();
		RenderedHiddenCount = 0;
		RenderedModelId.Reset();
		RenderedModelLabel.Reset();
		bRenderedModelKnown = false;
		bRenderedModelPicker = false;
		RenderedModelSpec = FUnrealCanvasParamSpec();
		PublishDebugState(TEXT("details"));
		return;
	}

	Content->AddSlot().AutoHeight()[BuildNodeSection()];
	Content->AddSlot().AutoHeight()[BuildModelSection()];
	Content->AddSlot().AutoHeight()[BuildParamSection()];
	Content->AddSlot().AutoHeight()[BuildPinSection()];

	// After the sections, not before: PublishDebugState reports what BuildParamSection recorded.
	PublishDebugState(TEXT("details"));
}

void SUnrealCanvasDetailsPanel::RequestRebuild()
{
	if (bRebuildQueued)
	{
		return;
	}
	bRebuildQueued = true;
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SUnrealCanvasDetailsPanel::RebuildOnTick));
}

EActiveTimerReturnType SUnrealCanvasDetailsPanel::RebuildOnTick(double InCurrentTime, float InDeltaTime)
{
	bRebuildQueued = false;
	Rebuild();
	return EActiveTimerReturnType::Stop;
}

void SUnrealCanvasDetailsPanel::PublishDebugState(const FString& Event) const
{
	if (!UnrealCanvasDebugState::IsEnabled())
	{
		return;
	}

	using namespace UnrealCanvasDetailsPanelLocal;

	const TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	State->SetNumberField(TEXT("selectionCount"), Selection.SelectionCount);
	State->SetBoolField(TEXT("editable"), Selection.CommitParam.IsBound());

	// Why it is or is not editable, in the same words the panel shows -- from the same function, so a
	// check can assert on the reason rather than on the presence of a widget that is always there.
	bool bEditingIsWarning = false;
	State->SetStringField(TEXT("editNote"), EditingNote(Selection, bEditingIsWarning).ToString());
	State->SetBoolField(TEXT("canSave"), !Selection.Doc.IsValid() || Selection.Doc->CanSave());

	if (Selection.SelectionCount != 1 || !Selection.NodeJson.IsValid())
	{
		UnrealCanvasDebugState::EmitIfChanged(TEXT("details"), Event, State);
		return;
	}

	State->SetStringField(TEXT("nodeId"), Selection.NodeId);
	State->SetStringField(TEXT("kind"), Selection.Kind.ToString());
	State->SetStringField(TEXT("model"), RenderedModelId);
	State->SetStringField(TEXT("modelLabel"), RenderedModelLabel);
	State->SetBoolField(TEXT("modelKnown"), bRenderedModelKnown);
	State->SetBoolField(TEXT("modelPicker"), bRenderedModelPicker);
	State->SetNumberField(TEXT("hiddenCount"), RenderedHiddenCount);

	const TSharedPtr<FJsonObject> DocParams = GetParams(Selection);

	// The Model row's key and its option list, published on exactly the terms the param rows are: the
	// key is what a commit writes (it is the kind manifest's, NOT `model` for every kind, which is the
	// one thing about this row nothing may guess), and the values come from the same OptionsFor call
	// the combo itself made, so `UnrealCanvas.ParamOption.<key>.<index>` and `modelOptions[index]` are the
	// same row. Only published when there IS a picker -- a read-only row has no rows to offer, and an
	// empty array would read as "the registry offers nothing".
	if (bRenderedModelPicker)
	{
		State->SetStringField(TEXT("modelKey"), RenderedModelSpec.Key);

		bool bModelIsDefault = false;
		const TSharedPtr<FJsonValue> ResolvedModel =
			UnrealCanvasParamDisplay::ResolveValue(RenderedModelSpec, DocParams, bModelIsDefault);

		TArray<TSharedPtr<FJsonValue>> ModelOptions;
		for (const FUnrealCanvasParamOption& Option : SUnrealCanvasParamControl::OptionsFor(RenderedModelSpec, ResolvedModel))
		{
			ModelOptions.Add(MakeShared<FJsonValueString>(Option.Value));
		}
		State->SetArrayField(TEXT("modelOptions"), ModelOptions);
	}

	TArray<TSharedPtr<FJsonValue>> Params;
	for (const FUnrealCanvasParamSpec& Spec : RenderedSpecs)
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("key"), Spec.Key);
		Entry->SetStringField(TEXT("type"), Spec.RawType);

		// The one fact nothing else can report. A dropdown and a text box showing "1024x1024" are
		// indistinguishable to a widget query, so "the workflow shows a text field instead of a
		// dropdown" is invisible to every value assertion we have -- unless the panel says which
		// control it built.
		const FString Control = SUnrealCanvasParamControl::ControlKindFor(Spec);
		Entry->SetStringField(TEXT("control"), Control);

		// Two readings of the same value, and both are load-bearing. `value` is what a user sees: an
		// option's LABEL where it has one, "random (re-rolled each run)" for a seed at its sentinel.
		// `raw` is what the document holds. A check that had only the label could not tell a panel
		// following the document from one following its own widget, because for most enums the label
		// and the value are the same string -- and it would be wrong, not merely weak, on the enums
		// where they differ.
		bool bIsDefault = false;
		Entry->SetStringField(TEXT("value"), FormatParamValue(Spec, DocParams, bIsDefault));

		bool bUnusedDefault = false;
		const TSharedPtr<FJsonValue> Resolved = UnrealCanvasParamDisplay::ResolveValue(Spec, DocParams, bUnusedDefault);
		Entry->SetStringField(TEXT("raw"), JsonValueToString(Resolved));

		Entry->SetBoolField(TEXT("default"), bIsDefault);
		Entry->SetBoolField(TEXT("editable"), Selection.CommitParam.IsBound());

		// Selects publish their rows, everything else publishes only how many the schema declared.
		// The distinction matters because OptionsFor synthesises a row for a value no option claims --
		// correct for a combo, meaningless for a text box, which has no rows at all.
		if (Control == TEXT("select"))
		{
			// The same list the combo built, in the same order, so `UnrealCanvas.ParamOption.<key>.<index>`
			// names a row and this names the value that row will write. Publishing Spec.Options instead
			// would be off by one whenever the synthetic entry is present -- which is precisely the case
			// worth testing.
			const TArray<FUnrealCanvasParamOption> Offered = SUnrealCanvasParamControl::OptionsFor(Spec, Resolved);

			TArray<TSharedPtr<FJsonValue>> OptionValues;
			OptionValues.Reserve(Offered.Num());
			for (const FUnrealCanvasParamOption& Option : Offered)
			{
				OptionValues.Add(MakeShared<FJsonValueString>(Option.Value));
			}
			Entry->SetArrayField(TEXT("optionValues"), OptionValues);
			Entry->SetNumberField(TEXT("options"), Offered.Num());
		}
		else
		{
			Entry->SetNumberField(TEXT("options"), Spec.Options.Num());
		}

		Params.Add(MakeShared<FJsonValueObject>(Entry));
	}
	State->SetArrayField(TEXT("params"), Params);

	UnrealCanvasDebugState::EmitIfChanged(TEXT("details"), Event, State);
}

TSharedRef<SWidget> SUnrealCanvasDetailsPanel::BuildNodeSection() const
{
	using namespace UnrealCanvasDetailsPanelLocal;

	const FUnrealCanvasNodeKind* KindDef = FindKind(Selection);

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	Box->AddSlot().AutoHeight()
		[UnrealCanvasPanelRows::SectionHeader(LOCTEXT("NodeSection", "Node"))];

	Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[UnrealCanvasPanelRows::LabelValue(LOCTEXT("NodeTitleLabel", "Name"),
			Selection.Title, TEXT("UnrealCanvas.Details.NodeTitle"))];

	// The kind row carries the manifest's verdict, because "this build does not know this kind" is
	// the difference between a node that renders plainly and a node that is actually broken.
	const FText KindValue = Selection.bUnknownKind
		? FText::Format(LOCTEXT("UnknownKindValue", "{0} — not in this build's node-kind manifest"),
			FText::FromName(Selection.Kind))
		: (KindDef && !KindDef->Label.IsEmpty()
			? FText::Format(LOCTEXT("KnownKindValue", "{0} ({1})"),
				FText::FromString(KindDef->Label), FText::FromName(Selection.Kind))
			: FText::FromName(Selection.Kind));

	Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[UnrealCanvasPanelRows::LabelValue(LOCTEXT("KindLabel", "Kind"), KindValue, TEXT("UnrealCanvas.Details.Kind"),
			Selection.bUnknownKind ? TOptional<FSlateColor>(WarningColor) : TOptional<FSlateColor>())];

	Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[UnrealCanvasPanelRows::LabelValue(LOCTEXT("NodeIdLabel", "Id"),
			FText::FromString(Selection.NodeId), TEXT("UnrealCanvas.Details.NodeId"))];

	if (KindDef && !KindDef->Category.IsNone())
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("CategoryLabel", "Category"),
				FText::FromName(KindDef->Category), TEXT("UnrealCanvas.Details.Category"))];
	}

	// Asked of the DOCUMENT, not of the kind: a node that carries a child-canvas pointer has one,
	// whatever kind it is, which is the same rule the double-click navigation uses.
	const FString ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(Selection.NodeJson);
	if (!ChildCanvasId.IsEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ChildCanvasLabel", "Child canvas"),
				FText::FromString(ChildCanvasId), TEXT("UnrealCanvas.Details.ChildCanvas"),
				TOptional<FSlateColor>(),
				LOCTEXT("ChildCanvasTip", "Double-click the node to open this canvas."))];
	}

	bool bEditingIsWarning = false;
	const FText Editing = EditingNote(Selection, bEditingIsWarning);

	// Tagged for what the row IS, not for one of the three things it can say. It was called
	// `UnrealCanvas.Details.ReadOnly` and it is present on every selection, editable or not -- so a check
	// asserting its presence to prove a canvas was read-only was asserting nothing at all, and passed
	// on the editable canvas it was pointed at by mistake. The state it reports is on the debug
	// channel (`editNote`), where it can be read rather than inferred from a tag name.
	Box->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 2.f)
		[UnrealCanvasPanelRows::LabelValue(LOCTEXT("EditingLabel", "Editing"),
			Editing, TEXT("UnrealCanvas.Details.Editing"),
			bEditingIsWarning ? TOptional<FSlateColor>(WarningColor) : TOptional<FSlateColor>())];

	return Box;
}

TSharedRef<SWidget> SUnrealCanvasDetailsPanel::BuildModelSection()
{
	using namespace UnrealCanvasDetailsPanelLocal;

	RenderedModelLabel.Reset();
	bRenderedModelKnown = false;
	bRenderedModelPicker = false;
	RenderedModelSpec = FUnrealCanvasParamSpec();

	const FUnrealCanvasNodeKind* KindDef = FindKind(Selection);
	if (!KindDef || KindDef->ServiceCategory.IsNone())
	{
		// No picker for this kind. A "Model: none" row would imply one was expected and missing.
		return SNullWidget::NullWidget;
	}

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[UnrealCanvasPanelRows::SectionHeader(LOCTEXT("ModelSection", "Model"))];

	const FString ModelId = ResolveModelId(Selection, KindDef);

	if (!FUnrealCanvasServiceRegistryCache::Get().IsLoaded())
	{
		const FText Status = bRegistryPending
			? LOCTEXT("RegistryLoading", "loading service registry…")
			: FText::Format(LOCTEXT("RegistryFailed", "service registry unavailable — {0}"), RegistryError);

		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ModelLabel", "Model"),
				ModelId.IsEmpty() ? LOCTEXT("ModelUnset", "(not set)") : FText::FromString(ModelId),
				TEXT("UnrealCanvas.Details.Model"))];

		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ModelStatusLabel", "Status"), Status,
				TEXT("UnrealCanvas.Details.ModelStatus"), TOptional<FSlateColor>(WarningColor))];

		return Box;
	}

	const FUnrealCanvasServiceRegistry& Registry = FUnrealCanvasServiceRegistryCache::Get().GetRegistry();
	const bool bStrict = FUnrealCanvasServiceRegistryCache::Get().IsStrictApproval();
	const FUnrealCanvasServiceSchema* Schema = ModelId.IsEmpty() ? nullptr : Registry.FindService(ModelId);

	// One statement of what this row is showing, made before the two arms diverge, so the picker arm and
	// the read-only arm cannot report it differently. `known` is the distinction a label alone loses: a
	// model whose id resolves and one the registry has never heard of both print a non-empty string.
	bRenderedModelKnown = Schema != nullptr;
	RenderedModelLabel = Schema
		? Schema->GetDisplayLabel()
		: (ModelId.IsEmpty() ? FString() : ModelId);

	// The kind's factory default, which is what an UNSET model actually runs on -- so it is also what the
	// picker has to show selected on a node nobody has touched, exactly as the web's does.
	FString RecommendedId;
	if (KindDef->DefaultParams.IsValid())
	{
		KindDef->DefaultParams->TryGetStringField(KindDef->ModelParamKey, RecommendedId);
	}

	if (Selection.CommitParam.IsBound() && !KindDef->ModelParamKey.IsEmpty())
	{
		// A real picker, built through BuildParamControl like every other dropdown on this panel rather
		// than as a bespoke widget: the model IS a param, it commits through the same FUnrealCanvasCommitParam,
		// and a second combo-box implementation here is exactly the duplication that lets one of them
		// forget the numeric/undo/rebuild rules the other learned.
		//
		// The option list is MakeModelSpec's, which is the same list the pin-control layer offers when a
		// static source is wired into a model key -- so the picker in the panel and the picker on a
		// workflow face cannot disagree about what this category contains.
		FUnrealCanvasParamSpec ModelSpec = UnrealCanvasPinControlSpec::MakeModelSpec(
			FUnrealCanvasPinControlContext::FromCaches(),
			KindDef->ServiceCategory,
			KindDef->ModelParamKey,
			UnrealCanvasPinControlSpec::ReadModelAllowlist(Selection.NodeJson));

		if (!RecommendedId.IsEmpty())
		{
			ModelSpec.Default = MakeShared<FJsonValueString>(RecommendedId);
		}

		bRenderedModelPicker = true;
		RenderedModelSpec = ModelSpec;

		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelWidget(LOCTEXT("ModelLabel2", "Model"), BuildParamControl(ModelSpec),
				TEXT("UnrealCanvas.Details.Model"),
				LOCTEXT("ModelPickerTip",
					"Changing the model re-derives this node's input pins from the new schema. A wired pin the "
					"new model does not declare is KEPT rather than disconnected, and reported as unmapped when "
					"the node runs."))];

		// The stored id resolving to nothing is a state the combo can show (it inserts the raw id with a
		// "not offered by this model" label) but cannot EXPLAIN, and the two causes want different actions:
		// a retired model is a pick-something-else, a server that predates the id is a check-your-server.
		if (!ModelId.IsEmpty() && !Schema)
		{
			Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
				[UnrealCanvasPanelRows::LabelValue(FText::GetEmpty(),
					FText::Format(LOCTEXT("ModelUnknown2", "'{0}' is not in this server's registry"),
						FText::FromString(ModelId)),
					TEXT("UnrealCanvas.Details.ModelUnknown"), TOptional<FSlateColor>(WarningColor))];
		}
	}
	else
	{
		// No commit path -- a read-only document, or a selection that arrived without one. Same row, same
		// tag, so nothing downstream (harness included) has to know which arm it got.
		const FText ModelValue = ModelId.IsEmpty()
			? LOCTEXT("ModelUnset2", "(not set)")
			: (Schema
				? FText::Format(LOCTEXT("ModelKnown", "{0} ({1})"),
					FText::FromString(Schema->GetDisplayLabel()), FText::FromString(ModelId))
				: FText::Format(LOCTEXT("ModelUnknown", "{0} — not in this server's registry"),
					FText::FromString(ModelId)));

		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ModelLabel2", "Model"), ModelValue, TEXT("UnrealCanvas.Details.Model"),
				(!ModelId.IsEmpty() && !Schema) ? TOptional<FSlateColor>(WarningColor) : TOptional<FSlateColor>())];
	}

	if (Schema && !Schema->Provider.IsEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ProviderLabel", "Provider"),
				FText::FromString(Schema->Provider), TEXT("UnrealCanvas.Details.Provider"))];
	}

	if (!ModelId.IsEmpty())
	{
		const EUnrealCanvasExecutability Executability = Registry.GetExecutability(ModelId, bStrict);
		const FString Reason = FUnrealCanvasServiceRegistry::DescribeExecutability(Executability);

		const FText StatusValue = (Executability == EUnrealCanvasExecutability::Allowed)
			? FText::Format(LOCTEXT("Runnable", "runnable — {0}"),
				FText::FromName(Registry.GetApprovalStatus(ModelId)))
			: FText::FromString(Reason);

		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ModelStatusLabel2", "Status"), StatusValue,
				TEXT("UnrealCanvas.Details.ModelStatus"),
				(Executability == EUnrealCanvasExecutability::Allowed)
					? TOptional<FSlateColor>()
					: TOptional<FSlateColor>(WarningColor),
				bStrict
					? LOCTEXT("StrictOn", "This project enforces approval status (strictApproval).")
					: LOCTEXT("StrictOff", "Approval status is advisory: this project does not set strictApproval."))];

		const FUnrealCanvasLifecycleEntry Lifecycle = Registry.GetLifecycle(ModelId);
		if (Lifecycle.Status != EUnrealCanvasLifecycleStatus::Active)
		{
			Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
				[UnrealCanvasPanelRows::LabelValue(LOCTEXT("LifecycleLabel", "Lifecycle"),
					DescribeLifecycle(Lifecycle, Registry.ResolveReplacement(ModelId)),
					TEXT("UnrealCanvas.Details.Lifecycle"), TOptional<FSlateColor>(WarningColor))];
		}
	}

	// The alternatives list PREDATES the picker above and is kept deliberately, in a collapsed area, for
	// the one thing a combo box cannot do: say WHY an entry is what it is. Slate's combo has no optgroup
	// and no disabled rows, so the picker flattens approval status into a label suffix and drops the
	// provider-family grouping the web applies. This is where a reader goes to see the category whole --
	// which is also the harness's read surface for "what does this server actually offer".
	const TArray<FUnrealCanvasModelPickerEntry> Entries =
		Registry.GetModelPickerEntries(KindDef->ServiceCategory, bStrict, RecommendedId);

	// Collapsed by default, and that is a layout decision with a reason: 27 always-open rows would push
	// the params and pins -- the parts a reader actually came for -- off the bottom of the panel.
	TSharedRef<SVerticalBox> AltBox = SNew(SVerticalBox);

	for (const FUnrealCanvasModelPickerEntry& Entry : Entries)
	{
		FText Suffix = FText::FromName(Entry.ApprovalStatus);
		if (!Entry.bSelectable)
		{
			Suffix = FText::Format(LOCTEXT("AltUnselectable", "{0} — {1}"),
				Suffix, FText::FromString(Entry.UnselectableReason));
		}
		if (Entry.bRecommended)
		{
			Suffix = FText::Format(LOCTEXT("AltRecommended", "{0} — default for this kind"), Suffix);
		}

		const bool bCurrent = Entry.Id == ModelId;

		AltBox->AddSlot().AutoHeight().Padding(12.f, 1.f, 0.f, 1.f)
			[UnrealCanvasPanelRows::LabelValue(
				bCurrent ? LOCTEXT("AltCurrent", "▸ current") : FText::GetEmpty(),
				FText::Format(LOCTEXT("AltRow", "{0} — {1}"), FText::FromString(Entry.Label), Suffix),
				TEXT("UnrealCanvas.Details.Alt"),
				Entry.bSelectable ? TOptional<FSlateColor>() : TOptional<FSlateColor>(WarningColor),
				FText::FromString(Entry.Id),
				90.f)];
	}

	Box->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 2.f)
		[
			SNew(SExpandableArea)
			.InitiallyCollapsed(true)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Details.Alternatives")))
			.HeaderContent()
			[
				UnrealCanvasPanelRows::LabelValue(LOCTEXT("AlternativesLabel", "Alternatives"),
					FText::Format(LOCTEXT("AlternativesValue", "{0} model(s) in category '{1}'"),
						FText::AsNumber(Entries.Num()), FText::FromName(KindDef->ServiceCategory)),
					TEXT("UnrealCanvas.Details.ModelCount"))
			]
			.BodyContent()
			[
				AltBox
			]
		];

	return Box;
}

TSharedRef<SWidget> SUnrealCanvasDetailsPanel::BuildParamControl(const FUnrealCanvasParamSpec& Spec)
{
	FUnrealCanvasParamBinding Binding;

	// The getter reads the DOCUMENT every time rather than closing over a value. A control that
	// captured its value at build time would keep showing it after an undo, a background write or a
	// sibling param's commit -- and the whole reason the document is the source of truth is so that
	// nothing downstream of it has to be told when it changes.
	const TSharedPtr<FJsonObject> NodeJson = Selection.NodeJson;
	const FString Key = Spec.Key;
	Binding.Get = [NodeJson, Key]() -> TSharedPtr<FJsonValue>
	{
		if (!NodeJson.IsValid())
		{
			return nullptr;
		}
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (!NodeJson->TryGetObjectField(TEXT("params"), Params) || !Params)
		{
			return nullptr;
		}
		return (*Params)->TryGetField(Key);
	};

	if (Selection.CommitParam.IsBound())
	{
		FUnrealCanvasCommitParam Commit = Selection.CommitParam;
		const FString Label = Spec.Label.IsEmpty() ? Spec.Key : Spec.Label;
		const FText TransactionLabel = FText::Format(
			LOCTEXT("ParamTransaction", "Set {0}"), FText::FromString(Label));

		TWeakPtr<SUnrealCanvasDetailsPanel> WeakSelf = SharedThis(this);
		Binding.Set = [Commit, Key, TransactionLabel, WeakSelf](const TSharedPtr<FJsonValue>& Value)
		{
			if (!Commit.IsBound() || !Commit.Execute(Key, Value, TransactionLabel))
			{
				return false;
			}
			// A write can change what is VISIBLE (a `visibleIf` gate keyed on the param just set), so
			// the panel has to reconsider itself -- next tick, never here. See RequestRebuild.
			if (TSharedPtr<SUnrealCanvasDetailsPanel> Self = WeakSelf.Pin())
			{
				Self->RequestRebuild();
			}
			return true;
		};
	}

	return SNew(SUnrealCanvasParamControl)
		.Spec(Spec)
		.Binding(Binding)
		.bEditable(Selection.CommitParam.IsBound());
}

TSharedRef<SWidget> SUnrealCanvasDetailsPanel::BuildParamSection()
{
	using namespace UnrealCanvasDetailsPanelLocal;

	const FUnrealCanvasNodeKind* KindDef = FindKind(Selection);
	const FString ModelId = ResolveModelId(Selection, KindDef);
	const TSharedPtr<FJsonObject> DocParams = GetParams(Selection);

	RenderedSpecs.Reset();
	RenderedHiddenCount = 0;
	RenderedModelId = ModelId;

	const FUnrealCanvasServiceSchema* Schema = nullptr;
	if (!ModelId.IsEmpty() && FUnrealCanvasServiceRegistryCache::Get().IsLoaded())
	{
		Schema = FUnrealCanvasServiceRegistryCache::Get().GetRegistry().FindService(ModelId);
	}

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[UnrealCanvasPanelRows::SectionHeader(LOCTEXT("ParamSection", "Parameters"))];

	TSet<FString> Declared;
	int32 HiddenCount = 0;

	if (Schema)
	{
		// GetEffectiveParams, not Schema->Params: the four legacy video fields live in top-level
		// arrays because video schemas predate the ParamSpec shape, and a panel rendering only
		// `params` drops four controls per video model.
		const TArray<FUnrealCanvasParamSpec> Effective = Schema->GetEffectiveParams();

		FUnrealCanvasVisibilityContext Context;
		Context.ConnectedPinNames = BuildConnectedPinNames();
		Context.Params = UnrealCanvasParamSpec::FillDefaults(Effective, DocParams);

		const TArray<FUnrealCanvasParamSpec> Visible = UnrealCanvasParamSpec::FilterVisible(Effective, Context);
		HiddenCount = Effective.Num() - Visible.Num();
		RenderedSpecs = Visible;
		RenderedHiddenCount = HiddenCount;

		for (const FUnrealCanvasParamSpec& Spec : Effective)
		{
			Declared.Add(Spec.Key);
		}

		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("ParamCountLabel", "Shown"),
				FText::Format(LOCTEXT("ParamCountValue", "{0} of {1} parameter(s)"),
					FText::AsNumber(Visible.Num()), FText::AsNumber(Effective.Num())),
				TEXT("UnrealCanvas.Details.ParamCount"))];

		for (const FUnrealCanvasParamSpec& Spec : Visible)
		{
			const FString Label = Spec.Label.IsEmpty() ? Spec.Key : Spec.Label;

			// The tooltip carries what the row used to say in its value: the key it writes, the
			// schema's description, and whether the control is sitting on a value nobody wrote. That
			// last one has to move somewhere, and the value slot is now a live control -- appending
			// "(default)" into a text box would put the word inside the prompt the user then edits.
			FText ToolTip = FText::FromString(Spec.Key);
			if (!Spec.Tooltip.IsEmpty())
			{
				ToolTip = FText::Format(LOCTEXT("ParamTip", "{0}\n\n{1}"),
					FText::FromString(Spec.Tooltip), ToolTip);
			}

			bool bIsDefault = false;
			const FString ValueText = FormatParamValue(Spec, DocParams, bIsDefault);
			if (bIsDefault)
			{
				ToolTip = FText::Format(LOCTEXT("ParamTipDefault",
					"{0}\n\nUnset — runs at the schema's default ({1}). Changing it writes the value into this node."),
					ToolTip, ValueText.IsEmpty() ? LOCTEXT("ParamNoDefault", "none") : Truncate(ValueText));
			}

			Box->AddSlot().AutoHeight().Padding(0.f, 1.f)
				[UnrealCanvasPanelRows::LabelWidget(FText::FromString(Label), BuildParamControl(Spec),
					FName(*FString::Printf(TEXT("UnrealCanvas.Details.Param.%s"), *Spec.Key)),
					ToolTip)];
		}

		if (HiddenCount > 0)
		{
			// Named, because a hidden param is hidden by a RULE (a `visibleIf` gate on another param
			// or on a pin's wiring), and a user comparing this panel to the web's needs to be able to
			// tell "not applicable" from "this port missed it".
			Box->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 1.f)
				[UnrealCanvasPanelRows::LabelValue(LOCTEXT("HiddenLabel", "Hidden"),
					FText::Format(LOCTEXT("HiddenValue", "{0} parameter(s) hidden by visibility rules"),
						FText::AsNumber(HiddenCount)),
					TEXT("UnrealCanvas.Details.HiddenCount"), TOptional<FSlateColor>(),
					LOCTEXT("HiddenTip",
						"A param whose `visibleIf` gate is unsatisfied — by another param's value, or by an unwired pin."))];
		}
	}

	// Everything the schema does not declare, which is also the WHOLE answer for a kind with no
	// model: a text node's `text`, a container's `subgraphId`, and any param a newer web build wrote
	// that this registry does not know about. Unreal Canvas's round-trip contract keeps those in the
	// document, so a panel that showed only declared params would describe less than the file holds.
	//
	// These used to be static labels, and that made a Text Input READ-ONLY IN ITS ENTIRETY (user,
	// 2026-08-27: "Missing a way to edit the text in a Text Input") -- a `textInput` has no
	// serviceCategory, so no schema declares `markdown`, `mode`, `fontSize` or `color`, and every one
	// of them landed here. Two resolvers now stand between the document and that fallback, in this
	// order because they answer with decreasing knowledge:
	//
	//  1. The node's OWN value key, resolved through the pins it feeds. `ResolveEditorSpec` is the
	//     capability path a workflow face tile already uses, so a Text Input wired into a generator's
	//     `prompt` inherits that schema's placeholder and rows, and a constant wired into a model pin
	//     becomes that category's model picker -- re-keyed onto the key this node actually stores.
	//  2. Failing that, the value's own shape (`InferSpecFromValue`). A string is a text box, a number
	//     a spinner, a bool a toggle. It knows nothing about bounds or options, which is exactly why
	//     it runs second.
	//
	// A value neither can turn into an editor (arrays, objects, null) keeps the read-only row. That is
	// not laziness: SUnrealCanvasParamControl renders an Unknown spec as `-- unrecognised type ''`, which
	// would accuse a perfectly good document of being malformed.
	FUnrealCanvasParamSpec OwnValueSpec;
	FString OwnValueKey;
	{
		const FUnrealCanvasPinControlContext PinContext = FUnrealCanvasPinControlContext::FromCaches();
		FString OutPinId, OutPinName;
		FName OutDataType;
		if (PinContext.IsValid() && Selection.Doc.IsValid() && Selection.NodeJson.IsValid()
			&& UnrealCanvasPinControlSpec::FindOutputPin(Selection.NodeJson, OutPinId, OutPinName, OutDataType)
			&& UnrealCanvasPinControlSpec::ResolveValueParamKey(
				PinContext, Selection.NodeJson, Selection.Kind, OutDataType, OwnValueKey))
		{
			const FUnrealCanvasPinControl Control = UnrealCanvasPinControlSpec::Resolve(
				PinContext, *Selection.Doc, Selection.NodeId, OutPinId, OutDataType);
			OwnValueSpec = UnrealCanvasPinControlSpec::ResolveEditorSpec(
				PinContext, Selection.NodeJson, Control, OwnValueKey, OutDataType);
		}
		else
		{
			OwnValueKey.Reset();
		}
	}

	TArray<FString> OtherKeys;
	if (DocParams.IsValid())
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : DocParams->Values)
		{
			if (Declared.Contains(*Pair.Key))
			{
				continue;
			}
			// The model key is the Model section's subject; repeating it here would read as a second,
			// unrelated setting.
			if (KindDef && !KindDef->ModelParamKey.IsEmpty() && *Pair.Key == KindDef->ModelParamKey)
			{
				continue;
			}
			OtherKeys.Add(*Pair.Key);
		}
	}
	OtherKeys.Sort();

	if (OtherKeys.Num() > 0)
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 1.f)
			[UnrealCanvasPanelRows::LabelValue(
				Schema ? LOCTEXT("OtherLabel", "Other") : LOCTEXT("OtherLabelNoSchema", "Params"),
				FText::Format(LOCTEXT("OtherValue", "{0} not declared by the schema"),
					FText::AsNumber(OtherKeys.Num())),
				TEXT("UnrealCanvas.Details.OtherCount"))];

		for (const FString& Key : OtherKeys)
		{
			const TSharedPtr<FJsonValue> Value = DocParams->TryGetField(Key);

			// A leading underscore is this document format's own marker for a field the APP writes and
			// the user does not. Measured across the corpus rather than assumed: `_imgRatio` (a derived
			// aspect ratio) on 283 nodes, `_pendingExecutions` on 170, `_scriptVar` on 76,
			// `_tileWidth`/`_tileHeight` on 39, plus `_baseName`, `_lastAutoTitle`, `_bundleCap`,
			// `_resultWidth`/`_resultHeight`, `_scriptCanvasId`, `_workflowEditPending`,
			// `_scriptDirtyVars` -- every one of them a cache, a geometry read-back, or execution
			// bookkeeping, and not one of them a setting. The web UI renders none of them at all, so a
			// read-only row is already more than it shows; a spin box on a cached ratio would invite a
			// user to correct a number that is recomputed behind them, and `_pendingExecutions` is the
			// recovery ledger.
			//
			// Gated on the convention, not on a list of keys: the list grows with every feature, and a
			// forgotten entry fails silently in the direction that loses data. The rule lives here, in
			// the panel's policy, rather than in `InferSpecFromValue` -- what shape a value has and
			// whether a user should be handed it are different questions, and a face tile deliberately
			// asking for an internal key should still get an answer.
			const bool bInternal = Key.StartsWith(TEXT("_"));

			FUnrealCanvasParamSpec Spec;
			bool bEditable = false;
			if (bInternal)
			{
				bEditable = false;
			}
			else if (!OwnValueKey.IsEmpty() && Key == OwnValueKey && OwnValueSpec.Type != EUnrealCanvasParamType::Unknown)
			{
				Spec = OwnValueSpec;
				bEditable = true;
			}
			else
			{
				bEditable = UnrealCanvasParamSpec::InferSpecFromValue(Key, Value, Spec);
			}

			if (bEditable)
			{
				// Tagged `UnrealCanvas.Details.Param.<key>`, the same as a declared row, because it IS one as
				// far as anything downstream is concerned -- same control, same commit, same transaction.
				// A separate tag would make every check that wants "the editor for `markdown`" ask which
				// half of the panel it landed in, which is the per-case conditional this panel avoids.
				// Recorded in RenderedSpecs so the debug channel publishes its control kind: a text box
				// and a dropdown reading the same string are indistinguishable to a value assertion.
				RenderedSpecs.Add(Spec);

				Box->AddSlot().AutoHeight().Padding(12.f, 1.f, 0.f, 1.f)
					[UnrealCanvasPanelRows::LabelWidget(FText::FromString(Key), BuildParamControl(Spec),
						FName(*FString::Printf(TEXT("UnrealCanvas.Details.Param.%s"), *Key)),
						FText::Format(LOCTEXT("OtherTip",
							"{0} — not declared by any schema; the control is resolved from the value and from the pins this node feeds."),
							FText::FromString(Key)))];
				continue;
			}

			const FString ValueText = JsonValueToString(Value);

			Box->AddSlot().AutoHeight().Padding(12.f, 1.f, 0.f, 1.f)
				[UnrealCanvasPanelRows::LabelValue(FText::FromString(Key),
					ValueText.IsEmpty() ? LOCTEXT("OtherEmpty", "(empty)") : Truncate(ValueText),
					FName(*FString::Printf(TEXT("UnrealCanvas.Details.Other.%s"), *Key)),
					TOptional<FSlateColor>(),
					FText::FromString(ValueText),
					98.f)];
		}
	}
	else if (!Schema)
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
			[UnrealCanvasPanelRows::LabelValue(LOCTEXT("NoParamsLabel", "Params"),
				LOCTEXT("NoParamsValue", "none"), TEXT("UnrealCanvas.Details.OtherCount"))];
	}

	return Box;
}

TSharedRef<SWidget> SUnrealCanvasDetailsPanel::BuildPinSection() const
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[UnrealCanvasPanelRows::SectionHeader(LOCTEXT("PinSection", "Pins"))];

	int32 Connected = 0;
	for (const FUnrealCanvasSelectedPin& Pin : Selection.Pins)
	{
		Connected += (Pin.LinkCount > 0) ? 1 : 0;
	}

	Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[UnrealCanvasPanelRows::LabelValue(LOCTEXT("PinCountLabel", "Count"),
			FText::Format(LOCTEXT("PinCountValue", "{0} pin(s), {1} wired"),
				FText::AsNumber(Selection.Pins.Num()), FText::AsNumber(Connected)),
			TEXT("UnrealCanvas.Details.PinCount"))];

	for (const FUnrealCanvasSelectedPin& Pin : Selection.Pins)
	{
		TArray<FString> Parts;
		Parts.Add(Pin.DataType.IsNone() ? TEXT("untyped") : Pin.DataType.ToString());
		Parts.Add(Pin.bOutput ? TEXT("out") : TEXT("in"));
		Parts.Add(Pin.LinkCount == 1 ? TEXT("1 link") : FString::Printf(TEXT("%d links"), Pin.LinkCount));
		if (Pin.bBundle)
		{
			Parts.Add(TEXT("bundle"));
		}
		if (Pin.bHidden)
		{
			// `hidden` in Unreal Canvas means "not drawn", not "not wired" -- so a hidden pin with a link is
			// normal, and a panel that omitted hidden pins would be hiding live wiring.
			Parts.Add(TEXT("hidden"));
		}

		Box->AddSlot().AutoHeight().Padding(0.f, 1.f)
			[UnrealCanvasPanelRows::LabelValue(FText::FromString(Pin.Name),
				FText::FromString(FString::Join(Parts, TEXT(" · "))),
				FName(*FString::Printf(TEXT("UnrealCanvas.Details.Pin.%s"), *Pin.Name)),
				TOptional<FSlateColor>(),
				FText::Format(LOCTEXT("PinTip", "Pin id: {0}"), FText::FromString(Pin.Id)))];
	}

	return Box;
}

#undef LOCTEXT_NAMESPACE
