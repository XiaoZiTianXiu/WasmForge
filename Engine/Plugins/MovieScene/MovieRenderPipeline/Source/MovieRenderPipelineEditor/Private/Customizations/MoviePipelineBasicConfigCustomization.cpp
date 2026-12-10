// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/MoviePipelineBasicConfigCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Graph/MovieRenderGraphEditorSettings.h"
#include "Graph/Nodes/MovieGraphFileOutputNode.h"
#include "Graph/Nodes/MovieGraphPathTracerPassNode.h"
#include "IDetailGroup.h"
#include "MoviePipelineBasicConfig.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

// Note: this static_assert needs to be done in the customization rather than where EMoviePipelineBasicDenoiserType is defined because it's
// defined in a module that cannot access EMovieGraphPathTracerDenoiserType.
static_assert(
	static_cast<uint8>(EMoviePipelineBasicDenoiserType::Spatial) == static_cast<uint8>(EMovieGraphPathTracerDenoiserType::Spatial)
	&& static_cast<uint8>(EMoviePipelineBasicDenoiserType::Temporal) == static_cast<uint8>(EMovieGraphPathTracerDenoiserType::Temporal),
	"EMoviePipelineBasicDenoiserType must match EMovieGraphPathTracerDenoiserType");

#define LOCTEXT_NAMESPACE "MoviePipelineBasicConfigCustomization"

