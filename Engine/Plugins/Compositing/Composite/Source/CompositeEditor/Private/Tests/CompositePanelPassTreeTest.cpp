// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/SCompositePanelLayerTree.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CompositeActor.h"
#include "CompositeEditorLibrary.h"
#include "Editor.h"
#include "Filters/SFilterSearchBox.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Engine/World.h"
#include "Layers/CompositeLayerPlate.h"
#include "Layout/Children.h"
#include "Misc/AutomationTest.h"
#include "Passes/CompositePassColorGrading.h"
#include "Passes/CompositePassDistortion.h"
#include "UI/CompositeEditorPanelSettings.h"
#include "Widgets/Views/STreeView.h"

// UE5 backport from UE6 CL 60587633: temporarily disabled in UE5. The test's first GEditor->UndoTransaction() trips the
// pre-existing engine ensure PinHelpers::UnresolvedPins.Num() == 0 in UEdGraphPin::SanitizePinsPostUndoRedo when the
// project leaves unresolved graph pins after load (System.Editor.UnrealEd.BrushRebuild.Undo fails the same way).
// All of this test's own assertions pass. Set to 1 to run it, and re-enable once the engine ensure is fixed.
#ifndef UE_COMPOSITE_ENABLE_PASS_TREE_EDITING_TEST
#define UE_COMPOSITE_ENABLE_PASS_TREE_EDITING_TEST 0
#endif

