// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Docking/SDockingArea.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "Widgets/Docking/SDockTab.h"
#include "Framework/Docking/SDockingTabStack.h"
#include "Framework/Docking/SDockingTarget.h"
#include "Framework/Docking/FDockingDragOperation.h"
#include "Framework/Docking/SPanelDrawerArea.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Framework/Docking/STabSidebar.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SDockingArea"

namespace UE::Slate::Private
{
	/**
	 * Top band widget supplied to SPanelDrawerArea::TopBandWidget. Renders a brush across the band's
	 * area at a caller-supplied height (typically matched to the window's title bar so the panel
	 * drawer's content doesn't slide under the title bar) and reports EWindowZone::TitleBar so the
	 * band acts as a drag handle for the window.
	 */
	class STitleBarMatchedBand : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(STitleBarMatchedBand)
			: _BorderImage(nullptr)
			{}
			SLATE_ATTRIBUTE(FOptionalSize, Height)
			SLATE_ARGUMENT(const FSlateBrush*, BorderImage)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			ChildSlot
			[
				SNew(SBox)
				.HeightOverride(InArgs._Height)
				.Visibility(EVisibility::SelfHitTestInvisible)
				[
					SNew(SImage)
					.Image(InArgs._BorderImage)
					.Visibility(EVisibility::SelfHitTestInvisible)
				]
			];
		}

		virtual EWindowZone::Type GetWindowZoneOverride() const override
		{
			return EWindowZone::TitleBar;
		}
	};

	/**
	 * Recurse through Splitter and invoke Visitor for every leaf SDockingTabStack whose top edge
	 * meets the top edge of the subtree and are not collapsed.
	 *   Orient_Vertical   → only the upper-most visible child touches the top.
	 *   Orient_Horizontal → every visible child shares the top edge.
	 *
	 *
	 * The visitor returns true to continue or false to stop early. VisitTopTabStacks propagates
	 * that value back up so callers can detect early exit.
	 */
	static bool VisitTopTabStacks(const SDockingSplitter& Splitter, const TFunction<bool(TSharedRef<SDockingTabStack>&&)>& Visitor)
	{
		auto VisitChild = [&Visitor](const TSharedRef<SDockingNode>& Child) -> bool
		{
			switch (Child->GetNodeType())
			{
				case SDockingNode::DockTabStack:
					if (Child->GetVisibility() != EVisibility::Collapsed)
					{
						return Visitor(StaticCastSharedRef<SDockingTabStack>(Child));
					}
					return true;

				case SDockingNode::DockSplitter:
					return VisitTopTabStacks(*StaticCastSharedRef<SDockingSplitter>(Child), Visitor);

				default:
					return true;
			}
		};

		const TArray<TSharedRef<SDockingNode>>& Children = Splitter.GetChildNodes();
		if (Splitter.GetOrientation() == Orient_Vertical)
		{
			// Children stack top-to-bottom — only the upper-most visible child touches the top.
			for (const TSharedRef<SDockingNode>& Child : Children)
			{
				if (Child->GetVisibility() != EVisibility::Collapsed)
				{
					return VisitChild(Child);
				}
			}
		}
		else
		{
			// Orient_Horizontal — every visible child shares the top edge.
			for (const TSharedRef<SDockingNode>& Child : Children)
			{
				if (!VisitChild(Child))
				{
					return false;
				}
			}
		}
		return true;
	}

	void SetAreaNodeWindowPlacementValues(TSharedPtr<FTabManager::FArea>& AreaToSet, const SWindow& InWindow)
	{
		bool bIsWindowMaximized = InWindow.IsWindowMaximized();
		FSlateRect WindowRect;
		if (bIsWindowMaximized || InWindow.IsWindowMinimized() || !InWindow.IsVisible())
		{
			// Confusing name but does use the restore size when there is one before the actual size of the window.
			WindowRect = InWindow.GetNonMaximizedRectInScreen();
		}
		else
		{
			WindowRect = InWindow.GetRectInScreen();
		}

		// In order to restore SWindows to their correct size, we need to save areas as 
		// client area sizes, since the Constructor for SWindow uses a client size
		if (!InWindow.HasOSWindowBorder())
		{
			const FMargin WindowBorder = InWindow.GetWindowBorderSize();
			WindowRect.Right -= WindowBorder.Left + WindowBorder.Right;
			WindowRect.Bottom -= WindowBorder.Top + WindowBorder.Bottom;
		}

		// Remove DPI Scale when saving layout so that the saved size is DPI independent
		float DPIScale = FPlatformApplicationMisc::GetDPIScaleFactorAtPoint(WindowRect.Left, WindowRect.Top);

		if (AreaToSet)
		{
			AreaToSet->SetWindowSize(WindowRect.GetSize() / DPIScale);
		}
		else
		{
			AreaToSet = FTabManager::NewArea(WindowRect.GetSize() / DPIScale);
		}
		AreaToSet->SetWindow(FVector2D(WindowRect.Left, WindowRect.Top) / DPIScale, bIsWindowMaximized);
	}
}


