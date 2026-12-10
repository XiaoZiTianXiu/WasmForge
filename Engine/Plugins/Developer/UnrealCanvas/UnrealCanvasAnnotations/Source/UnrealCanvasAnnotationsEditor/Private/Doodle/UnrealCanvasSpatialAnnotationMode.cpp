// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationMode.h"
#include "Algo/AllOf.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "DoodleEditorToolboxNames.h"
#include "Editor.h"
#include "Editor/ActorPositioning.h"
#include "Editor/EditorEngine.h"
#include "EditorViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "LevelEditorViewport.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Modes/DoodleEditorContext.h"
#include "SceneCaptureService.h"
#include "SceneView.h"
#include "ScopedTransaction.h"
#include "SEditorViewport.h"
#include "SUnrealCanvasSpatialAnnotationList.h"
#include "Selection.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "ToolMenus.h"
#include "UnrealCanvasSpatialAnnotationActor.h"
#include "UnrealCanvasSpatialAnnotationCommands.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationLabels.h"
#include "UnrealCanvasSpatialAnnotationMaterial.h"
#include "UnrealCanvasSpatialAnnotationOps.h"
#include "UnrealCanvasSpatialAnnotationStyle.h"
#include "UnrealClient.h"
#include "UObject/Class.h"
#include "Viewport/DoodleEditorViewportFunctions.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasSpatialAnnotationMode"

namespace
{
	/** Toolbox section that holds the visibility menu */
	const FLazyName VisibilitySectionName("UnrealCanvasAnnotationVisibility");

	/** Prompt of the annotations the toolbox creates */
	constexpr const TCHAR* NewAnnotationPrompt = TEXT("New annotation");

	/** Input processor that passes Esc to a delegate. Consumes the key when the delegate returns true. */
	class FEscapeKeyProcessor : public IInputProcessor
	{
	public:
		explicit FEscapeKeyProcessor(TDelegate<bool(uint32)> InOnEscape)
			: OnEscape(MoveTemp(InOnEscape))
		{
		}

		//~ Begin IInputProcessor
		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			return InKeyEvent.GetKey() == EKeys::Escape && OnEscape.IsBound() && OnEscape.Execute(InKeyEvent.GetUserIndex());
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("UnrealCanvasSpatialAnnotationCancel");
		}
		//~ End IInputProcessor

