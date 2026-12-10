// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Diff/SUAFDiff.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "AsyncDetailViewDiff.h"
#include "DetailsViewArgs.h"
#include "DiffResults.h"
#include "DiffUtils.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/RigVMEdGraph.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "EdGraphUtilities.h"
#include "Editor/RigVMDetailsViewWrapperObject.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Framework/Commands/Commands.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GraphDiffControl.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailsView.h"
#include "IAnimNextRigVMGraphInterface.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "RigVMModel/RigVMNode.h"
#include "SDetailsSplitter.h"
#include "SlateOptMacros.h"
#include "Styling/AppStyle.h"
#include "UncookedOnlyUtils.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SUAFDiff"

namespace UE::UAF::Diff::Private
{
	static UUAFRigVMAssetEditorData* GetEditorData(UUAFRigVMAsset* InAsset)
	{
		if (!InAsset)
		{
			return nullptr;
		}
		return UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset);
	}

	static TSharedRef<IDetailsView> CreateDiffDetailsView()
	{
		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		FDetailsViewArgs DetailsViewArgs;
		DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		DetailsViewArgs.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Hide;
		TSharedRef<IDetailsView> DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
		DetailsView->SetObject(nullptr);
		DetailsView->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateLambda([]() { return false; }));
		return DetailsView;
	}

	static TSharedRef<SWidget> MakeRowText(FText InText, FSlateColor InColor = FSlateColor::UseForeground(), FText InTooltip = FText::GetEmpty())
	{
		return SNew(STextBlock)
			.ColorAndOpacity(InColor)
			.Text(InText)
			.ToolTipText(InTooltip);
	}

	// Single leaf-builder: every diff entry in the tree comes through here. Color and
	// tooltip come from FDiffSingleResult so all leaves share the engine's color scheme.
	static TSharedPtr<FBlueprintDifferenceTreeEntry> MakeLeafFromDiffResult(
		const FDiffSingleResult& InResult,
		FOnDiffEntryFocused InOnFocus)
	{
		return MakeShared<FBlueprintDifferenceTreeEntry>(
			InOnFocus,
			FGenerateDiffEntryWidget::CreateLambda([InResult]()
			{
				return SNew(STextBlock)
					.ColorAndOpacity(InResult.GetDisplayColor())
					.Text(InResult.DisplayString.IsEmpty()
						? LOCTEXT("UnknownDiff", "Unknown difference")
						: InResult.DisplayString)
					.ToolTipText(InResult.ToolTip);
			}));
	}

	// Convert a DiffUtils-style property diff into a FDiffSingleResult so it travels through
	// the same color/text pipeline as graph diffs. ContextLabel prefixes the property path.
	static FDiffSingleResult ResultFromObjectDiff(
		const FSingleObjectDiffEntry& Diff,
		const FText& ContextLabel,
		UEdGraphNode* OldNode = nullptr,
		UEdGraphNode* NewNode = nullptr)
	{
		FDiffSingleResult SingleDiff;
		SingleDiff.Node1 = NewNode;
		SingleDiff.Node2 = OldNode;
		switch (Diff.DiffType)
		{
			case EPropertyDiffType::PropertyAddedToB: 
				SingleDiff.Diff = EDiffType::NODE_ADDED;
				SingleDiff.Category = EDiffType::ADDITION;
				SingleDiff.DisplayString = FText::Format(
					LOCTEXT("PropChangeFmtAdd", "{0}: {1} added."),
					ContextLabel,
					FText::FromString(Diff.Identifier.ToDisplayName()));
				break;
			case EPropertyDiffType::PropertyAddedToA: 
				SingleDiff.Diff = EDiffType::NODE_REMOVED;
				SingleDiff.Category = EDiffType::SUBTRACTION;
				SingleDiff.DisplayString = FText::Format(
					LOCTEXT("PropChangeFmtRemove", "{0}: {1} removed."),
					ContextLabel,
					FText::FromString(Diff.Identifier.ToDisplayName()));
				break;
			case EPropertyDiffType::PropertyValueChanged:
			default:                                  
				SingleDiff.Category = EDiffType::MODIFICATION;
				SingleDiff.Diff = EDiffType::PIN_DEFAULT_VALUE;
				SingleDiff.DisplayString = FText::Format(
					LOCTEXT
					("PropChangeFmtChange", "{0}: {1} changed."),
					ContextLabel,
					FText::FromString(Diff.Identifier.ToDisplayName()));
				break;
		}

		// @TODO: Change tooltip to be slightly more verbose. Duplicate display string for now.
		SingleDiff.ToolTip = SingleDiff.DisplayString;
		return SingleDiff;
	}
}

class FUAFDiffListCommands : public TCommands<FUAFDiffListCommands>
{
public:
	FUAFDiffListCommands()
		: TCommands<FUAFDiffListCommands>("UAFDiffList", LOCTEXT("UAFDiff", "UAF Diff"), NAME_None, FAppStyle::GetAppStyleSetName())
	{}

	virtual void RegisterCommands() override
	{
		UI_COMMAND(Previous, "Prev", "Go to previous difference", EUserInterfaceActionType::Button, FInputChord(EKeys::F7, EModifierKey::Control));
		UI_COMMAND(Next, "Next", "Go to next difference", EUserInterfaceActionType::Button, FInputChord(EKeys::F7));
	}

	TSharedPtr<FUICommandInfo> Previous;
	TSharedPtr<FUICommandInfo> Next;
};