void SDockingArea::Construct( const FArguments& InArgs, const TSharedRef<FTabManager>& InTabManager, const TSharedRef<FTabManager::FArea>& PersistentNode )
{
	MyTabManager = InTabManager;
	InTabManager->GetPrivateApi().OnDockAreaCreated( SharedThis(this) );

	bManageParentWindow = InArgs._ShouldManageParentWindow;
	bIsOverlayVisible = false;

	bIsCenterTargetVisible = false;

	const TAttribute<EVisibility> TargetCrossVisibility = TAttribute<EVisibility>(SharedThis(this), &SDockingArea::TargetCrossVisibility);
	const TAttribute<EVisibility> TargetCrossCenterVisibility = TAttribute<EVisibility>(SharedThis(this), &SDockingArea::TargetCrossCenterVisibility);

	const TSharedRef<SOverlay> SidebarDrawersOverlay = SNew(SOverlay);

	// Shared title-bar height attribute used by every STitleBarMatchedBand we hand out below
	TWeakPtr<SDockingArea> WeakSelf = SharedThis(this);
	TAttribute<FOptionalSize> TitleBarHeightAttr = TAttribute<FOptionalSize>::CreateLambda([WeakSelf]() -> FOptionalSize
	{
		if (TSharedPtr<SDockingArea> Self = WeakSelf.Pin())
		{
			if (TSharedPtr<SWidget> TitleBar = Self->WindowTitleBarWidget.Pin())
			{
				return FOptionalSize(static_cast<float>(TitleBar->GetDesiredSize().Y));
			}
		}
		return FOptionalSize();
	});
	const FSlateBrush* TitleBarMatchedBrush = &FAppStyle::Get().GetWidgetStyle<FDockTabStyle>("Docking.MajorTab").ContentAreaBrush;

	auto MakeTitleBarBand = [TitleBarHeightAttr, TitleBarMatchedBrush]() -> TSharedRef<SWidget>
	{
		return SNew(UE::Slate::Private::STitleBarMatchedBand)
			.Height(TitleBarHeightAttr)
			.BorderImage(TitleBarMatchedBrush);
	};

	TSharedRef<SWidget> NoOpenTabsWidget =
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]()
			{
				// This text is visible when we have no child tabs
				return GetNumTabs() == 0 ? EVisibility::Visible : EVisibility::Collapsed;
			})
			
			+SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoTabsDockedText", "This asset editor has no docked tabs."))
				.TextStyle( FAppStyle::Get(), "HintText")
			]
			+SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Image(FAppStyle::GetBrush("Icons.Help"))
				.ToolTipText(LOCTEXT("NoTabsDockedTooltip", "To recover your tabs, you can reopen them from the Window menu, or drag and drop them back from floating windows.\n"
					"You can also reset your editor layout completely from the Window > Load Layout menu, but this affects all editor windows."))
			];


	// Build the main dock area content (sidebar row, docking targets, sidebar drawers overlay).
	TSharedRef<SWidget> MainAreaContent = SNew(SOverlay)
		.Visibility( EVisibility::SelfHitTestInvisible )
		+SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				// Title-bar-matched drag band stacked above the actual sidebar — clicking + dragging
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeTitleBarBand()
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SAssignNew(LeftSidebar, STabSidebar, SidebarDrawersOverlay)
					.Location(ESidebarLocation::Left)
					.Visibility(EVisibility::Collapsed)
				]
			]
			+ SHorizontalBox::Slot()
			[
				SNew(SOverlay)
				+SOverlay::Slot()
				[
					SAssignNew(Splitter, SSplitter)
					.Orientation(PersistentNode->GetOrientation())
					.PhysicalSplitterHandleSize(PhysicalSplitterHandleSize)
				]
				+SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					NoOpenTabsWidget
				]
			]
			+SHorizontalBox::Slot()
			.AutoWidth()
			[
				// Title-bar-matched drag band stacked above the actual sidebar (mirrors the left side).
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeTitleBarBand()
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SAssignNew(RightSidebar, STabSidebar, SidebarDrawersOverlay)
					.Location(ESidebarLocation::Right)
					.Visibility(EVisibility::Collapsed)
				]
			]
		]
		+SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Fill)
		[
			SNew(SDockingTarget)
			.Visibility(TargetCrossVisibility)
			.OwnerNode( SharedThis(this) )
			.DockDirection( SDockingNode::LeftOf )
		]
		+SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Fill)
		[
			SNew(SDockingTarget)
			.Visibility(TargetCrossVisibility)
			.OwnerNode( SharedThis(this) )
			.DockDirection( SDockingNode::RightOf )
		]
		+SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Top)
		[
			SNew(SDockingTarget)
			.Visibility(TargetCrossVisibility)
			.OwnerNode( SharedThis(this) )
			.DockDirection( SDockingNode::Above )
		]
		+SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Bottom)
		[
			SNew(SDockingTarget)
			.Visibility(TargetCrossVisibility)
			.OwnerNode( SharedThis(this) )
			.DockDirection( SDockingNode::Below )
		]
		+SOverlay::Slot()
		[
			SNew(SDockingTarget)
			.Visibility(TargetCrossCenterVisibility)
			.OwnerNode( SharedThis(this) )
			.DockDirection( SDockingNode::Center )
		]
		+SOverlay::Slot()
		.Padding(TAttribute<FMargin>::CreateLambda([TitleBarHeightAttr]()
		{
			const FOptionalSize Height = TitleBarHeightAttr.Get();
			return FMargin(0.0f, Height.IsSet() ? Height.Get() : 0.0f, 0.0f, 0.0f);
		}))
		[
			SidebarDrawersOverlay
		];

	MainAreaContentWidget = MainAreaContent;


	TSharedRef<SVerticalBox> RootVerticalBox = SNew(SVerticalBox);
	TSharedRef<SOverlay> RootOverlay = SNew(SOverlay)
		+SOverlay::Slot()
		[
			RootVerticalBox
		]
		+SOverlay::Slot()
		// Houses the minimize, maximize, restore, and icon
		.Expose(WindowControlsArea)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Top);

	bCleanUpUponTabRelocation = false;


	// Wrap the splitter content in a panel drawer unless this dock area is owned by the global tab manager.
	// In the global case, SDockingTabStack::SetParentNode creates per-tab-stack panel drawers instead.
	TSharedRef<SWidget> FinalMainContent = MainAreaContent;
	TSharedRef<SWidget> StatusBarWidget = SNullWidget::NullWidget;
	if (InArgs._ParentWindow.IsValid())
	{
		SetParentWindow(InArgs._ParentWindow.ToSharedRef());

		TSharedPtr<FTabManager> TabMgr = MyTabManager.Pin();
		if (TabMgr.IsValid())
		{
			const bool bIsGlobalTabManager = TabMgr == FGlobalTabmanager::Get();
			if (!bIsGlobalTabManager)
			{
				//  The band acts as a drag handle for the window when the user click and drags on it.
				if (TSharedPtr<SWidget> PanelDrawer = TabMgr->GetPrivateApi().RestorePanelDrawer(MainAreaContent, InArgs._ParentWindow.ToSharedRef(), MakeTitleBarBand()))
				{
					FinalMainContent = PanelDrawer.ToSharedRef();
				}
			}

			if (FGlobalTabmanager::Get()->OnCreateDockAreaStatusBar.IsBound())
			{
				// Only top-level docking areas (those that directly own a window) get a status bar.
				if (TSharedPtr<SDockTab> OwnerTab = TabMgr->GetOwnerTab())
				{
					StatusBarWidget = SNew(SBorder)
						.BorderImage(&FAppStyle::Get().GetWidgetStyle<FDockTabStyle>("Docking.MajorTab").ContentAreaBrush)
						.Padding(0.f, 4.f, 0.f, 0.f)
						[
							FGlobalTabmanager::Get()->OnCreateDockAreaStatusBar.Execute(FGlobalTabmanager::Get()->GetPrivateApi().ResolveStatusBarNameForTab(OwnerTab.ToSharedRef()), OwnerTab.ToSharedRef(), FGlobalTabmanager::Get()->GetPrivateApi().MakePanelDrawerControlArgs(SharedThis(this)), FGlobalTabmanager::Get()->GetPrivateApi().ResolveStatusBarCreationOptionsForTab(OwnerTab.ToSharedRef()))
						];
				}
				else
				{
					// Global tab manager (main editor window): the controlling major/nomad tab is not known yet.
					// OnTabForegrounded will populate this container when the first major tab comes to front.
					StatusBarWidget = SAssignNew(StatusBarContainer, SBorder)
					.BorderImage(&FAppStyle::Get().GetWidgetStyle<FDockTabStyle>("Docking.MajorTab").ContentAreaBrush)
					.Padding(0.f, 4.f, 0.f, 0.f);
				}
			}
		}
	}

	// Now that the (possibly panel-drawer-wrapped) main content is known, populate the vertical box.
	RootVerticalBox->AddSlot()
		.FillHeight(1.0f)
		[
			FinalMainContent
		];

	// Only add the status bar slot when there's an actual status bar — otherwise the slot's top
	// padding adds an unwanted gap below the dock area content for dock areas that don't own a status bar.
	if (StatusBarWidget != SNullWidget::NullWidget)
	{
		RootVerticalBox->AddSlot()
			.AutoHeight()
			[
				StatusBarWidget
			];
	}


	this->ChildSlot
	[
		RootOverlay
	];
	
		
	// Add initial content if it was provided
	if ( InArgs._InitialContent.IsValid() )
	{
		AddChildNode( InArgs._InitialContent.ToSharedRef() );
	}

	for (const FTabManager::FPanelDrawerTab& InactivePanelDrawerTab : PersistentNode->GetPanelDrawerInactiveTabs())
	{
		TSharedRef<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = MakeShared<UE::Slate::Private::FPanelDrawerData>();
		PanelDrawerData->Size = InactivePanelDrawerTab.Size;
		InactivePanelDrawerTabs.Add(InactivePanelDrawerTab.TabId, MoveTemp(PanelDrawerData));
	}
}

