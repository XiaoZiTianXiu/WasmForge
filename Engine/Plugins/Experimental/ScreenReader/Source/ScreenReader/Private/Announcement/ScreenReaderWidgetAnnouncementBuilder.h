// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Templates/SharedPointer.h"

class IAccessibleWidget;
enum class EAccessibleWidgetType : uint8;


class FScreenReaderWidgetAnnouncementBuilder
{
public:
	FScreenReaderWidgetAnnouncementBuilder() = default;
	~FScreenReaderWidgetAnnouncementBuilder() = default;
	FString BuildWidgetAnnouncement(const TSharedRef<IAccessibleWidget>& InWidget);

private:
	FString BuildLabel(const TSharedRef<IAccessibleWidget>& InWidget) const;
	FString BuildRole(const TSharedRef<IAccessibleWidget>& InWidget) const;
	FString BuildValue(const TSharedRef<IAccessibleWidget>& InWidget) const;
	FString BuildHelpText(const TSharedRef<IAccessibleWidget>& InWidget) const;
	FString BuildInteractionDescription(const TSharedRef<IAccessibleWidget>& InWidget) const;

	static const TMap<EAccessibleWidgetType, FText> WidgetTypeToAccessibleRoleMap;
	static const TMap<EAccessibleWidgetType, FText> WidgetTypeToInteractionDescriptionMap;
};

