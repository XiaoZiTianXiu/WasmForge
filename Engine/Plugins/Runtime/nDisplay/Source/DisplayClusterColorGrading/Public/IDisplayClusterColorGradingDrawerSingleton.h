// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class IPropertyRowGenerator;

/** A singleton used to manage and store persistent state for the color grading drawer */
class IDisplayClusterColorGradingDrawerSingleton
{
public:
	/** Docks the color grading drawer in the nDisplay operator window */
	virtual void DockColorGradingDrawer() = 0;

	/** Refreshes the UI of any open color grading drawers */
	virtual void RefreshColorGradingDrawers() = 0;
};