void SDockingArea::OnDragEnter( const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent )
{
	TSharedPtr<FDockingDragOperation> DragDropOperation = DragDropEvent.GetOperationAs<FDockingDragOperation>();
	if ( DragDropOperation.IsValid() )
	{
		if ( DragDropOperation->CanDockInNode(SharedThis(this), FDockingDragOperation::DockingViaTarget) )
		{
			ShowCross();
		}		
	}

}

void SDockingArea::OnDragLeave( const FDragDropEvent& DragDropEvent )
{
	if ( DragDropEvent.GetOperationAs<FDockingDragOperation>().IsValid() )
	{
		HideCross();
	}
}

FReply SDockingArea::OnDrop( const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent )
{
	if ( DragDropEvent.GetOperationAs<FDockingDragOperation>().IsValid() )
	{
		HideCross();
	}

	return FReply::Unhandled();
}

FReply SDockingArea::OnUserAttemptingDock( SDockingNode::RelativeDirection Direction, const FDragDropEvent& DragDropEvent )
{
	TSharedPtr<FDockingDragOperation> DragDropOperation = DragDropEvent.GetOperationAs<FDockingDragOperation>();
	if ( DragDropOperation.IsValid() )
	{
		if (Direction == Center)
		{
			//check(Children.Num() <= 1);

			TSharedRef<SDockingTabStack> NewStack = SNew(SDockingTabStack, FTabManager::NewStack());
			AddChildNode( NewStack );
			NewStack->OpenTab( DragDropOperation->GetTabBeingDragged().ToSharedRef() );
		}
		else
		{
			DockFromOutside( Direction, DragDropEvent );
		}		

		return FReply::Handled();
	}
	else
	{
		return FReply::Unhandled();
	}
}

void SDockingArea::OnTabFoundNewHome( const TSharedRef<SDockTab>& RelocatedTab, const TSharedRef<SWindow>& NewOwnerWindow )
{
	HideCross();

	// The last tab has been successfully relocated elsewhere.
	// Destroy this window.
	if (IsTopLevelDockingArea() && bManageParentWindow && bCleanUpUponTabRelocation)
	{
		TSharedPtr<SWindow> ParentWindow = GetParentWindow();
		if (ParentWindow != NewOwnerWindow)
		{
			// A cursor-based tab drag defers announcing the area as closing until its window really goes
			// (see CleanUp). The destroy is only queued, so clear the flag to announce it once.
			if (FPlatformApplicationMisc::RequiresCursorBasedTabDrag())
			{
				bCleanUpUponTabRelocation = false;
				if (TSharedPtr<FTabManager> TabManagerPinned = MyTabManager.Pin())
				{
					TabManagerPinned->GetPrivateApi().OnDockAreaClosing( SharedThis(this) );
				}
			}
			ParentWindow->SetRequestDestroyWindowOverride( FRequestDestroyWindowOverride() );
			ParentWindow->RequestDestroyWindow();
		}
	}
}

TSharedPtr<SDockingArea> SDockingArea::GetDockArea()
{
	return SharedThis(this);
}

TSharedPtr<const SDockingArea> SDockingArea::GetDockArea() const
{
	return SharedThis(this);
}

TSharedPtr<SWindow> SDockingArea::GetParentWindow() const
{
	return ParentWindowPtr.IsValid() ? ParentWindowPtr.Pin() : TSharedPtr<SWindow>();
}

bool SDockingArea::IsTopLevelDockingArea() const
{
	return ParentWindowPtr.IsValid();
}

TArray<TSharedRef<SDockingTabStack>> SDockingArea::GetTabStacksAtTopOfArea() const
{
	TArray<TSharedRef<SDockingTabStack>> Result;
	UE::Slate::Private::VisitTopTabStacks(*this, [&Result](TSharedRef<SDockingTabStack>&& Stack) -> bool
	{
		Result.Add(MoveTemp(Stack));
		return true;
	});
	return Result;
}

bool SDockingArea::IsTabStackAtTopOfArea(const TSharedRef<const SDockingTabStack>& InTabStack) const
{
	bool bFound = false;
	UE::Slate::Private::VisitTopTabStacks(*this, [&bFound, &InTabStack](TSharedRef<SDockingTabStack>&& Stack) -> bool
	{
		if (Stack == InTabStack)
		{
			bFound = true;
			return false;
		}
		return true;
	});
	return bFound;
}

void SDockingArea::ShowCross()
{
	bIsOverlayVisible = true;
}

void SDockingArea::HideCross()
{
	bIsOverlayVisible = false;
}

void SDockingArea::CleanUp( ELayoutModification RemovalMethod )
{
	const ECleanupRetVal CleanupResult = CleanUpNodes();
	
	if ( CleanupResult != VisibleTabsUnderNode )
	{
		bIsCenterTargetVisible = true;
		// We may have a window to manage.
		TSharedPtr<SWindow> ParentWindow = ParentWindowPtr.Pin();
		if ( bManageParentWindow && ParentWindow.IsValid() )
		{
			if (RemovalMethod == TabRemoval_Closed)
			{
				MyTabManager.Pin()->GetPrivateApi().OnDockAreaClosing( SharedThis(this) );
				ParentWindow->RequestDestroyWindow();
			}
			// An interrupted drag can reach this twice for the same area, once from the tab well and
			// again from the drag operation's destructor. Announcing the area twice files it twice in
			// the saved layout, so only the first pass does the work.
			else if ( RemovalMethod == TabRemoval_DraggedOut && !bCleanUpUponTabRelocation )
			{
				// We can't actually destroy this due to limitations of some platforms.
				// Just hide the window. We will destroy it when the drag and drop is done.
				bCleanUpUponTabRelocation = true;
				// A cursor-based tab drag keeps the source window visible: hiding it unmaps the window
				// holding the button grab and ends the drag. The drop destroys it (OnTabFoundNewHome).
				// The window can also take the tab back (a sidebar tab keeps its tab well), so the area is
				// not announced as closing yet: announcing files its layout and empties its panel drawer,
				// which a drop back into it would leave stale. OnTabFoundNewHome announces it instead.
				if (!FPlatformApplicationMisc::RequiresCursorBasedTabDrag())
				{
					ParentWindow->HideWindow();
					// The drag-operation destructor can reach here during teardown, when the tab manager
					// may already be gone.
					if (TSharedPtr<FTabManager> TabManagerPinned = MyTabManager.Pin())
					{
						TabManagerPinned->GetPrivateApi().OnDockAreaClosing( SharedThis(this) );
					}
				}
			}
		}
	}
	else
	{
		bIsCenterTargetVisible = false;
		// The area has tabs again, so it is no longer awaiting the relocation that destroys its window.
		bCleanUpUponTabRelocation = false;
	}

	// In some cases a dock area will control the window,
	// and we need to move some of the tabs out of the way
	// to make room for window chrome.
	UpdateWindowChromeAndSidebar();
}