namespace UE::MovieRenderPipelineEditor::Private
{
namespace
{
void NotifyBasicConfigModified(UMoviePipelineBasicConfig* InConfig)
{
	if (InConfig)
	{
		InConfig->PostEditChange();
	}
}

const TArray<FSoftClassPath>& GetVisibleBasicConfigOutputTypes(const UMovieRenderGraphEditorSettings* InSettings, const EMoviePipelineBasicConfigCustomizationContext InContext)
{
	return InContext == EMoviePipelineBasicConfigCustomizationContext::QuickRender
		? InSettings->VisibleQuickRenderBasicConfigOutputTypes
		: InSettings->VisibleBasicConfigOutputTypes;
}

TArray<FSoftClassPath>& GetVisibleBasicConfigOutputTypes(UMovieRenderGraphEditorSettings* InSettings, const EMoviePipelineBasicConfigCustomizationContext InContext)
{
	return InContext == EMoviePipelineBasicConfigCustomizationContext::QuickRender
		? InSettings->VisibleQuickRenderBasicConfigOutputTypes
		: InSettings->VisibleBasicConfigOutputTypes;
}

bool GetShowBurnInForBasicConfig(const UMovieRenderGraphEditorSettings* InSettings, const EMoviePipelineBasicConfigCustomizationContext InContext)
{
	return InContext == EMoviePipelineBasicConfigCustomizationContext::QuickRender
		? InSettings->bShowBurnInForQuickRenderBasicConfig
		: InSettings->bShowBurnInForBasicConfig;
}

void ToggleShowBurnInForBasicConfig(UMovieRenderGraphEditorSettings* InSettings, const EMoviePipelineBasicConfigCustomizationContext InContext)
{
	bool& bShowBurnIn = InContext == EMoviePipelineBasicConfigCustomizationContext::QuickRender
		? InSettings->bShowBurnInForQuickRenderBasicConfig
		: InSettings->bShowBurnInForBasicConfig;
	bShowBurnIn = !bShowBurnIn;
}

struct FToggleButtonDef
{
	FText Label;
	bool* Value;
	// Optional: called when the user tries to uncheck this button. Return false to prevent unchecking.
	// Use this for cross-button constraints (e.g. "at least one renderer must be active").
	TFunction<bool()> CanUncheck;
};

/**
 * Adds a row of toggle-style checkboxes to a detail category.
 * When InGetRowOverride is set (shot mode), a single override checkbox appears in the name column
 * controlling the whole row — all buttons and the row label are disabled when the override is off.
 */
void AddToggleButtonRow(
	IDetailCategoryBuilder& InCategory,
	UMoviePipelineBasicConfig* InConfig,
	const FText& InFilterText,
	const FText& InRowLabel,
	TArrayView<const FToggleButtonDef> InButtons,
	TFunction<bool()> InGetRowOverride = {},
	TFunction<void(bool)> InSetRowOverride = {})
{
	const bool bHasRowOverride = !!InGetRowOverride;

	// When a row override is present, all buttons and the label are enabled only when the override is active.
	TAttribute<bool> RowEnabled = bHasRowOverride
		? TAttribute<bool>::CreateLambda([InGetRowOverride]() { return InGetRowOverride(); })
		: TAttribute<bool>(true);

	TSharedRef<SHorizontalBox> ButtonBox = SNew(SHorizontalBox);
	for (const FToggleButtonDef& Button : InButtons)
	{
		bool* BoolPtr = Button.Value;
		TFunction<bool()> CanUncheck = Button.CanUncheck;
		ButtonBox->AddSlot()
			.AutoWidth()
			.Padding(0, 0, 5, 0)
			[
				SNew(SCheckBox)
				.Style(FAppStyle::Get(), "DetailsView.SectionButton")
				.IsEnabled(RowEnabled)
				.IsChecked_Lambda([BoolPtr]()
				{
					return *BoolPtr ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([InConfig, BoolPtr, CanUncheck](ECheckBoxState NewState)
				{
					if (NewState == ECheckBoxState::Unchecked && CanUncheck && !CanUncheck())
					{
						return;
					}
					InConfig->Modify();
					*BoolPtr = (NewState == ECheckBoxState::Checked);
					NotifyBasicConfigModified(InConfig);
				})
				[
					SNew(STextBlock)
					.TextStyle(FAppStyle::Get(), "SmallText")
					.Text(Button.Label)
				]
			];
	}

	InCategory.AddCustomRow(InFilterText)
		.NameContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(-2, 0, 2, 0)
			[
				// Single override toggle for the whole row — visible in shot mode only.
				SNew(SCheckBox)
				.Visibility(bHasRowOverride ? EVisibility::Visible : EVisibility::Collapsed)
				.IsChecked_Lambda([bHasRowOverride, InGetRowOverride]()
				{
					return (bHasRowOverride && InGetRowOverride())
						? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([InConfig, bHasRowOverride, InSetRowOverride](ECheckBoxState NewState)
				{
					if (bHasRowOverride)
					{
						InConfig->Modify();
						InSetRowOverride(NewState == ECheckBoxState::Checked);
						NotifyBasicConfigModified(InConfig);
					}
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(InRowLabel)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.IsEnabled(RowEnabled)
			]
		]
		.ValueContent()
		[ ButtonBox ];
}

/**
 * Wires an inline override toggle to a property row for shots.
 * For primary jobs (bIsShot == false) this is a no-op -- all properties are always editable.
 */
void OptionallyAddShotInlineEditCondition(
	IDetailPropertyRow* InRow,
	UMoviePipelineBasicConfig* InConfig,
	const bool bIsShot,
	TFunction<bool()> InGetFlag,
	TFunction<void(bool)> InSetFlag)
{
	if (!bIsShot || !InRow)
	{
		return;
	}

	InRow->EditCondition(
		TAttribute<bool>::CreateLambda([InGetFlag]() -> bool
		{
			return InGetFlag();
		}),
		FOnBooleanValueChanged::CreateLambda([InConfig, InSetFlag](const bool bNew)
		{
			InConfig->Modify();
			InSetFlag(bNew);
			NotifyBasicConfigModified(InConfig);
		})
	);
}
}

void AddBasicConfigOutputTypeProperties(
	IDetailLayoutBuilder& InDetailBuilder,
	UMoviePipelineBasicConfig* InActiveConfig,
	const bool bIsShot,
	const bool bShowFrameRangeProperties,
	const EMoviePipelineBasicConfigCustomizationContext InContext)
{
	const TArray<UObject*> ActiveConfigObjects = { InActiveConfig };

	IDetailCategoryBuilder& OutputCategory = InDetailBuilder.EditCategory(
		"Output", LOCTEXT("OutputCategory", "Output"));
	OptionallyAddShotInlineEditCondition(
		OutputCategory.AddExternalObjectProperty(ActiveConfigObjects, GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, OutputDirectory)),
		InActiveConfig, bIsShot,
		[InActiveConfig]{ return !!InActiveConfig->bOverride_OutputDirectory; },
		[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_OutputDirectory = bNewValue; });
	OptionallyAddShotInlineEditCondition(
		OutputCategory.AddExternalObjectProperty(ActiveConfigObjects, GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, FileNameFormat)),
		InActiveConfig, bIsShot,
		[InActiveConfig]{ return !!InActiveConfig->bOverride_FileNameFormat; },
		[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_FileNameFormat = bNewValue; });
	OptionallyAddShotInlineEditCondition(
		OutputCategory.AddExternalObjectProperty(ActiveConfigObjects, GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, OutputResolution)),
		InActiveConfig, bIsShot,
		[InActiveConfig]{ return !!InActiveConfig->bOverride_OutputResolution; },
		[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_OutputResolution = bNewValue; });

	// Custom Start/End Frame cannot be configured at the shot level
	if (!bIsShot && bShowFrameRangeProperties)
	{
		OutputCategory.AddExternalObjectProperty(ActiveConfigObjects, GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, CustomStartFrame));
		OutputCategory.AddExternalObjectProperty(ActiveConfigObjects, GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, CustomEndFrame));
	}