BEGIN_SLATE_FUNCTION_BUILD_OPTIMIZATION
void SUAFDiff::Construct(const FArguments& InArgs)
{
	using namespace UE::UAF::Diff::Private;

	FoundDiffs = MakeShared<TArray<FDiffSingleResult>>();
	FUAFDiffListCommands::Register();

	PanelOld.Asset = TStrongObjectPtr(InArgs._AssetOld);
	PanelNew.Asset = TStrongObjectPtr(InArgs._AssetNew);
	PanelOld.RevisionInfo = InArgs._OldRevision;
	PanelNew.RevisionInfo = InArgs._NewRevision;
	PanelOld.bShowAssetName = InArgs._ShowAssetNames;
	PanelNew.bShowAssetName = InArgs._ShowAssetNames;
	PanelOld.bIsLeftPanel = true;
	PanelNew.bIsLeftPanel = false;
	PanelOld.OwningDiff = SharedThis(this);
	PanelNew.OwningDiff = SharedThis(this);

	LeftDetailsView = CreateDiffDetailsView();
	RightDetailsView = CreateDiffDetailsView();
	PanelOld.DetailsView = LeftDetailsView;
	PanelNew.DetailsView = RightDetailsView;

	DetailsDiff = MakeShared<FAsyncDetailViewDiff>(LeftDetailsView.ToSharedRef(), RightDetailsView.ToSharedRef());

	TSharedRef<SWidget> EmptyPanel = SNew(SBorder)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(LOCTEXT("SelectGraphTip", "Select a difference to view its graph"))
		];

	SAssignNew(DetailsSplitter, SDetailsSplitter)
		+ SDetailsSplitter::Slot()
			.Value(0.5f)
			.DetailsView(LeftDetailsView)
			.DifferencesWithRightPanel(DetailsDiff)
		+ SDetailsSplitter::Slot()
			.Value(0.5f)
			.DetailsView(RightDetailsView);

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SSplitter)
			.Orientation(Orient_Vertical)
			+ SSplitter::Slot()
			.Value(0.65f)
			[
				SNew(SSplitter)
				+ SSplitter::Slot()
				.Value(0.2f)
				[
					SNew(SBorder)
					[
						GenerateDiffListWidget()
					]
				]
				+ SSplitter::Slot()
				.Value(0.8f)
				[
					SNew(SSplitter)
					+ SSplitter::Slot()
					.Value(0.5f)
					[
						SAssignNew(PanelOld.GraphEditorBorder, SBorder)
						.VAlign(VAlign_Fill)
						[
							EmptyPanel
						]
					]
					+ SSplitter::Slot()
					.Value(0.5f)
					[
						SAssignNew(PanelNew.GraphEditorBorder, SBorder)
						.VAlign(VAlign_Fill)
						[
							EmptyPanel
						]
					]
				]
			]
			+ SSplitter::Slot()
			.Value(0.35f)
			[
				DetailsSplitter.ToSharedRef()
			]
		]
	];

	// Default panels show the first event graph (or any graph, if none).
	UUAFRigVMAssetEditorData* OldEditorData = GetEditorData(PanelOld.Asset.Get());
	UUAFRigVMAssetEditorData* NewEditorData = GetEditorData(PanelNew.Asset.Get());
	const TArray<URigVMEdGraph*> OldEvents = EnumerateEventGraphs(OldEditorData);
	const TArray<URigVMEdGraph*> NewEvents = EnumerateEventGraphs(NewEditorData);
	UEdGraph* DefaultOld = OldEvents.Num() > 0 ? OldEvents[0] : nullptr;
	UEdGraph* DefaultNew = NewEvents.Num() > 0 ? NewEvents[0] : nullptr;
	PanelOld.GeneratePanel(DefaultOld, FoundDiffs);
	PanelNew.GeneratePanel(DefaultNew, FoundDiffs);
}
END_SLATE_FUNCTION_BUILD_OPTIMIZATION

void SUAFDiff::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (DetailsDiff)
	{
		DetailsDiff->Tick();
	}
}