void SDockingArea::SetParentWindow( const TSharedRef<SWindow>& NewParentWindow )
{
	if( bManageParentWindow )
	{
		NewParentWindow->SetRequestDestroyWindowOverride( FRequestDestroyWindowOverride::CreateSP( this, &SDockingArea::OnOwningWindowBeingDestroyed ) );
	}

	// Even though we don't manage the parent window's lifetime, we are still responsible for making its window chrome.
	{
		TSharedPtr<IWindowTitleBar> TitleBar;

		FWindowTitleBarArgs Args(NewParentWindow);
		Args.CenterContent = SNullWidget::NullWidget;
		Args.CenterContentAlignment = HAlign_Fill;
		Args.CloseButtonToolTipText = NewParentWindow->GetWindowCloseButtonToolTipText();

		TSharedRef<SWidget> TitleBarWidget = FSlateApplication::Get().MakeWindowTitleBar(Args, TitleBar);
		(*WindowControlsArea)
		[
			TitleBarWidget
		];

		WindowTitleBarWidget = TitleBarWidget;
		NewParentWindow->SetTitleBar(TitleBar);
	}

	ParentWindowPtr = NewParentWindow;
	NewParentWindow->GetOnWindowActivatedEvent().AddSP(this, &SDockingArea::OnOwningWindowActivated);
}

TSharedPtr<FTabManager::FLayoutNode> SDockingArea::GatherPersistentLayout() const
{
	// Assume that all the nodes were dragged out, and there's no meaningful layout data to be gathered.
	bool bHaveLayoutData = false;

	TSharedPtr<FTabManager::FArea> PersistentNode;

	TSharedPtr<SWindow> ParentWindow = ParentWindowPtr.Pin();
	if ( ParentWindow.IsValid() && bManageParentWindow )
	{
		UE::Slate::Private::SetAreaNodeWindowPlacementValues(PersistentNode, *ParentWindow.Get());
	}
	else
	{
		// An area without a window persists because it must be a primary area.
		// Those must always be restored, even if they are empty.
		PersistentNode = FTabManager::NewPrimaryArea();
		bHaveLayoutData = true;
	}	

	PersistentNode->SetOrientation( this->GetOrientation() );

	for (int32 ChildIndex=0; ChildIndex < Children.Num(); ++ChildIndex)
	{
		TSharedPtr<FTabManager::FLayoutNode> PersistentChild = Children[ChildIndex]->GatherPersistentLayout();
		if ( PersistentChild.IsValid() )
		{
			bHaveLayoutData = true;
			PersistentNode->Split( PersistentChild.ToSharedRef() );
		}
	}

	// PanelDrawer layout data
	{
		FTabManager::FPanelDrawerTab PanelDrawerTab;
		if (const TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
		{
			if (const TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = PanelDrawer->GetHostedPanelDrawerData())
			{
				if (PanelDrawerData->HostedTab)
				{
					// Only store the nomad tab in the area that manager their window
					ETabRole HostedTabRole = PanelDrawerData->HostedTab->GetTabRole();
					if ((HostedTabRole == ETabRole::NomadTab && IsTopLevelDockingArea())
						|| (HostedTabRole != ETabRole::NomadTab && !IsTopLevelDockingArea()))
					{
						PanelDrawerTab.TabId = PanelDrawerData->HostedTab->GetLayoutIdentifier();
						const FTabManager::FPanelDrawerSize& Size = PanelDrawerData->Size;
						PanelDrawerTab.Size = Size;
					}
				}
			}
		}

		if (PanelDrawerTab.TabId.TabType.IsNone())
		{
			if (HiddenPanelDrawerTabToReopenOnRestore && HiddenPanelDrawerTabToReopenOnRestore->HostedTab)
			{
				PanelDrawerTab.TabId = HiddenPanelDrawerTabToReopenOnRestore->HostedTab->GetLayoutIdentifier();
				const FTabManager::FPanelDrawerSize& Size = HiddenPanelDrawerTabToReopenOnRestore->Size;
				PanelDrawerTab.Size = Size;
			}
		}

		if (!PanelDrawerTab.TabId.TabType.IsNone())
		{
			PersistentNode->SetPanelDrawerActiveTab(MoveTemp(PanelDrawerTab));
		}
	}

	for (const TPair<FTabId, TSharedPtr<UE::Slate::Private::FPanelDrawerData>>& Pair : InactivePanelDrawerTabs)
	{
		FTabManager::FPanelDrawerTab PanelDrawerTab;
		PanelDrawerTab.TabId = Pair.Key;
		const FTabManager::FPanelDrawerSize& Size = Pair.Value->Size;
		PanelDrawerTab.Size = Size;
		PersistentNode->AddPanelDrawerInactiveTab(MoveTemp(PanelDrawerTab));
	}

	if( !bHaveLayoutData )
	{
		PersistentNode.Reset();
	}

	return PersistentNode;
}

TSharedRef<FTabManager> SDockingArea::GetTabManager() const
{
	return MyTabManager.Pin().ToSharedRef();
}

ESidebarLocation SDockingArea::AddTabToSidebar(TSharedRef<SDockTab> TabToAdd)
{
	ESidebarLocation Location = ESidebarLocation::None;

	if(ensure(bCanHaveSidebar))
	{
		// Decide which sidebar gets the tab by comparing the tab's rect against the left and right halves of the area; both rects are in paint space, so they share a coordinate space.
		// Measure the main area content (which hosts the sidebars) rather than this whole widget, so space consumed by a wrapping panel drawer doesn't shift the halfway split.
		TSharedPtr<SWidget> MainAreaContent = MainAreaContentWidget.Pin();
		FSlateRect AreaRect = (MainAreaContent ? MainAreaContent->GetPaintSpaceGeometry() : GetPaintSpaceGeometry()).GetLayoutBoundingRect();
		const float AreaCenterX = (AreaRect.Left + AreaRect.Right) / 2.0f;
		FSlateRect LeftRect = FSlateRect(AreaRect.Left, AreaRect.Top, AreaCenterX, AreaRect.Bottom);
		FSlateRect RightRect = FSlateRect(AreaCenterX, AreaRect.Top, AreaRect.Right, AreaRect.Bottom);

		FSlateRect TabRect = TabToAdd->GetPaintSpaceGeometry().GetLayoutBoundingRect();

		bool bOverlapsLeft = false;
		FSlateRect LeftOverlap = LeftRect.IntersectionWith(TabRect, bOverlapsLeft);

		bool bOverlapsRight = false;
		FSlateRect RightOverlap = RightRect.IntersectionWith(TabRect, bOverlapsRight);

		if (bOverlapsLeft && bOverlapsRight)
		{
			if (LeftOverlap.GetArea() > RightOverlap.GetArea())
			{
				// Left side
				Location = ESidebarLocation::Left;
			}
			else
			{
				// Right side
				Location = ESidebarLocation::Right;
			}
		}
		else if (bOverlapsLeft)
		{
			// left side
			Location = ESidebarLocation::Left;
		}
		else
		{
			ensure(bOverlapsRight);
			// right side
			Location = ESidebarLocation::Right;
		}

		if (Location == ESidebarLocation::Left)
		{
			LeftSidebar->AddTab(TabToAdd);
		}
		else
		{
			RightSidebar->AddTab(TabToAdd);
		}
	}
	

	return Location;

}

bool SDockingArea::RestoreTabFromSidebar(TSharedRef<SDockTab> TabToRemove)
{
	return LeftSidebar->RestoreTab(TabToRemove) || RightSidebar->RestoreTab(TabToRemove);
}

bool SDockingArea::IsTabInSidebar(TSharedRef<SDockTab> Tab) const
{
	return LeftSidebar->ContainsTab(Tab) || RightSidebar->ContainsTab(Tab);
}

bool SDockingArea::RemoveTabFromSidebar(TSharedRef<SDockTab> Tab)
{
	return LeftSidebar->RemoveTab(Tab) || RightSidebar->RemoveTab(Tab);
}

bool SDockingArea::TryOpenSidebarDrawer(TSharedRef<SDockTab> TabToModify) const
{
	return LeftSidebar->TryOpenSidebarDrawer(TabToModify) || RightSidebar->TryOpenSidebarDrawer(TabToModify);
}

bool SDockingArea::TryDismissSidebarDrawer(TSharedRef<SDockTab> TabToModify) const
{
	return LeftSidebar->TryDismissSidebarDrawer(TabToModify) || RightSidebar->TryDismissSidebarDrawer(TabToModify);
}

bool SDockingArea::TryToggleSidebarDrawer(TSharedRef<SDockTab> TabToModify) const
{
	return LeftSidebar->TryToggleSidebarDrawer(TabToModify) || RightSidebar->TryToggleSidebarDrawer(TabToModify);
}

void SDockingArea::AddSidebarTabsFromRestoredLayout(const FSidebarTabLists& SidebarTabs)
{
	for (const TSharedRef<SDockTab>& Tab : SidebarTabs.LeftSidebarTabs)
	{
		LeftSidebar->AddTab(Tab);
	}

	for (const TSharedRef<SDockTab>& Tab : SidebarTabs.RightSidebarTabs)
	{
		RightSidebar->AddTab(Tab);
	}
}

TArray<TSharedRef<SDockTab>> SDockingArea::GetAllSidebarTabs() const
{
	TArray<TSharedRef<SDockTab>> AllSidebarTabs;
	AllSidebarTabs.Append(LeftSidebar->GetAllTabs());
	AllSidebarTabs.Append(RightSidebar->GetAllTabs());

	return AllSidebarTabs;
}

bool SDockingArea::HostTabIntoPanelDrawer(const TSharedRef<SDockTab>& InTab)
{
	TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin();
	if (!PanelDrawer)
	{
		return false;
	}

	TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = PanelDrawer->GetHostedPanelDrawerData();
	if (PanelDrawerData && PanelDrawerData->HostedTab)
	{
		InactivePanelDrawerTabs.Add(PanelDrawerData->HostedTab->GetLayoutIdentifier(), MoveTemp(PanelDrawerData));
	}


	if (!InactivePanelDrawerTabs.RemoveAndCopyValue(InTab->GetLayoutIdentifier(), PanelDrawerData))
	{
		PanelDrawerData = MakeShared<UE::Slate::Private::FPanelDrawerData>();
	}

	PanelDrawerData->HostedTab = InTab;
	InTab->SetTabManager(GetTabManager());
	InTab->SetParentDockingArea(AsSharedSubobject(this));
	HiddenPanelDrawerTabToReopenOnRestore.Reset();

	constexpr bool bWithAnimation = true;
	PanelDrawer->OpenPanel(bWithAnimation, PanelDrawerData.ToSharedRef());

	return true;
}

void SDockingArea::ClosePanelDrawer()
{
	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = PanelDrawer->GetHostedPanelDrawerData();
		if (PanelDrawerData && PanelDrawerData->HostedTab)
		{
			InactivePanelDrawerTabs.Add(PanelDrawerData->HostedTab->GetLayoutIdentifier(), MoveTemp(PanelDrawerData));
		}

		constexpr bool bWithAnimation = true;
		PanelDrawer->ClosePanel(bWithAnimation);

		HiddenPanelDrawerTabToReopenOnRestore.Reset();
	}
}

