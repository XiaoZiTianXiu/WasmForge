// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Containers/Array.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::Insights { class FTableColumn; }

namespace UE::Insights::NetworkingProfiler
{

struct FNetWasteViewColumns
{
	static const FName NameColumnID;
	static const FName PollCountColumnID;
	static const FName PollWasteCountColumnID;
	static const FName PollWastePctColumnID;
	static const FName WriteCountColumnID;
	static const FName WriteWasteCountColumnID;
	static const FName SendWastePctColumnID;
	static const FName WriteBytesColumnID;
	static const FName WriteWasteBytesColumnID;
	static const FName BandwidthWastePctColumnID;
};

struct FNetWasteViewColumnFactory
{
public:
	static void CreateNetWasteViewColumns(TArray<TSharedRef<FTableColumn>>& Columns);

	static TSharedRef<FTableColumn> CreateNameColumn();
	static TSharedRef<FTableColumn> CreatePollCountColumn();
	static TSharedRef<FTableColumn> CreatePollWasteCountColumn();
	static TSharedRef<FTableColumn> CreatePollWastePctColumn();
	static TSharedRef<FTableColumn> CreateWriteCountColumn();
	static TSharedRef<FTableColumn> CreateWriteWasteCountColumn();
	static TSharedRef<FTableColumn> CreateSendWastePctColumn();
	static TSharedRef<FTableColumn> CreateWriteBytesColumn();
	static TSharedRef<FTableColumn> CreateWriteWasteBytesColumn();
	static TSharedRef<FTableColumn> CreateBandwidthWastePctColumn();

private:
	static constexpr float CountColumnInitialWidth = 60.0f;
	static constexpr float PercentColumnInitialWidth = 70.0f;
	static constexpr float BytesColumnInitialWidth = 80.0f;
};

} // namespace UE::Insights::NetworkingProfiler