FReply SUAFDiff::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (KeyCommands.IsValid() && KeyCommands->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

TSharedRef<SWidget> SUAFDiff::GetWidgetToFocusOnOpen() const
{
	return DiffTree.ToSharedRef();
}

void SUAFDiff::ApplySelectionToDetailsView(
	const FGraphPanelSelectionSet& NewSelection,
	TWeakPtr<IDetailsView> TargetDetailsView,
	TStrongObjectPtr<URigVMDetailsViewWrapperObject>& OutActiveWrapper)
{
	TSharedPtr<IDetailsView> View = TargetDetailsView.Pin();
	if (!View.IsValid())
	{
		return;
	}

	OutActiveWrapper.Reset();

	if (NewSelection.Num() != 1)
	{
		View->SetObject(nullptr);
		return;
	}

	UObject* SelectedObject = NewSelection.Array()[0];

	if (URigVMEdGraphNode* RigVMNode = Cast<URigVMEdGraphNode>(SelectedObject))
	{
		if (URigVMNode* ModelNode = RigVMNode->GetModelNode())
		{
			if (URigVMDetailsViewWrapperObject* Wrapper = URigVMDetailsViewWrapperObject::MakeInstance(
					URigVMDetailsViewWrapperObject::StaticClass(),
					/*Outer*/ nullptr,
					{ ModelNode },
					ModelNode))
			{
				OutActiveWrapper.Reset(Wrapper);
				View->SetObject(Wrapper);
				return;
			}
		}
	}

	View->SetObject(SelectedObject);
}

// -----------------------------------------------------------------------------
// Enumeration helpers
// -----------------------------------------------------------------------------

TArray<URigVMEdGraph*> SUAFDiff::EnumerateEventGraphs(UUAFRigVMAssetEditorData* EditorData)
{
	TArray<URigVMEdGraph*> Result;
	if (!EditorData)
	{
		return Result;
	}
	for (UUAFRigVMAssetEntry* Entry : EditorData->GetAllEntries())
	{
		if (IUAFRigVMGraphInterface* GraphIface = Cast<IUAFRigVMGraphInterface>(Entry))
		{
			if (URigVMEdGraph* EdGraph = GraphIface->GetEdGraph())
			{
				Result.Add(EdGraph);
			}
		}
	}
	return Result;
}

TArray<URigVMEdGraph*> SUAFDiff::EnumerateFunctionGraphs(UUAFRigVMAssetEditorData* EditorData)
{
	TArray<URigVMEdGraph*> Result;
	if (!EditorData)
	{
		return Result;
	}
	for (URigVMEdGraph* FuncGraph : EditorData->FunctionEdGraphs)
	{
		if (FuncGraph)
		{
			Result.Add(FuncGraph);
		}
	}
	return Result;
}

TArray<UAnimNextVariableEntry*> SUAFDiff::EnumerateVariableEntries(UUAFRigVMAssetEditorData* EditorData)
{
	TArray<UAnimNextVariableEntry*> Result;
	if (!EditorData)
	{
		return Result;
	}
	for (UUAFRigVMAssetEntry* Entry : EditorData->GetAllEntries())
	{
		if (UAnimNextVariableEntry* VarEntry = Cast<UAnimNextVariableEntry>(Entry))
		{
			Result.Add(VarEntry);
		}
	}
	return Result;
}

// -----------------------------------------------------------------------------
// Tree assembly
// -----------------------------------------------------------------------------

void SUAFDiff::BuildTreeEntries()
{
	using namespace UE::UAF::Diff::Private;

	RootEntries.Reset();
	RealDifferences.Reset();
	FoundDiffs->Reset();

	UUAFRigVMAssetEditorData* OldEditorData = GetEditorData(PanelOld.Asset.Get());
	UUAFRigVMAssetEditorData* NewEditorData = GetEditorData(PanelNew.Asset.Get());

	TArray<URigVMEdGraph*> OldEventGraphs = EnumerateEventGraphs(OldEditorData);
	TArray<URigVMEdGraph*> NewEventGraphs = EnumerateEventGraphs(NewEditorData);

	if (TSharedPtr<FBlueprintDifferenceTreeEntry> Graphs = BuildGraphsCategory(OldEventGraphs, NewEventGraphs))
	{
		RootEntries.Add(Graphs);
	}
	if (TSharedPtr<FBlueprintDifferenceTreeEntry> Shared = BuildSharedVariablesCategory())
	{
		RootEntries.Add(Shared);
	}
}

TSharedPtr<FBlueprintDifferenceTreeEntry> SUAFDiff::BuildGraphsCategory(
	TArray<URigVMEdGraph*>& OldEventGraphs, TArray<URigVMEdGraph*>& NewEventGraphs)
{
	using namespace UE::UAF::Diff::Private;

	const int32 StartSize = RealDifferences.Num();
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> Children;

	TMap<FName, URigVMEdGraph*> NewByName;
	NewByName.Reserve(NewEventGraphs.Num());
	for (URigVMEdGraph* Graph : NewEventGraphs)
	{
		if (Graph)
		{
			NewByName.Add(Graph->GetFName(), Graph);
		}
	}

	TWeakPtr<SUAFDiff> WeakThis = SharedThis(this);
	TSet<FName> Matched;
	for (URigVMEdGraph* OldGraph : OldEventGraphs)
	{
		if (!OldGraph)
		{
			continue;
		}
		const FName Name = OldGraph->GetFName();
		if (URigVMEdGraph** NewGraphPtr = NewByName.Find(Name))
		{
			Matched.Add(Name);
			Children.Add(BuildGraphSubCategoryFromPair(OldGraph, *NewGraphPtr, FText::FromName(Name)));
		}
		else
		{
			FDiffSingleResult SingleDiff;
			SingleDiff.Diff = EDiffType::NODE_REMOVED;
			SingleDiff.DisplayString = FText::Format(LOCTEXT("GraphRemoved", "Graph removed: {0}"), FText::FromName(Name));
			SingleDiff.ToolTip = LOCTEXT("GraphRemovedTip", "This graph is present in the old revision but not the new one.");
			TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
				FOnDiffEntryFocused::CreateLambda([WeakThis, OldGraph]()
				{
					if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
					{
						StrongThis->FocusGraphPair(OldGraph, nullptr);
					}
				}));
			Children.Add(Leaf);
			RealDifferences.Add(Leaf);
		}
	}
	for (URigVMEdGraph* NewGraph : NewEventGraphs)
	{
		if (!NewGraph || Matched.Contains(NewGraph->GetFName()))
		{
			continue;
		}
		const FName Name = NewGraph->GetFName();
		FDiffSingleResult SingleDiff;
		SingleDiff.Diff = EDiffType::NODE_ADDED;
		SingleDiff.DisplayString = FText::Format(LOCTEXT("GraphAdded", "Graph added: {0}"), FText::FromName(Name));
		SingleDiff.ToolTip = LOCTEXT("GraphAddedTip", "This graph is present in the new revision but not the old one.");
		TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
			FOnDiffEntryFocused::CreateLambda([WeakThis, NewGraph]()
			{
				if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
				{
					StrongThis->FocusGraphPair(nullptr, NewGraph);
				}
			}));
		Children.Add(Leaf);
		RealDifferences.Add(Leaf);
	}

	const bool bHasDifferences = (RealDifferences.Num() > StartSize);
	if (!bHasDifferences)
	{
		Children.Add(FBlueprintDifferenceTreeEntry::NoDifferencesEntry());
	}

	return FBlueprintDifferenceTreeEntry::CreateCategoryEntry(
		LOCTEXT("GraphsCategory", "Graphs"),
		LOCTEXT("GraphsCategoryTooltip", "Event graphs in the asset"),
		FOnDiffEntryFocused(),
		Children,
		bHasDifferences);
}