TSharedPtr<SDockTab> SDockingArea::ClosePanelDrawerForTransfer()
{
	TSharedPtr<SDockTab> HostedTab;
	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = PanelDrawer->GetHostedPanelDrawerData();
		if (PanelDrawerData && PanelDrawerData->HostedTab)
		{
			// Purposely null the stored Hosted Tab
			HostedTab = MoveTemp(PanelDrawerData->HostedTab);
			InactivePanelDrawerTabs.Add(HostedTab->GetLayoutIdentifier(), MoveTemp(PanelDrawerData));
		}

		constexpr bool bWithAnimation = true;
		constexpr bool bForTransfer = true;
		PanelDrawer->ClosePanel(bWithAnimation, bForTransfer);

		HiddenPanelDrawerTabToReopenOnRestore.Reset();
	}

	return HostedTab;
}

bool SDockingArea::IsPanelDrawerOpen() const
{
	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		return PanelDrawer->IsOpen();
	}
	return false;
}

bool SDockingArea::HasPanelDrawer() const
{
	return PanelDrawerPtr.IsValid();
}

TSharedPtr<SDockTab> SDockingArea::GetPanelDrawerSystemHostedTab(const FTabId& TabId) const
{
	if (HiddenPanelDrawerTabToReopenOnRestore && HiddenPanelDrawerTabToReopenOnRestore->HostedTab)
	{
		if (HiddenPanelDrawerTabToReopenOnRestore->HostedTab->GetLayoutIdentifier() == TabId)
		{
			return HiddenPanelDrawerTabToReopenOnRestore->HostedTab;
		}
	}

	if (const TSharedPtr<UE::Slate::Private::FPanelDrawerData>* PanelDrawerData = InactivePanelDrawerTabs.Find(TabId))
	{
		return (*PanelDrawerData)->HostedTab;
	}

	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		if (TSharedPtr<SDockTab> HostedTab = PanelDrawer->GetHostedTab())
		{
			if (HostedTab->GetLayoutIdentifier() == TabId)
			{
				return HostedTab;
			}
		}
	}

	return {};
}

TSharedPtr<SDockTab> SDockingArea::GetPanelDrawerHostedTab() const
{
	// Handle the case of this local area hosting a nomad tab
	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		// Note: Consider only returning the data when open if this cause some issue
		return PanelDrawer->GetHostedTab();
	}

	return {};
}

