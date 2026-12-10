// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SCompositePassTreePanel.h"

#include "DetailsViewArgs.h"
#include "PropertyEditorModule.h"
#include "PropertyPath.h"
#include "SCompositeEditorPanel.h"
#include "SCompositePassTree.h"
#include "SCompositeTransform2DGizmo.h"
#include "Customizations/CompositePassBaseCustomization.h"
#include "Layers/CompositeLayerBase.h"
#include "Layers/CompositeLayerPlate.h"
#include "Modules/ModuleManager.h"
#include "Passes/CompositePassTransform2D.h"
#include "Sequencer/CompositeDetailKeyframeHandler.h"

void SCompositePassTreePanel::Construct(const FArguments& InArgs, const TSharedPtr<ICompositePassListOwner>& InPassListOwner)
{
	OnLayoutSizeChanged = InArgs._OnLayoutSizeChanged;
	PassListOwner = InPassListOwner;
	
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bAllowMultipleTopLevelObjects = true;
	DetailsViewArgs.bShowPropertyMatrixButton = false;
	DetailsViewArgs.bShowScrollBar = false;
	DetailsViewArgs.bAllowSearch = false;
	
	DetailsView = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(DetailsViewArgs);
	DetailsView->SetKeyframeHandler(MakeShared<FCompositeDetailKeyframeHandler>());

	DetailsView->RegisterInstancedCustomPropertyLayout(
		UCompositePassBase::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FCompositePassBaseCustomization::MakeInstance));

	ChildSlot
	[
		SNew(SVerticalBox)

		+SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(TreeView, SCompositePassTree, InPassListOwner)
			.OnSelectionChanged(this, &SCompositePassTreePanel::OnTreeViewSelectionChanged)
			.OnLayoutChanged_Lambda([this]
			{
				OnLayoutSizeChanged.ExecuteIfBound();
			})
		]

		+SVerticalBox::Slot()
		.AutoHeight()
		[
			DetailsView.ToSharedRef()
		]
	];
}

SCompositePassTreePanel::~SCompositePassTreePanel()
{
	// If this panel's selection put a gizmo up, take it down with the panel.
	if (UCompositePassTransform2D* ActiveTransformPass = SCompositeTransform2DGizmo::GetActivePass())
	{
		if (TreeView.IsValid() && TreeView->GetSelectedPasses().Contains(ActiveTransformPass))
		{
			SCompositeTransform2DGizmo::Hide();
		}
	}
}

void SCompositePassTreePanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// This panel often changes its size dynamically due to the details panel (showing new objects, expanding properties, etc.)
	// When this panel is embedded into a parent details panel (or any list/tree view), the dynamic size is an issue when it comes to
	// determining scroll bar visibility and size. As such, this panel invokes a OnLayoutSizeChange event that allows parent containers
	// to request a layout refresh, where the correct scroll bar size can be computed. To detect if the details view may have changed size,
	// we can use GetPropertyRowNumbers, which returns a list of properties that are actively being displayed as widgets (thus will exclude collapsed
	// properties). Caching this count on tick allows this panel to detect if the object properties being displayed have changed or been expanded.
	// The actual layout size changed event must be invoked one tick after a row count difference has been detected to give the details view
	// time to actually change its rendered geometry
	
	if (bLayoutSizeChanged)
	{
		OnLayoutSizeChanged.ExecuteIfBound();
		bLayoutSizeChanged = false;
	}
	
	const int32 RowCount = DetailsView->GetPropertyRowNumbers().Num();	
 	if (CachedDetailsViewRowCount != RowCount)
	{
		CachedDetailsViewRowCount = RowCount;
 		bLayoutSizeChanged = true;
	}
}

void SCompositePassTreePanel::SelectPasses(TArray<UCompositePassBase*>& InPasses)
{
	if (TreeView.IsValid())
	{
		TreeView->SelectPasses(InPasses);
	}
}