TSharedPtr<FBlueprintDifferenceTreeEntry> SUAFDiff::BuildSharedVariablesCategory()
{
	const int32 StartSize = RealDifferences.Num();
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> Children;

	TSharedPtr<FBlueprintDifferenceTreeEntry> Vars = BuildVariablesSubCategory();
	TSharedPtr<FBlueprintDifferenceTreeEntry> Funcs = BuildFunctionsSubCategory();
	if (Vars)
	{
		Children.Add(Vars);
	}
	if (Funcs)
	{
		Children.Add(Funcs);
	}

	const bool bHasDifferences = (RealDifferences.Num() > StartSize);
	return FBlueprintDifferenceTreeEntry::CreateCategoryEntry(
		LOCTEXT("SharedVariablesCategory", "Shared Variables"),
		LOCTEXT("SharedVariablesCategoryTooltip", "Asset-level variables and function library"),
		FOnDiffEntryFocused(),
		Children,
		bHasDifferences);
}

TSharedPtr<FBlueprintDifferenceTreeEntry> SUAFDiff::BuildVariablesSubCategory()
{
	using namespace UE::UAF::Diff::Private;

	const int32 StartSize = RealDifferences.Num();
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> Children;

	UUAFRigVMAssetEditorData* OldEditorData = GetEditorData(PanelOld.Asset.Get());
	UUAFRigVMAssetEditorData* NewEditorData = GetEditorData(PanelNew.Asset.Get());

	TArray<UAnimNextVariableEntry*> OldVars = EnumerateVariableEntries(OldEditorData);
	TArray<UAnimNextVariableEntry*> NewVars = EnumerateVariableEntries(NewEditorData);

	TMap<FGuid, UAnimNextVariableEntry*> NewByGuid;
	TMap<FName, UAnimNextVariableEntry*> NewByName;
	for (UAnimNextVariableEntry* Variable : NewVars)
	{
		if (!Variable)
		{
			continue;
		}
		if (Variable->GetGuid().IsValid())
		{
			NewByGuid.Add(Variable->GetGuid(), Variable);
		}
		NewByName.Add(Variable->GetVariableName(), Variable);
	}

	TWeakPtr<SUAFDiff> WeakThis = SharedThis(this);
	TSet<UAnimNextVariableEntry*> ConsumedNew;

	for (UAnimNextVariableEntry* OldVariable : OldVars)
	{
		if (!OldVariable)
		{
			continue;
		}

		UAnimNextVariableEntry* NewVariable = nullptr;
		if (OldVariable->GetGuid().IsValid())
		{
			if (UAnimNextVariableEntry** Found = NewByGuid.Find(OldVariable->GetGuid()))
			{
				NewVariable = *Found;
			}
		}
		if (!NewVariable)
		{
			if (UAnimNextVariableEntry** Found = NewByName.Find(OldVariable->GetVariableName()))
			{
				NewVariable = *Found;
			}
		}

		if (NewVariable)
		{
			ConsumedNew.Add(NewVariable);

			TArray<FSingleObjectDiffEntry> PropertyDiffs;
			DiffUtils::CompareUnrelatedObjects(OldVariable, NewVariable, PropertyDiffs);

			// FInstancedPropertyBag contents don't reliably round-trip through
			// FProperty::Identical, so check the serialized default value explicitly.
			if (!OldVariable->DefaultValue.Identical(&(NewVariable->DefaultValue), PPF_DeepComparison | PPF_ForDiff))
			{
				const bool bAlreadyFlagged = PropertyDiffs.ContainsByPredicate([](const FSingleObjectDiffEntry& Entry)
				{
					// @TODO: Add FInstancedProprtyBag support to DiffUtils::CompareUnrelatedStructs.
					//This probably never fires but will make sure we don't have duplicates if/when the TODO is addressed.
					return Entry.DiffType == EPropertyDiffType::PropertyValueChanged;
				});

				if (!bAlreadyFlagged)
				{
					// @TODO: Adding a fake "DefaultValue" so the display text makes sense, but this is a hack.
					TArray<FName> Chain;
					Chain.Add(FName(TEXT("DefaultValue")));
					PropertyDiffs.Add(FSingleObjectDiffEntry(
						FPropertySoftPath(Chain), EPropertyDiffType::PropertyValueChanged));
				}
			}

			for (const FSingleObjectDiffEntry& Diff : PropertyDiffs)
			{
				const FDiffSingleResult SingleDiff = ResultFromObjectDiff(
					Diff, FText::FromName(OldVariable->GetVariableName()));
				TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
					FOnDiffEntryFocused::CreateLambda([WeakThis, OldVariable, NewVariable]()
					{
						if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
						{
							StrongThis->FocusVariablePair(OldVariable, NewVariable);
						}
					}));
				Children.Add(Leaf);
				RealDifferences.Add(Leaf);
			}
		}
		else
		{
			FDiffSingleResult SingleDiff;
			SingleDiff.Diff = EDiffType::NODE_REMOVED;
			SingleDiff.DisplayString = FText::Format(LOCTEXT("VariableRemoved", "Variable removed: {0}"), FText::FromName(OldVariable->GetVariableName()));
			SingleDiff.ToolTip = LOCTEXT("VariableRemovedTip", "This variable is present in the old revision but not the new one.");
			TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
				FOnDiffEntryFocused::CreateLambda([WeakThis, OldVariable]()
				{
					if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
					{
						StrongThis->FocusVariablePair(OldVariable, nullptr);
					}
				}));
			Children.Add(Leaf);
			RealDifferences.Add(Leaf);
		}
	}

	for (UAnimNextVariableEntry* NewVariable : NewVars)
	{
		if (!NewVariable || ConsumedNew.Contains(NewVariable))
		{
			continue;
		}
		FDiffSingleResult SingleDiff;
		SingleDiff.Diff = EDiffType::NODE_ADDED;
		SingleDiff.DisplayString = FText::Format(LOCTEXT("VariableAdded", "Variable added: {0}"), FText::FromName(NewVariable->GetVariableName()));
		SingleDiff.ToolTip = LOCTEXT("VariableAddedTip", "This variable is present in the new revision but not the old one.");
		TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
			FOnDiffEntryFocused::CreateLambda([WeakThis, NewVariable]()
			{
				if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
				{
					StrongThis->FocusVariablePair(nullptr, NewVariable);
				}
			}));
		Children.Add(Leaf);
		RealDifferences.Add(Leaf);
	}

	const bool bHasDifferences = (RealDifferences.Num() > StartSize);
	if (!bHasDifferences)
	{
		Children.Add(FBlueprintDifferenceTreeEntry::NoDifferencesEntry());
	}

	return FBlueprintDifferenceTreeEntry::CreateCategoryEntry(
		LOCTEXT("VariablesSubCategory", "Variables"),
		LOCTEXT("VariablesSubCategoryTooltip", "Per-variable default value differences"),
		FOnDiffEntryFocused(),
		Children,
		bHasDifferences);
}

