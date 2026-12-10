// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/SRigMapperPosePairsPanel.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "AssetRegistry/AssetData.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigRuntimeAsset.h"
#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "CrossRig/SRigMapperPoseChannelEditor.h"
#include "DesktopPlatformModule.h"
#include "EditorViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "InputCoreTypes.h"
#include "Misc/Crc.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "PropertyCustomizationHelpers.h"
#include "SEditorViewport.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/STextEntryPopup.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "RigMapperPosePairsWizard"

namespace UE::RigMapper::PoseWizard
{
	static const FRotator FrontViewRotation(0.0, -90.0, 0.0);

	/** Status lines never wrap: errors can span lines, so they are flattened here and shown in full in the tooltip. */
	static FText ToSingleLine(const FString& InText)
	{
		// Every character Slate breaks lines on, including the Unicode line and paragraph separators.
		FString Line = InText;
		for (int32 Index = 0; Index < Line.Len(); ++Index)
		{
			if (FChar::IsLinebreak(Line[Index]))
			{
				Line[Index] = TEXT(' ');
			}
		}
		return FText::FromString(Line);
	}

	static bool CalculateRigFraming(const FBox& InBounds, const FIntPoint& InViewportSize, float InHorizontalFOV,
		float InNearClipPlane, FVector& OutLocation, FVector& OutLookAt)
	{
		if (!InBounds.IsValid || InViewportSize.X <= 0 || InViewportSize.Y <= 0)
		{
			return false;
		}

		const double AspectRatio = static_cast<double>(InViewportSize.X) / InViewportSize.Y;
		const double HorizontalTangent = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(InHorizontalFOV, 1.0f, 179.0f) * 0.5));
		const double VerticalTangent = HorizontalTangent / AspectRatio;
		const FVector Extent = InBounds.GetExtent();
		// Fit the projected rectangle, not a sphere widened by the viewport's aspect ratio.
		constexpr double Padding = 1.1;
		const double FramingDistance = Padding * FMath::Max(Extent.X / HorizontalTangent, Extent.Z / VerticalTangent);
		const double Distance = Extent.Y + FMath::Max(FramingDistance, static_cast<double>(InNearClipPlane) * Padding);
		OutLookAt = InBounds.GetCenter();
		OutLocation = OutLookAt - FrontViewRotation.Vector() * Distance;
		return true;
	}

	class SAuthoringViewport : public SEditorViewport
	{
	public:
		SLATE_BEGIN_ARGS(SAuthoringViewport)
		{
		}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<FRigMapperPoseAuthoringViewModel>& InViewModel)
		{
			ViewModel = InViewModel;
			Scene = InViewModel->GetScene();
			SEditorViewport::Construct(SEditorViewport::FArguments());
			PlacementChangedHandle = InViewModel->OnPlacementChanged.AddSP(this, &SAuthoringViewport::RequestFocus);
			AddOverlayWidget(
				SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(6.0f)
				[
					SNew(SButton).Text(LOCTEXT("FrameRigs", "Frame Rigs (F)"))
					.ToolTipText(LOCTEXT("FrameRigsTooltip", "Center all displayed rigs in the front view."))
					.OnClicked(this, &SAuthoringViewport::FrameRigs)
				]);
		}

		virtual ~SAuthoringViewport() override
		{
			if (const TSharedPtr<FRigMapperPoseAuthoringViewModel> Pinned = ViewModel.Pin())
			{
				Pinned->OnPlacementChanged.Remove(PlacementChangedHandle);
			}
		}

		void RequestFocus()
		{
			bFocusPending = true;
		}

		virtual void Tick(const FGeometry& AllottedGeometry, double InCurrentTime, float InDeltaTime) override
		{
			SEditorViewport::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
			if (!AuthoringClient || !AuthoringClient->Viewport)
			{
				return;
			}
			const FIntPoint ViewportSize = AuthoringClient->Viewport->GetSizeXY();
			bFocusPending |= ViewportSize != LastFramedSize;
			const FVector2D WidgetSize = AllottedGeometry.GetLocalSize();
			const TSharedPtr<FRigMapperPoseAuthoringViewModel> Pinned = ViewModel.Pin();
			if (!bFocusPending || !Pinned || WidgetSize.X <= 0.0 || WidgetSize.Y <= 0.0)
			{
				return;
			}

			// Rig setup runs while this wizard page is collapsed. Wait for its real render size before framing.
			FVector Location;
			FVector LookAt;
			if (CalculateRigFraming(Pinned->GetPreviewBounds(), ViewportSize, AuthoringClient->ViewFOV,
				AuthoringClient->GetNearClipPlane(), Location, LookAt))
			{
				AuthoringClient->ToggleOrbitCamera(false);
				AuthoringClient->SetViewRotation(FrontViewRotation);
				AuthoringClient->SetViewLocation(Location);
				AuthoringClient->SetLookAtLocation(LookAt);
				AuthoringClient->Invalidate();
				LastFramedSize = ViewportSize;
				bFocusPending = false;
			}
		}

		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
		{
			if (InKeyEvent.GetKey() == EKeys::F)
			{
				return FrameRigs();
			}
			return SEditorViewport::OnKeyDown(MyGeometry, InKeyEvent);
		}

	protected:
		virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
		{
			AuthoringClient = MakeShared<FEditorViewportClient>(nullptr, Scene.Get(), StaticCastSharedRef<SEditorViewport>(SharedThis(this)));
			AuthoringClient->ViewportType = LVT_Perspective;
			AuthoringClient->bSetListenerPosition = false;
			AuthoringClient->SetViewLocation(FVector(0.0, 250.0, 0.0));
			AuthoringClient->SetViewRotation(FrontViewRotation);
			AuthoringClient->SetViewMode(VMI_Lit);
			AuthoringClient->SetRealtime(true);
			return AuthoringClient.ToSharedRef();
		}

	private:
		FReply FrameRigs()
		{
			RequestFocus();
			return FReply::Handled();
		}

		TWeakPtr<FRigMapperPoseAuthoringViewModel> ViewModel;
		TSharedPtr<FRigMapperPoseAuthoringScene> Scene;
		TSharedPtr<FEditorViewportClient> AuthoringClient;
		FDelegateHandle PlacementChangedHandle;
		FIntPoint LastFramedSize = FIntPoint::ZeroValue;
		bool bFocusPending = true;
	};

	static const FSoftObjectPath& AssetField(const FRigMapperAuthoringRigSettings& Settings, int32 Field)
	{
		switch (Field)
		{
		case 0:
			return Settings.Mesh;
		case 1:
			return Settings.ControlRig;
		case 2:
			return Settings.PostProcessAnimBlueprint;
		case 4:
			return Settings.PoseAsset;
		default:
			return Settings.Animation;
		}
	}

	// Drafts live on the view model so scripts and the tab share one setup; every picker edit goes
	// through the view model's setters, which also apply the mesh-default inheritance rules.
	static void SetAssetField(FRigMapperPoseAuthoringViewModel& ViewModel, bool bSource, int32 Field, const FSoftObjectPath& InAsset)
	{
		switch (Field)
		{
		case 0:
			ViewModel.SetDraftMesh(bSource, InAsset);
			break;
		case 1:
			ViewModel.SetDraftControlRig(bSource, InAsset);
			break;
		case 2:
			ViewModel.SetDraftPostProcessAnimBlueprint(bSource, InAsset);
			break;
		case 4:
			ViewModel.SetDraftPoseAsset(bSource, InAsset);
			break;
		default:
			ViewModel.SetDraftAnimation(bSource, InAsset, ViewModel.GetDraft(bSource).TimeSeconds);
			break;
		}
	}
}

