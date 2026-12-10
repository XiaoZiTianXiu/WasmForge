// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDatePicker.h"
#include "Widgets/Input/SComboBox.h"
#include "Styling/StyleColors.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlWidgets"

/**
 * Construct this widget
 *
 * @param	InArgs	The declaration data for this widget
 */
void SDatePicker::Construct(const SDatePicker::FArguments& InArgs)
{
	OnDateSelectedDelegate = InArgs._OnDateSelected;
	OnDateSelectedEndOfDayDelegate = InArgs._OnDateSelectedEndOfDay;

	ComboBoxWidgetStyle = FAppStyle::Get().GetWidgetStyle<FComboBoxStyle>("ComboBox");

	// Set up the Date combo boxes
	bool bYearSet = false;
	for (int32 year = InArgs._MaxDate.GetYear(); year >= InArgs._MinDate.GetYear(); year--)
	{
		YearsOptions.Add(MakeShareable(new FComboNumberType(year)));
		if (year == InArgs._InitialDate.GetYear())
		{
			CurrentYear = YearsOptions.Last();
			bYearSet = true;
		}
	}

	if (!bYearSet)
	{
		CurrentYear = YearsOptions[0];
	}

	bool bMonthSet = false;
	for (int32 month = 1; month <= 12; month++)
	{
		MonthsOptions.Add(MakeShareable(new FComboNumberType(month)));
		if (month == InArgs._InitialDate.GetMonth())
		{
			CurrentMonth = MonthsOptions.Last();
			bMonthSet = true;
		}
	}

	if (!bMonthSet)
	{
		CurrentMonth = MonthsOptions[0];
	}

	GenerateDaysOptions();

	CurrentDay = DaysOptions[0];

	for (int i = 0; i < DaysOptions.Num(); i++)
	{
		if (*DaysOptions[i] == InArgs._InitialDate.GetDay())
		{
			CurrentDay = DaysOptions[i];
		}
	}

	DaysCombo = SNew(SComboBox<FComboItemType>)
		.ComboBoxStyle(&ComboBoxWidgetStyle)
		.OptionsSource(&DaysOptions)
		.InitiallySelectedItem(CurrentDay)
		.OnGenerateWidget(this, &SDatePicker::GenerateWidget)
		.OnSelectionChanged_Lambda([this](FComboItemType InDay, ESelectInfo::Type InSelectType)
		{
			CurrentDay = InDay;
			TriggerDateSelected();
		})
		[
			SNew(STextBlock)
			.Text_Lambda([this] { return GetItemLabel(CurrentDay); })
		];

	MonthsCombo = SNew(SComboBox<FComboItemType>)
		.ComboBoxStyle(&ComboBoxWidgetStyle)
		.OptionsSource(&MonthsOptions)
		.InitiallySelectedItem(CurrentMonth)
		.OnGenerateWidget(this, &SDatePicker::GenerateWidget)
		.OnSelectionChanged_Lambda([this](FComboItemType InMonth, ESelectInfo::Type InSelectType)
		{
			CurrentMonth = InMonth;
			GenerateDaysOptions();
			TriggerDateSelected();
		})
		[
			SNew(STextBlock)
			.Text_Lambda([this] { return GetItemLabel(CurrentMonth); })
		];

	YearsCombo = SNew(SComboBox<FComboItemType>)
		.ComboBoxStyle(&ComboBoxWidgetStyle)
		.OptionsSource(&YearsOptions)
		.InitiallySelectedItem(CurrentYear)
		.OnGenerateWidget(this, &SDatePicker::GenerateWidget)
		.OnSelectionChanged_Lambda([this](FComboItemType InYear, ESelectInfo::Type InSelectType)
		{
			CurrentYear = InYear;
			GenerateDaysOptions();
			TriggerDateSelected();
		})
		[
			SNew(STextBlock)
			.Text_Lambda([this] { return GetItemLabel(CurrentYear); })
		];

	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot() // Year
			.AutoWidth()
			.Padding(4.f, 2.f, 0.f, 2.f)
			.VAlign(VAlign_Center)
			[
				YearsCombo.ToSharedRef()
			]
			+ SHorizontalBox::Slot() // Month
			.AutoWidth()
			.Padding(0.f, 2.f, 0.f, 2.f)
			.VAlign(VAlign_Center)
			[
				MonthsCombo.ToSharedRef()
			]
			+ SHorizontalBox::Slot() // Day
			.AutoWidth()
			.Padding(0.f, 2.f, 4.f, 2.f)
			.VAlign(VAlign_Center)
			[
				DaysCombo.ToSharedRef()
			]
		]
	];
}

TSharedRef<SWidget> SDatePicker::GenerateWidget(FComboItemType Item)
{
	return SNew(STextBlock)
		.Text(FText::FromString(FString::Printf(TEXT("%02d"), *Item)));
}

FText SDatePicker::GetItemLabel(FComboItemType Item) const
{
	if (Item.IsValid())
	{
		return FText::FromString(FString::Printf(TEXT("%02d"), *Item));
	}

	return LOCTEXT("InvalidComboEntryText", "<<Invalid option>>");
}

void SDatePicker::GenerateDaysOptions()
{
	DaysOptions.Empty();

	FComboNumberType NumDays = FDateTime::DaysInMonth(*CurrentYear, *CurrentMonth);
	bool bDaySet = false;
	for (FComboNumberType day = 1; day <= NumDays; day++)
	{
		DaysOptions.Add(MakeShareable(new FComboNumberType(day)));
		if (CurrentDay.IsValid() && day == *CurrentDay)
		{
			CurrentDay = DaysOptions.Last();
			bDaySet = true;
		}
	}

	if (!bDaySet)
	{
		CurrentDay = DaysOptions[0];
	}

	if (DaysCombo.IsValid())
	{
		DaysCombo->SetSelectedItem(CurrentDay);
	}
}

void SDatePicker::GetSelectedDate(FDateTime& OutDate, bool InSelectEndOfDay = false)
{
	OutDate = FDateTime(*CurrentYear, *CurrentMonth, *CurrentDay,
		InSelectEndOfDay ? 23 : 0, InSelectEndOfDay ? 59 : 0, InSelectEndOfDay ? 59 : 0, InSelectEndOfDay ? 999 : 0);
}

void SDatePicker::SetSelectedDate(FDateTime& InDate)
{
	CurrentYear = *YearsOptions.FindByPredicate([InDate](FComboItemType Item) { return *Item == InDate.GetYear(); });
	CurrentMonth = *MonthsOptions.FindByPredicate([InDate](FComboItemType Item) { return *Item == InDate.GetMonth(); });
	GenerateDaysOptions();
	CurrentDay = *DaysOptions.FindByPredicate([InDate](FComboItemType Item) { return *Item == InDate.GetDay(); });

	YearsCombo->SetSelectedItem(CurrentYear);
	MonthsCombo->SetSelectedItem(CurrentMonth);
	DaysCombo->SetSelectedItem(CurrentDay);

	TriggerDateSelected();
}

void SDatePicker::TriggerDateSelected()
{
	FDateTime SelectedDate;
	FDateTime SelectedDateEndOfDay;
	GetSelectedDate(SelectedDate);
	GetSelectedDate(SelectedDateEndOfDay, true);

	OnDateSelectedDelegate.ExecuteIfBound(SelectedDate);
	OnDateSelectedEndOfDayDelegate.ExecuteIfBound(SelectedDateEndOfDay);
}


#undef LOCTEXT_NAMESPACE