	private:
		/** Delegate that gets Esc with the index of the user who pressed it. Returns true if it handled the key. */
		TDelegate<bool(uint32)> OnEscape;
	};

	/** Returns every command of the mode. Each can have a hotkey. */
	TArray<TSharedPtr<FUICommandInfo>> GetModeCommands()
	{
		TArray<TSharedPtr<FUICommandInfo>> Result;
		FInputBindingManager::Get().GetCommandInfosFromContext(FUnrealCanvasSpatialAnnotationCommands::Get().GetContextName(), Result);
		return Result;
	}

	/** Returns the name of the realtime override, shown in the viewport's options menu */
	FText GetPlacementRealtimeOverrideName()
	{
		return LOCTEXT("PlacementRealtimeOverride", "3D Annotation Placement");
	}

	/** Returns true while a Play or Simulate session runs, or is about to start */
	bool IsPlaySessionRunning()
	{
		return GEditor && (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress());
	}

	/** Returns true when a region can be placed: there is an editor world, and no Play or Simulate session */
	bool CanPlaceRegion()
	{
		return UnrealCanvasSpatialAnnotation::GetEditorWorld() && !IsPlaySessionRunning();
	}

	/** Returns the color of the active group */
	FLinearColor GetActiveGroupColor()
	{
		return UnrealCanvasAnnotationGroups::GroupColorLinear(UnrealCanvasSpatialAnnotation::GroupState().ActiveGroup);
	}

	/** Returns the display name of the group */
	FText GetGroupName(EUnrealCanvasAnnotationGroup Group)
	{
		return StaticEnum<EUnrealCanvasAnnotationGroup>()->GetDisplayNameTextByValue(static_cast<int64>(Group));
	}

	/** Returns the group color, dimmed while the group is hidden */
	FSlateColor GetGroupSwatchColor(EUnrealCanvasAnnotationGroup Group)
	{
		const FLinearColor Color = UnrealCanvasAnnotationGroups::GroupColorLinear(Group);
		return UnrealCanvasSpatialAnnotation::GroupState().Visible[static_cast<int32>(Group)] ? Color : Color.CopyWithNewOpacity(0.25f);
	}

	/** Makes a rounded square of the color, Size wide */
	TSharedRef<SWidget> MakeGroupSwatch(const TAttribute<FSlateColor>& Color, float Size)
	{
		static const FSlateRoundedBoxBrush SwatchBrush(FLinearColor::White, 3.f);

		return SNew(SBox)
			.WidthOverride(Size)
			.HeightOverride(Size)
			[
				SNew(SImage)
				.Image(&SwatchBrush)
				.ColorAndOpacity(Color)
			];
	}

	/** Content a group menu entry shows beside its swatch */
	enum class EGroupEntryLabel : uint8
	{
		SwatchOnly,
		SwatchAndName,
	};

	/** Makes the content of a group menu entry: the group's swatch, and its name if asked for */
	TSharedRef<SWidget> MakeGroupMenuEntryContent(EUnrealCanvasAnnotationGroup Group, EGroupEntryLabel Label)
	{
		const TSharedRef<SHorizontalBox> Content = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f, 6.f, 0.f)
			[
				// Not an icon: menu icons are tinted, which would dull the group color.
				MakeGroupSwatch(TAttribute<FSlateColor>::CreateStatic(&GetGroupSwatchColor, Group), 14.f)
			];
		if (Label == EGroupEntryLabel::SwatchAndName)
		{
			Content->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock)
					.TextStyle(FAppStyle::Get(), "Menu.Label")
					.Text(GetGroupName(Group))
				];
		}
		return Content;
	}

	/** Returns the command that places a region of the shape */
	const TSharedPtr<FUICommandInfo>& GetPlaceCommand(EUnrealCanvasAnnotationShape Shape)
	{
		return FUnrealCanvasSpatialAnnotationCommands::Get().PlaceShapes[static_cast<int32>(Shape)];
	}

	/** Returns true if any selected actor can be tagged */
	bool IsTaggableActorSelected()
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		if (!Selection)
		{
			return false;
		}
		for (FSelectionIterator It(*Selection); It; ++It)
		{
			if (UnrealCanvasSpatialAnnotation::CanAnnotateActor(Cast<AActor>(*It)))
			{
				return true;
			}
		}
		return false;
	}

	/** Returns the prompt the selected annotations share, or empty if they differ. bOutMixed is true when they differ. */
	FText CollectSelectedPrompt(bool& bOutMixed)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> AnnotationComponents;
		UnrealCanvasSpatialAnnotation::CollectSelectedAnnotations(UnrealCanvasSpatialAnnotation::GetEditorWorld(), AnnotationComponents);
		const FString* const FirstPrompt = AnnotationComponents.IsEmpty() ? nullptr : &AnnotationComponents[0]->Prompt;
		bOutMixed = FirstPrompt != nullptr && !Algo::AllOf(AnnotationComponents,
			[FirstPrompt](const UUnrealCanvasSpatialAnnotationComponent* AnnotationComponent)
			{
				return AnnotationComponent->Prompt.Equals(*FirstPrompt, ESearchCase::CaseSensitive);
			});
		return FirstPrompt != nullptr && !bOutMixed ? FText::FromString(*FirstPrompt) : FText::GetEmpty();
	}

	/** Returns true while any actor is selected */
	bool IsSelectedPromptEditable()
	{
		if (!GEditor)
		{
			return false;
		}
		USelection* Selection = GEditor->GetSelectedActors();
		return Selection && Selection->CountSelections<AActor>() > 0;
	}

	/** Returns the prompt wrap width for the prompt box's width, or unset before the box is laid out */
	TOptional<float> GetPromptBoxWrapWidth(const SWidget& InPromptBox)
	{
		// The text sits inside the box's padding, beside room for its scrollbar
		const FEditableTextBoxStyle& Style = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		const float ReservedWidth = Style.Padding.GetTotalSpaceAlong<Orient_Horizontal>()
			+ Style.VScrollBarPadding.GetTotalSpaceAlong<Orient_Horizontal>()
			+ Style.ScrollBarStyle.Thickness;
		const float BoxWidth = InPromptBox.GetTickSpaceGeometry().GetLocalSize().X;
		if (BoxWidth <= ReservedWidth)
		{
			return {};
		}
		return BoxWidth - ReservedWidth;
	}

	/** Sets the prompt of every annotation of the selection. A selected actor with no annotation gets one, unless the prompt is empty. */
	void OnSelectedPromptCommitted(const FText& NewText, ETextCommit::Type CommitType)
	{
		// Enter clears focus itself, so OnCleared arrives right after OnEnter and would double-apply.
		if ((CommitType != ETextCommit::OnEnter && CommitType != ETextCommit::OnUserMovedFocus) || !GEditor)
		{
			return;
		}

		const FString NewPrompt = NewText.ToString();
		bool bMixed = false;
		const bool bUnchanged = NewPrompt.Equals(CollectSelectedPrompt(bMixed).ToString(), ESearchCase::CaseSensitive);
		// Slate commits on focus loss even when the text is unchanged.
		if (bUnchanged && CommitType == ETextCommit::OnUserMovedFocus)
		{
			return;
		}
		USelection* Selection = GEditor->GetSelectedActors();
		if (!Selection)
		{
			return;
		}
		TArray<AActor*> Actors;
		Selection->GetSelectedObjects<AActor>(Actors);

		TArray<UUnrealCanvasSpatialAnnotationComponent*> ChangedAnnotations;
		TArray<AActor*> ActorsToAnnotate;
		TArray<UUnrealCanvasSpatialAnnotationComponent*> AnnotationComponents;
		for (AActor* Actor : Actors)
		{
			if (!Actor)
			{
				continue;
			}
			AnnotationComponents.Reset();
			if (!UnrealCanvasSpatialAnnotation::IsAnnotationActor(Actor))
			{
				UnrealCanvasSpatialAnnotation::FindAnnotationsTargeting(Actor->GetWorld(), Actor, AnnotationComponents);
			}
			TInlineComponentArray<UUnrealCanvasSpatialAnnotationComponent*> Owned(Actor);
			AnnotationComponents.Append(Owned);
			if (AnnotationComponents.IsEmpty())
			{
				if (!NewPrompt.IsEmpty() && UnrealCanvasSpatialAnnotation::CanAnnotateActor(Actor))
				{
					ActorsToAnnotate.Add(Actor);
				}
				continue;
			}
			// Unchanged text keeps every prompt. A mixed selection shows empty, which would wipe them all.
			if (bUnchanged)
			{
				continue;
			}
			for (UUnrealCanvasSpatialAnnotationComponent* AnnotationComponent : AnnotationComponents)
			{
				if (AnnotationComponent && !AnnotationComponent->Prompt.Equals(NewPrompt, ESearchCase::CaseSensitive))
				{
					ChangedAnnotations.AddUnique(AnnotationComponent);
				}
			}
		}
		// Nothing to change, so no undo step and no dirty level
		if (ChangedAnnotations.IsEmpty() && ActorsToAnnotate.IsEmpty())
		{
			return;
		}

		// UpdateAnnotation opens its own transaction. It nests in this one, so the whole change is one undo step.
		const FScopedTransaction Transaction(LOCTEXT("SetAnnotationPrompt", "Set Annotation Prompt"));
		bool bChanged = !ChangedAnnotations.IsEmpty();
		for (UUnrealCanvasSpatialAnnotationComponent* AnnotationComponent : ChangedAnnotations)
		{
			UnrealCanvasSpatialAnnotation::UpdateAnnotation(AnnotationComponent, NewPrompt, {});
		}
		for (AActor* Actor : ActorsToAnnotate)
		{
			if (UnrealCanvasSpatialAnnotation::AnnotateExistingActor(Actor, NewPrompt, /*bShowLabel*/ true))
			{
				bChanged = true;
			}
		}
		if (bChanged)
		{
			GEditor->NoteSelectionChange();
		}
	}

	/** Fills the menu of the Place button: Tag Actor and the region shapes */
	void PopulatePlaceMenu(UToolMenu* InToolMenu)
	{
		if (!InToolMenu)
		{
			return;
		}

		const FUnrealCanvasSpatialAnnotationCommands& Commands = FUnrealCanvasSpatialAnnotationCommands::Get();

		FToolMenuSection& ActorSection = InToolMenu->FindOrAddSection("Actor", LOCTEXT("ActorSection", "Actor"));
		ActorSection.AddMenuEntry(Commands.TagActor);

		FToolMenuSection& ShapesSection = InToolMenu->FindOrAddSection("Shapes", LOCTEXT("ShapesSection", "Region"));
		for (const TSharedPtr<FUICommandInfo>& PlaceCommand : Commands.PlaceShapes)
		{
			ShapesSection.AddMenuEntry(PlaceCommand);
		}
	}

	/** Makes the face of the group button: the swatch of the active group */
	TSharedRef<SWidget> MakeGroupComboFace(const FToolMenuContext&, const FToolMenuCustomWidgetContext&)
	{
		return SNew(SBox)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				MakeGroupSwatch(TAttribute<FSlateColor>::CreateLambda([]()
					{
						return GetGroupSwatchColor(UnrealCanvasSpatialAnnotation::GroupState().ActiveGroup);
					}), 20.f)
			];
	}

	/** Fills the group menu. While InIsPlacing returns true, choosing a group keeps the selected annotations in their groups. */
	void PopulateGroupMenu(UToolMenu* InToolMenu, TDelegate<bool()> InIsPlacing)
	{
		if (!InToolMenu)
		{
			return;
		}

		FToolMenuSection& Section = InToolMenu->FindOrAddSection("Groups");
		for (int32 GroupIndex = 0; GroupIndex < UnrealCanvasAnnotationGroups::Count; ++GroupIndex)
		{
			const EUnrealCanvasAnnotationGroup Group = static_cast<EUnrealCanvasAnnotationGroup>(GroupIndex);
			FToolMenuEntry Entry = FToolMenuEntry::InitMenuEntry(*FString::Printf(TEXT("Group%d"), GroupIndex + 1)
				, FUIAction(
					FExecuteAction::CreateLambda([Group, InIsPlacing]()
						{
							UnrealCanvasSpatialAnnotation::GroupState().ActiveGroup = Group;
							// While placing, the group is for the new region only
							if (!InIsPlacing.IsBound() || !InIsPlacing.Execute())
							{
								UnrealCanvasSpatialAnnotation::MoveSelectedAnnotationsToGroup(Group);
							}
						})
					, FCanExecuteAction()
					, FIsActionChecked::CreateLambda([Group]()
						{
							return UnrealCanvasSpatialAnnotation::GroupState().ActiveGroup == Group;
						}))
				, MakeGroupMenuEntryContent(Group, EGroupEntryLabel::SwatchOnly));
			Entry.UserInterfaceActionType = EUserInterfaceActionType::RadioButton;
			Entry.ToolTip = FText::Format(LOCTEXT("GroupEntryToolTip", "Makes group {0} active. New annotations join it. Also moves the selected annotations into it, except while placing a region."), GetGroupName(Group));
			Section.AddEntry(Entry);
		}
	}

	/** Fills the visibility menu: overlay, labels, and a toggle per group */
	void PopulateGroupVisibilityMenu(UToolMenu* InToolMenu)
	{
		if (!InToolMenu)
		{
			return;
		}

		// Stays open, so several groups can be toggled before it closes
		InToolMenu->bShouldCloseWindowAfterMenuSelection = false;

		const FUnrealCanvasSpatialAnnotationCommands& Commands = FUnrealCanvasSpatialAnnotationCommands::Get();
		FToolMenuSection& DisplaySection = InToolMenu->FindOrAddSection("Display");
		DisplaySection.AddMenuEntry(Commands.ToggleOverlay);
		DisplaySection.AddMenuEntry(Commands.ToggleLabels);

		FToolMenuSection& GroupsSection = InToolMenu->FindOrAddSection("Groups");
		GroupsSection.AddSeparator("GroupsSeparator");
		for (int32 GroupIndex = 0; GroupIndex < UnrealCanvasAnnotationGroups::Count; ++GroupIndex)
		{
			const EUnrealCanvasAnnotationGroup Group = static_cast<EUnrealCanvasAnnotationGroup>(GroupIndex);
			FToolMenuEntry Entry = FToolMenuEntry::InitMenuEntry(*FString::Printf(TEXT("VisibleGroup%d"), GroupIndex + 1)
				, FUIAction(
					FExecuteAction::CreateLambda([GroupIndex]()
						{
							UnrealCanvasSpatialAnnotation::FGroupState& State = UnrealCanvasSpatialAnnotation::GroupState();
							State.Visible[GroupIndex] = !State.Visible[GroupIndex];
						})
					, FCanExecuteAction()
					, FIsActionChecked::CreateLambda([GroupIndex]()
						{
							return UnrealCanvasSpatialAnnotation::GroupState().Visible[GroupIndex];
						}))
				, MakeGroupMenuEntryContent(Group, EGroupEntryLabel::SwatchAndName));
			Entry.UserInterfaceActionType = EUserInterfaceActionType::ToggleButton;
			Entry.ToolTip = FText::Format(LOCTEXT("GroupVisibleToolTip", "Shows or hides group {0} in the annotation overlay and matte"), GetGroupName(Group));
			GroupsSection.AddEntry(Entry);
		}

		FToolMenuSection& AllSection = InToolMenu->FindOrAddSection("All");
		AllSection.AddSeparator("AllSeparator");
		AllSection.AddMenuEntry("ShowAllGroups"
			, LOCTEXT("ShowAllGroups", "Show All")
			, LOCTEXT("ShowAllGroupsToolTip", "Shows every group in the annotation overlay and matte")
			, FSlateIcon()
			, FUIAction(FExecuteAction::CreateStatic(&UnrealCanvasSpatialAnnotation::SetAllAnnotationGroupsVisible, true)));
		AllSection.AddMenuEntry("ShowNoGroups"
			, LOCTEXT("ShowNoGroups", "Show None")
			, LOCTEXT("ShowNoGroupsToolTip", "Hides every group in the annotation overlay and matte")
			, FSlateIcon()
			, FUIAction(FExecuteAction::CreateStatic(&UnrealCanvasSpatialAnnotation::SetAllAnnotationGroupsVisible, false)));
	}

	/** Returns the viewport pixel at a screen position, from the geometry of a widget that covers the whole viewport */
	TOptional<FIntPoint> GetViewportPixel(const FViewport& Viewport, const FGeometry& InGeometry, const FVector2f& InScreenPosition)
	{
		const FVector2f LocalSize = InGeometry.GetLocalSize();
		if (LocalSize.X <= 0.f || LocalSize.Y <= 0.f)
		{
			return {};
		}
		const FVector2f LocalPosition = InGeometry.AbsoluteToLocal(InScreenPosition);
		const FIntPoint ViewportSize = Viewport.GetSizeXY();
		return FIntPoint(
			FMath::TruncToInt32(LocalPosition.X * ViewportSize.X / LocalSize.X),
			FMath::TruncToInt32(LocalPosition.Y * ViewportSize.Y / LocalSize.Y));
	}
}

