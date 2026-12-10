// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClothingAssetBase.h"

#if WITH_EDITOR
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClothingAssetBase)

DEFINE_LOG_CATEGORY(LogClothingAsset)

#if WITH_EDITOR
void UClothingAssetBase::PostInitProperties()
{
	Super::PostInitProperties();
	SetFlags(RF_Transactional);
}

void UClothingAssetBase::WarningNotification(const FText& Text)
{
	FNotificationInfo* const NotificationInfo = new FNotificationInfo(Text);
	NotificationInfo->ExpireDuration = 5.0f;
	FSlateNotificationManager::Get().QueueNotification(NotificationInfo);

	UE_LOGF(LogClothingAsset, Warning, "%ls", *Text.ToString());
}
#endif