TSharedPtr<FBlueprintDifferenceTreeEntry> SUAFDiff::BuildFunctionsSubCategory()
{
	using namespace UE::UAF::Diff::Private;

	const int32 StartSize = RealDifferences.Num();
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> Children;

	UUAFRigVMAssetEditorData* OldEditorData = GetEditorData(PanelOld.Asset.Get());
	UUAFRigVMAssetEditorData* NewEditorData = GetEditorData(PanelNew.Asset.Get());
	TArray<URigVMEdGraph*> OldFuncs = EnumerateFunctionGraphs(OldEditorData);
	TArray<URigVMEdGraph*> NewFuncs = EnumerateFunctionGraphs(NewEditorData);

	TMap<FName, URigVMEdGraph*> NewByName;
	for (URigVMEdGraph* Graph : NewFuncs)
	{
		if (Graph)
		{
			NewByName.Add(Graph->GetFName(), Graph);
		}
	}

	TWeakPtr<SUAFDiff> WeakThis = SharedThis(this);
	TSet<FName> Matched;
	for (URigVMEdGraph* OldGraph : OldFuncs)
	{
		if (!OldGraph)
		{
			continue;
		}
		const FName Name = OldGraph->GetFName();
		if (URigVMEdGraph** NewGraphPtr = NewByName.Find(Name))
		{
			Matched.Add(Name);
			Children.Add(BuildGraphSubCategoryFromPair(OldGraph, *NewGraphPtr, FText::FromName(Name)));
		}
		else
		{
			FDiffSingleResult SingleDiff;
			SingleDiff.Diff = EDiffType::NODE_REMOVED;
			SingleDiff.Category = EDiffType::SUBTRACTION;
			SingleDiff.DisplayString = FText::Format(LOCTEXT("FunctionRemoved", "Function removed: {0}"), FText::FromName(Name));
			SingleDiff.ToolTip = LOCTEXT("FunctionRemovedTip", "This function is present in the old revision but not the new one.");
			TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
				FOnDiffEntryFocused::CreateLambda([WeakThis, OldGraph]()
				{
					if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
					{
						StrongThis->FocusGraphPair(OldGraph, nullptr);
					}
				}));
			Children.Add(Leaf);
			RealDifferences.Add(Leaf);
		}
	}
	for (URigVMEdGraph* NewGraph : NewFuncs)
	{
		if (!NewGraph || Matched.Contains(NewGraph->GetFName()))
		{
			continue;
		}
		const FName Name = NewGraph->GetFName();
		FDiffSingleResult SingleDiff;
		SingleDiff.Diff = EDiffType::NODE_ADDED;
		SingleDiff.Category = EDiffType::ADDITION;
		SingleDiff.DisplayString = FText::Format(LOCTEXT("FunctionAdded", "Function added: {0}"), FText::FromName(Name));
		SingleDiff.ToolTip = LOCTEXT("FunctionAddedTip", "This function is present in the new revision but not the old one.");
		TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
			FOnDiffEntryFocused::CreateLambda([WeakThis, NewGraph]()
			{
				if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
				{
					StrongThis->FocusGraphPair(nullptr, NewGraph);
				}
			}));
		Children.Add(Leaf);
		RealDifferences.Add(Leaf);
	}

	const bool bHasDifferences = (RealDifferences.Num() > StartSize);
	if (!bHasDifferences)
	{
		Children.Add(FBlueprintDifferenceTreeEntry::NoDifferencesEntry());
	}

	return FBlueprintDifferenceTreeEntry::CreateCategoryEntry(
		LOCTEXT("FunctionsSubCategory", "Functions"),
		LOCTEXT("FunctionsSubCategoryTooltip", "Per-function body differences"),
		FOnDiffEntryFocused(),
		Children,
		bHasDifferences);
}