FUnrealCanvasSpatialAnnotationMode::~FUnrealCanvasSpatialAnnotationMode()
{
	CancelPlacing();
	UnmapViewportHotkeys();
	FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
	FEditorDelegates::PreBeginPIE.Remove(PreBeginPlayHandle);
}

void FUnrealCanvasSpatialAnnotationMode::OnInitialize(TSharedRef<UE::Doodle::IEditorContext> InContext)
{
	FMode::OnInitialize(InContext);

	Context = InContext;
	CancelInput = MakeShared<FEscapeKeyProcessor>(TDelegate<bool(uint32)>::CreateSP(this, &FUnrealCanvasSpatialAnnotationMode::HandleEscape));
	WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddSP(this, &FUnrealCanvasSpatialAnnotationMode::HandleWorldCleanup);
	// Fires for Simulate too
	PreBeginPlayHandle = FEditorDelegates::PreBeginPIE.AddSPLambda(this, [this](bool)
		{
			CancelPlacing();
		});

	// The click catcher of the Place tool, over the whole viewport
	Content = SNew(SBorder)
		.BorderImage(FAppStyle::GetNoBrush())
		.Cursor(EMouseCursor::Crosshairs)
		.Visibility(TAttribute<EVisibility>::CreateSPLambda(this, [this]()
			{
				// Stays while it holds the mouse, so the release of the click that placed a region comes back to it
				const bool bHoldsMouse = Content.IsValid() && Content->HasMouseCapture();
				return (IsPlacing() || bHoldsMouse) && !bCapturing ? EVisibility::Visible : EVisibility::Collapsed;
			}))
		.OnMouseButtonDown(this, &FUnrealCanvasSpatialAnnotationMode::HandleViewportClick)
		.OnMouseDoubleClick(this, &FUnrealCanvasSpatialAnnotationMode::HandleViewportClick)
		.OnMouseButtonUp(this, &FUnrealCanvasSpatialAnnotationMode::HandleViewportRelease);

	PromptText = TAttribute<FText>::CreateSPLambda(this, [this]()
		{
			return IsPlacing() ? FText::FromString(PendingPrompt) : GetSelectedPrompt().Text;
		});

	// While placing, the prompt is the new region's. Otherwise it is the selected annotations'.
	PromptBox = SNew(SBox)
		// Takes the toolbox's width without widening it as the prompt grows
		.WidthOverride(1.f)
		// About six lines, then the box scrolls
		.MaxDesiredHeight(100.f)
		[
			SAssignNew(PromptTextBox, SMultiLineEditableTextBox)
			// Wraps at the box's width, and the viewport labels wrap at the same width
			.Font(UnrealCanvasSpatialAnnotation::GetPromptFont())
			.WrapTextAt(TAttribute<float>::CreateSPLambda(this, [this]()
				{
					return UpdatePromptWrapWidth();
				}))
			.AutoWrapText(true)
			// Enter applies the prompt, and Shift+Enter starts a new line
			.ModiferKeyForNewLine(EModifierKey::Shift)
			.Text(PromptText)
			.HintText(TAttribute<FText>::CreateSPLambda(this, [this]()
				{
					if (IsPlacing())
					{
						return LOCTEXT("PromptHintPlacing", "Prompt for the new region...");
					}
					return GetSelectedPrompt().bMixed
						? LOCTEXT("PromptHintMultiple", "(Multiple values)")
						: LOCTEXT("PromptHint", "Prompt/Annotation/Text Label...");
				}))
			.IsEnabled(TAttribute<bool>::CreateSPLambda(this, [this]()
				{
					return IsPlacing() || IsSelectedPromptEditable();
				}))
			// Without this, Esc keeps the typed text, and the next click away commits it.
			.RevertTextOnEscape(true)
			// Kept as typed, since the click that places the region may come before the text box commits
			.OnTextChanged(FOnTextChanged::CreateSPLambda(this, [this](const FText& InText)
				{
					if (IsPlacing())
					{
						PendingPrompt = InText.ToString();
					}
				}))
			.OnTextCommitted(FOnTextCommitted::CreateSPLambda(this, [this](const FText& InText, ETextCommit::Type InCommitType)
				{
					if (IsPlacing())
					{
						PendingPrompt = InText.ToString();
						return;
					}
					OnSelectedPromptCommitted(InText, InCommitType);
				}))
			.ToolTipText(LOCTEXT("PromptToolTip", "Prompt of the selected annotated object(s), also drawn as the annotation's on-screen label. While placing a region, the prompt the new region gets. Enter applies it to every selected actor, annotating any that has none yet. Shift+Enter starts a new line. Clicking away applies it only if you changed it. Esc cancels."))
		];

	BindCommands();
}

