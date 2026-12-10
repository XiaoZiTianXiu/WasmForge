// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

namespace UE::ConcertSharedSlate
{
	class IEditableMultiReplicationStreamModel;
	class IEditableReplicationStreamModel;
	class IReplicationStreamEditor;
	class IReplicationStreamModel;
	
	/**
	 * Widget which edits multiple replication stream.
	 * @see ReplicationWidgetFactories.h
	 */
	class IMultiReplicationStreamEditor : public SCompoundWidget
	{
	public:

		/** @return The widget drawing the consolidated model. */
		virtual IReplicationStreamEditor& GetEditorBase() const = 0;

		/** @return The source of the sub-streams */
		virtual IEditableMultiReplicationStreamModel& GetMultiStreamModel() const = 0;

		/** @return Gets a model that combines all streams into one. */
		virtual IEditableReplicationStreamModel& GetConsolidatedModel() const = 0;
	};
}
