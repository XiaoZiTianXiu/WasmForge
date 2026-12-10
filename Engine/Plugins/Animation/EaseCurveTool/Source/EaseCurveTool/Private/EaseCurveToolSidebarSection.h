// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sidebar/ISidebarDrawerContent.h"
#include "Templates/SharedPointer.h"

class FName;
class FText;
class ISequencer;
class SWidget;

namespace UE::EaseCurveTool
{

class FEaseCurveToolSidebarSection : public ISidebarDrawerContent
{
public:
	static const FName UniqueId;

	FEaseCurveToolSidebarSection(const TSharedRef<ISequencer>& InSequencer);

	//~ Begin ISidebarDrawerContent
	virtual FName GetUniqueId() const override;
	virtual FName GetSectionId() const override;
	virtual FText GetSectionDisplayText() const override;
	virtual bool ShouldShowSection() const override;
	virtual int32 GetSortOrder() const override;
	virtual TSharedRef<SWidget> CreateContentWidget() override;
	//~ End ISidebarDrawerContent

protected:
	TWeakPtr<ISequencer> WeakSequencer;
};

} // namespace UE::EaseCurveTool
