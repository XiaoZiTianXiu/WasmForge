// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/Ticker.h"
#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWidget.h"

namespace UE::Editor::DataStorage
{
	class STedsTableViewer;

	namespace QueryStack
	{
		class IRowNode;
		class FRowViewNode;
	}
}

class SActorComponentTreeWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SActorComponentTreeWidget) {}
		
	SLATE_END_ARGS();

public:
	virtual ~SActorComponentTreeWidget() override;

	void Construct(
		const FArguments& InArgs,
		UE::Editor::DataStorage::FHierarchyHandle InHierarchyHandle,
		TSharedPtr<UE::Editor::DataStorage::QueryStack::IRowNode>& InRowProvider);

private:
};