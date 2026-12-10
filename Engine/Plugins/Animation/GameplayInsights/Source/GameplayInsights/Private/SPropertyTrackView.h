// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PropertiesTrack.h"

#include "SPropertiesDebugViewBase.h"

namespace RewindDebugger
{
	class FPropertyTrack;
}

namespace TraceServices { class IAnalysisSession; }

/**
 * Used to display the properties of a single traced variable. 
 */
class SPropertyTrackView : public SPropertiesDebugViewBase
{
public:

	/** Begin SPropertiesDebugViewBase interface */
	virtual void GetVariantsAtFrame(const TraceServices::FFrame& InFrame, TArray<TSharedRef<FVariantTreeNode>>& OutVariants) const override;
	virtual FName GetName() const override;
	virtual void BuildContextMenu(FMenuBuilder& MenuBuilder) override;
	/** End SPropertiesDebugViewBase interface */

	/** Update the track from which information will be queried and displayed */
	void SetTrack(const TWeakPtr<RewindDebugger::FPropertyTrack> & InTrack);

private:
	TWeakPtr<RewindDebugger::FPropertyTrack> Track = nullptr;
};