void SRigMapperPosePairsPanel::Construct(
	const FArguments& InArgs, const TSharedRef<FRigMapperPoseAuthoringViewModel>& InViewModel)
{
	ViewModel = InViewModel;
	ProviderOptions = {
		MakeShared<FString>(TEXT("Raw Curves")),
		MakeShared<FString>(TEXT("Control Curves")),
		MakeShared<FString>(TEXT("Animation Frame"))
	};
	// The session is shared with scripts and may already be configured when the tab first opens.
	AdoptSessionSetup();

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8.0f)
		[
			BuildSessionBar()
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]()
			{
				const FText Steps[] = {
					LOCTEXT("StepRigs", "1  Choose rigs   >   2  Providers   >   3  Pose and examples   >   4  Review mapping"),
					LOCTEXT("StepProviders", "1  Rigs   >   2  Choose providers   >   3  Pose and examples   >   4  Review mapping"),
					LOCTEXT("StepPose", "1  Rigs   >   2  Providers   >   3  Pose and examples   >   4  Review mapping"),
					LOCTEXT("StepReview", "1  Rigs   >   2  Providers   >   3  Pose and examples   >   4  Review and commit")
				};
				return Steps[CurrentPage];
			})
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(8.0f)
		[
			SAssignNew(Pages, SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()
			[
				BuildRigPage()
			]
			+ SWidgetSwitcher::Slot()
			[
				BuildProviderPage()
			]
			+ SWidgetSwitcher::Slot()
			[
				BuildPosePage()
			]
			+ SWidgetSwitcher::Slot()
			[
				BuildReviewPage()
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(6.0f)
			[
				SNew(STextBlock)
				.Text(this, &SRigMapperPosePairsPanel::GetStatusText)
				.ToolTipText_Lambda([this]() { return FText::FromString(ViewModel->GetStatus()); })
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		]
	];
	RefreshExampleRows();
	RecordSeenRevisions();
	SetPage(ViewModel->IsConfigured() ? 2 : 0);
	ViewModel->SetActive(true);
}

void SRigMapperPosePairsPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// Polled rather than delegate-driven: changes made while the tab is hidden or closed are adopted when it
	// is shown again, and no view model call can rebuild widgets from inside a widget callback.
	SyncWithViewModel();
}

const FRigMapperAuthoringRigSettings& SRigMapperPosePairsPanel::Draft(bool bSource) const
{
	return ViewModel->GetDraft(bSource);
}

void SRigMapperPosePairsPanel::RecordSeenRevisions()
{
	SeenRevision = ViewModel->GetRevision();
	SeenDraftRevision = ViewModel->GetDraftRevision();
	SeenConfigurationRevision = ViewModel->GetConfigurationRevision();
	SeenSourceSideRevision = ViewModel->GetSideRevision(true);
	SeenTargetSideRevision = ViewModel->GetSideRevision(false);
	SeenChannelRevision = ViewModel->GetChannelRevision();
}

void SRigMapperPosePairsPanel::AdoptSessionSetup()
{
	SyncProviderCombos();
}

