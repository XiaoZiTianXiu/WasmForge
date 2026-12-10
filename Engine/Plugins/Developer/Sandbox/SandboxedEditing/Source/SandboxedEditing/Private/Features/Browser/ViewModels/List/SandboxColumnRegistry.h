// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "SandboxColumns.h"
#include "Templates/SharedPointer.h"

namespace UE::SandboxedEditing
{
class ISandboxColumnBehavior;

struct FSandboxColumnRegistry
{
	/** The behavior of the columns for view models. */
	TMap<FName, TSharedRef<ISandboxColumnBehavior>> ColumnBehaviors;
	
	/** Creates the widgets for the columns. */
	TMap<FName, TSharedRef<ISandboxColumnWidgetFactory>> ColumnFactories;
	
	TArray<TSharedRef<ISandboxColumnBehavior>> GetBehaviorArray() const
	{
		TArray<TSharedRef<ISandboxColumnBehavior>> Columns;
		ColumnBehaviors.GenerateValueArray(Columns);
		return Columns;
	}
};
}