void FUnrealCanvasSpatialAnnotationMode::OnEnter()
{
	FMode::OnEnter();
	MapViewportHotkeys();
}

void FUnrealCanvasSpatialAnnotationMode::OnExit()
{
	CancelPlacing();
	UnmapViewportHotkeys();
	FMode::OnExit();
}

TSharedPtr<SWidget> FUnrealCanvasSpatialAnnotationMode::OnGetWidget() const
{
	return Content;
}

TSharedPtr<SWidget> FUnrealCanvasSpatialAnnotationMode::OnGetToolboxHeader() const
{
	return PromptBox;
}

void FUnrealCanvasSpatialAnnotationMode::OnPopulateToolbox(UToolMenu* InToolMenu) const
{
	FMode::OnPopulateToolbox(InToolMenu);

	const FUnrealCanvasSpatialAnnotationCommands& Commands = FUnrealCanvasSpatialAnnotationCommands::Get();

	FToolMenuSection& ToolsSection = InToolMenu->FindOrAddSection(UE::Doodle::ToolsSectionName, LOCTEXT("ToolsSection", "Tools"));
	ToolsSection.AddEntry(FToolMenuEntry::InitToolBarButton(Commands.SelectTool));

	FToolMenuEntry& PlaceEntry = ToolsSection.AddEntry(FToolMenuEntry::InitComboButton("PlaceAnnotation"
		, FToolUIActionChoice(PlaceButtonAction)
		, FNewToolMenuDelegate::CreateStatic(&PopulatePlaceMenu)
		, TAttribute<FText>::CreateSPLambda(this, [this]()
			{
				return GetChosenPlaceCommand()->GetLabel();
			})
		, TAttribute<FText>::CreateSPLambda(this, [this]()
			{
				return GetChosenPlaceCommand()->GetDescription();
			})
		, TAttribute<FSlateIcon>::CreateSPLambda(this, [this]()
			{
				return GetChosenPlaceCommand()->GetIcon();
			})
		, /*bSimpleComboBox*/ false));
	// Toggle like the Doodle tool categories, so it takes the toolbox's split button style
	PlaceEntry.UserInterfaceActionType = EUserInterfaceActionType::ToggleButton;

	FToolMenuSection& StyleSection = InToolMenu->FindOrAddSection(UE::Doodle::StyleSectionName, LOCTEXT("GroupSection", "Group"));
	FToolMenuEntry& GroupEntry = StyleSection.AddEntry(FToolMenuEntry::InitComboButton("ActiveGroup"
		, FUIAction()
		, FNewToolMenuDelegate::CreateStatic(&PopulateGroupMenu, TDelegate<bool()>::CreateSP(this, &FUnrealCanvasSpatialAnnotationMode::IsPlacing))
		, LOCTEXT("ActiveGroup", "Group")
		, LOCTEXT("ActiveGroupToolTip", "Group that new annotations join. Choosing a group also moves the selected annotations into it, except while placing a region.")));
	GroupEntry.MakeCustomWidget.BindStatic(&MakeGroupComboFace);

	FToolMenuSection& VisibilitySection = InToolMenu->FindOrAddSection(VisibilitySectionName, LOCTEXT("VisibilitySection", "Visibility"));
	VisibilitySection.AddEntry(FToolMenuEntry::InitComboButton("GroupVisibility"
		, FUIAction()
		, FNewToolMenuDelegate::CreateStatic(&PopulateGroupVisibilityMenu)
		, LOCTEXT("GroupVisibility", "Visibility")
		, LOCTEXT("GroupVisibilityToolTip", "Shows or hides each group in the annotation overlay and matte, and the overlay and labels in the viewport")
		, FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Filter")));

	// Doodle adds Share after it, in the same style
	FToolMenuSection& MiscSection = InToolMenu->FindOrAddSection(UE::Doodle::MiscSectionName, LOCTEXT("MiscSection", "Misc"));
	FToolMenuEntry& AnnotationListEntry = MiscSection.AddEntry(FToolMenuEntry::InitToolBarButton(Commands.OpenAnnotationList));
	AnnotationListEntry.StyleNameOverride = "CalloutToolbar";
}

void FUnrealCanvasSpatialAnnotationMode::OnBeginCapture()
{
	bCapturing = true;
	if (UStaticMeshComponent* Mesh = Preview.Get())
	{
		Mesh->SetVisibility(false);
	}
}

void FUnrealCanvasSpatialAnnotationMode::OnEndCapture()
{
	bCapturing = false;
	// TickPlacement shows the preview again, but it traces only when the trace key changes. The capture runs within one
	// frame, so the cursor may not have moved, and the key is reset here.
	LastTraceKey = FPlacementTraceKey();
}

void FUnrealCanvasSpatialAnnotationMode::BindCommands()
{
	const FUnrealCanvasSpatialAnnotationCommands& Commands = FUnrealCanvasSpatialAnnotationCommands::Get();
	const TSharedRef<FUICommandList> ModeCommandList = GetCommandList();

	ModeCommandList->MapAction(Commands.SelectTool
		, FExecuteAction::CreateSP(this, &FUnrealCanvasSpatialAnnotationMode::CancelPlacing)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSPLambda(this, [this]()
			{
				return !IsPlacing();
			}));

	// Made here, since populating the toolbox is const. The Place button runs the last command chosen from its menu.
	// While placing, it cancels.
	PlaceButtonAction = FUIAction(
		FExecuteAction::CreateSPLambda(this, [this]()
			{
				if (IsPlacing())
				{
					CancelPlacing();
				}
				// Does nothing if the command cannot run, as Tag Actor with nothing to tag
				else if (const FUIAction* const Action = GetCommandList()->GetActionForCommand(GetChosenPlaceCommand()))
				{
					Action->Execute();
				}
			})
		// No can-execute: it would disable the whole button, menu arrow included, so no other command could be chosen
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FUnrealCanvasSpatialAnnotationMode::IsPlacing));

	for (int32 ShapeIndex = 0; ShapeIndex < UnrealCanvasAnnotationShapes::Count; ++ShapeIndex)
	{
		ModeCommandList->MapAction(Commands.PlaceShapes[ShapeIndex]
			, FExecuteAction::CreateSP(this, &FUnrealCanvasSpatialAnnotationMode::BeginPlaceShape, static_cast<EUnrealCanvasAnnotationShape>(ShapeIndex))
			, FCanExecuteAction::CreateStatic(&CanPlaceRegion));
	}

	ModeCommandList->MapAction(Commands.TagActor
		, FExecuteAction::CreateSPLambda(this, [this]()
			{
				CancelPlacing();
				bChoseTagActor = true;
				UnrealCanvasSpatialAnnotation::TagSelectedActors();
			})
		, FCanExecuteAction::CreateStatic(&IsTaggableActorSelected));

	ModeCommandList->MapAction(Commands.ToggleLabels
		, FExecuteAction::CreateLambda([]()
			{
				UnrealCanvasSpatialAnnotation::SetLabelsVisible(!UnrealCanvasSpatialAnnotation::AreLabelsVisible());
			})
		, FCanExecuteAction()
		, FIsActionChecked::CreateStatic(&UnrealCanvasSpatialAnnotation::AreLabelsVisible));

	ModeCommandList->MapAction(Commands.ToggleOverlay
		, FExecuteAction::CreateLambda([]()
			{
				FSceneCaptureService& CaptureService = FSceneCaptureService::Get();
				CaptureService.SetShowAnnotationsInViewport(!CaptureService.IsShowAnnotationsInViewport());
			})
		, FCanExecuteAction()
		, FIsActionChecked::CreateLambda([]()
			{
				return FSceneCaptureService::Get().IsShowAnnotationsInViewport();
			}));

	ModeCommandList->MapAction(Commands.OpenAnnotationList
		, FExecuteAction::CreateStatic(&SUnrealCanvasSpatialAnnotationList::ToggleTab)
		, FCanExecuteAction()
		, FIsActionChecked::CreateStatic(&SUnrealCanvasSpatialAnnotationList::IsTabOpen));

	ModeCommandList->MapAction(Commands.PersistAnnotations
		, FExecuteAction::CreateLambda([]()
			{
				// The editor world, as the other commands use. During Simulate the viewport shows the play world.
				UnrealCanvasSpatialAnnotation::PersistAnnotations(UnrealCanvasSpatialAnnotation::GetEditorWorld());
			})
		, FCanExecuteAction()
		, FIsActionChecked()
		// Polls the count the gather tick publishes, so painting the toolbox costs no world sweep.
		, FIsActionButtonVisible::CreateLambda([]()
			{
				return UnrealCanvasSpatialAnnotation::TransientAnnotationCount() > 0;
			}));

	ModeCommandList->MapAction(Commands.RemoveSelected
		, FExecuteAction::CreateLambda([]()
			{
				UnrealCanvasSpatialAnnotation::RemoveAnnotationsFromSelectedActors(UnrealCanvasSpatialAnnotation::GetEditorWorld());
			}));

	ModeCommandList->MapAction(Commands.ClearAll
		, FExecuteAction::CreateLambda([]()
			{
				UnrealCanvasSpatialAnnotation::DestroyAllAnnotations(UnrealCanvasSpatialAnnotation::GetEditorWorld());
			}));
}

void FUnrealCanvasSpatialAnnotationMode::MapViewportHotkeys()
{
	// The overlay only gets keys while it has focus, and this mode leaves focus in the viewport.
	const TSharedPtr<SEditorViewport> Viewport = Context.IsValid() ? UE::Doodle::FindEditorViewport(*Context) : nullptr;
	const TSharedPtr<FUICommandList> ViewportCommandList = Viewport.IsValid() ? Viewport->GetCommandList() : nullptr;
	if (!ViewportCommandList.IsValid())
	{
		return;
	}

	const TSharedRef<FUICommandList> ModeCommandList = GetCommandList();
	for (const TSharedPtr<FUICommandInfo>& Command : GetModeCommands())
	{
		const FUIAction* const Action = ModeCommandList->GetActionForCommand(Command);
		if (Action && !ViewportCommandList->IsActionMapped(Command))
		{
			ViewportCommandList->MapAction(Command, *Action);
		}
	}
	HotkeyCommandList = ViewportCommandList;
}

void FUnrealCanvasSpatialAnnotationMode::UnmapViewportHotkeys()
{
	const TSharedPtr<FUICommandList> ViewportCommandList = HotkeyCommandList.Pin();
	HotkeyCommandList.Reset();
	if (!ViewportCommandList.IsValid() || !FUnrealCanvasSpatialAnnotationCommands::IsRegistered())
	{
		return;
	}
	for (const TSharedPtr<FUICommandInfo>& Command : GetModeCommands())
	{
		ViewportCommandList->UnmapAction(Command);
	}
}

TSharedPtr<FLevelEditorViewportClient> FUnrealCanvasSpatialAnnotationMode::GetLevelViewportClient() const
{
	const TSharedPtr<SEditorViewport> Viewport = Context.IsValid() ? UE::Doodle::FindEditorViewport(*Context) : nullptr;
	const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport.IsValid() ? Viewport->GetViewportClient() : nullptr;
	if (!ViewportClient.IsValid() || !ViewportClient->IsLevelEditorClient())
	{
		return nullptr;
	}
	return StaticCastSharedPtr<FLevelEditorViewportClient>(ViewportClient);
}

void FUnrealCanvasSpatialAnnotationMode::BeginPlaceShape(EUnrealCanvasAnnotationShape InShape)
{
	// Switching shapes while placing keeps what was typed
	if (!IsPlacing())
	{
		PendingPrompt.Reset();
	}
	CancelPlacing();
	bChoseTagActor = false;
	ChosenShape = InShape;

	// Regions go in the editor world only. A play world goes away when its session ends.
	if (!CanPlaceRegion())
	{
		return;
	}
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, UnrealCanvasAnnotationShapes::MeshPath(InShape));
	if (!World || !Mesh || !Content.IsValid())
	{
		return;
	}

	UStaticMeshComponent* NewPreview = NewObject<UStaticMeshComponent>(World, NAME_None, RF_Transient);
	NewPreview->SetStaticMesh(Mesh);
	NewPreview->SetMobility(EComponentMobility::Movable);
	NewPreview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	NewPreview->SetCastShadow(false);
	// No hit proxy, so a click never selects it
	NewPreview->bSelectable = false;
	if (UMaterialInterface* BaseMaterial = UnrealCanvasSpatialAnnotation::GetProxyBaseMaterial())
	{
		NewPreview->SetMaterial(0, UMaterialInstanceDynamic::Create(BaseMaterial, NewPreview));
	}
	// Shown once the first tick puts it at the cursor
	NewPreview->SetVisibility(false);
	NewPreview->RegisterComponentWithWorld(World);
	Preview.Reset(NewPreview);

	LastTraceKey = FPlacementTraceKey();
	// Shows the pending prompt now, even if the box has focus
	ResetPromptText();

	// Redraws every frame, so the preview keeps up with the cursor
	if (const TSharedPtr<FLevelEditorViewportClient> ViewportClient = GetLevelViewportClient())
	{
		ViewportClient->AddRealtimeOverride(/*bShouldBeRealtime*/ true, GetPlacementRealtimeOverrideName());
		RealtimeViewportClient = ViewportClient;
	}

	if (CancelInput.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().RegisterInputPreProcessor(CancelInput);
	}
	// A core ticker, not a widget tick or paint: the trace waits on the render thread.
	PlacementTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FUnrealCanvasSpatialAnnotationMode::TickPlacement));
}