TSharedPtr<FBlueprintDifferenceTreeEntry> SUAFDiff::BuildGraphSubCategoryFromPair(
	UEdGraph* OldGraph, UEdGraph* NewGraph, const FText& Label)
{
	using namespace UE::UAF::Diff::Private;

	const int32 StartSize = RealDifferences.Num();
	TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> Children;

	const int32 PrevDiffCount = FoundDiffs->Num();
	FGraphDiffControl::DiffGraphs(OldGraph, NewGraph, *FoundDiffs);

	TWeakPtr<SUAFDiff> WeakThis = SharedThis(this);

	for (int32 Index = PrevDiffCount; Index < FoundDiffs->Num(); ++Index)
	{
		const FDiffSingleResult SingleDiff = (*FoundDiffs)[Index];
		TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(
			SingleDiff,
			FOnDiffEntryFocused::CreateLambda([WeakThis, SingleDiff, OldGraph, NewGraph]()
			{
				if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
				{
					StrongThis->FocusDiffResult(SingleDiff, OldGraph, NewGraph);
				}
			}));
		Children.Add(Leaf);
		RealDifferences.Add(Leaf);
	}

	// Per-node property scan via the RigVM wrapper + DiffUtils::CompareUnrelatedObjects.
	if (OldGraph && NewGraph)
	{
		TMap<FName, UEdGraphNode*> NewNodesByName;
		NewNodesByName.Reserve(NewGraph->Nodes.Num());
		for (UEdGraphNode* Node : NewGraph->Nodes)
		{
			if (Node)
			{
				NewNodesByName.Add(Node->GetFName(), Node);
			}
		}

		for (UEdGraphNode* OldNode : OldGraph->Nodes)
		{
			URigVMEdGraphNode* OldRigVM = Cast<URigVMEdGraphNode>(OldNode);
			if (!OldRigVM)
			{
				continue;
			}
			UEdGraphNode** FoundNewNode = NewNodesByName.Find(OldNode->GetFName());
			URigVMEdGraphNode* NewRigVM = FoundNewNode ? Cast<URigVMEdGraphNode>(*FoundNewNode) : nullptr;
			if (!NewRigVM)
			{
				continue;
			}

			URigVMNode* OldModel = OldRigVM->GetModelNode();
			URigVMNode* NewModel = NewRigVM->GetModelNode();
			if (!OldModel || !NewModel)
			{
				continue;
			}

			TStrongObjectPtr<URigVMDetailsViewWrapperObject> OldWrapper(
				URigVMDetailsViewWrapperObject::MakeInstance(
					URigVMDetailsViewWrapperObject::StaticClass(), nullptr, { OldModel }, OldModel));
			TStrongObjectPtr<URigVMDetailsViewWrapperObject> NewWrapper(
				URigVMDetailsViewWrapperObject::MakeInstance(
					URigVMDetailsViewWrapperObject::StaticClass(), nullptr, { NewModel }, NewModel));
			if (!OldWrapper.IsValid() || !NewWrapper.IsValid() || OldWrapper->GetClass() != NewWrapper->GetClass())
			{
				continue;
			}

			TArray<FSingleObjectDiffEntry> PropertyDiffs;
			DiffUtils::CompareUnrelatedObjects(OldWrapper.Get(), NewWrapper.Get(), PropertyDiffs);

			UEdGraphNode* MatchedNewNode = *FoundNewNode;
			for (const FSingleObjectDiffEntry& Diff : PropertyDiffs)
			{
				const FDiffSingleResult SingleDiff = ResultFromObjectDiff(
					Diff, FText::FromName(OldNode->GetFName()), OldNode, MatchedNewNode);
				TSharedPtr<FBlueprintDifferenceTreeEntry> Leaf = MakeLeafFromDiffResult(SingleDiff,
					FOnDiffEntryFocused::CreateLambda([WeakThis, SingleDiff, OldGraph, NewGraph]()
					{
						if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
						{
							StrongThis->FocusDiffResult(SingleDiff, OldGraph, NewGraph);
						}
					}));
				Children.Add(Leaf);
				RealDifferences.Add(Leaf);
			}
		}
	}

	const bool bHasDifferences = (RealDifferences.Num() > StartSize);
	if (!bHasDifferences)
	{
		Children.Add(FBlueprintDifferenceTreeEntry::NoDifferencesEntry());
	}

	return FBlueprintDifferenceTreeEntry::CreateCategoryEntry(
		Label,
		FText::GetEmpty(),
		FOnDiffEntryFocused::CreateLambda([WeakThis, OldGraph, NewGraph]()
		{
			if (TSharedPtr<SUAFDiff> StrongThis = WeakThis.Pin())
			{
				StrongThis->FocusGraphPair(OldGraph, NewGraph);
			}
		}),
		Children,
		bHasDifferences);
}