void SRigMapperPosePairsPanel::SyncWithViewModel()
{
	if (!ViewModel.IsValid() || ViewModel->GetRevision() == SeenRevision)
	{
		return;
	}
	const bool bDraftChanged = ViewModel->GetDraftRevision() != SeenDraftRevision;
	const bool bConfigurationChanged = ViewModel->GetConfigurationRevision() != SeenConfigurationRevision;
	const bool bSourceReplaced = ViewModel->GetSideRevision(true) != SeenSourceSideRevision;
	const bool bTargetReplaced = ViewModel->GetSideRevision(false) != SeenTargetSideRevision;
	// Live pose values (slider ticks) bump only the session revision; everything else here is structural.
	const bool bStructureChanged = bConfigurationChanged || bSourceReplaced || bTargetReplaced
		|| ViewModel->GetChannelRevision() != SeenChannelRevision;
	if (bStructureChanged && FSlateApplication::IsInitialized() && FSlateApplication::Get().HasAnyMouseCaptor())
	{
		// A captured slider, spin box or pressed button may live in a row a refresh would regenerate. Retry
		// on a later tick; the revisions stay unseen until then.
		return;
	}
	RecordSeenRevisions();
	if (bDraftChanged)
	{
		// A script (or Configure/Load, which re-adopt the configured rigs) changed the shared drafts.
		AdoptSessionSetup();
	}
	if (bConfigurationChanged)
	{
		// A loaded session can reuse labels and capture times with different contents; never trust the signature here.
		RefreshExampleRows();
	}
	if (bSourceReplaced && SourceChannels)
	{
		SourceChannels->InvalidateFrameBaseline();
	}
	if (bTargetReplaced && TargetChannels)
	{
		TargetChannels->InvalidateFrameBaseline();
	}
	if (bStructureChanged)
	{
		RefreshSessionWidgets();
	}
	if (bConfigurationChanged && ViewModel->IsConfigured())
	{
		SetPage(2);
	}
	else if (CurrentPage == 3 && !ViewModel->HasProposal())
	{
		// The reviewed proposal was committed or invalidated elsewhere; the review page has nothing left to show.
		SetPage(2);
	}
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildSessionBar()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton).Text(LOCTEXT("SaveSession", "Save Session…"))
			.IsEnabled_Lambda([this]()
			{
				return ViewModel->IsConfigured();
			})
			.OnClicked_Lambda([this]()
			{
				SaveSessionDialog();
				return FReply::Handled();
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SButton).Text(LOCTEXT("LoadSession", "Load Session…"))
			.OnClicked_Lambda([this]()
			{
				LoadSessionDialog();
				return FReply::Handled();
			})
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text_Lambda([this]()
			{
				return FText::FromString(ViewModel->GetSession().DefinitionPath + (ViewModel->IsDirty() ? TEXT("  • unsaved session") : TEXT("")));
			})
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SButton).Text(LOCTEXT("ChangeSetup", "Rig Setup"))
			.OnClicked_Lambda([this]()
			{
				// Do not copy Session settings over the drafts: they already hold in-progress picks
				// (and stay empty until the first Start Posing / Load Session).
				SetPage(0);
				return FReply::Handled();
			})
		];
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::MakeAssetPicker(bool bSource, int32 InField, UClass* InClass)
{
	// Field 1 is the ControlRig picker: Blueprint is only the editor wrapper, so admit the runtime
	// asset class too instead of hiding it behind a Legacy-class filter.
	const bool bControlRig = InField == 1;
	TSharedRef<SObjectPropertyEntryBox> Picker = SNew(SObjectPropertyEntryBox)
		.AllowedClass(bControlRig ? UObject::StaticClass() : InClass)
		.AllowClear(true)
		.DisplayThumbnail(true)
		.ObjectPath_Lambda([this, bSource, InField]()
		{
			return UE::RigMapper::PoseWizard::AssetField(Draft(bSource), InField).ToString();
		})
		.OnShouldFilterAsset_Lambda([bControlRig](const FAssetData& InAsset)
		{
			if (!bControlRig)
			{
				return false;
			}
			return !InAsset.IsInstanceOf(UControlRigBlueprint::StaticClass())
				&& !InAsset.IsInstanceOf(UControlRigRuntimeAsset::StaticClass());
		})
		.OnObjectChanged_Lambda([this, bSource, InField](const FAssetData& InAsset)
		{
			UE::RigMapper::PoseWizard::SetAssetField(*ViewModel, bSource, InField, InAsset.GetSoftObjectPath());
		});
	return Picker;
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildRigCard(bool bSource)
{
	return SNew(SBorder).Padding(12.0f).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock).Text(bSource ? LOCTEXT("SourceRig", "SOURCE RIG") : LOCTEXT("TargetRig", "TARGET RIG — desired result"))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(LOCTEXT("Mesh", "Skeletal mesh"))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 12.0f)
			[
				MakeAssetPicker(bSource, 0, USkeletalMesh::StaticClass())
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(LOCTEXT("PostProcess", "Post-process AnimBlueprint"))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
			[
				MakeAssetPicker(bSource, 2, UAnimBlueprint::StaticClass())
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock).Text(LOCTEXT("PoseAsset", "Optional deformation PoseAsset"))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
			[
				MakeAssetPicker(bSource, 4, UPoseAsset::StaticClass())
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text_Lambda([this, bSource]()
				{
					return FText::FromString(UE::RigMapper::PoseAuthoring::DescribeDeformationSetup(Draft(bSource)));
				})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text(LOCTEXT("DeformSetup", "Assets attached to the mesh are selected automatically; an empty field runs nothing. "
					"Use a post-process AnimBlueprint or a PoseAsset, not both. These options affect only this session, never the mesh asset."))
			]
		];
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildRigPage()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
		[
			SNew(STextBlock).AutoWrapText(true)
			.Text(LOCTEXT("ChooseRigsHelp", "Choose the two rigs you want to map. Each will have independent controls and a live pose. Preview is not used."))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				BuildRigCard(true)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				BuildRigCard(false)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text(LOCTEXT("BackPosingFromRigs", "← Posing"))
				.Visibility_Lambda([this]()
				{
					return ViewModel->IsConfigured() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.OnClicked_Lambda([this]()
				{
					SetPage(2);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
			[
				SNew(SButton).Text(LOCTEXT("NextProviders", "Next: Providers →"))
				.IsEnabled_Lambda([this]()
				{
					return !Draft(true).Mesh.IsNull() && !Draft(false).Mesh.IsNull();
				})
				.OnClicked_Lambda([this]()
				{
					SetPage(1);
					return FReply::Handled();
				})
			]
		];
}

void SRigMapperPosePairsPanel::SelectProvider(bool bSource, int32 InIndex)
{
	ViewModel->SetDraftProvider(bSource, static_cast<ERigMapperAuthoringProvider>(InIndex));
}

void SRigMapperPosePairsPanel::SyncProviderCombos()
{
	if (SourceProviderCombo)
	{
		SourceProviderCombo->SetSelectedItem(ProviderOptions[static_cast<int32>(Draft(true).Provider)]);
	}
	if (TargetProviderCombo)
	{
		TargetProviderCombo->SetSelectedItem(ProviderOptions[static_cast<int32>(Draft(false).Provider)]);
	}
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildProviderCard(bool bSource)
{
	TSharedRef<SComboBox<TSharedPtr<FString>>> ProviderCombo = SNew(SComboBox<TSharedPtr<FString>>)
		.OptionsSource(&ProviderOptions)
		.InitiallySelectedItem(ProviderOptions[static_cast<int32>(Draft(bSource).Provider)])
		.OnGenerateWidget_Lambda([](TSharedPtr<FString> InOption)
		{
			return SNew(STextBlock).Text(FText::FromString(*InOption));
		})
		.OnSelectionChanged_Lambda([this, bSource](TSharedPtr<FString> InOption, ESelectInfo::Type)
		{
			const int32 Index = ProviderOptions.IndexOfByKey(InOption);
			if (Index != INDEX_NONE)
			{
				SelectProvider(bSource, Index);
			}
		})
		[
			SNew(STextBlock).Text_Lambda([this, bSource]()
			{
				const int32 Index = static_cast<int32>(Draft(bSource).Provider);
				return FText::FromString(*ProviderOptions[Index]);
			})
		];
	if (bSource)
	{
		SourceProviderCombo = ProviderCombo;
	}
	else
	{
		TargetProviderCombo = ProviderCombo;
	}
	return SNew(SBorder).Padding(12.0f).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock).Text(bSource ? LOCTEXT("SourceProvider", "SOURCE PROVIDER") : LOCTEXT("TargetProvider", "TARGET PROVIDER"))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				ProviderCombo
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f)
			[
				SNew(SVerticalBox)
				.Visibility_Lambda([this, bSource]()
				{
					return Draft(bSource).Provider == ERigMapperAuthoringProvider::ControlCurves
						? EVisibility::Visible : EVisibility::Collapsed;
				})
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(LOCTEXT("RigOverride", "ControlRig override (empty uses mesh default)"))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
				[
					MakeAssetPicker(bSource, 1, UControlRigBlueprint::StaticClass())
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SVerticalBox)
				.Visibility_Lambda([this, bSource]()
				{
					return Draft(bSource).Provider == ERigMapperAuthoringProvider::AnimationFrame
						? EVisibility::Visible : EVisibility::Collapsed;
				})
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(LOCTEXT("Animation", "Animation sequence"))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
				[
					MakeAssetPicker(bSource, 3, UAnimSequence::StaticClass())
				]
			]
		];
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildProviderPage()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
		[
			SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("ProviderHelp",
				"Raw curves and ControlRig channels are different domains; they are never converted implicitly. "
				"Animation Frame samples authored curves, with an explicit Freeze and Edit option."))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				BuildProviderCard(true)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				BuildProviderCard(false)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock)
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.ColorAndOpacity_Lambda([this]()
			{
				return FSlateColor(FLinearColor(0.9f, 0.35f, 0.3f));
			})
			.Text_Lambda([this]()
			{
				return UE::RigMapper::PoseWizard::ToSingleLine(GetSetupError());
			})
			.ToolTipText_Lambda([this]()
			{
				return FText::FromString(GetSetupError());
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text(LOCTEXT("BackRigs", "← Rigs"))
				.OnClicked_Lambda([this]()
				{
					SetPage(0);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("BackPosingFromProviders", "← Posing"))
				.Visibility_Lambda([this]()
				{
					return ViewModel->IsConfigured() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.OnClicked_Lambda([this]()
				{
					SetPage(2);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
			[
				SNew(SButton).Text(LOCTEXT("StartPosing", "Start Posing →"))
				.IsEnabled_Lambda([this]()
				{
					return GetSetupError().IsEmpty();
				})
				.ToolTipText_Lambda([this]()
				{
					return FText::FromString(GetSetupError());
				})
				.OnClicked(this, &SRigMapperPosePairsPanel::StartPosing)
			]
		];
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildPosePage()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(0.45f)
		[
			SNew(UE::RigMapper::PoseWizard::SAuthoringViewport, ViewModel.ToSharedRef())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(STextBlock).Text_Lambda([this]()
			{
				return ViewModel->IsShowingMapped()
					? LOCTEXT("PoseCompareHelp", "LEFT: Source     CENTER: Desired target     RIGHT: Proposed mapping — source edits update the comparison.")
					: LOCTEXT("PoseHelp", "LEFT: Source     RIGHT: Desired target. Select the channels for this example, pose both rigs, then Add Example.");
			})
		]
		+ SVerticalBox::Slot().FillHeight(0.55f)
		[
			SNew(SSplitter)
			+ SSplitter::Slot().Value(0.5f)
			[
				SAssignNew(SourceChannels, SRigMapperPoseChannelEditor, ViewModel.ToSharedRef(), true)
			]
			+ SSplitter::Slot().Value(0.5f)
			[
				SAssignNew(TargetChannels, SRigMapperPoseChannelEditor, ViewModel.ToSharedRef(), false)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
		[
			BuildExampleBar()
		];
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildExampleBar()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(STextBlock).AutoWrapText(true)
			.Text(LOCTEXT("ExampleExplanation",
				"An example records the checked source and desired target channel values for one pose. "
				"It teaches how those source values should map to those target values. Checked zeros are recorded; unchecked channels are ignored."))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(STextBlock)
			.Text(this, &SRigMapperPosePairsPanel::GetChecklistText)
			.ToolTipText(LOCTEXT("ChecklistTip", "Your progress through the current mapping group. The marked step is what to do next."))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(FMargin(8.0f, 4.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([this]()
					{
						const FRigMapperPoseAuthoringViewModel::FReadiness& Readiness = ViewModel->GetReadiness();
						return UE::RigMapper::PoseWizard::ToSingleLine((Readiness.bReady ? TEXT("✓  ") : TEXT("●  ")) + Readiness.Message);
					})
					.ToolTipText_Lambda([this]()
					{
						return FText::FromString(ViewModel->GetReadiness().Message);
					})
					.ColorAndOpacity_Lambda([this]()
					{
						return ViewModel->GetReadiness().bReady
							? FSlateColor(FLinearColor(0.45f, 0.9f, 0.45f)) : FSlateColor(FLinearColor(1.0f, 0.78f, 0.35f));
					})
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock).Text_Lambda([this]()
				{
					return ViewModel->HasCustomNeutral()
						? LOCTEXT("NeutralCustom", "Neutral: custom pose")
						: LOCTEXT("NeutralRest", "Neutral: rest pose (default)");
				})
				.ToolTipText(LOCTEXT("NeutralExplain",
					"The neutral is the matching starting pose of both rigs: examples are measured relative to it, and Reset returns to it. "
					"The rest pose (every channel at its default) is right for most rigs."))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("UseCurrentNeutral", "Use Current Poses as Neutral…"))
				.ToolTipText(LOCTEXT("UseCurrentNeutralTip",
					"Only needed when the rigs' rest poses do not match, e.g. one rest face is slightly smiling. "
					"Pose both rigs into the matching starting pose first. Available before adding examples."))
				.IsEnabled_Lambda([this]()
				{
					return ViewModel->GetSession().Examples.IsEmpty();
				})
				.OnClicked_Lambda([this]()
				{
					if (ConfirmDiscard(LOCTEXT("ConfirmNeutral",
						"Use the current source and target poses as the neutral (starting) pose?\n"
						"Examples will be measured from it, and Reset will return to it.")))
					{
						ViewModel->SetCurrentPoseAsNeutral();
						SyncWithViewModel();
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("RevertNeutral", "Revert to Rest Pose"))
				.Visibility_Lambda([this]()
				{
					return ViewModel->HasCustomNeutral() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.IsEnabled_Lambda([this]()
				{
					return ViewModel->GetSession().Examples.IsEmpty();
				})
				.OnClicked_Lambda([this]()
				{
					ViewModel->RevertNeutralToRest();
					SyncWithViewModel();
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NeutralLocked", "Locked while examples exist."))
				.ToolTipText(LOCTEXT("NeutralLockedTip",
					"Examples are measured from the neutral. Remove them or start a New Group to change it."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.Visibility_Lambda([this]()
				{
					return ViewModel->GetSession().Examples.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
				})
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SEditableTextBox).HintText(LOCTEXT("ExampleName", "New example name (optional) — e.g. left brow raise"))
				.ToolTipText(LOCTEXT("ExampleNameTip", "Press Enter to add an example. Leave the name empty to use Example 1, Example 2, etc."))
				.Text_Lambda([this]()
				{
					return FText::FromString(ExampleLabel);
				})
				.OnTextChanged_Lambda([this](const FText& InText)
				{
					ExampleLabel = InText.ToString();
				})
				.OnTextCommitted_Lambda([this](const FText& InText, ETextCommit::Type InCommitType)
				{
					if (InCommitType == ETextCommit::OnEnter)
					{
						ExampleLabel = InText.ToString();
						AddExample();
					}
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("AddExample", "Add Example"))
				.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
				.ToolTipText(LOCTEXT("AddExampleTip",
					"Record selected channels and their values, including zeros. Clear selections for the next example; keep the live poses."))
				.OnClicked(this, &SRigMapperPosePairsPanel::AddExample)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text(LOCTEXT("Review", "Review Mapping →"))
				.ToolTipText(LOCTEXT("ReviewTip", "Build the mapping and compare its result against your desired target."))
				.IsEnabled_Lambda([this]()
				{
					return ViewModel->GetReadiness().bReady;
				})
				.OnClicked(this, &SRigMapperPosePairsPanel::ReviewMapping)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SBox).HeightOverride(68.0f)
				[
					SAssignNew(ExamplesList, SListView<TSharedPtr<int32>>).ListItemsSource(&ExampleRows)
					.OnGenerateRow(this, &SRigMapperPosePairsPanel::GenerateExampleRow)
					.OnMouseButtonDoubleClick(this, &SRigMapperPosePairsPanel::RecallExample)
					.SelectionMode(ESelectionMode::Single)
					.ToolTipText(LOCTEXT("ExamplesTip",
						"Select an example to update, rename or remove it. Double-click to recall its channels and full pose. F2 renames it."))
					.OnKeyDownHandler_Lambda([this](const FGeometry&, const FKeyEvent& InKeyEvent)
					{
						if (InKeyEvent.GetKey() == EKeys::F2 && HasSelectedExample())
						{
							return RenameSelectedExample();
						}
						return FReply::Unhandled();
					})
					.OnSelectionChanged_Lambda([this](TSharedPtr<int32> InIndex, ESelectInfo::Type)
					{
						SelectedExample = InIndex;
					})
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("Recall", "Recall"))
				.IsEnabled_Lambda([this]()
				{
					return HasSelectedExample();
				})
				.OnClicked_Lambda([this]()
				{
					RecallExample(SelectedExample);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("UpdateExample", "Update Example"))
				.ToolTipText(LOCTEXT("UpdateExampleTip",
					"Replace the selected example with the current checked channels and pose values on both rigs. Keep its name."))
				.IsEnabled(this, &SRigMapperPosePairsPanel::HasSelectedExample)
				.OnClicked(this, &SRigMapperPosePairsPanel::UpdateSelectedExample)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SButton).Text(LOCTEXT("RenameExample", "Rename…"))
				.ToolTipText(LOCTEXT("RenameExampleTip", "Rename the selected example without changing its recorded channels or pose. Shortcut: F2."))
				.IsEnabled(this, &SRigMapperPosePairsPanel::HasSelectedExample)
				.OnClicked(this, &SRigMapperPosePairsPanel::RenameSelectedExample)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text(LOCTEXT("RemoveExample", "Remove"))
				.IsEnabled_Lambda([this]()
				{
					return HasSelectedExample();
				})
				.OnClicked_Lambda([this]()
				{
					if (HasSelectedExample())
					{
						ViewModel->RemoveExample(*SelectedExample);
						SyncWithViewModel();
					}
					return FReply::Handled();
				})
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock).Text(LOCTEXT("MappingName", "Mapping name:"))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				SNew(SEditableTextBox).HintText(LOCTEXT("GroupLabel", "e.g. Left blink — used to name the generated graph nodes"))
				.ToolTipText(LOCTEXT("GroupLabelTip", "Name of this mapping group. The generated graph nodes are named after it."))
				.Text_Lambda([this]()
				{
					return FText::FromString(ViewModel->GetSession().Label);
				})
				.OnTextCommitted_Lambda([this](const FText& InText, ETextCommit::Type)
				{
					ViewModel->SetLabel(InText.ToString());
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock).Text(LOCTEXT("SourceWeights", "Source weights:"))
				.ToolTipText(LOCTEXT("SourceWeightsTip",
					"How source channels recorded together for a target combine. With a single source channel both choices give the same curve."))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				MakeRuleChoice(ERigMapperAuthoringRule::Independent, LOCTEXT("LearnWeights", "Learn from examples"),
					LOCTEXT("LearnWeightsTip",
						"The tool learns how strongly each source channel drives each target. "
						"For each target, only source channels recorded with that target are used. "
						"Several sources need complete examples in which they move independently."))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				MakeRuleChoice(ERigMapperAuthoringRule::CombinedExpression, LOCTEXT("ManualWeights", "Set blend weights manually"),
					LOCTEXT("ManualWeightsTip",
						"You type a blend weight for each source channel (new column in the source list). "
						"The weighted sum then drives each target through a curve, so one example is enough. "
						"Available only when multiple source channels contribute to the same target."))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text(LOCTEXT("NewGroup", "New Group…"))
				.ToolTipText(LOCTEXT("NewGroupTip",
					"Reset both poses to neutral and clear examples and selections. Animation frames are frozen for neutral curve overrides. "
					"Mappings already committed to the graph are kept."))
				.OnClicked_Lambda([this]()
				{
					if (ConfirmDiscard(LOCTEXT("ClearExamples",
						"Start a new group, reset both poses to neutral, and clear examples and selections? Save Session first to retain them.")))
					{
						if (ViewModel->StartNewMappingGroup())
						{
							ExampleLabel.Reset();
							ExamplesList->ClearSelection();
						}
						SyncWithViewModel();
					}
					return FReply::Handled();
				})
			]
		];
}

bool SRigMapperPosePairsPanel::HasSelectedExample() const
{
	return SelectedExample.IsValid() && ViewModel->GetSession().Examples.IsValidIndex(*SelectedExample)
		&& SeenExamplesSignature == ComputeExamplesSignature();
}

FReply SRigMapperPosePairsPanel::AddExample()
{
	if (ViewModel->AddExample(ExampleLabel))
	{
		ExampleLabel.Reset();
		ExamplesList->ClearSelection();
	}
	SyncWithViewModel();
	return FReply::Handled();
}

void SRigMapperPosePairsPanel::RefreshAndSelectExample(int32 InIndex)
{
	RefreshExampleRows();
	if (ExampleRows.IsValidIndex(InIndex))
	{
		ExamplesList->SetSelection(ExampleRows[InIndex]);
	}
	SyncWithViewModel();
}

FReply SRigMapperPosePairsPanel::UpdateSelectedExample()
{
	if (HasSelectedExample())
	{
		const int32 Index = *SelectedExample;
		if (ViewModel->UpdateExample(Index))
		{
			RefreshAndSelectExample(Index);
		}
	}
	return FReply::Handled();
}

FReply SRigMapperPosePairsPanel::RenameSelectedExample()
{
	if (!HasSelectedExample())
	{
		return FReply::Handled();
	}
	const int32 Index = *SelectedExample;
	const TSharedRef<STextEntryPopup> TextEntry = SNew(STextEntryPopup)
		.Label(LOCTEXT("RenameExamplePrompt", "Example name"))
		.DefaultText(FText::FromString(ViewModel->GetSession().Examples[Index].Label))
		.SelectAllTextWhenFocused(true)
		.ClearKeyboardFocusOnCommit(false)
		.OnTextCommitted(this, &SRigMapperPosePairsPanel::CommitExampleRename, Index, ViewModel->GetRevision());
	RenameExamplePopup = TextEntry;
	FSlateApplication::Get().PushMenu(SharedThis(this), FWidgetPath(), TextEntry,
		FSlateApplication::Get().GetCursorPos(), FPopupTransitionEffect(FPopupTransitionEffect::TypeInPopup));
	return FReply::Handled();
}

void SRigMapperPosePairsPanel::CommitExampleRename(
	const FText& InText, ETextCommit::Type InCommitType, int32 InIndex, uint64 InRevision)
{
	if (InCommitType != ETextCommit::OnEnter)
	{
		return;
	}
	// A tool can replace or remove examples while the name popup is open.
	if (ViewModel->GetRevision() != InRevision)
	{
		FSlateApplication::Get().DismissAllMenus();
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("RenameExampleChanged",
			"The authoring session changed while renaming. Select the example again and retry."));
		return;
	}
	if (ViewModel->RenameExample(InIndex, InText.ToString()))
	{
		FSlateApplication::Get().DismissAllMenus();
		RefreshAndSelectExample(InIndex);
	}
	else if (const TSharedPtr<STextEntryPopup> Popup = RenameExamplePopup.Pin())
	{
		Popup->SetError(ViewModel->GetStatus());
	}
}

void SRigMapperPosePairsPanel::RecallExample(TSharedPtr<int32> InIndex)
{
	if (InIndex.IsValid() && SeenExamplesSignature == ComputeExamplesSignature() && ViewModel->RestoreExample(*InIndex))
	{
		ExampleLabel.Reset();
		// Recall replaces both rigs; discard the channel widgets' previous frozen-pose baselines.
		SyncWithViewModel();
	}
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::MakeRuleChoice(ERigMapperAuthoringRule InRule, const FText& InLabel, const FText& InToolTip)
{
	return SNew(SCheckBox)
		.Style(FAppStyle::Get(), "RadioButton")
		.ToolTipText(InToolTip)
		.IsEnabled_Lambda([this, InRule]()
		{
			return InRule != ERigMapperAuthoringRule::CombinedExpression || ViewModel->CanUseManualBlendWeights();
		})
		.IsChecked_Lambda([this, InRule]()
		{
			return ViewModel->GetSession().Rule == InRule ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		})
		.OnCheckStateChanged_Lambda([this, InRule](ECheckBoxState InState)
		{
			if (InState == ECheckBoxState::Checked)
			{
				ViewModel->SetRule(InRule);
				SyncWithViewModel();
			}
		})
		[
			SNew(STextBlock).Text(InLabel)
		];
}

FText SRigMapperPosePairsPanel::GetChecklistText() const
{
	static const TCHAR* const Steps[] = {
		TEXT("Choose channels"), TEXT("Pose both rigs"), TEXT("Add examples"), TEXT("Review"), TEXT("Commit")
	};
	// The review page is the only place Commit happens; on the pose page readiness decides the current step.
	const int32 Current = CurrentPage == 3 ? 5 : ViewModel->GetReadiness().Step;
	FString Text;
	constexpr int32 StepCount = static_cast<int32>(UE_ARRAY_COUNT(Steps));
	for (int32 Index = 0; Index < StepCount; ++Index)
	{
		const int32 Step = Index + 1;
		const TCHAR* const Marker = Step < Current ? TEXT("✓") : Step == Current ? TEXT("▶") : TEXT("  ");
		Text += FString::Printf(TEXT("%s%s %d %s"), Index > 0 ? TEXT("      ") : TEXT(""), Marker, Step, Steps[Index]);
	}
	return FText::FromString(Text);
}

TSharedRef<SWidget> SRigMapperPosePairsPanel::BuildReviewPage()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(0.55f)
		[
			SNew(UE::RigMapper::PoseWizard::SAuthoringViewport, ViewModel.ToSharedRef())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
		[
			SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("ReviewHelp",
				"LEFT: source   CENTER: desired target   RIGHT: proposed mapping. "
				"Fit error is not confidence; test individual channels and poses you did not teach."))
		]
		+ SVerticalBox::Slot().FillHeight(0.45f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]()
				{
					return FText::FromString(ViewModel->GetProposalSummary());
				})
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this]()
			{
				return bReplaceExistingOutputs ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this](ECheckBoxState InState)
			{
				bReplaceExistingOutputs = InState == ECheckBoxState::Checked;
			})
			[
				SNew(STextBlock).Text(LOCTEXT("ReplaceOutputs", "Allow replacing existing connections on the selected target outputs"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).Text(LOCTEXT("BackPose", "← Pose / test channels"))
				.OnClicked_Lambda([this]()
				{
					SetPage(2);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right)
			[
				SNew(SButton).Text(LOCTEXT("Commit", "Commit Mapping"))
				.IsEnabled_Lambda([this]()
				{
					return ViewModel->CanCommitProposal();
				})
				.OnClicked(this, &SRigMapperPosePairsPanel::CommitMapping)
			]
		];
}

TSharedRef<ITableRow> SRigMapperPosePairsPanel::GenerateExampleRow(
	TSharedPtr<int32> InIndex, const TSharedRef<STableViewBase>& InOwner)
{
	const TArray<FRigMapperPosePair>& Examples = ViewModel->GetSession().Examples;
	if (!InIndex.IsValid() || !Examples.IsValidIndex(*InIndex))
	{
		// Rows can regenerate (scroll, resize) before the next sync drops indices of examples removed elsewhere.
		return SNew(STableRow<TSharedPtr<int32>>, InOwner);
	}
	const FRigMapperPosePair& Pair = Examples[*InIndex];
	return SNew(STableRow<TSharedPtr<int32>>, InOwner)
		[
			SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%s — %d source / %d target values"),
				*Pair.Label, Pair.Source.Values.Num(), Pair.TargetReference.Values.Num())))
		];
}

uint32 SRigMapperPosePairsPanel::ComputeExamplesSignature() const
{
	const FRigMapperPoseAuthoringSession& Session = ViewModel->GetSession();
	uint32 Signature = HashCombineFast(GetTypeHash(Session.GroupId), GetTypeHash(Session.Examples.Num()));
	for (const FRigMapperPosePair& Example : Session.Examples)
	{
		Signature = HashCombineFast(Signature, FCrc::StrCrc32(*Example.Label));
		Signature = HashCombineFast(Signature, GetTypeHash(Example.CapturedAtUtc.GetTicks()));
		// Everything the row displays: the label above and these value counts.
		Signature = HashCombineFast(Signature, GetTypeHash(Example.Source.Values.Num()));
		Signature = HashCombineFast(Signature, GetTypeHash(Example.TargetReference.Values.Num()));
	}
	return Signature;
}

void SRigMapperPosePairsPanel::RefreshExampleRows()
{
	SeenExamplesSignature = ComputeExamplesSignature();
	ExampleRows.Reset();
	SelectedExample.Reset();
	for (int32 Index = 0; Index < ViewModel->GetSession().Examples.Num(); ++Index)
	{
		ExampleRows.Add(MakeShared<int32>(Index));
	}
	if (ExamplesList)
	{
		ExamplesList->ClearSelection();
		ExamplesList->RequestListRefresh();
	}
}

void SRigMapperPosePairsPanel::RefreshSessionWidgets()
{
	// Inclusion and rule edits also bump the channel revision; keep the example selection unless the examples changed.
	if (ExampleRows.Num() != ViewModel->GetSession().Examples.Num() || ComputeExamplesSignature() != SeenExamplesSignature)
	{
		RefreshExampleRows();
	}
	if (SourceChannels)
	{
		SourceChannels->RefreshChannels();
	}
	if (TargetChannels)
	{
		TargetChannels->RefreshChannels();
	}
}

void SRigMapperPosePairsPanel::SetPage(int32 InPage)
{
	CurrentPage = InPage;
	Pages->SetActiveWidgetIndex(InPage);
}

bool SRigMapperPosePairsPanel::ConfirmDiscard(const FText& InAction)
{
	return FMessageDialog::Open(EAppMsgType::YesNo, InAction) == EAppReturnType::Yes;
}

FString SRigMapperPosePairsPanel::GetSetupError() const
{
	return ViewModel->GetDraftSetupError();
}

FReply SRigMapperPosePairsPanel::StartPosing()
{
	const FString SetupError = GetSetupError();
	if (!SetupError.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(SetupError));
		return FReply::Handled();
	}
	if (ViewModel->IsConfigured() && !ConfirmDiscard(LOCTEXT("ReplaceSession",
		"Rebuild the rig pair and clear its current examples? This does not change graph commits. Save Session first to retain the old session.")))
	{
		return FReply::Handled();
	}
	if (ViewModel->ConfigureFromDrafts())
	{
		// Configure replaces the committed frame; SyncWithViewModel reseeds the draft time and frozen baseline from it.
		SyncWithViewModel();
		SetPage(2);
	}
	else
	{
		// A driver failure after a passing preflight must not collapse back to a footer-only message.
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(ViewModel->GetStatus()));
	}
	return FReply::Handled();
}

FReply SRigMapperPosePairsPanel::ReviewMapping()
{
	bReplaceExistingOutputs = false;
	if (ViewModel->BuildProposal())
	{
		if (!ViewModel->CompareProposal(true))
		{
			return FReply::Handled();
		}
		SetPage(3);
	}
	return FReply::Handled();
}

FReply SRigMapperPosePairsPanel::CommitMapping()
{
	if (ViewModel->CommitProposal(bReplaceExistingOutputs))
	{
		SetPage(2);
	}
	return FReply::Handled();
}

bool SRigMapperPosePairsPanel::SaveSessionDialog(bool* bOutCancelled)
{
	if (bOutCancelled)
	{
		*bOutCancelled = false;
	}
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return false;
	}
	TArray<FString> Filenames;
	const FString Existing = ViewModel->GetSessionFilename();
	const FString Folder = Existing.IsEmpty() ? FPaths::ProjectSavedDir() : FPaths::GetPath(Existing);
	const FString Name = Existing.IsEmpty() ? TEXT("PoseMapping.posepairs.json") : FPaths::GetCleanFilename(Existing);
	if (!DesktopPlatform->SaveFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
		TEXT("Save Pose Pairs Session"), Folder, Name, TEXT("Pose pair sessions (*.json)|*.json"), 0, Filenames)
		|| Filenames.IsEmpty())
	{
		if (bOutCancelled)
		{
			*bOutCancelled = true;
		}
		return false;
	}
	return ViewModel->SaveSession(Filenames[0]);
}

bool SRigMapperPosePairsPanel::LoadSessionDialog()
{
	if (ViewModel->IsDirty() && !ConfirmClose())
	{
		return false;
	}
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return false;
	}
	TArray<FString> Filenames;
	if (!DesktopPlatform->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
		TEXT("Load Pose Pairs Session"), FPaths::ProjectSavedDir(), TEXT(""),
		TEXT("Pose pair sessions (*.json)|*.json"), 0, Filenames) || Filenames.IsEmpty())
	{
		return false;
	}
	if (!ViewModel->LoadSession(Filenames[0]))
	{
		return false;
	}
	// The configuration revision changed: SyncWithViewModel adopts the loaded rig settings as drafts and
	// drops both frozen-pose baselines, now or on the next tick once the button releases mouse capture.
	SyncWithViewModel();
	SetPage(2);
	return true;
}

bool SRigMapperPosePairsPanel::ConfirmClose()
{
	if (!ViewModel->IsDirty())
	{
		return true;
	}
	const EAppReturnType::Type Choice = FMessageDialog::Open(EAppMsgType::YesNoCancel,
		LOCTEXT("UnsavedSession", "Save the Pose Pairs session? Examples are not stored with the RigMapper definition.\n"
			"Yes: Save    No: Discard    Cancel: Keep editing"));
	if (Choice == EAppReturnType::Yes)
	{
		// A cancelled file dialog is not an error; only a failed save says why and blocks the close.
		bool bCancelled = false;
		if (SaveSessionDialog(&bCancelled))
		{
			return true;
		}
		if (!bCancelled)
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(ViewModel->GetStatus()));
		}
		return false;
	}
	return Choice == EAppReturnType::No;
}