#if UE_COMPOSITE_ENABLE_PASS_TREE_EDITING_TEST
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositePanelPassTreeTest,
	"Composite.Editor.PassTree.Editing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositePanelPassTreeTest::RunTest(const FString& Parameters)
{
	using FItem = SCompositePanelLayerTree::FCompositeActorTreeItem;
	using FItemPtr = SCompositePanelLayerTree::FCompositeActorTreeItemPtr;
	// Plate rows target media passes by default; restore the user's choice when the test ends
	UCompositeEditorPanelSettings* PanelSettings = GetMutableDefault<UCompositeEditorPanelSettings>();
	TGuardValue<bool> PlatePassListGuard(PanelSettings->bAddPlatePassesToMediaPasses, true);
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!TestNotNull(TEXT("Editor world"), World)) { return false; }
	ACompositeActor* Actor = World->SpawnActor<ACompositeActor>();
	if (!TestNotNull(TEXT("Composite actor"), Actor)) { return false; }
	Actor->SetFlags(RF_Transactional);
	UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor, NAME_None, RF_Transactional);
	UCompositeLayerPlate* OtherPlate = NewObject<UCompositeLayerPlate>(Actor, NAME_None, RF_Transactional);
	Actor->SetCompositeLayers({ Plate, OtherPlate });
	Plate->LayerPasses.Empty();
	Plate->MediaPasses.Empty();
	OtherPlate->LayerPasses.Empty();
	OtherPlate->MediaPasses.Empty();

	TSharedRef<SCompositePanelLayerTree> Tree = SNew(SCompositePanelLayerTree);
	auto FindItem = [&](UObject* Object) -> FItemPtr
	{
		for (const FItemPtr& ActorItem : Tree->CompositeActorTreeItems)
		{
			for (const FItemPtr& LayerItem : ActorItem->Children)
			{
				if (LayerItem->GetObject() == Object) { return LayerItem; }
				for (const FItemPtr& PassItem : LayerItem->Children)
				{
					if (PassItem->GetObject() == Object) { return PassItem; }
				}
			}
		}
		return nullptr;
	};
	if (!TestTrue(TEXT("Tree shows the test plate"), FindItem(Plate).IsValid()))
	{
		Actor->Destroy();
		return false;
	}
	TestTrue(TEXT("Empty plate has no separator"), FindItem(Plate)->Children.IsEmpty());
	FItemPtr MediaTarget = SCompositePanelLayerTree::ResolveDefaultPassListTarget(FindItem(Plate));
	TestTrue(TEXT("Plate rows target media passes by default"), MediaTarget->bMediaPass);
	PanelSettings->bAddPlatePassesToMediaPasses = false;
	TestFalse(TEXT("Plate rows follow the layer passes setting"), SCompositePanelLayerTree::ResolveDefaultPassListTarget(FindItem(Plate))->bMediaPass);
	PanelSettings->bAddPlatePassesToMediaPasses = true;

	// The plate's list choice is a menu section of its own, so it must never be filled while another section is open.
	// The toolbar's Add menu fills it right after closing its Layer section; the context menu fills it in a submenu.
	{
		FMenuBuilder ToolbarMenu(true, nullptr);
		ToolbarMenu.BeginSection("Layer");
		ToolbarMenu.EndSection();
		Tree->FillPassTypeMenu(ToolbarMenu, MediaTarget);
		Tree->FillPlatePassListSection(ToolbarMenu, FindItem(Plate));

		FMenuBuilder ContextSubMenu(true, nullptr);
		Tree->FillAddPassSubMenu(ContextSubMenu, FindItem(Plate));
	}

	// The actor row's context menu offers Add Layer, filled from the same layer list as the toolbar
	{
		Tree->SelectObjects({ Actor });
		TestTrue(TEXT("Actor row context menu builds"), Tree->CreateTreeContextMenu().IsValid());
		FMenuBuilder AddLayerSubMenu(true, nullptr);
		Tree->FillAddLayerSubMenu(AddLayerSubMenu);
		TestTrue(TEXT("Add Layer submenu lists layer types"), AddLayerSubMenu.GetMultiBox()->GetBlocks().Num() > 0);
		Tree->SelectObjects({});
	}
	Tree->AddPassToLayer(UCompositePassColorGrading::StaticClass(), MediaTarget);
	TestEqual(TEXT("Add to empty media list"), Plate->MediaPasses.Num(), 1);
	TestEqual(TEXT("Media add leaves layer list empty"), Plate->LayerPasses.Num(), 0);
	Tree->AddPassToLayer(UCompositePassColorGrading::StaticClass(), FindItem(Plate));
	if (Plate->MediaPasses.Num() != 1 || Plate->LayerPasses.Num() != 1)
	{
		Actor->Destroy();
		return false;
	}
	UCompositePassBase* Media = Plate->MediaPasses[0];
	UCompositePassBase* Layer = Plate->LayerPasses[0];
	if (!TestTrue(TEXT("Plate and pass rows exist"), FindItem(Plate).IsValid() && FindItem(Media).IsValid() && FindItem(Layer).IsValid()))
	{
		Actor->Destroy();
		return false;
	}
	TestTrue(TEXT("Media row identifies its list"), FindItem(Media)->bMediaPass);
	const TArray<FItemPtr>& PassRows = FindItem(Plate)->Children;
	TestEqual(TEXT("Plate rows are layer header, layer pass, media header, media pass"), PassRows.Num(), 4);
	if (PassRows.Num() != 4)
	{
		Actor->Destroy();
		return false;
	}
	TestTrue(TEXT("Layer passes precede media passes"), PassRows[1] == FindItem(Layer) && PassRows[3] == FindItem(Media));
	TestTrue(TEXT("Layer Passes header leads the plate's passes"), PassRows[0]->IsPassListHeaderItem() && !PassRows[0]->IsMediaSeparatorItem());
	TestTrue(TEXT("Media Passes header sits between the pass lists"), PassRows[2]->IsMediaSeparatorItem());
	for (int32 HeaderRow : { 0, 2 })
	{
		TestFalse(TEXT("Header is not a layer row"), PassRows[HeaderRow]->IsLayerItem());
		TestNull(TEXT("Header has no object"), PassRows[HeaderRow]->GetObject());
	}
	TestFalse(TEXT("Layer row is separate"), FindItem(Layer)->bMediaPass);

	Tree->SelectObjects({ Layer, Media });
	Tree->DuplicateSelectedItems();
	TestEqual(TEXT("Duplicate only in own layer list"), Plate->LayerPasses.Num(), 2);
	if (!TestEqual(TEXT("Duplicate only in own media list"), Plate->MediaPasses.Num(), 2))
	{
		Actor->Destroy();
		return false;
	}
	TestEqual(TEXT("Both duplicates selected"), Tree->GetSelectedObjects().Num(), 2);
	TestNotEqual(TEXT("Unique media display names"), Plate->MediaPasses[0]->GetDisplayName(), Plate->MediaPasses[1]->GetDisplayName());
	Tree->DeleteSelectedItems();
	TestEqual(TEXT("Delete selected layer duplicate"), Plate->LayerPasses.Num(), 1);
	TestEqual(TEXT("Delete selected media duplicate"), Plate->MediaPasses.Num(), 1);
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores layer duplicate"), Plate->LayerPasses.Num(), 2);
	TestEqual(TEXT("Undo restores media duplicate"), Plate->MediaPasses.Num(), 2);
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo removes media duplicate"), Plate->MediaPasses.Num(), 1);

	// Moving into an outer with an identically named object must preserve both objects.
	UCompositePassBase* Collision = NewObject<UCompositePassColorGrading>(OtherPlate, Media->GetFName(), RF_Transactional);
	OtherPlate->LayerPasses.Add(Collision);
	Tree->FillCompositeActorTree();
	Tree->OnPassMoved(FindItem(Media), FindItem(OtherPlate), 1);
	TestEqual(TEXT("Move removes source media pass"), Plate->MediaPasses.Num(), 0);
	TestEqual(TEXT("Move inserts at destination"), OtherPlate->LayerPasses.Num(), 2);
	TestTrue(TEXT("Destination collision survives"), OtherPlate->LayerPasses.Num() == 2 && OtherPlate->LayerPasses[0] == Collision);
	TestTrue(TEXT("Pass gets new outer"), Media->GetOuter() == OtherPlate);
	TestNotEqual(TEXT("UObject names remain unique"), Media->GetFName(), Collision->GetFName());
	TestTrue(TEXT("Moved object remains selected"), Tree->GetSelectedObjects().Contains(Media));

	// Undoing a cross-layer move must put the pass back in its source list and outer, with no empty slots left behind.
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo move restores source entry"), Plate->MediaPasses.Num() == 1 && Plate->MediaPasses[0] == Media);
	TestTrue(TEXT("Undo move removes destination entry"), OtherPlate->LayerPasses.Num() == 1 && OtherPlate->LayerPasses[0] == Collision);
	TestTrue(TEXT("Undo move restores outer"), Media->GetOuter() == Plate);
	Tree->FillCompositeActorTree();
	TestTrue(TEXT("Undo move leaves a valid pass row"), FindItem(Media).IsValid() && FindItem(Media)->HasValidCompositePass());
	GEditor->RedoTransaction();
	TestTrue(TEXT("Redo move removes source entry"), Plate->MediaPasses.IsEmpty());
	TestTrue(TEXT("Redo move restores destination entry"), OtherPlate->LayerPasses.Num() == 2 && OtherPlate->LayerPasses[1] == Media);
	TestTrue(TEXT("Redo move restores outer"), Media->GetOuter() == OtherPlate);
	Tree->FillCompositeActorTree();

	Tree->OnPassMoved(FindItem(Media), FindItem(Collision), 0);
	TestTrue(TEXT("Same-list reorder"), OtherPlate->LayerPasses[0] == Media);
	Tree->OnPassMoved(FindItem(Media), FindItem(Media), 0);
	TestTrue(TEXT("Drop onto self preserves order"), OtherPlate->LayerPasses[0] == Media);
	Tree->SelectObjects({ Collision });
	Tree->OnPassMoved(FindItem(Media), MediaTarget, 0);
	TestTrue(TEXT("Move back into empty media list"), Plate->MediaPasses.Num() == 1 && Plate->MediaPasses[0] == Media);

	Tree->SelectObjects({ Collision });
	OtherPlate->LayerPasses.Insert(NewObject<UCompositePassColorGrading>(OtherPlate), 0);
	Tree->RefreshCompositeActorLayers(Actor, true, true);
	TestTrue(TEXT("Selection survives insertion before sibling"), Tree->GetSelectedObjects().Contains(Collision));
	Tree->TreeView->SetItemExpansion(FindItem(Plate), false);
	Actor->SetCompositeLayers({ OtherPlate, Plate });
	Tree->FillCompositeActorTree(true);
	TestFalse(TEXT("Collapsed state follows reordered layer"), Tree->TreeView->IsItemExpanded(FindItem(Plate)));

	UCompositePassBase* Disallowed = NewObject<UCompositePassDistortion>(GetTransientPackage());
	const int32 BeforePaste = Plate->MediaPasses.Num();
	Tree->PastePassesIntoSelectedItems({ Disallowed }, { FindItem(Media) });
	TestEqual(TEXT("Paste rejects disallowed class"), Plate->MediaPasses.Num(), BeforePaste);
	Tree->PastePassesIntoSelectedItems({ Layer }, { FindItem(Media) });
	TestEqual(TEXT("Paste targets selected media list"), Plate->MediaPasses.Num(), BeforePaste + 1);
	TestEqual(TEXT("Paste selects only pasted pass"), Tree->GetSelectedObjects().Num(), 1);

	// Dragging a group of passes moves all of them, in tree order, as one undoable step.
	UCompositePassBase* GroupA = NewObject<UCompositePassColorGrading>(Plate, NAME_None, RF_Transactional);
	UCompositePassBase* GroupB = NewObject<UCompositePassColorGrading>(Plate, NAME_None, RF_Transactional);
	UCompositePassBase* GroupC = NewObject<UCompositePassColorGrading>(Plate, NAME_None, RF_Transactional);
	Plate->LayerPasses = { GroupA, GroupB, GroupC };
	OtherPlate->LayerPasses.Empty();
	Tree->FillCompositeActorTree();
	Tree->OnPassesMoved({ FindItem(GroupC), FindItem(GroupA) }, FindItem(OtherPlate), 0);
	TestTrue(TEXT("Group move removes every dragged pass"), Plate->LayerPasses.Num() == 1 && Plate->LayerPasses[0] == GroupB);
	TestTrue(TEXT("Group move keeps tree order"),
		OtherPlate->LayerPasses.Num() == 2 && OtherPlate->LayerPasses[0] == GroupA && OtherPlate->LayerPasses[1] == GroupC);
	TestTrue(TEXT("Group move reparents every pass"), GroupA->GetOuter() == OtherPlate && GroupC->GetOuter() == OtherPlate);
	TestEqual(TEXT("Group move selects every moved pass"), Tree->GetSelectedObjects().Num(), 2);

	GEditor->UndoTransaction();
	TestTrue(TEXT("Group move undoes in one step"),
		Plate->LayerPasses.Num() == 3 && Plate->LayerPasses[0] == GroupA && Plate->LayerPasses[1] == GroupB && Plate->LayerPasses[2] == GroupC);
	TestTrue(TEXT("Group move undo empties destination"), OtherPlate->LayerPasses.IsEmpty());
	TestTrue(TEXT("Group move undo restores outers"), GroupA->GetOuter() == Plate && GroupC->GetOuter() == Plate);

	// Same-list group move: the drop index is before removal, so dropping A and B below C gives C, A, B.
	Tree->FillCompositeActorTree();
	Tree->OnPassesMoved({ FindItem(GroupA), FindItem(GroupB) }, FindItem(GroupC), 3);
	TestTrue(TEXT("Same-list group move"),
		Plate->LayerPasses.Num() == 3 && Plate->LayerPasses[0] == GroupC && Plate->LayerPasses[1] == GroupA && Plate->LayerPasses[2] == GroupB);
	GEditor->UndoTransaction();
	TestTrue(TEXT("Same-list group move undo"),
		Plate->LayerPasses.Num() == 3 && Plate->LayerPasses[0] == GroupA && Plate->LayerPasses[1] == GroupB && Plate->LayerPasses[2] == GroupC);

	// A plate gets a separator row once it has a pass. Until then the plate row takes drops into the default list.
	UCompositeLayerPlate* SourcePlate = NewObject<UCompositeLayerPlate>(Actor, NAME_None, RF_Transactional);
	UCompositeLayerPlate* EmptyPlate = NewObject<UCompositeLayerPlate>(Actor, NAME_None, RF_Transactional);
	SourcePlate->LayerPasses.Empty();
	SourcePlate->MediaPasses.Empty();
	EmptyPlate->LayerPasses.Empty();
	EmptyPlate->MediaPasses.Empty();
	UCompositePassBase* SepA = NewObject<UCompositePassColorGrading>(SourcePlate, NAME_None, RF_Transactional);
	UCompositePassBase* SepB = NewObject<UCompositePassColorGrading>(SourcePlate, NAME_None, RF_Transactional);
	SourcePlate->LayerPasses = { SepA, SepB };
	Actor->SetCompositeLayers({ SourcePlate, EmptyPlate });
	Tree->FillCompositeActorTree();
	auto FindLayerHeader = [&](UCompositeLayerPlate* InPlate) -> FItemPtr
	{
		const FItemPtr PlateItem = FindItem(InPlate);
		const FItemPtr* Found = PlateItem.IsValid()
			? PlateItem->Children.FindByPredicate([](const FItemPtr& Item) { return Item->IsPassListHeaderItem() && !Item->IsMediaSeparatorItem(); })
			: nullptr;
		return Found ? *Found : nullptr;
	};
	auto FindSeparator = [&](UCompositeLayerPlate* InPlate) -> FItemPtr
	{
		const FItemPtr PlateItem = FindItem(InPlate);
		const FItemPtr* Found = PlateItem.IsValid()
			? PlateItem->Children.FindByPredicate([](const FItemPtr& Item) { return Item->IsMediaSeparatorItem(); })
			: nullptr;
		return Found ? *Found : nullptr;
	};
	TestFalse(TEXT("Empty plate hides its separator"), FindSeparator(EmptyPlate).IsValid());
	TestTrue(TEXT("Plate with passes shows its separator"), FindSeparator(SourcePlate).IsValid());
	TestFalse(TEXT("Separator can't be selected"), Tree->TreeView->Private_IsItemSelectableOrNavigable(FindSeparator(SourcePlate)));
	TestTrue(TEXT("Plate with passes shows its layer header"), FindLayerHeader(SourcePlate).IsValid());
	TestFalse(TEXT("Empty plate hides its layer header"), FindLayerHeader(EmptyPlate).IsValid());
	TestFalse(TEXT("Layer header can't be selected"), Tree->TreeView->Private_IsItemSelectableOrNavigable(FindLayerHeader(SourcePlate)));

	// A drop on an expanded plate row with headers lands above the Layer Passes header, so it goes to the top of the layer passes.
	// Collapsed, or with no headers yet, the plate row follows the setting.
	FItemPtr ExpandedPlateTarget = SCompositePanelLayerTree::ResolvePassDropTarget(FindItem(SourcePlate), true);
	TestTrue(TEXT("Drop under expanded plate targets layer list"), ExpandedPlateTarget.IsValid() && !ExpandedPlateTarget->bMediaPass);
	TestTrue(TEXT("Drop on collapsed plate follows the setting"), SCompositePanelLayerTree::ResolvePassDropTarget(FindItem(SourcePlate), false)->bMediaPass);
	TestTrue(TEXT("Drop on plate without headers follows the setting"), SCompositePanelLayerTree::ResolvePassDropTarget(FindItem(EmptyPlate), true)->bMediaPass);

	Tree->OnPassesMoved({ FindItem(SepA), FindItem(SepB) }, SCompositePanelLayerTree::ResolveDefaultPassListTarget(FindItem(EmptyPlate)), 0);
	TestTrue(TEXT("Drop on empty plate row fills media list"),
		EmptyPlate->MediaPasses.Num() == 2 && EmptyPlate->MediaPasses[0] == SepA && EmptyPlate->MediaPasses[1] == SepB);
	TestTrue(TEXT("Drop on plate row empties source"), SourcePlate->LayerPasses.IsEmpty() && EmptyPlate->LayerPasses.IsEmpty());
	TestTrue(TEXT("Separator appears once the plate has a pass"), FindSeparator(EmptyPlate).IsValid());
	TestFalse(TEXT("Separator hides once the plate is empty"), FindSeparator(SourcePlate).IsValid());

	// Dropping onto or below the separator puts the passes at the top of the media list
	int32 SeparatorDestIndex = INDEX_NONE;
	FItemPtr MediaDropTarget = SCompositePanelLayerTree::MakeSeparatorDropTarget(FindSeparator(EmptyPlate), false, SeparatorDestIndex);
	TestTrue(TEXT("Below separator targets media list top"), MediaDropTarget.IsValid() && MediaDropTarget->bMediaPass && SeparatorDestIndex == 0);

	// Dropping above it appends to the layer list, here moving within the same plate
	FItemPtr LayerDropTarget = SCompositePanelLayerTree::MakeSeparatorDropTarget(FindSeparator(EmptyPlate), true, SeparatorDestIndex);
	TestTrue(TEXT("Above separator targets layer list end"), LayerDropTarget.IsValid() && !LayerDropTarget->bMediaPass && SeparatorDestIndex == 0);
	Tree->OnPassesMoved({ FindItem(SepB) }, LayerDropTarget, SeparatorDestIndex);
	TestTrue(TEXT("Drop above separator moves media pass to layer list"),
		EmptyPlate->LayerPasses.Num() == 1 && EmptyPlate->LayerPasses[0] == SepB && EmptyPlate->MediaPasses.Num() == 1 && EmptyPlate->MediaPasses[0] == SepA);

	// Dropping on the Layer Passes header, from above or below, puts the passes at the top of the layer list
	SeparatorDestIndex = INDEX_NONE;
	FItemPtr LayerHeaderTarget = SCompositePanelLayerTree::MakeSeparatorDropTarget(FindLayerHeader(EmptyPlate), false, SeparatorDestIndex);
	TestTrue(TEXT("Layer header targets layer list top"), LayerHeaderTarget.IsValid() && !LayerHeaderTarget->bMediaPass && SeparatorDestIndex == 0);
	SeparatorDestIndex = INDEX_NONE;
	LayerHeaderTarget = SCompositePanelLayerTree::MakeSeparatorDropTarget(FindLayerHeader(EmptyPlate), true, SeparatorDestIndex);
	TestTrue(TEXT("Above layer header still targets layer list top"), LayerHeaderTarget.IsValid() && !LayerHeaderTarget->bMediaPass && SeparatorDestIndex == 0);

	// Media lists still refuse pass classes they don't accept
	UCompositePassBase* SepDisallowed = NewObject<UCompositePassDistortion>(SourcePlate, NAME_None, RF_Transactional);
	SourcePlate->LayerPasses = { SepDisallowed };
	Tree->FillCompositeActorTree();
	MediaDropTarget = SCompositePanelLayerTree::MakeSeparatorDropTarget(FindSeparator(EmptyPlate), false, SeparatorDestIndex);
	Tree->OnPassesMoved({ FindItem(SepDisallowed) }, MediaDropTarget, SeparatorDestIndex);
	TestTrue(TEXT("Separator drop rejects disallowed media class"),
		EmptyPlate->MediaPasses.Num() == 1 && SourcePlate->LayerPasses.Num() == 1 && SourcePlate->LayerPasses[0] == SepDisallowed);

	// Both moves undo in turn
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo drop above separator"), EmptyPlate->LayerPasses.IsEmpty() && EmptyPlate->MediaPasses.Num() == 2);
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo drop on plate row"), EmptyPlate->MediaPasses.IsEmpty() && SepA->GetOuter() == SourcePlate && SepB->GetOuter() == SourcePlate);
	TestTrue(TEXT("Undo drop on plate row restores source list"),
		SourcePlate->LayerPasses.Num() == 2 && SourcePlate->LayerPasses[0] == SepA && SourcePlate->LayerPasses[1] == SepB);

	Actor->Destroy();
	return true;
}
#endif // UE_COMPOSITE_ENABLE_PASS_TREE_EDITING_TEST

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositePanelPassListsTest,
	"Composite.Editor.PassTree.PassLists", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositePanelPassListsTest::RunTest(const FString& Parameters)
{
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!TestNotNull(TEXT("Editor world"), World)) { return false; }
	ACompositeActor* Actor = World->SpawnActor<ACompositeActor>();
	if (!TestNotNull(TEXT("Composite actor"), Actor)) { return false; }
	UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor, NAME_None, RF_Transactional);
	Plate->LayerPasses.Empty();
	Plate->MediaPasses.Empty();

	// The editor library addresses a plate's two lists by group
	UCompositePassBase* LayerPass = UCompositeEditorLibrary::AddPass(Plate, UCompositePassColorGrading::StaticClass(), ECompositeEditorPassGroup::Layer, INDEX_NONE);
	UCompositePassBase* MediaPass = UCompositeEditorLibrary::AddPass(Plate, UCompositePassColorGrading::StaticClass(), ECompositeEditorPassGroup::Media, INDEX_NONE);
	if (!TestNotNull(TEXT("Layer pass created"), LayerPass) || !TestNotNull(TEXT("Media pass created"), MediaPass))
	{
		Actor->Destroy();
		return false;
	}
	TestTrue(TEXT("Library adds to each plate list"), Plate->LayerPasses == TArray<TObjectPtr<UCompositePassBase>>{ LayerPass } && Plate->MediaPasses == TArray<TObjectPtr<UCompositePassBase>>{ MediaPass });
	TestTrue(TEXT("Library moves between plate lists"), UCompositeEditorLibrary::MovePass(Plate, MediaPass, ECompositeEditorPassGroup::Layer, 0)
		&& Plate->LayerPasses.Num() == 2 && Plate->LayerPasses[0] == MediaPass && Plate->MediaPasses.IsEmpty());
	TestTrue(TEXT("Library removes a plate pass"), UCompositeEditorLibrary::RemovePass(Plate, MediaPass) && Plate->LayerPasses.Num() == 1);

	// Deleting an empty layer slot removes the slot, not its actor
	Actor->SetCompositeLayers({ Plate, nullptr });
	TSharedRef<SCompositePanelLayerTree> Tree = SNew(SCompositePanelLayerTree);
	for (const SCompositePanelLayerTree::FCompositeActorTreeItemPtr& Item : Tree->CompositeActorTreeItems)
	{
		if (Item->CompositeActor.Get() == Actor && Item->Children.Num() == 2)
		{
			Tree->TreeView->SetItemSelection(Item->Children[1], true);
		}
	}
	Tree->DeleteSelectedItems();
	TestTrue(TEXT("Deleting an empty layer slot keeps the actor"), IsValid(Actor) && Actor->GetCompositeLayers().Num() == 1);

	TSharedPtr<SFilterSearchBox> SearchBox;
	TArray<TSharedRef<SWidget>> WidgetsToVisit = { Tree };
	while (!WidgetsToVisit.IsEmpty() && !SearchBox.IsValid())
	{
		TSharedRef<SWidget> Widget = WidgetsToVisit.Pop();
		if (Widget->GetType() == FName("SFilterSearchBox"))
		{
			SearchBox = StaticCastSharedRef<SFilterSearchBox>(Widget);
			break;
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			WidgetsToVisit.Add(Children->GetChildAt(Index));
		}
	}
	if (!TestTrue(TEXT("Tree search box exists"), SearchBox.IsValid()))
	{
		Actor->Destroy();
		return false;
	}

	ACompositeActor* OtherActor = World->SpawnActor<ACompositeActor>();
	if (!TestNotNull(TEXT("Second composite actor"), OtherActor))
	{
		Actor->Destroy();
		return false;
	}
	UCompositeLayerPlate* OtherPlate = NewObject<UCompositeLayerPlate>(OtherActor, NAME_None, RF_Transactional);
	OtherActor->SetCompositeLayers({ OtherPlate });
	UCompositePassBase* OtherPass = UCompositeEditorLibrary::AddPass(OtherPlate, UCompositePassColorGrading::StaticClass(), ECompositeEditorPassGroup::Media, INDEX_NONE);
	UCompositePassBase* UnmatchedPass = UCompositeEditorLibrary::AddPass(Plate, UCompositePassColorGrading::StaticClass(), ECompositeEditorPassGroup::Media, INDEX_NONE);
	if (!TestNotNull(TEXT("Second actor pass created"), OtherPass) || !TestNotNull(TEXT("Unmatched pass created"), UnmatchedPass))
	{
		OtherActor->Destroy();
		Actor->Destroy();
		return false;
	}
	LayerPass->SetDisplayName(TEXT("FilterTarget"));
	OtherPass->SetDisplayName(TEXT("FilterTarget"));
	Actor->SetIsEnabled(true);
	OtherActor->SetIsEnabled(true);
	Plate->SetIsEnabled(true);
	OtherPlate->SetIsEnabled(true);
	Tree->FillCompositeActorTree();
	// Keep unfiltered bulk operations confined to the fixture's actors.
	Tree->CompositeActorTreeItems.RemoveAll([Actor, OtherActor](const SCompositePanelLayerTree::FCompositeActorTreeItemPtr& Item)
	{
		return Item->CompositeActor.Get() != Actor && Item->CompositeActor.Get() != OtherActor;
	});
	SearchBox->SetText(FText::FromString(TEXT("FilterTarget")));
	TestEqual(TEXT("Matching passes keep both actors visible"), Tree->FilteredCompositeActorTreeItems.Num(), 2);
	Tree->OnGlobalEnabledCheckStateChanged(ECheckBoxState::Unchecked);
	TestTrue(TEXT("Search disables matching passes across actors"), !LayerPass->GetIsEnabled() && !OtherPass->GetIsEnabled());
	TestTrue(TEXT("Search preserves contextual actors and layers"), Actor->GetIsEnabled() && OtherActor->GetIsEnabled() && Plate->GetIsEnabled() && OtherPlate->GetIsEnabled());
	TestTrue(TEXT("Search preserves unmatched passes"), UnmatchedPass->GetIsEnabled());
	TestTrue(TEXT("Header ignores enabled contextual parents"), Tree->GetGlobalEnabledCheckState() == ECheckBoxState::Unchecked);
	OtherPass->SetIsEnabled(true);
	TestTrue(TEXT("Header combines matches across actors"), Tree->GetGlobalEnabledCheckState() == ECheckBoxState::Undetermined);
	Actor->SetIsEnabled(false);
	Plate->SetIsEnabled(false);
	Tree->OnGlobalEnabledCheckStateChanged(ECheckBoxState::Checked);
	TestTrue(TEXT("Search enables matching passes across actors"), LayerPass->GetIsEnabled() && OtherPass->GetIsEnabled());
	TestTrue(TEXT("Search preserves disabled contextual parents"), !Actor->GetIsEnabled() && !Plate->GetIsEnabled());
	TestTrue(TEXT("Header ignores disabled contextual parents"), Tree->GetGlobalEnabledCheckState() == ECheckBoxState::Checked);
	SearchBox->SetText(FText::GetEmpty());
	Tree->OnGlobalEnabledCheckStateChanged(ECheckBoxState::Unchecked);
	TestTrue(TEXT("Unfiltered header disables both actors and their layers"), !Actor->GetIsEnabled() && !OtherActor->GetIsEnabled() && !Plate->GetIsEnabled() && !OtherPlate->GetIsEnabled());
	TestTrue(TEXT("Unfiltered header also disables previously unmatched passes"), !UnmatchedPass->GetIsEnabled());
	OtherActor->Destroy();

	Actor->Destroy();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
