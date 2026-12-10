// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Styling/SlateTypes.h"

/** Forward Declarations */
template <typename OptionType> class SComboBox;

DECLARE_DELEGATE_OneParam(FOnDateSelected, FDateTime&);

/** Widget for displaying a date picker */
class SDatePicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDatePicker) {}

		SLATE_ARGUMENT(FDateTime, MinDate)
		SLATE_ARGUMENT(FDateTime, MaxDate)
		SLATE_ARGUMENT(FDateTime, InitialDate)
		SLATE_EVENT(FOnDateSelected, OnDateSelected)
		SLATE_EVENT(FOnDateSelected, OnDateSelectedEndOfDay)

	SLATE_END_ARGS()

	typedef uint32 FComboNumberType;
	typedef TSharedPtr<FComboNumberType> FComboItemType;

public:
	/** Construct this widget */
	void Construct(const FArguments& InArgs);

	/**
	  * Retrieves the selected date.
	  * @param InSelectEndOfDay true if the returned date should be the end of the day on the selected date
	  */
	void GetSelectedDate(FDateTime& OutDate, bool InSelectEndOfDay);

	/**
	 * Sets the selected date
	 * @param InDate the date to select
	 */
	void SetSelectedDate(FDateTime& InDate);

private:
	void GenerateDaysOptions();
	FText GetItemLabel(FComboItemType Item) const;
	TSharedRef<SWidget> GenerateWidget(FComboItemType Item);
	void TriggerDateSelected();

	FComboBoxStyle ComboBoxWidgetStyle;
	TArray<FComboItemType> YearsOptions;
	TArray<FComboItemType> MonthsOptions;
	TArray<FComboItemType> DaysOptions;

	FComboItemType CurrentYear;
	FComboItemType CurrentMonth;
	FComboItemType CurrentDay;

	TSharedPtr<SComboBox<FComboItemType>> YearsCombo;
	TSharedPtr<SComboBox<FComboItemType>> MonthsCombo;
	TSharedPtr<SComboBox<FComboItemType>> DaysCombo;

	FOnDateSelected OnDateSelectedDelegate;
	FOnDateSelected OnDateSelectedEndOfDayDelegate;
};