// -----------------------------------------------------------------------------
// Tree widget + navigation
// -----------------------------------------------------------------------------

TSharedRef<SWidget> SUAFDiff::GenerateDiffListWidget()
{
	BuildTreeEntries();

	const FUAFDiffListCommands& Commands = FUAFDiffListCommands::Get();
	KeyCommands = MakeShared<FUICommandList>();
	KeyCommands->MapAction(Commands.Previous, FExecuteAction::CreateSP(this, &SUAFDiff::PrevDiff));
	KeyCommands->MapAction(Commands.Next, FExecuteAction::CreateSP(this, &SUAFDiff::NextDiff));

	FToolBarBuilder ToolbarBuilder(KeyCommands.ToSharedRef(), FMultiBoxCustomization::None);
	ToolbarBuilder.AddToolBarButton(Commands.Previous, NAME_None, TAttribute<FText>(), TAttribute<FText>(),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "BlueprintDif.PrevDiff"));
	ToolbarBuilder.AddToolBarButton(Commands.Next, NAME_None, TAttribute<FText>(), TAttribute<FText>(),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "BlueprintDif.NextDiff"));

	DiffTree = DiffTreeView::CreateTreeView(&RootEntries);

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			ToolbarBuilder.MakeWidget()
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("PropertyWindow.CategoryBackground"))
			.Padding(FMargin(2.0f))
			.ForegroundColor(FAppStyle::GetColor("PropertyWindow.CategoryForeground"))
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(LOCTEXT("RevisionDifferences", "Revision Differences"))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			DiffTree.ToSharedRef()
		];
}

void SUAFDiff::NextDiff()
{
	// @TODO: Should this wrap instead of clamp?
	if (DiffTree && RealDifferences.Num() > 0 &&
		DiffTreeView::HasNextDifference(DiffTree.ToSharedRef(), RealDifferences))
	{
		DiffTreeView::HighlightNextDifference(DiffTree.ToSharedRef(), RealDifferences, RootEntries);
	}
}

void SUAFDiff::PrevDiff()
{
	// @TODO: Should this wrap instead of clamp?
	if (DiffTree && RealDifferences.Num() > 0 &&
		DiffTreeView::HasPrevDifference(DiffTree.ToSharedRef(), RealDifferences))
	{
		DiffTreeView::HighlightPrevDifference(DiffTree.ToSharedRef(), RealDifferences, RootEntries);
	}
}

// -----------------------------------------------------------------------------
// Focus / panel navigation
// -----------------------------------------------------------------------------

void SUAFDiff::EnsurePanelShowingGraph(FUAFDiffPanel& Panel, UEdGraph* Graph)
{
	if (!Graph)
	{
		return;
	}
	TSharedPtr<SGraphEditor> CurrentEditor = Panel.GraphEditor.Pin();
	if (CurrentEditor.IsValid() && CurrentEditor->GetCurrentGraph() == Graph)
	{
		return;
	}
	Panel.GeneratePanel(Graph, FoundDiffs);
}

SGraphEditor* SUAFDiff::GetGraphEditorForGraph(UEdGraph* Graph) const
{
	if (TSharedPtr<SGraphEditor> Old = PanelOld.GraphEditor.Pin())
	{
		if (Old->GetCurrentGraph() == Graph)
		{
			return Old.Get();
		}
	}
	if (TSharedPtr<SGraphEditor> New = PanelNew.GraphEditor.Pin())
	{
		if (New->GetCurrentGraph() == Graph)
		{
			return New.Get();
		}
	}
	return nullptr;
}

void SUAFDiff::FocusGraphPair(UEdGraph* OldGraph, UEdGraph* NewGraph)
{
	if (OldGraph)
	{
		EnsurePanelShowingGraph(PanelOld, OldGraph);
	}
	if (NewGraph)
	{
		EnsurePanelShowingGraph(PanelNew, NewGraph);
	}
}

void SUAFDiff::FocusDiffResult(const FDiffSingleResult& Result, UEdGraph* OldGraph, UEdGraph* NewGraph)
{
	if (OldGraph)
	{
		EnsurePanelShowingGraph(PanelOld, OldGraph);
	}
	if (NewGraph)
	{
		EnsurePanelShowingGraph(PanelNew, NewGraph);
	}

	auto ClearSelection = [](FUAFDiffPanel& Panel)
	{
		if (TSharedPtr<SGraphEditor> Editor = Panel.GraphEditor.Pin())
		{
			Editor->ClearSelectionSet();
		}
	};

	if (Result.Pin1 || Result.Pin2)
	{
		ClearSelection(PanelOld);
		ClearSelection(PanelNew);
		auto FocusPin = [this](UEdGraphPin* Pin)
		{
			if (!Pin)
			{
				return;
			}
			if (SGraphEditor* Editor = GetGraphEditorForGraph(Pin->GetOwningNode()->GetGraph()))
			{
				Editor->JumpToPin(Pin);
			}
		};
		FocusPin(Result.Pin1);
		FocusPin(Result.Pin2);
	}
	else if (Result.Node1 || Result.Node2)
	{
		ClearSelection(PanelOld);
		ClearSelection(PanelNew);
		auto FocusNode = [this](UEdGraphNode* Node)
		{
			if (!Node)
			{
				return;
			}
			if (SGraphEditor* Editor = GetGraphEditorForGraph(Node->GetGraph()))
			{
				Editor->JumpToNode(Node, false);
			}
		};
		FocusNode(Result.Node1);
		FocusNode(Result.Node2);
	}
}

