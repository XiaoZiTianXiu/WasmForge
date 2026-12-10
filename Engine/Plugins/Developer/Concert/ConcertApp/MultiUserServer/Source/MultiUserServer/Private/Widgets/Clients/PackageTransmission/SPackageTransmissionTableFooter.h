// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class FMenuBuilder;
class IConcertSyncServer;

namespace UE::MultiUserServer
{
	class IPackageTransmissionEntrySource;

	/** Contains all UI for displaying package transmission, including filters, the table, and view options. */
	class SPackageTransmissionTableFooter : public SCompoundWidget
	{
	public:

		DECLARE_DELEGATE_OneParam(FExtendContextMenu, FMenuBuilder&)

		SLATE_BEGIN_ARGS(SPackageTransmissionTableFooter)
		{}
			SLATE_EVENT(FExtendContextMenu, ExtendViewOptions)
			SLATE_ATTRIBUTE(uint32, TotalUnfilteredNum)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedRef<IPackageTransmissionEntrySource> InPackageEntrySource);

	private:
		
		TSharedPtr<IPackageTransmissionEntrySource> PackageEntrySource;
		TAttribute<uint32> TotalUnfilteredNum;
	};
}
