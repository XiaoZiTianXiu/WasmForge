// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/Filters/NavigationToolFilterBase.h"
#include "Filters/NavigationToolFilterData.h"
#include "Templates/Function.h"

struct FMovieSceneMarkedFrame;

namespace UE::SequenceNavigator
{

class FNavigationToolFilter_Marks : public FNavigationToolFilter
{
public:
	static FString StaticName() { return TEXT("Marks"); }

	static bool ContainsMarkedFrameMatching(const FNavigationToolViewModelPtr& InItem
		, const TFunctionRef<bool(const FMovieSceneMarkedFrame&)> InPredicate);

	FNavigationToolFilter_Marks(INavigationToolFilterBar& InFilterInterface, TSharedPtr<FFilterCategory> InCategory = nullptr);

	//~ Begin FNavigationToolFilter
	virtual FText GetDefaultToolTipText() const override;
	virtual TSharedPtr<FUICommandInfo> GetToggleCommand() const override;
	//~ End FNavigationToolFilter

	//~ Begin FFilterBase
	virtual FText GetDisplayName() const override;
	virtual FSlateIcon GetIcon() const override;
	//~ End FFilterBase

	//~ Begin IFilter
	virtual FString GetName() const override;
	virtual bool PassesFilter(const FNavigationToolViewModelPtr InItem) const override;
	//~ End IFilter
};

} // namespace UE::SequenceNavigator