FText SRigMapperPosePairsPanel::GetStatusText() const
{
	return UE::RigMapper::PoseWizard::ToSingleLine(ViewModel->GetStatus());
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseAuthoringFramingTest,
	"RigMapper.CrossRig.PoseAuthoring.ViewportFraming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseAuthoringFramingTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseWizard;
	const FBox Bounds(FVector(-25.0, -12.0, 135.0), FVector(45.0, 8.0, 175.0));
	FVector Location(1.0, 2.0, 3.0);
	FVector LookAt(4.0, 5.0, 6.0);
	TestFalse(TEXT("A hidden viewport cannot consume the framing request"),
		CalculateRigFraming(Bounds, FIntPoint::ZeroValue, 90.0f, 10.0f, Location, LookAt));
	TestTrue(TEXT("Hidden viewport leaves camera untouched"), Location.Equals(FVector(1.0, 2.0, 3.0)));
	TestFalse(TEXT("Empty scene cannot be framed"),
		CalculateRigFraming(FBox(ForceInit), FIntPoint(1200, 300), 90.0f, 10.0f, Location, LookAt));
	TestTrue(TEXT("Front camera looks along negative Y"), FrontViewRotation.Vector().Equals(FVector(0.0, -1.0, 0.0)));

	for (const FIntPoint Size : { FIntPoint(1200, 300), FIntPoint(300, 900), FIntPoint(640, 640) })
	{
		TestTrue(TEXT("Visible viewport can be framed"), CalculateRigFraming(Bounds, Size, 90.0f, 10.0f, Location, LookAt));
		TestTrue(TEXT("Off-origin geometry is centered"), LookAt.Equals(Bounds.GetCenter()));
		TestTrue(TEXT("Camera is in front, not behind the rigs"), Location.Y > Bounds.Max.Y);
		TestTrue(TEXT("Camera aims at the geometry center"),
			(LookAt - Location).GetSafeNormal().Equals(FrontViewRotation.Vector()));
		const double AspectRatio = static_cast<double>(Size.X) / Size.Y;
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector Point(
				(Corner & 1) ? Bounds.Max.X : Bounds.Min.X,
				(Corner & 2) ? Bounds.Max.Y : Bounds.Min.Y,
				(Corner & 4) ? Bounds.Max.Z : Bounds.Min.Z);
			const FVector FromCamera = Point - Location;
			const double Depth = FVector::DotProduct(FromCamera, FrontViewRotation.Vector());
			TestTrue(TEXT("All corners clear the near plane"), Depth > 10.0);
			TestTrue(TEXT("All corners fit horizontally with margin"), FMath::Abs(FromCamera.X) / Depth < 0.92);
			TestTrue(TEXT("All corners fit vertically with margin"), FMath::Abs(FromCamera.Z) * AspectRatio / Depth < 0.92);
		}
	}
	CalculateRigFraming(Bounds, FIntPoint(1200, 300), 90.0f, 10.0f, Location, LookAt);
	TestTrue(TEXT("Wide viewport does not multiply a width-dominated sphere by aspect ratio"),
		FVector::Distance(Location, LookAt) < 100.0);
	const FBox TinyBounds(FVector(-0.01), FVector(0.01));
	CalculateRigFraming(TinyBounds, FIntPoint(640, 480), 90.0f, 10.0f, Location, LookAt);
	TestTrue(TEXT("Small rigs remain beyond the near plane"), Location.Y - TinyBounds.Max.Y > 10.0);
	return true;
}
#endif

#undef LOCTEXT_NAMESPACE
