// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMultiReplicationStreamEditor.h"

#include "ConsolidatedMultiStreamModel.h"
#include "Replication/ReplicationWidgetFactories.h"
#include "Replication/Editor/Model/IEditableMultiReplicationStreamModel.h"
#include "Replication/Editor/View/IReplicationStreamEditor.h"

namespace UE::ConcertSharedSlate
{
	void SMultiReplicationStreamEditor::Construct(const FArguments& InArgs, FCreateMultiStreamEditorParams EditorParams, FCreateViewerParams ViewerParams)
	{
		MultiStreamModel = MoveTemp(EditorParams.MultiStreamModel);
		ConsolidatedModel = MakeShared<FConsolidatedMultiStreamModel>(MoveTemp(EditorParams.ConsolidatedObjectModel), MoveTemp(EditorParams.MultiStreamModel), EditorParams.GetAutoAssignToStreamDelegate);
		
		FCreateEditorParams BaseEditorParams
		{
			.DataModel = ConsolidatedModel.ToSharedRef(),
			.ObjectSource = MoveTemp(EditorParams.ObjectSource),
			.PropertySource = MoveTemp(EditorParams.PropertySource),
			.OnPreAddSelectedObjectsDelegate = MoveTemp(EditorParams.OnPreAddSelectedObjectsDelegate),
			.OnPostAddSelectedObjectsDelegate = MoveTemp(EditorParams.OnPostAddSelectedObjectsDelegate)
		};
		EditorView = CreateBaseStreamEditor(MoveTemp(BaseEditorParams), MoveTemp(ViewerParams));

		ChildSlot
		[
			EditorView.ToSharedRef()
		];
	}
}
