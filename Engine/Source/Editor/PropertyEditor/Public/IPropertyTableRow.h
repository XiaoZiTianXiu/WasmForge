// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class IPropertyTableRow
{
public:

	virtual TSharedRef< class IDataSource > GetDataSource() const = 0;
	
	virtual bool HasChildren() const = 0;

	virtual void GetChildRows( TArray< TSharedRef< class IPropertyTableRow > >& OutChildren ) const = 0;

	virtual TSharedRef< class IPropertyTable > GetTable() const = 0;

	virtual bool HasCells() const = 0;

	virtual TSharedRef< class FPropertyPath > GetPartialPath() const = 0;

	virtual void Tick() = 0;

	virtual void Refresh() = 0;

	DECLARE_EVENT( IPropertyTableRow, FRefreshed );
	virtual FRefreshed* OnRefresh() = 0;
};
