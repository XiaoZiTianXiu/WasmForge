// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserColumnHeader.h"

#include "ChooserEditorStyle.h"
#include "ChooserTableEditor.h"
#include "DetailLayoutBuilder.h"
#include "GraphEditorSettings.h"
#include "ObjectChooserWidgetFactories.h"
#include "SPropertyAccessChainWidget.h"
#include "ScopedTransaction.h"
#include "UObject/FastReferenceCollector.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SScaleBox.h"

#define LOCTEXT_NAMESPACE "ChooserColumnHeader"

namespace UE::ChooserEditor
{
	TSharedRef<SWidget> MakeParameterBindingWidget(const FParameterBindingWidgetArgs& InArgs)
	{
		UObject* TransactionObject = InArgs.TransactionObject;
		const UStruct* ParameterBaseType = InArgs.ParameterBaseType;
		TFunction<const IHasContextClass*()> GetContextOwner = InArgs.GetContextOwner;
		TFunction<void()> BindingChanged = InArgs.BindingChanged;
		const EChooserParameterAccess Access = InArgs.Access;

		TFunction<FInstancedStruct*()> GetParameterSlot = InArgs.GetParameter;
		if (!GetParameterSlot)
		{
			GetParameterSlot = [Parameter = InArgs.Parameter]() { return Parameter; };
		}

		// Resolved on demand, since the parameter instance can change during the header widget lifetime
		auto GetParameter = [GetParameterSlot]() -> FChooserParameterBase*
			{
				FInstancedStruct* ParameterSlot = GetParameterSlot();
				return ParameterSlot ? ParameterSlot->GetMutablePtr<FChooserParameterBase>() : nullptr;
			};

		return SNew(SComboButton)
		.ButtonContent()
		[
			SNew(SHorizontalBox)
			.Clipping(EWidgetClipping::ClipToBounds)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.HeightOverride(16.0f)
				[
					SNew(SImage)
					.Image_Lambda([GetParameter]()
					{
						static FName PropertyIcon(TEXT("Kismet.Tabs.Variables"));

						FName IconName = PropertyIcon;

						if (FChooserParameterBase* InputValue = GetParameter())
						{
							IconName = InputValue->GetIconName();
						}

						return FAppStyle::GetBrush(IconName);
					})
					.ColorAndOpacity_Lambda([GetParameter]()
					{
						if (FChooserParameterBase* InputValue = GetParameter())
						{
							return InputValue->GetIconColor();
						}
						return FLinearColor::Gray;
					})
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4, 0, 0, 0)
			[
				SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.Text_Lambda([GetParameter]()
					{
						if (FChooserParameterBase* InputValue = GetParameter())
						{
							FText DisplayName;
							InputValue->GetDisplayName(DisplayName);
							return DisplayName;
						}
						return LOCTEXT("Bind Input Value", "[None]");
					})
			]
		]
		.ToolTipText_Lambda([GetParameter]()
		{
			bool bHasErrors = false;
			FText ErrorMessage;

			if (FChooserParameterBase* InputValue = GetParameter())
			{
				bHasErrors = InputValue->HasCompileErrors(ErrorMessage);
			}

			return bHasErrors ?  ErrorMessage : LOCTEXT("Select value to Bind", "Select value to Bind");
		})
		.OnGetMenuContent_Lambda([TransactionObject, ParameterBaseType, GetParameterSlot, GetContextOwner, BindingChanged, Access]()
			{
				FMenuBuilder MenuBuilder(true, MakeShared<FUICommandList>());

				if (ParameterBaseType)
				{
					const IHasContextClass* ContextOwner = GetContextOwner ? GetContextOwner() : nullptr;
					FObjectChooserWidgetFactories::CreateParametersMenu(ParameterBaseType, TransactionObject, ContextOwner, GetParameterSlot(), MenuBuilder, BindingChanged, Access);
				}

				return MenuBuilder.MakeWidget();
			});
	}


