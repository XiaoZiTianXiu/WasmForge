// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

namespace UE::DMX
{
	/** The UI presented when exporting MVR files */
	class SDMXMVRExportOptions final
		: public SCompoundWidget 
	{
	public:
		SLATE_BEGIN_ARGS(SDMXMVRExportOptions)
		{}

		SLATE_END_ARGS()

		~SDMXMVRExportOptions();

		/** Constructs the widget */
		void Construct(const FArguments& InArgs, const TSharedRef<SWindow>& ParentWindow);
	};
}