void SDockingArea::SetPanelDrawerArea(const TSharedPtr<UE::Slate::Private::SPanelDrawerArea>& InPanelDrawerArea)
{
	// Close any previously registered drawer when a different one is being installed (e.g. when
	// SDockingTabStack creates a fresh drawer for a newly parented stack in the global tab manager case).
	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		if (InPanelDrawerArea != PanelDrawer)
		{
			PanelDrawer->ClosePanel(false);
		}
	}

	PanelDrawerPtr = InPanelDrawerArea;

	if (InPanelDrawerArea)
	{
		RestorePanelDrawerArea();
	}
}

bool SDockingArea::RestorePanelDrawerArea()
{
	TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin();
	if (!PanelDrawer)
	{
		return false;
	}

	// Consume the queued Restore on the local dock area. Each SDockingArea now owns its own
	// SPanelDrawerArea built during Construct, so we don't need to mirror the pointer up to the
	// top-level dock area like the old model did.
	TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = MoveTemp(HiddenPanelDrawerTabToReopenOnRestore);
	if (PanelDrawerData && PanelDrawerData->HostedTab)
	{
		PanelDrawerData->HostedTab->SetTabManager(GetTabManager());
		PanelDrawerData->HostedTab->SetParentDockingArea(AsSharedSubobject(this));
		InactivePanelDrawerTabs.Remove(PanelDrawerData->HostedTab->GetLayoutIdentifier());

		constexpr bool bWithAnimation = false;
		PanelDrawer->OpenPanel(bWithAnimation, PanelDrawerData.ToSharedRef());

		return true;
	}

	return false;
}

TMap<FTabId, TSharedRef<SDockTab>> SDockingArea::GetPanelDrawerKeepAliveTabs() const
{
	TMap<FTabId, TSharedRef<SDockTab>> Output;
	Output.Reserve(InactivePanelDrawerTabs.Num() + 1);

	if (TSharedPtr < UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData = PanelDrawer->GetHostedPanelDrawerData();
		if (PanelDrawerData && PanelDrawerData->HostedTab)
		{
			ETabRole HostedTabRole = PanelDrawerData->HostedTab->GetTabRole();
			// Only keep alive the nomad tab if we own the window
			if (HostedTabRole != ETabRole::NomadTab || IsTopLevelDockingArea())
			{
				Output.Add(PanelDrawerData->HostedTab->GetLayoutIdentifier(), PanelDrawerData->HostedTab.ToSharedRef());
			}
		}
		else if (HiddenPanelDrawerTabToReopenOnRestore && HiddenPanelDrawerTabToReopenOnRestore->HostedTab)
		{
			Output.Add(HiddenPanelDrawerTabToReopenOnRestore->HostedTab->GetLayoutIdentifier(), HiddenPanelDrawerTabToReopenOnRestore->HostedTab.ToSharedRef());
		}

	}

	for (const TPair<FTabId, TSharedPtr<UE::Slate::Private::FPanelDrawerData>>& Pair : InactivePanelDrawerTabs)
	{
		if (Pair.Value && Pair.Value->HostedTab)
		{
			Output.Add(Pair.Key, Pair.Value->HostedTab.ToSharedRef());
		}
	}

	return Output;
}

TSharedPtr<UE::Slate::Private::SPanelDrawerArea> SDockingArea::GetPanelDrawerArea() const
{
	return PanelDrawerPtr.Pin();
}

bool SDockingArea::RemoveHiddenInactivePanelDrawerTab(const TSharedPtr<SDockTab>& TabToRemove)
{
	if (TabToRemove)
	{
		for (TPair<FTabId, TSharedPtr<UE::Slate::Private::FPanelDrawerData>>& Pair : InactivePanelDrawerTabs)
		{
			if (Pair.Value && Pair.Value->HostedTab == TabToRemove)
			{
				Pair.Value->HostedTab.Reset();
				return true;
			}
		}

		if (HiddenPanelDrawerTabToReopenOnRestore && HiddenPanelDrawerTabToReopenOnRestore->HostedTab == TabToRemove)
		{
			HiddenPanelDrawerTabToReopenOnRestore.Reset();
			return true;
		}
	}

	return false;
}

void SDockingArea::CleanPanelDrawer()
{
	// Per-area cleanup. The old model forwarded the nomad tab's queued-restore data to the global
	// top-level dock area; now that every SDockingArea owns its own SPanelDrawerArea we just drop
	// the local state and let each area manage its own drawer.
	HiddenPanelDrawerTabToReopenOnRestore.Reset();
	InactivePanelDrawerTabs.Empty();
}

void SDockingArea::SetPanelDrawerHiddenActiveTab(TSharedRef<UE::Slate::Private::FPanelDrawerData>&& InPanelDrawerData)
{
	if (!InPanelDrawerData->HostedTab)
	{
		return;
	}

	InPanelDrawerData->HostedTab->SetTabManager(GetTabManager());
	InPanelDrawerData->HostedTab->SetParentDockingArea(SharedThis(this));

	if (TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawer = PanelDrawerPtr.Pin())
	{
		// Panel drawer was already created (e.g. by SDockingTabStack::SetParentNode during layout restore),
		// so the queued-restore path won't fire. Open the tab in the drawer immediately so the saved active tab from the layout is honored.
		InactivePanelDrawerTabs.Remove(InPanelDrawerData->HostedTab->GetLayoutIdentifier());
		HiddenPanelDrawerTabToReopenOnRestore.Reset();

		constexpr bool bWithAnimation = false;
		PanelDrawer->OpenPanel(bWithAnimation, MoveTemp(InPanelDrawerData));
	}
	else
	{
		HiddenPanelDrawerTabToReopenOnRestore = MoveTemp(InPanelDrawerData);
	}
}

SDockingNode::ECleanupRetVal SDockingArea::CleanUpNodes()
{
	SDockingNode::ECleanupRetVal ReturnValue = SDockingSplitter::CleanUpNodes();
	return ReturnValue;
}

EVisibility SDockingArea::TargetCrossVisibility() const
{
	return (bIsOverlayVisible && !bIsCenterTargetVisible)
		? EVisibility::Visible
		: EVisibility::Collapsed;
}

EVisibility SDockingArea::TargetCrossCenterVisibility() const
{
	return (bIsOverlayVisible && bIsCenterTargetVisible)
		? EVisibility::Visible
		: EVisibility::Collapsed;
}


