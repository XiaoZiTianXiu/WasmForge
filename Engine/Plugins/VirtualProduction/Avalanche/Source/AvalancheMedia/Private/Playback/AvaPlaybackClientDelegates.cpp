// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/AvaPlaybackClientDelegates.h"

namespace UE::AvaPlaybackClient::Delegates
{
	namespace Private
	{
		static FOnConnectionEvent OnConnectionEvent;
		static FOnPlaybackStatusChanged OnPlaybackStatusChanged;
		static FOnPlaybackAssetStatusChanged OnPlaybackAssetStatusChanged;
		static FOnPlaybackSequenceEvent OnPlaybackSequenceEvent;
		static FOnPlaybackTransitionEvent OnPlaybackTransitionEvent;
	}
	
	FOnConnectionEvent& GetOnConnectionEvent()
	{
		return Private::OnConnectionEvent;
	}
	
	FOnPlaybackStatusChanged& GetOnPlaybackStatusChanged()
	{
		return Private::OnPlaybackStatusChanged;
	}
	
	FOnPlaybackAssetStatusChanged& GetOnPlaybackAssetStatusChanged()
	{
		return Private::OnPlaybackAssetStatusChanged;	
	}
	
	FOnPlaybackSequenceEvent& GetOnPlaybackSequenceEvent()
	{
		return Private::OnPlaybackSequenceEvent;
	}

	FOnPlaybackTransitionEvent& GetOnPlaybackTransitionEvent()
	{
		return Private::OnPlaybackTransitionEvent;
	}
}
