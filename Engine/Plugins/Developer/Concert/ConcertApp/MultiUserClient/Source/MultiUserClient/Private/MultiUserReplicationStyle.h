// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/ISlateStyle.h"
#include "Styling/SlateStyle.h"

class FSlateStyleSet;
class ISlateStyle;

namespace UE::MultiUserClient
{
	/**
	 * Style settings specifically for all replication widgets.
	 * Separate class to make it more straight forward to move to a separate module (there are no specific plans for that only future proofing).
	 */
	class FMultiUserReplicationStyle
	{
	public:
	
		static void Initialize();
		static void Shutdown();

		static TSharedPtr<ISlateStyle> Get();

		static FName GetStyleSetName();
	
	private:
	
		static FString InContent(const FString& RelativePath, const ANSICHAR* Extension);
		static TSharedPtr<FSlateStyleSet> StyleSet;
	};
}