	// Discover ALL output node classes that opt in to Basic config via GetBasicConfigShortDisplayName()
	auto IsValidBasicConfigOutputType = [](const UClass* Class) -> bool
	{
		if (Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_Hidden | CLASS_HideDropDown))
		{
			return false;
		}
		const UMovieGraphFileOutputNode* CDO = Cast<UMovieGraphFileOutputNode>(Class->GetDefaultObject());
		return CDO && CDO->CanBeAddedByUser() && !CDO->GetBasicConfigShortDisplayName().IsEmpty();
	};

	auto SortByDisplayName = [](const UClass& A, const UClass& B)
	{
		const UMovieGraphFileOutputNode* CDOA = CastChecked<UMovieGraphFileOutputNode>(A.GetDefaultObject());
		const UMovieGraphFileOutputNode* CDOB = CastChecked<UMovieGraphFileOutputNode>(B.GetDefaultObject());
		return CDOA->GetBasicConfigShortDisplayName().CompareTo(CDOB->GetBasicConfigShortDisplayName()) < 0;
	};

	TArray<UClass*> AllOutputNodeClasses;
	GetDerivedClasses(UMovieGraphFileOutputNode::StaticClass(), AllOutputNodeClasses, /*bRecursive=*/ true);
	AllOutputNodeClasses.RemoveAll([&IsValidBasicConfigOutputType](const UClass* Class) { return !IsValidBasicConfigOutputType(Class); });
	AllOutputNodeClasses.Sort(SortByDisplayName);

	// For shots: output type buttons are enabled only when the override flag is active.
	const TAttribute<bool> OutputTypeEnabled = bIsShot
		? TAttribute<bool>::CreateLambda([InActiveConfig]() { return !!InActiveConfig->bOverride_EnabledOutputTypes; })
		: TAttribute<bool>(true);