void FUnrealCanvasSpatialAnnotationMode::CancelPlacing()
{
	const bool bWasPlacing = IsPlacing();

	FTSTicker::RemoveTicker(PlacementTicker);
	PlacementTicker.Reset();

	if (UStaticMeshComponent* Mesh = Preview.Get())
	{
		Mesh->UnregisterComponent();
	}
	Preview.Reset();

	if (const TSharedPtr<FLevelEditorViewportClient> ViewportClient = RealtimeViewportClient.Pin())
	{
		ViewportClient->RemoveRealtimeOverride(GetPlacementRealtimeOverrideName(), /*bCheckMissingOverride*/ false);
	}
	RealtimeViewportClient.Reset();

	if (CancelInput.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(CancelInput);
	}

	if (bWasPlacing && PromptTextBox.IsValid())
	{
		// Text typed for the region would go to the selected annotations when the box commits later.
		// A cleared box commits as OnCleared, which changes no annotation.
		if (PromptTextBox->HasKeyboardFocus() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::Cleared);
		}
		ResetPromptText();
	}
}

bool FUnrealCanvasSpatialAnnotationMode::IsPlacing() const
{
	return Preview.IsValid();
}

bool FUnrealCanvasSpatialAnnotationMode::HandleEscape(uint32 InUserIndex)
{
	if (!IsPlacing() || !FSlateApplication::IsInitialized())
	{
		return false;
	}

	// Esc in a menu, a dialog or another panel is for that widget. The overlay, its toolbox and the viewport count as here.
	const TSharedPtr<SWidget> FocusedWidget = FSlateApplication::Get().GetUserFocusedWidget(InUserIndex);
	if (FocusedWidget.IsValid())
	{
		const TSharedPtr<SEditorViewport> Viewport = Context.IsValid() ? UE::Doodle::FindEditorViewport(*Context) : nullptr;
		const bool bFocusInViewport = Viewport.IsValid()
			&& (FocusedWidget == Viewport || Viewport->HasUserFocusedDescendants(static_cast<int32>(InUserIndex)));
		if (!bFocusInViewport)
		{
			return false;
		}
	}

	CancelPlacing();
	return true;
}