void SDockingArea::DockFromOutside(SDockingNode::RelativeDirection Direction, const FDragDropEvent& DragDropEvent)
{
	TSharedPtr<FDockingDragOperation> DragDropOperation = StaticCastSharedPtr<FDockingDragOperation>(DragDropEvent.GetOperation());
		
	//
	// Dock from outside.
	//
	const bool bDirectionMatches = DoesDirectionMatchOrientation( Direction, this->Splitter->GetOrientation() );

	if (!bDirectionMatches && Children.Num() > 1)
	{
		// We have multiple children, but the user wants to add a new node that's perpendicular to their orientation.
		// We need to nest our children into a child splitter so that we can re-orient ourselves.
		{
			// Create a new, re-oriented splitter and copy all the children into it.
			TSharedRef<SDockingSplitter> NewSplitter = SNew(SDockingSplitter, FTabManager::NewSplitter()->SetOrientation(Splitter->GetOrientation()) );
			for( int32 ChildIndex=0; ChildIndex < Children.Num(); ++ChildIndex )
			{
				NewSplitter->AddChildNode( Children[ChildIndex], INDEX_NONE );
			}

			// Remove all our children.
			while( Children.Num() > 0 )
			{
				RemoveChildAt(Children.Num()-1);
			}
				
			AddChildNode( NewSplitter );
		}

		// Re-orient ourselves
		const EOrientation NewOrientation = (this->Splitter->GetOrientation() == Orient_Horizontal)
			? Orient_Vertical
			: Orient_Horizontal;

		this->SetOrientation( NewOrientation );
	}

	// Add the new node.
	{
		TSharedRef<SDockingTabStack> NewStack = SNew(SDockingTabStack, FTabManager::NewStack());

		if ( Direction == LeftOf || Direction == Above )
		{
			this->PlaceNode( NewStack, Direction, Children[0] );
		}
		else
		{
			this->PlaceNode( NewStack, Direction, Children.Last() );
		}

		NewStack->OpenTab( DragDropOperation->GetTabBeingDragged().ToSharedRef() );
	}

	HideCross();
}

void SDockingArea::OnOwningWindowBeingDestroyed(const TSharedRef<SWindow>& WindowBeingDestroyed)
{
	TArray< TSharedRef<SDockTab> > AllTabs = GetAllChildTabs();
	
	// Save the visual states of all the tabs.
	for (int32 TabIndex=0; TabIndex < AllTabs.Num(); ++TabIndex)
	{
		AllTabs[TabIndex]->PersistVisualState();
	}

	// First check if it's ok to close all the tabs that we have.
	bool CanDestroy = true;
	for (int32 TabIndex=0; CanDestroy && TabIndex < AllTabs.Num(); ++TabIndex)
	{
		CanDestroy = AllTabs[TabIndex]->CanCloseTab();
	}

	if ( CanDestroy )
	{
		// The window can be closed mid-drag while a cursor-based tab drag defers announcing this area (see
		// CleanUp). It has no tab-well tabs left to close, so nothing below would announce it. Clearing the
		// flag keeps the drop's OnTabFoundNewHome from announcing it again.
		if (bCleanUpUponTabRelocation && FPlatformApplicationMisc::RequiresCursorBasedTabDrag())
		{
			bCleanUpUponTabRelocation = false;
			if (TSharedPtr<FTabManager> TabManagerPinned = MyTabManager.Pin())
			{
				TabManagerPinned->GetPrivateApi().OnDockAreaClosing( SharedThis(this) );
			}
		}

		// It's cool to close all tabs, so destroy them all and destroy the window.
		for (int32 TabIndex=0; TabIndex < AllTabs.Num(); ++TabIndex)
		{
			AllTabs[TabIndex]->RemoveTabFromParent();
		}

		// Destroy the window
		FSlateApplication::Get().RequestDestroyWindow(WindowBeingDestroyed);
	}
	else
	{
		// Some of the tabs cannot be closed, so we cannot close the window.
	}

}

void SDockingArea::OnOwningWindowActivated()
{
	// Update the global menu bar when the window activation changes.
	TArray< TSharedRef<SDockTab> > AllTabs = GetAllChildTabs();
	for (int32 TabIndex=0; TabIndex < AllTabs.Num(); ++TabIndex)
	{
		if (AllTabs[TabIndex]->IsForeground())
		{
			FGlobalTabmanager::Get()->UpdateMainMenu(AllTabs[TabIndex], true);
			break;
		}
	}
}

void SDockingArea::OnSubtreeStructureChanged()
{
	if (!StatusBarContainer.IsValid())
	{
		return;
	}

	RefreshChildStackSubscriptions();
	RefreshStatusBarFromForegroundTab();
}

void SDockingArea::RefreshChildStackSubscriptions()
{
	// Rebuild against the whole subtree rather than tracking adds and removes one child at a time: a stack can be
	// re-parented to any depth (PlaceNode wraps one in a new splitter, CleanUpNodes hoists grandchildren up a level)
	// without this area ever being its immediate parent, so an incremental set drifts out of step with the tree.
	TArray<TSharedRef<SDockingNode>> AllNodes = GetChildNodesRecursively();

	TArray<TSharedRef<SDockingTabStack>> CurrentStacks;
	CurrentStacks.Reserve(AllNodes.Num());
	for (const TSharedRef<SDockingNode>& Node : AllNodes)
	{
		if (Node->GetNodeType() == SDockingNode::DockTabStack)
		{
			CurrentStacks.Add(StaticCastSharedRef<SDockingTabStack>(Node));
		}
	}

	// Drop subscriptions to stacks that have expired or left this area; a stack dragged into a floating window stays
	// alive, so leaving it subscribed would let it keep driving the status bar of the area it no longer belongs to.
	ChildStackSubscriptions.RemoveAll([&CurrentStacks](const TPair<TWeakPtr<SDockingTabStack>, FDelegateHandle>& Subscription)
	{
		TSharedPtr<SDockingTabStack> ExistingStack = Subscription.Key.Pin();
		if (!ExistingStack.IsValid())
		{
			return true;
		}
		if (!CurrentStacks.Contains(ExistingStack.ToSharedRef()))
		{
			ExistingStack->OnForegroundTabChanged_Unsubscribe(Subscription.Value);
			return true;
		}
		return false;
	});

	// Skip stacks already subscribed: a re-parent within this area would otherwise accumulate a second handle on the
	// same delegate and fire OnChildStackForegroundTabChanged twice.
	for (const TSharedRef<SDockingTabStack>& TabStack : CurrentStacks)
	{
		const bool bAlreadySubscribed = ChildStackSubscriptions.ContainsByPredicate(
			[&TabStack](const TPair<TWeakPtr<SDockingTabStack>, FDelegateHandle>& Subscription)
			{
				return Subscription.Key.Pin() == TabStack;
			});

		if (!bAlreadySubscribed)
		{
			FDelegateHandle Handle = TabStack->OnForegroundTabChanged_Subscribe(
				FOnActiveTabChanged::FDelegate::CreateSP(this, &SDockingArea::OnChildStackForegroundTabChanged));
			ChildStackSubscriptions.Emplace(TabStack, Handle);
		}
	}
}

void SDockingArea::RefreshStatusBarFromForegroundTab()
{
	if (!StatusBarContainer.IsValid())
	{
		return;
	}

	// The globally active tab wins when it lives here, since that is the tab the user is working in. Several stacks
	// can each report a foreground tab of their own well, so without that tie-break the choice would come down to
	// iteration order.
	TSharedPtr<SDockTab> GloballyActiveTab = FGlobalTabmanager::Get()->GetActiveTab();
	TSharedPtr<SDockTab> ControllingTab;

	for (const TPair<TWeakPtr<SDockingTabStack>, FDelegateHandle>& Subscription : ChildStackSubscriptions)
	{
		TSharedPtr<SDockingTabStack> TabStack = Subscription.Key.Pin();
		if (!TabStack.IsValid())
		{
			continue;
		}

		TSharedPtr<SDockTab> ForegroundTab = TabStack->GetSelectedTabFromWell();
		if (!ForegroundTab.IsValid())
		{
			continue;
		}

		const ETabRole Role = ForegroundTab->GetTabRole();
		if (Role != ETabRole::MajorTab && Role != ETabRole::NomadTab)
		{
			continue;
		}

		if (ForegroundTab == GloballyActiveTab)
		{
			ControllingTab = ForegroundTab;
			break;
		}

		if (!ControllingTab.IsValid())
		{
			ControllingTab = ForegroundTab;
		}
	}

	if (ControllingTab.IsValid())
	{
		FGlobalTabmanager::Get()->GetPrivateApi().ShowStatusBarForTab(SharedThis(this), ControllingTab.ToSharedRef());
	}
	else
	{
		// No major/nomad tab left here - e.g. the last one was dragged out. Without this the area would keep
		// displaying the departed tab's bar, which is a different widget with its own messages and drawers.
		ClearStatusBarContent();
	}
}

