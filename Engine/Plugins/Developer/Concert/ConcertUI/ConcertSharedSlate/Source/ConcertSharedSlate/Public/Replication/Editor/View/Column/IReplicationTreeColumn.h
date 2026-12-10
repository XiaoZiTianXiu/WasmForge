// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Views/SHeaderRow.h"

class FString;
class FText;

namespace UE::ConcertSharedSlate
{
	template<typename TTreeItemType>
	class IReplicationTreeColumn
	{
	public:

		struct FBuildArgs
		{
			TSharedPtr<FText> HighlightText;
			const TTreeItemType& RowItem;
		};
		
		virtual SHeaderRow::FColumn::FArguments CreateHeaderRowArgs() const = 0;

		virtual TSharedRef<SWidget> GenerateColumnWidget(const FBuildArgs& InArgs) = 0;
		virtual void PopulateSearchString(const TTreeItemType& InItem, TArray<FString>& InOutSearchStrings) const {}

		virtual bool CanBeSorted() const { return false; }
		virtual bool IsLessThan(const TTreeItemType& Left, const TTreeItemType& Right) const { return false; }

		virtual ~IReplicationTreeColumn() = default;
	};
}