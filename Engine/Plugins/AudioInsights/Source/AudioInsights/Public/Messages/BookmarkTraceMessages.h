// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Cache/IAudioCachedMessage.h"

#define UE_API AUDIOINSIGHTS_API

namespace UE::Audio::Insights
{
	namespace BookmarkMessageNames
	{
		extern UE_API const FName Bookmark;
	};

	// Shared prefix for all Audio Insights bookmark labels. TraceAudioInsightsBookmark prepends it and
	// FBookmarkTraceProvider filters decoded Misc/Bookmark labels by it, distinguishing Audio Insights
	// bookmarks from engine bookmarks (level load, boot phases, etc.).
	inline const TCHAR* const AudioInsightsBookmarkPrefix = TEXT("Audio Insights - ");

	// Emits a standard engine bookmark tagged as an Audio Insights bookmark. FBookmarkTraceProvider's
	// analyzer catches it and caches it for snapshot inclusion. Safe to call from editor and runtime.
	UE_API void TraceAudioInsightsBookmark(const FString& InMessage);

	struct FBookmarkTraceMessage : public IAudioCachedMessage
	{
		UE_API FBookmarkTraceMessage(double InTimestamp, const FString& InLabel);

		// Decodes a Misc/Bookmark event. The label is only meaningful for bookmarks that carry it as a single "%s" argument (see FBookmarkTraceProvider).
		UE_API FBookmarkTraceMessage(const Trace::IAnalyzer::FOnEventContext& InContext);

		virtual uint64 GetID() const override { return 0; }
		virtual const FName GetMessageName() const override { return BookmarkMessageNames::Bookmark; }
		virtual UE_API uint32 GetSizeOf() const override;
		virtual UE_API FCacheWriteHandler GetCacheWriteHandler() const override;

		FString Label;
	};
} // namespace UE::Audio::Insights

#undef UE_API