void SDockingArea::OnChildStackForegroundTabChanged(TSharedPtr<SDockTab> NewTab, TSharedPtr<SDockTab> PreviousTab)
{
	if (!StatusBarContainer.IsValid() || !NewTab.IsValid())
	{
		return;
	}

	const ETabRole Role = NewTab->GetTabRole();
	if (Role != ETabRole::MajorTab && Role != ETabRole::NomadTab)
	{
		return;
	}

	FGlobalTabmanager::Get()->GetPrivateApi().ShowStatusBarForTab(SharedThis(this), NewTab.ToSharedRef());
}

bool SDockingArea::HasStatusBarSlot() const
{
	return StatusBarContainer.IsValid();
}

void SDockingArea::SetStatusBarContent(const TSharedRef<SWidget>& InStatusBar)
{
	if (StatusBarContainer.IsValid())
	{
		StatusBarContainer->SetContent(InStatusBar);
	}
}

void SDockingArea::ClearStatusBarContent()
{
	if (StatusBarContainer.IsValid())
	{
		StatusBarContainer->SetContent(SNullWidget::NullWidget);
	}
}

SDockingArea::~SDockingArea()
{
	for (TPair<TWeakPtr<SDockingTabStack>, FDelegateHandle>& Pair : ChildStackSubscriptions)
	{
		if (TSharedPtr<SDockingTabStack> Stack = Pair.Key.Pin())
		{
			Stack->OnForegroundTabChanged_Unsubscribe(Pair.Value);
		}
	}
}

void SDockingArea::OnLiveTabAdded()
{
	bIsCenterTargetVisible = false;
	SDockingNode::OnLiveTabAdded();

	CleanUp(SDockingNode::TabRemoval_None);
}

void SDockingArea::UpdateWindowChromeAndSidebar()
{
	TArray< TSharedRef<SDockingNode> > AllNodes = this->GetChildNodesRecursively();
	if (AllNodes.Num() > 0)
	{
		// Clear out all the reserved space.
		for (auto SomeNode : AllNodes)
		{
			if (SomeNode->GetNodeType() == DockTabStack)
			{
				auto SomeTabStack = StaticCastSharedRef<SDockingTabStack>(SomeNode);
				SomeTabStack->ClearReservedSpace();
			}
		}

		bCanHaveSidebar = true;

		// CleanUp can reach here from a drag operation's destructor, after the tab manager is gone.
		const TSharedPtr<FTabManager> TabManagerPinned = MyTabManager.Pin();

		if (TSharedPtr<SWindow> ParentWindow = GetParentWindow())
		{
			bool bContainsMajorTabs = false;
			if (TabManagerPinned.IsValid() && TabManagerPinned->AllowsWindowMenuBar())
			{
				TArray<TSharedRef<SDockTab>> AllTabs = GetAllChildTabs();
				for (auto& Tab : AllTabs)
				{
					if (Tab->GetParentWindow() == ParentWindow && Tab->GetTabRole() == ETabRole::MajorTab)
					{
						bContainsMajorTabs = true;
						break;
					}
				}
			}

			const bool bAccountForMenuBarPadding = bContainsMajorTabs;

			if (LeftSidebar->GetAllTabIds().IsEmpty())
			{
				LeftSidebar->SetVisibility(EVisibility::Collapsed);
			}
			if (RightSidebar->GetAllTabIds().IsEmpty())
			{
				RightSidebar->SetVisibility(EVisibility::Collapsed);
			}

			bCanHaveSidebar = !bContainsMajorTabs;

			TWeakPtr<STabSidebar> WeakLeft = LeftSidebar;
			TWeakPtr<STabSidebar> WeakRight = RightSidebar;
			TWeakPtr<SDockingArea> WeakSelf = SharedThis(this);
			auto GetUsedMargin = [WeakLeft, WeakRight, WeakSelf]() -> FMargin
			{
				auto VisibleWidth = [](const TWeakPtr<STabSidebar>& WeakSidebar) -> float
				{
					if (TSharedPtr<STabSidebar> Sidebar = WeakSidebar.Pin())
					{
						if (Sidebar->GetVisibility().IsVisible())
						{
							return Sidebar->GetCachedGeometry().GetLocalSize().X;
						}
					}
					return 0.f;
				};

				// When this area is hosted in a panel drawer, the drawer's panel opens to the right of
				// the main content area; whatever width it occupies is clearance our tab stacks already
				// have from the window's right-edge controls.
				float PanelDrawerWidth = 0.f;
				if (TSharedPtr<SDockingArea> Self = WeakSelf.Pin())
				{
					TSharedPtr<UE::Slate::Private::SPanelDrawerArea> PanelDrawerArea = Self->PanelDrawerPtr.Pin();
					TSharedPtr<SWidget> MainAreaContent = Self->MainAreaContentWidget.Pin();
					if (PanelDrawerArea && MainAreaContent)
					{
						PanelDrawerWidth = FMath::Max(0.f,
							PanelDrawerArea->GetCachedGeometry().GetLocalSize().X - MainAreaContent->GetCachedGeometry().GetLocalSize().X);
					}
				}

				return FMargin(VisibleWidth(WeakLeft), 0.f, VisibleWidth(WeakRight) + PanelDrawerWidth, 0.f);
			};


			TArray<TSharedRef<SDockingTabStack>> TopDockingTabStacks = GetTabStacksAtTopOfArea();
			for (const TSharedRef<SDockingTabStack>& DockingTabStack : TopDockingTabStacks)
			{
				DockingTabStack->SetTabWellHidden(false);
			}

			// Reserve some space for the minimize, restore, and close controls
			SDockingTabStack::ReserveSpaceForWindowChromes(TopDockingTabStacks, bAccountForMenuBarPadding, !bContainsMajorTabs, MoveTemp(GetUsedMargin));

			if (ParentWindow->GetTitleBar())
			{
				ParentWindow->GetTitleBar()->SetAllowMenuBar(bAccountForMenuBarPadding);
			}
		}

		AdjustDockedTabsIfNeeded();

		// Call the delegate for when the window is activated, to update the global menu bar without the user having to click on it.
		// The menu bar update goes through the foreground tab's manager, which is this area's.
		if (TabManagerPinned.IsValid())
		{
			OnOwningWindowActivated();
		}
	}

}

#undef LOCTEXT_NAMESPACE