void FUnrealCanvasSpatialAnnotationMode::ResetPromptText()
{
	if (PromptTextBox.IsValid())
	{
		// Setting the same binding again makes the box take its value, even while it has focus
		PromptTextBox->SetText(PromptText);
	}
}

const FUnrealCanvasSpatialAnnotationMode::FSelectedPrompt& FUnrealCanvasSpatialAnnotationMode::GetSelectedPrompt()
{
	// The prompt box asks for it more than once a frame
	if (SelectedPromptFrame != GFrameCounter)
	{
		SelectedPromptFrame = GFrameCounter;
		SelectedPrompt.Text = CollectSelectedPrompt(SelectedPrompt.bMixed);
	}
	return SelectedPrompt;
}

float FUnrealCanvasSpatialAnnotationMode::UpdatePromptWrapWidth()
{
	const TOptional<float> WrapWidth = PromptBox.IsValid() ? GetPromptBoxWrapWidth(*PromptBox) : TOptional<float>();
	if (!WrapWidth.IsSet())
	{
		return UnrealCanvasSpatialAnnotation::GetPromptWrapWidth();
	}

	// The labels of every viewport share one wrap width, so only the active level viewport sets it
	const TSharedPtr<FLevelEditorViewportClient> ViewportClient = GetLevelViewportClient();
	if (ViewportClient.IsValid() && (!GCurrentLevelEditingViewportClient || GCurrentLevelEditingViewportClient == ViewportClient.Get()))
	{
		UnrealCanvasSpatialAnnotation::SetPromptWrapWidth(*WrapWidth);
	}
	return *WrapWidth;
}

