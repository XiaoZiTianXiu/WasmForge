// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"

#define UE_API TRACEINSIGHTSCORE_API

namespace UE::Insights
{

////////////////////////////////////////////////////////////////////////////////////////////////////

enum class EDialogResponse
{
	OK = 0,
	Cancel = 1
};

////////////////////////////////////////////////////////////////////////////////////////////////////

class FMessageDialogUtils
{
public:
	static UE_API EDialogResponse ShowChoiceDialog(const FText& Title, const FText& Content);
};

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace UE::Insights

#undef UE_API