	TSharedRef<SWidget> MakeColumnHeaderWidget(UChooserTable* Chooser, FChooserColumnBase* Column, const FText& ColumnName,const FText& ColumnTooltip, const FSlateBrush* ColumnIcon, TSharedPtr<SWidget> DebugWidget, FChooserWidgetValueChanged ValueChanged)
	{
		TSharedPtr<SWidget> InputValueWidget = nullptr;
		
		auto GetContainerName = [Chooser, Column]()-> FText
			{
				if (FChooserParameterBase* InputValue = Column->GetInputValue())
				{
					FText ContainerName;
					InputValue->GetContainerName(Chooser, ContainerName);
					return ContainerName;
				}
				return FText();
			};

		// Columns without a primary input either have none at all, or treat their input as optional.
		auto IsUnboundOptionalInput = [Column, GetContainerName]() -> bool
			{
				return !Column->HasPrimaryInput() && GetContainerName().IsEmpty();
			};

		// Why this column's input binding is unhealthy, or empty text when it's fine.
		// Covers two separate failures: we can't tell which Parameter the column reads from, and the bound
		// property no longer compiles.  The second one is what you hit after editing the Parameters out from
		// under an existing binding - the property chain still names a property which no longer exists on the
		// new type - and it isn't visible from the container name alone.
		auto GetBindingError = [Chooser, Column, IsUnboundOptionalInput]() -> FText
			{
				// Checked before compile errors, since a stale message can outlive the binding it came from.
				if (IsUnboundOptionalInput())
				{
					return FText();
				}

				FChooserParameterBase* InputValue = Column->GetInputValue();
				if (InputValue == nullptr)
				{
					return LOCTEXT("NoInputValueError", "This column has no input value bound.");
				}

				// Set by FChooserPropertyBinding::Compile, and cleared on each successful compile.
				FText CompileMessage;
				if (InputValue->HasCompileErrors(CompileMessage))
				{
					return CompileMessage;
				}

				FText ContainerName;
				InputValue->GetContainerName(Chooser, ContainerName);
				if (ContainerName.IsEmpty())
				{
					return LOCTEXT("UnboundContainerError", "This column isn't bound to a valid Parameter.");
				}

				return FText();
			};

		if (Column->HasPrimaryInput())
		{
			FParameterBindingWidgetArgs BindingArgs;
			BindingArgs.TransactionObject = Chooser;
			BindingArgs.ParameterBaseType = Column->GetInputBaseType();
			BindingArgs.Parameter = Column->GetInputValuePtr();
			BindingArgs.GetContextOwner = [Chooser]() -> const IHasContextClass* { return Chooser->GetContextOwner(); };
			BindingArgs.BindingChanged = [Column]() { Column->InputValueChanged(); };
			// An output-only column writes its input value rather than reading it.
			BindingArgs.Access = Column->HasOutputs() && !Column->HasFilters() ? EChooserParameterAccess::Write : EChooserParameterAccess::Read;

			InputValueWidget = MakeParameterBindingWidget(BindingArgs);
		}
	
		TSharedRef<SVerticalBox> ColumnHeaderWidget =
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBorder)
					.ToolTipText(ColumnTooltip)
					.BorderBackgroundColor(FLinearColor(0,0,0,0))
					.Content()
					[
						SNew(SImage).Image(ColumnIcon)
					]
				]
				+ SHorizontalBox::Slot().VAlign(VAlign_Center).FillWidth(1)
				[
					SNew(STextBlock)
						.Margin(FMargin(5, 0, 0, 0))
						.Text(ColumnName)
						.ToolTipText(ColumnTooltip)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.ToolTipText(LOCTEXT("ToggleDisableTooltip","Toggle disable this column.  Disabled columns will not be evaluated and will be stripped from cooked data."))
					.ButtonStyle(FAppStyle::Get(), "NoBorder")
					.OnClicked_Lambda([Column, Chooser]()
					{
						FScopedTransaction Transaction(LOCTEXT("Toggle Disable Column", "Toggle Disable Column"));
						Chooser->Modify();
						Column->bDisabled = !Column->bDisabled;
						Chooser->PostEditChange();
						return FReply::Handled();
					})
					.Content()
					[
						SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.Visible"))
								.Visibility_Lambda([Column]() { return Column->bDisabled ? EVisibility::Hidden : EVisibility::Visible; })
							]
							+ SOverlay::Slot()
							[
								SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.Hidden"))
								.Visibility_Lambda([Column]() { return Column->bDisabled ? EVisibility::Visible : EVisibility::Hidden; })
							]
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SBorder)
							.BorderBackgroundColor(FLinearColor(0, 0, 0, 0))
							.Visibility_Lambda([IsUnboundOptionalInput]()
							{
								return IsUnboundOptionalInput() ? EVisibility::Collapsed : EVisibility::Visible;
							})
							.ToolTipText_Lambda([GetBindingError]()
							{
								const FText BindingError = GetBindingError();
								return BindingError.IsEmpty()
									? LOCTEXT("BindingOkTooltip", "This column's input is bound and compiles.")
									: BindingError;
							})
							.Content()
							[
								SNew(SImage)
									.Image_Lambda([GetBindingError]()
									{
										return GetBindingError().IsEmpty() ? FAppStyle::Get().GetBrush("Icons.Check") : FAppStyle::Get().GetBrush("Icons.Warning");
									})
									.ColorAndOpacity_Lambda([GetBindingError]()
									{
										return GetBindingError().IsEmpty()
											? FSlateColor(FLinearColor::Green)
											: FSlateColor(FLinearColor::Red);
									})
							]
					]
				+ SHorizontalBox::Slot().VAlign(VAlign_Center).FillWidth(1)
					[
						SNew(SScaleBox)
							.Stretch(EStretch::ScaleToFitX)
							.StretchDirection(EStretchDirection::DownOnly)
							.HAlign(EHorizontalAlignment::HAlign_Left)
							[
								SNew(STextBlock)
									.Margin(FMargin(5, 0, 0, 0))
									.Text_Lambda([GetContainerName, IsUnboundOptionalInput]()
										{
											if (IsUnboundOptionalInput())
											{
												return FText::GetEmpty();
											}
											FText ContainerName = GetContainerName();
											return ContainerName.IsEmpty() ? LOCTEXT("Unbounded Struct Type", "[Unbound]") : ContainerName;
										})
									.TextStyle(FAppStyle::Get(), "SmallText")
							]
					]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				InputValueWidget ? InputValueWidget.ToSharedRef() : SNullWidget::NullWidget
			];
		
		if (DebugWidget.IsValid())
		{
			ColumnHeaderWidget->AddSlot().AutoHeight()
			[
				SNew(SBorder)
					.BorderBackgroundColor(FLinearColor(0,0,0,0))
					.Padding(FMargin(0,5,0,0))
					.Content()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SBorder)
							.ToolTipText(LOCTEXT("DebugTooltip","Debug Value: This value either comes from the attached debug target, or is manually entered.  It is used to colorize the column cells based on how they would evaulate for the given input."))
							.BorderBackgroundColor(FLinearColor(0,0,0,0))
							.Content()
							[
								SNew(SImage).Image(FAppStyle::Get().GetBrush("Debug"))
							]
						]
						+ SHorizontalBox::Slot().FillWidth(1)
						[
							DebugWidget.ToSharedRef()
						]
					]
			];
		}

		return ColumnHeaderWidget;
	}
	
}

#undef LOCTEXT_NAMESPACE