TArray<UCompositePassBase*> SCompositePassTreePanel::GetSelectedPasses() const
{
	if (TreeView)
	{
		return TreeView->GetSelectedPasses();
	}

	return { };
}

UCompositeLayerBase* SCompositePassTreePanel::GetOwningLayer() const
{
	if (PassListOwner.IsValid() && PassListOwner->IsObjectValid())
	{
		return Cast<UCompositeLayerBase>(PassListOwner->GetObject().Get());
	}

	return nullptr;
}

FCompositePassPosition SCompositePassTreePanel::GetSelectedPassPosition() const
{
	FCompositePassPosition Position;

	if (!TreeView.IsValid() || !PassListOwner.IsValid() || !PassListOwner->IsObjectValid())
	{
		return Position;
	}

	const TArray<UCompositePassBase*> SelectedPasses = TreeView->GetSelectedPasses();
	if (SelectedPasses.Num() == 0 || SelectedPasses[0] == nullptr)
	{
		return Position;
	}

	// Locate the first selected pass by walking the owner's groups. Mirrors the group-resolution in
	// OnTreeViewSelectionChanged: a positive group count means distinct groups (e.g. plate Layer/Media),
	// otherwise the owner exposes a single list addressed with INDEX_NONE.
	UCompositePassBase* Pass = SelectedPasses[0];
	const int32 NumGroups = PassListOwner->GetNumGroups();

	if (NumGroups > 0)
	{
		for (int32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
		{
			const int32 PassIndex = PassListOwner->GetPassesForGroup(GroupIndex).IndexOfByKey(Pass);
			if (PassIndex != INDEX_NONE)
			{
				Position.GroupIndex = GroupIndex;
				Position.PassIndex = PassIndex;
				break;
			}
		}
	}
	else
	{
		const int32 PassIndex = PassListOwner->GetPassesForGroup(INDEX_NONE).IndexOfByKey(Pass);
		if (PassIndex != INDEX_NONE)
		{
			Position.GroupIndex = INDEX_NONE;
			Position.PassIndex = PassIndex;
		}
	}

	return Position;
}

void SCompositePassTreePanel::SelectPassByPosition(const FCompositePassPosition& InPosition)
{
	if (!InPosition.IsValid() || !PassListOwner.IsValid() || !PassListOwner->IsObjectValid())
	{
		return;
	}

	// Resolve via GetPassesForGroup (rather than GetPass) so INDEX_NONE single-list owners are handled
	// the same proven way as elsewhere in this panel. A position that no longer addresses a pass (e.g.
	// the new layer has fewer passes) simply selects nothing.
	TArray<TObjectPtr<UCompositePassBase>>& Passes = PassListOwner->GetPassesForGroup(InPosition.GroupIndex);
	if (!Passes.IsValidIndex(InPosition.PassIndex))
	{
		return;
	}

	if (UCompositePassBase* Pass = Passes[InPosition.PassIndex].Get())
	{
		TArray<UCompositePassBase*> PassesToSelect = { Pass };
		SelectPasses(PassesToSelect);
	}
}

void SCompositePassTreePanel::OnTreeViewSelectionChanged(const TArray<UObject*>& Objects)
{
	if (!DetailsView.IsValid())
	{
		return;
	}

	DetailsView->SetObjects(Objects);

	// Show the Transform 2D viewport gizmo while a single Transform 2D pass is selected.
	UObject* SelectedObject = (Objects.Num() == 1) ? Objects[0] : nullptr;
	UCompositePassTransform2D* Transform2DPass = Cast<UCompositePassTransform2D>(SelectedObject);

	if (Transform2DPass)
	{
		SCompositeTransform2DGizmo::ShowForPass(Transform2DPass);
	}
	else
	{
		SCompositeTransform2DGizmo::Hide();
	}

	SCompositeEditorPanel::GetOnSelectionChanged().Broadcast();
}