const TSharedPtr<FUICommandInfo>& FUnrealCanvasSpatialAnnotationMode::GetChosenPlaceCommand() const
{
	return bChoseTagActor ? FUnrealCanvasSpatialAnnotationCommands::Get().TagActor : GetPlaceCommand(ChosenShape);
}

TOptional<FVector> FUnrealCanvasSpatialAnnotationMode::FindPlacementLocation(FLevelEditorViewportClient& ViewportClient, const FIntPoint& InPixel) const
{
	UWorld* World = ViewportClient.GetWorld();
	const UStaticMeshComponent* Mesh = Preview.Get();
	const UStaticMesh* StaticMesh = Mesh ? Mesh->GetStaticMesh().Get() : nullptr;
	// The trace must be in the world the region goes in. During Simulate the viewport shows the play world.
	if (!World || !ViewportClient.Viewport || !Mesh || !StaticMesh || Mesh->GetWorld() != World)
	{
		return {};
	}

	FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
		ViewportClient.Viewport, ViewportClient.GetScene(), ViewportClient.EngineShowFlags).SetRealtimeUpdate(ViewportClient.IsRealtime()));
	const FSceneView* View = ViewportClient.CalcSceneView(&ViewFamily);
	if (!View)
	{
		return {};
	}

	// Regions are see-through, so the cursor finds the surface behind them.
	TArray<UUnrealCanvasSpatialAnnotationComponent*> Annotations;
	UnrealCanvasSpatialAnnotation::CollectAnnotations(World, Annotations);
	TArray<AActor*> IgnoreActors;
	for (const UUnrealCanvasSpatialAnnotationComponent* Annotation : Annotations)
	{
		if (AActor* Owner = Annotation ? Annotation->GetOwner() : nullptr)
		{
			IgnoreActors.AddUnique(Owner);
		}
	}

	// Same trace as dropping an asset in the viewport: a point in front of the camera when nothing is hit
	const FViewportCursorLocation Cursor(View, &ViewportClient, InPixel.X, InPixel.Y);
	const FActorPositionTraceResult Trace = FActorPositioning::TraceWorldForPositionWithDefault(Cursor, *View, &IgnoreActors);
	if (Trace.State == FActorPositionTraceResult::Failed)
	{
		return {};
	}
	if (Trace.State != FActorPositionTraceResult::HitSuccess)
	{
		return Trace.Location;
	}

	// Lifts the region along the normal until its lowest point touches the surface
	const FBox Bounds = StaticMesh->GetBoundingBox();
	const FVector& Normal = Trace.SurfaceNormal;
	return Trace.Location + Normal * (FVector::DotProduct(Bounds.GetExtent(), Normal.GetAbs()) - FVector::DotProduct(Bounds.GetCenter(), Normal));
}