	// Create buttons for ALL output types; bind visibility to editor settings so
	// the gear menu can show/hide them without rebuilding the details panel.
	const TSharedRef<SWrapBox> OutputButtonBox = SNew(SWrapBox)
		// Avoid an over-wrapped first prepass before UseAllottedSize has ticked in virtualized details views.
		.PreferredSize(2000.f)
		.UseAllottedSize(true);
	for (const UClass* OutputClass : AllOutputNodeClasses)
	{
		TSoftClassPtr<UMovieGraphFileOutputNode> SoftClassPtr(OutputClass);
		FSoftClassPath ClassPath(OutputClass);
		const UMovieGraphFileOutputNode* OutputNodeCDO = CastChecked<UMovieGraphFileOutputNode>(OutputClass->GetDefaultObject());
		FText ButtonLabel = OutputNodeCDO->GetBasicConfigShortDisplayName();

		OutputButtonBox->AddSlot()
			.Padding(0, 0, 5, 2)
			[
				SNew(SCheckBox)
				.Visibility_Lambda([ClassPath, InContext]()
				{
					const UMovieRenderGraphEditorSettings* Settings = GetDefault<UMovieRenderGraphEditorSettings>();
					return GetVisibleBasicConfigOutputTypes(Settings, InContext).Contains(ClassPath)
						? EVisibility::Visible : EVisibility::Collapsed;
				})
				.Style(FAppStyle::Get(), "DetailsView.SectionButton")
				.IsEnabled(OutputTypeEnabled)
				.IsChecked_Lambda([InActiveConfig, SoftClassPtr]()
				{
					return InActiveConfig->EnabledOutputTypes.Contains(SoftClassPtr)
						? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([InActiveConfig, SoftClassPtr](ECheckBoxState NewState)
				{
					if (NewState == ECheckBoxState::Unchecked && InActiveConfig->EnabledOutputTypes.Num() <= 1)
					{
						return;
					}
					InActiveConfig->Modify();
					if (NewState == ECheckBoxState::Checked)
					{
						InActiveConfig->EnabledOutputTypes.AddUnique(SoftClassPtr);
					}
					else
					{
						InActiveConfig->EnabledOutputTypes.Remove(SoftClassPtr);
					}
					NotifyBasicConfigModified(InActiveConfig);
				})
				[
					SNew(STextBlock)
					.TextStyle(FAppStyle::Get(), "SmallText")
					.Text(ButtonLabel)
				]
			];
	}

	// Gear menu for controlling which output types are visible and burn-in visibility.
	// All changes take effect immediately via visibility bindings.
	const TSharedRef<SComboButton> OutputTypeGearMenu = SNew(SComboButton)
		.HasDownArrow(false)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnGetMenuContent_Lambda([InActiveConfig, AllOutputNodeClasses, InContext]() -> TSharedRef<SWidget>
		{
			FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection=*/ false, nullptr);
			UMovieRenderGraphEditorSettings* MutableSettings = GetMutableDefault<UMovieRenderGraphEditorSettings>();

			MenuBuilder.BeginSection(NAME_None, LOCTEXT("BasicOutputTypesSection", "Basic Output Types"));
			for (const UClass* OutputClass : AllOutputNodeClasses)
			{
				FSoftClassPath ClassPath(OutputClass);
				const UMovieGraphFileOutputNode* OutputNodeCDO = CastChecked<UMovieGraphFileOutputNode>(OutputClass->GetDefaultObject());
				FText Label = OutputNodeCDO->GetBasicConfigShortDisplayName();

				MenuBuilder.AddMenuEntry(
					Label,
					FText::GetEmpty(),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([MutableSettings, ClassPath, InActiveConfig, InContext]()
						{
							TArray<FSoftClassPath>& MutableVisibleOutputTypes = GetVisibleBasicConfigOutputTypes(MutableSettings, InContext);
							if (MutableVisibleOutputTypes.Contains(ClassPath))
							{
								// Don't allow hiding the last enabled output type
								const TSoftClassPtr<UMovieGraphFileOutputNode> SoftPtr(ClassPath);
								if (InActiveConfig->EnabledOutputTypes.Contains(SoftPtr) && InActiveConfig->EnabledOutputTypes.Num() <= 1)
								{
									return;
								}
								
								MutableVisibleOutputTypes.Remove(ClassPath);
								
								// Remove from EnabledOutputTypes to prevent phantom graph nodes
								InActiveConfig->Modify();
								InActiveConfig->EnabledOutputTypes.Remove(SoftPtr);
								NotifyBasicConfigModified(InActiveConfig);
							}
							else
							{
								MutableVisibleOutputTypes.AddUnique(ClassPath);
							}
							
							MutableSettings->SaveConfig();
						}),
						FCanExecuteAction(),
						FIsActionChecked::CreateLambda([MutableSettings, ClassPath, InContext]()
						{
							return GetVisibleBasicConfigOutputTypes(MutableSettings, InContext).Contains(ClassPath);
						})
					),
					NAME_None,
					EUserInterfaceActionType::ToggleButton
				);
			}
			MenuBuilder.EndSection();

			MenuBuilder.AddSeparator();

			MenuBuilder.BeginSection(NAME_None);
			MenuBuilder.AddMenuEntry(
				LOCTEXT("BurnInClassMenu", "Burn In Class"),
				LOCTEXT("BurnInClassMenuTooltip", "Show the Burn In Class property in Basic Config"),
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateLambda([MutableSettings, InContext]()
					{
						ToggleShowBurnInForBasicConfig(MutableSettings, InContext);
						MutableSettings->SaveConfig();
					}),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([MutableSettings, InContext]()
					{
						return GetShowBurnInForBasicConfig(MutableSettings, InContext);
					})
				),
				NAME_None,
				EUserInterfaceActionType::ToggleButton
			);
			MenuBuilder.EndSection();

			return MenuBuilder.MakeWidget();
		})
		.ButtonContent()
		[
			SNew(SImage)
			.Image(FAppStyle::Get().GetBrush("Icons.Settings"))
			.DesiredSizeOverride(FVector2D(16.f, 16.f))
			.ColorAndOpacity(FSlateColor::UseForeground())
		];

	OutputCategory.AddCustomRow(LOCTEXT("OutputTypeFilter", "Output Type"))
		.NameContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(-2, 0, 2, 0)
			[
				// Override toggle — visible only in shot mode
				SNew(SCheckBox)
				.Visibility(bIsShot ? EVisibility::Visible : EVisibility::Collapsed)
				.IsChecked_Lambda([InActiveConfig]()
				{
					return InActiveConfig->bOverride_EnabledOutputTypes
						? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([InActiveConfig](const ECheckBoxState NewState)
				{
					InActiveConfig->Modify();
					InActiveConfig->bOverride_EnabledOutputTypes = (NewState == ECheckBoxState::Checked) ? 1 : 0;
					NotifyBasicConfigModified(InActiveConfig);
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("OutputTypeLabel", "Output Type"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.IsEnabled(OutputTypeEnabled)
			]
		]
		.ValueContent()
		.HAlign(HAlign_Fill)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				OutputButtonBox
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4, 0, 0, 0)
			[
				OutputTypeGearMenu
			]
		];

	// BurnInClass row — always created, visibility bound to editor settings
	if (IDetailPropertyRow* BurnInRow = OutputCategory.AddExternalObjectProperty(ActiveConfigObjects,
		GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, BurnInClass)))
	{
		BurnInRow->Visibility(TAttribute<EVisibility>::CreateLambda([InContext]()
		{
			const UMovieRenderGraphEditorSettings* Settings = GetDefault<UMovieRenderGraphEditorSettings>();
			return GetShowBurnInForBasicConfig(Settings, InContext) ? EVisibility::Visible : EVisibility::Collapsed;
		}));
		OptionallyAddShotInlineEditCondition(BurnInRow, InActiveConfig, bIsShot,
			[InActiveConfig]{ return !!InActiveConfig->bOverride_BurnInClass; },
			[InActiveConfig](const bool bInNewValue){ InActiveConfig->bOverride_BurnInClass = bInNewValue; });
	}
}