void SUAFDiff::FocusVariablePair(UAnimNextVariableEntry* OldEntry, UAnimNextVariableEntry* NewEntry)
{
	// Push entry objects to the details splitter so users see the property highlight.
	ActiveLeftWrapper.Reset();
	ActiveRightWrapper.Reset();
	if (LeftDetailsView)
	{
		LeftDetailsView->SetObject(OldEntry);
	}
	if (RightDetailsView)
	{
		RightDetailsView->SetObject(NewEntry);
	}
}

// -----------------------------------------------------------------------------
// FUAFDiffPanel
// -----------------------------------------------------------------------------

FGraphPanelSelectionSet SUAFDiff::FUAFDiffPanel::GetSelectedNodes() const
{
	if (TSharedPtr<SGraphEditor> Editor = GraphEditor.Pin())
	{
		return Editor->GetSelectedNodes();
	}
	return {};
}

void SUAFDiff::FUAFDiffPanel::GeneratePanel(UEdGraph* Graph, TSharedPtr<TArray<FDiffSingleResult>> DiffResults)
{
	TSharedRef<SWidget> NoGraphWidget = SNew(SBorder)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(LOCTEXT("UAFDifPanelNoGraphTip", "Graph does not exist in this revision"))
		];

	TSharedRef<SWidget> Content = NoGraphWidget;
	if (Graph)
	{
		TWeakPtr<IDetailsView> TargetDetailsView = DetailsView;
		TWeakPtr<SUAFDiff> WeakOwner = OwningDiff;
		const bool bIsLeftSide = bIsLeftPanel;

		SGraphEditor::FGraphEditorEvents InEvents;
		InEvents.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateLambda(
			[TargetDetailsView, WeakOwner, bIsLeftSide](const FGraphPanelSelectionSet& NewSelection)
			{
				TSharedPtr<SUAFDiff> Owner = WeakOwner.Pin();
				if (!Owner.IsValid())
				{
					return;
				}
				Owner->ApplySelectionToDetailsView(
					NewSelection,
					TargetDetailsView,
					bIsLeftSide ? Owner->ActiveLeftWrapper : Owner->ActiveRightWrapper);
			});

		FGraphAppearanceInfo AppearanceInfo;
		AppearanceInfo.CornerText = LOCTEXT("AppearanceCornerText_UAFDiff", "DIFF");

		TSharedRef<SGraphEditor> Editor = SNew(SGraphEditor)
			.GraphToEdit(Graph)
			.DiffResults(DiffResults)
			.IsEditable(false)
			.TitleBar(SNew(SBorder).HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(GetTitle())
			])
			.Appearance(AppearanceInfo)
			.GraphEvents(InEvents);

		GraphEditor = Editor;
		Content = Editor;
	}

	if (GraphEditorBorder.IsValid())
	{
		GraphEditorBorder->SetContent(Content);
	}
}

FText SUAFDiff::FUAFDiffPanel::GetTitle() const
{
	FText Title = LOCTEXT("CurrentRevision", "Current Revision");

	if (!RevisionInfo.Revision.IsEmpty())
	{
		const FText DateText = FText::AsDate(RevisionInfo.Date, EDateTimeStyle::Short);
		const FText RevisionText = FText::FromString(RevisionInfo.Revision);
		const FText ChangelistText = FText::AsNumber(RevisionInfo.Changelist, &FNumberFormattingOptions::DefaultNoGrouping());
		const bool bUsesChangelists = ISourceControlModule::Get().GetProvider().UsesChangelists();
		if (bShowAssetName && Asset.IsValid())
		{
			const FString AssetName = Asset->GetName();
			Title = bUsesChangelists
				? FText::Format(LOCTEXT("NamedRevisionDiffFmtUsesChangelists", "{0} - Revision {1}, CL {2}, {3}"),
					FText::FromString(AssetName), RevisionText, ChangelistText, DateText)
				: FText::Format(LOCTEXT("NamedRevisionDiffFmt", "{0} - Revision {1}, {2}"),
					FText::FromString(AssetName), RevisionText, DateText);
		}
		else
		{
			Title = bUsesChangelists
				? FText::Format(LOCTEXT("PreviousRevisionDifFmtUsesChangelists", "Revision {0}, CL {1}, {2}"),
					RevisionText, ChangelistText, DateText)
				: FText::Format(LOCTEXT("PreviousRevisionDifFmt", "Revision {0}, {1}"),
					RevisionText, DateText);
		}
	}
	else if (bShowAssetName && Asset.IsValid())
	{
		Title = FText::Format(LOCTEXT("NamedCurrentRevisionFmt", "{0} - Current Revision"), FText::FromString(Asset->GetName()));
	}

	return Title;
}

#undef LOCTEXT_NAMESPACE
