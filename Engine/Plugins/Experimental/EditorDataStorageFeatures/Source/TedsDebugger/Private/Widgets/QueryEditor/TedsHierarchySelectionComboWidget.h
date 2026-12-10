// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Input/SSearchableComboBox.h"
#include "QueryEditor/TedsQueryEditorModel.h"

namespace UE::Editor::DataStorage::Debug::QueryEditor
{
	class SHierarchyComboWidget : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS( SHierarchyComboWidget ){}
		SLATE_END_ARGS()
		
		void Construct(const FArguments& InArgs, FTedsQueryEditorModel& InModel);

	protected:
		void GenerateHierarchyList();
		
	protected:
		TArray<TSharedPtr<FString>> Hierarchies;
		// Maps display name (e.g. "InheritsFrom (relation)") → RelationTypeHandle for entries added from ListRelationTypes.
		// Entries not present in this map are named hierarchies resolved via FindHierarchyByName.
		TMap<FString, RelationTypeHandle> RelationHandleByDisplayName;
		FTedsQueryEditorModel* Model = nullptr;
		TSharedPtr<SSearchableComboBox> SearchableComboBox;
	};
}
