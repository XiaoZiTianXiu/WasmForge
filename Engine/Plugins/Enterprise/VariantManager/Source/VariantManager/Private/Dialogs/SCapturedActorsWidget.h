// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class ITableRow;
class STableViewBase;
struct FCapturableProperty;

class SCapturedActorsWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCapturedActorsWidget) {}
	SLATE_ARGUMENT(const TArray<UObject*>*, Actors)
	SLATE_END_ARGS()

	SCapturedActorsWidget()
	{
	}

	~SCapturedActorsWidget() = default;

	void Construct(const FArguments& InArgs);
	TArray<UObject*> GetCurrentCheckedActors();

protected: // Changed from "private:" to allow SCapturedActorsWidgetTwo to inherit

	TSharedRef<ITableRow> MakeRow(UObject* Item, const TSharedRef<STableViewBase>& OwnerTable);

	TArray<UObject*> AllActors;
	TMap<UObject*, bool> ActorChecked;
};