void AddBasicConfigRenderingProperties(
	IDetailLayoutBuilder& InDetailBuilder,
	UMoviePipelineBasicConfig* InActiveConfig,
	const bool bIsShot)
{
	const TArray<UObject*> ActiveConfigObjects = { InActiveConfig };

	IDetailCategoryBuilder& RenderingCategory = InDetailBuilder.EditCategory(
		"Rendering", LOCTEXT("RenderingCategory", "Rendering"));
	RenderingCategory.SetShowAdvanced(false);

	// Renderer toggle row -- for shots, a single row-level override checkbox controls
	// both renderer flags together (renderer choice is a single setting, not two independent ones).
	const FToggleButtonDef RendererButtons[] = {
		{ LOCTEXT("DeferredToggle", "Deferred"), &InActiveConfig->bUseDeferredRenderer,
			[InActiveConfig]{ return !!InActiveConfig->bUsePathTracedRenderer; } },
		{ LOCTEXT("PathTracedToggle", "Path Traced"), &InActiveConfig->bUsePathTracedRenderer,
			[InActiveConfig]{ return !!InActiveConfig->bUseDeferredRenderer; } },
	};
	AddToggleButtonRow(RenderingCategory, InActiveConfig,
		LOCTEXT("RendererFilter", "Renderer"),
		LOCTEXT("RendererLabel", "Renderer"),
		RendererButtons,
		// Row override: enabled in shot mode, controlling both renderer flags together.
		bIsShot
			? TFunction<bool()>([InActiveConfig]{ return !!InActiveConfig->bOverride_bUseDeferredRenderer; })
			: TFunction<bool()>{},
		bIsShot
			? TFunction<void(bool)>([InActiveConfig](const bool bNewValue)
				{
					InActiveConfig->bOverride_bUseDeferredRenderer = bNewValue;
					InActiveConfig->bOverride_bUsePathTracedRenderer = bNewValue;
				})
			: TFunction<void(bool)>{});

	// Properties that apply to all renderers
	OptionallyAddShotInlineEditCondition(
		RenderingCategory.AddExternalObjectProperty(ActiveConfigObjects,
			GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, NumWarmUpFrames)),
		InActiveConfig, bIsShot,
		[InActiveConfig]{ return !!InActiveConfig->bOverride_NumWarmUpFrames; },
		[InActiveConfig](bool v){ InActiveConfig->bOverride_NumWarmUpFrames = v; });
	OptionallyAddShotInlineEditCondition(
		RenderingCategory.AddExternalObjectProperty(ActiveConfigObjects,
			GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, TemporalSampleCount)),
		InActiveConfig, bIsShot,
		[InActiveConfig]{ return !!InActiveConfig->bOverride_TemporalSampleCount; },
		[InActiveConfig](bool v){ InActiveConfig->bOverride_TemporalSampleCount = v; });

	// Always create both renderer sub-groups; bind visibility so toggling is immediate without a full panel refresh.
	const TAttribute<EVisibility> DeferredVisibility = TAttribute<EVisibility>::CreateLambda([InActiveConfig]()
	{
		return InActiveConfig->bUseDeferredRenderer ? EVisibility::Visible : EVisibility::Collapsed;
	});
	const TAttribute<EVisibility> PathTracedVisibility = TAttribute<EVisibility>::CreateLambda([InActiveConfig]()
	{
		return InActiveConfig->bUsePathTracedRenderer ? EVisibility::Visible : EVisibility::Collapsed;
	});

	{
		IDetailGroup& DeferredGroup = RenderingCategory.AddGroup("DeferredRenderer",
			LOCTEXT("DeferredRendererGroup", "Deferred Renderer"), /*bForAdvanced=*/ false, /*bStartExpanded=*/ true);
		DeferredGroup.HeaderRow()
			.Visibility(DeferredVisibility)
			.NameContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(LOCTEXT("DeferredRendererGroup", "Deferred Renderer"))
			];
		{
			IDetailPropertyRow& DeferredSpatialRow = DeferredGroup.AddExternalObjectProperty(ActiveConfigObjects,
				GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, DeferredSpatialSampleCount), EPropertyLocation::Default, FAddPropertyParams());
			DeferredSpatialRow.Visibility(DeferredVisibility);
			OptionallyAddShotInlineEditCondition(&DeferredSpatialRow, InActiveConfig, bIsShot,
				[InActiveConfig]{ return !!InActiveConfig->bOverride_DeferredSpatialSampleCount; },
				[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_DeferredSpatialSampleCount = bNewValue; });
		}
		{
			IDetailPropertyRow& DeferredAntiAliasingRow = DeferredGroup.AddExternalObjectProperty(ActiveConfigObjects,
				GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, DeferredAntiAliasingMethod), EPropertyLocation::Default, FAddPropertyParams());
			DeferredAntiAliasingRow.Visibility(DeferredVisibility);
			OptionallyAddShotInlineEditCondition(&DeferredAntiAliasingRow, InActiveConfig, bIsShot,
				[InActiveConfig]{ return !!InActiveConfig->bOverride_DeferredAntiAliasingMethod; },
				[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_DeferredAntiAliasingMethod = bNewValue; });
		}
	}

	{
		IDetailGroup& PathTracedGroup = RenderingCategory.AddGroup("PathTracedRenderer",
			LOCTEXT("PathTracedRendererGroup", "Path Traced Renderer"), /*bForAdvanced=*/ false, /*bStartExpanded=*/ true);
		PathTracedGroup.HeaderRow()
			.Visibility(PathTracedVisibility)
			.NameContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(LOCTEXT("PathTracedRendererGroup", "Path Traced Renderer"))
			];
		{
			IDetailPropertyRow& PathTracerSpatialRow = PathTracedGroup.AddExternalObjectProperty(ActiveConfigObjects,
				GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, PathTracedSpatialSampleCount), EPropertyLocation::Default, FAddPropertyParams());
			PathTracerSpatialRow.Visibility(PathTracedVisibility);
			OptionallyAddShotInlineEditCondition(&PathTracerSpatialRow, InActiveConfig, bIsShot,
				[InActiveConfig]{ return !!InActiveConfig->bOverride_PathTracedSpatialSampleCount; },
				[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_PathTracedSpatialSampleCount = bNewValue; });
		}
		{
			IDetailPropertyRow& PathTracerDenoiserRow = PathTracedGroup.AddExternalObjectProperty(ActiveConfigObjects,
				GET_MEMBER_NAME_CHECKED(UMoviePipelineBasicConfig, PathTracedDenoiserType), EPropertyLocation::Default, FAddPropertyParams());
			PathTracerDenoiserRow.Visibility(PathTracedVisibility);
			OptionallyAddShotInlineEditCondition(&PathTracerDenoiserRow, InActiveConfig, bIsShot,
				[InActiveConfig]{ return !!InActiveConfig->bOverride_PathTracedDenoiserType; },
				[InActiveConfig](const bool bNewValue){ InActiveConfig->bOverride_PathTracedDenoiserType = bNewValue; });
		}
	}
}

void AddBasicConfigProperties(IDetailLayoutBuilder& InDetailBuilder, UMoviePipelineBasicConfig* InActiveConfig, const bool bIsShot, const bool bShowFrameRangeProperties, const EMoviePipelineBasicConfigCustomizationContext InContext)
{
	AddBasicConfigOutputTypeProperties(InDetailBuilder, InActiveConfig, bIsShot, bShowFrameRangeProperties, InContext);
	AddBasicConfigRenderingProperties(InDetailBuilder, InActiveConfig, bIsShot);
}
}

#undef LOCTEXT_NAMESPACE