bool FUnrealCanvasSpatialAnnotationMode::TickPlacement(float InDeltaTime)
{
	UStaticMeshComponent* Mesh = Preview.Get();
	// Also covers a session start or a world change that no delegate reported
	if (!Mesh || !Content.IsValid() || !FSlateApplication::IsInitialized()
		|| !CanPlaceRegion() || Mesh->GetWorld() != UnrealCanvasSpatialAnnotation::GetEditorWorld())
	{
		CancelPlacing();
		return false;
	}

	// The active group can change while placing.
	if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
	{
		Material->SetVectorParameterValue(TEXT("Color"), GetActiveGroupColor());
	}

	// The cursor, not mouse moves: the camera can move while the cursor stays still.
	const TSharedPtr<FLevelEditorViewportClient> ViewportClient = GetLevelViewportClient();
	FViewport* Viewport = ViewportClient.IsValid() ? ViewportClient->Viewport : nullptr;
	const FGeometry& Geometry = Content->GetTickSpaceGeometry();
	const FVector2f CursorPosition = FSlateApplication::Get().GetCursorPos();
	// Only over the click catcher itself. Over the toolbox, as when choosing Share, the preview hides before Share reads
	// the viewport pixels.
	const TOptional<FIntPoint> Pixel = Viewport && !bCapturing && Content->IsHovered()
		? GetViewportPixel(*Viewport, Geometry, CursorPosition)
		: TOptional<FIntPoint>();
	if (!Viewport || !Pixel.IsSet())
	{
		LastTraceKey = FPlacementTraceKey();
		Mesh->SetVisibility(false);
		return true;
	}

	FPlacementTraceKey TraceKey;
	TraceKey.Pixel = *Pixel;
	TraceKey.ViewportSize = Viewport->GetSizeXY();
	TraceKey.ViewLocation = ViewportClient->GetViewLocation();
	TraceKey.ViewRotation = ViewportClient->GetViewRotation();
	TraceKey.ViewFOV = ViewportClient->ViewFOV;
	TraceKey.OrthoZoom = ViewportClient->GetOrthoZoom();
	// The trace waits on the render thread, so it runs only when the cursor or the camera moved.
	if (TraceKey == LastTraceKey)
	{
		return true;
	}
	LastTraceKey = TraceKey;

	const TOptional<FVector> Location = FindPlacementLocation(*ViewportClient, *Pixel);
	if (Location.IsSet())
	{
		Mesh->SetWorldLocation(*Location);
	}
	Mesh->SetVisibility(Location.IsSet());
	return true;
}

FReply FUnrealCanvasSpatialAnnotationMode::HandleViewportClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// Camera moves and modified clicks still reach the viewport.
	if (!IsPlacing()
		|| InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton
		|| InMouseEvent.GetModifierKeys().AnyModifiersDown()
		|| InMouseEvent.IsMouseButtonDown(EKeys::RightMouseButton)
		|| InMouseEvent.IsMouseButtonDown(EKeys::MiddleMouseButton))
	{
		return FReply::Unhandled();
	}

	const TSharedPtr<FLevelEditorViewportClient> ViewportClient = GetLevelViewportClient();
	FViewport* Viewport = ViewportClient.IsValid() ? ViewportClient->Viewport : nullptr;
	const UStaticMeshComponent* Mesh = Preview.Get();
	UWorld* World = Mesh ? Mesh->GetWorld() : nullptr;
	// A session may have started since the last tick. The next tick then cancels placing.
	if (!Viewport || !World || !Content.IsValid() || !CanPlaceRegion())
	{
		return FReply::Unhandled();
	}

	// The viewport saw no press, so its release must come here too. Holding the mouse makes sure it does.
	const FReply Reply = FReply::Handled().CaptureMouse(Content.ToSharedRef());

	const TOptional<FIntPoint> Pixel = GetViewportPixel(*Viewport, InGeometry, InMouseEvent.GetScreenSpacePosition());
	const TOptional<FVector> Location = Pixel.IsSet() ? FindPlacementLocation(*ViewportClient, *Pixel) : TOptional<FVector>();
	if (!Location.IsSet())
	{
		// Keeps placing, so the next click can try again
		return Reply;
	}

	const EUnrealCanvasAnnotationShape Shape = ChosenShape;
	const FString Prompt = PendingPrompt.IsEmpty() ? FString(NewAnnotationPrompt) : MoveTemp(PendingPrompt);
	PendingPrompt.Reset();
	CancelPlacing();
	UnrealCanvasSpatialAnnotation::PlaceProxy(
		World, *Location, FRotator::ZeroRotator,
		Prompt, GetActiveGroupColor(), /*ScaleCm*/ 0.0, /*bSelect*/ true, Shape);
	return Reply;
}

FReply FUnrealCanvasSpatialAnnotationMode::HandleViewportRelease(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// The viewport saw no press, so a release would make it run a selection click.
	if (Content.IsValid() && Content->HasMouseCapture() && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

void FUnrealCanvasSpatialAnnotationMode::HandleWorldCleanup(UWorld* InWorld, bool bSessionEnded, bool bCleanupResources)
{
	const UStaticMeshComponent* Mesh = Preview.Get();
	if (Mesh && Mesh->GetWorld() == InWorld)
	{
		CancelPlacing();
	}
}

FName UE::Doodle::TModeTraits<FUnrealCanvasSpatialAnnotationMode>::GetModeName()
{
	static const FName ModeName("UnrealCanvasSpatialAnnotation");
	return ModeName;
}

UE::Doodle::FModeMetadata UE::Doodle::TModeTraits<FUnrealCanvasSpatialAnnotationMode>::GetMetadata()
{
	return
		{
			.DisplayName = LOCTEXT("DisplayName", "Spatial Annotation"),
			.ToolTip = LOCTEXT("ToolTip", "Place and edit spatial annotations in the level"),
			.Icon = FSlateIcon(FUnrealCanvasSpatialAnnotationStyle::Get().GetStyleSetName(), "UnrealCanvasSpatialAnnotation.Mode"),
			.DisplayPriority = 10,
		};
}

bool UE::Doodle::TModeTraits<FUnrealCanvasSpatialAnnotationMode>::Supports(const UE::Doodle::IEditorContext& InContext)
{
	if (TSharedPtr<SEditorViewport> Viewport = UE::Doodle::FindEditorViewport(InContext))
	{
		const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport->GetViewportClient();
		return ViewportClient.IsValid() && ViewportClient->IsLevelEditorClient();
	}
	return false;
}

#undef LOCTEXT_NAMESPACE
