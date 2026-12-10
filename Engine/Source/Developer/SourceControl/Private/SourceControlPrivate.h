// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlProvider.h"

#ifndef SOURCE_CONTROL_WITH_SLATE
	#error SOURCE_CONTROL_WITH_SLATE not defined
#endif // SOURCE_CONTROL_WITH_SLATE

#if SOURCE_CONTROL_WITH_SLATE
	#include "SlateBasics.h"
	#include "Styling/AppStyle.h"
#endif // SOURCE_CONTROL_WITH_SLATE

#if WITH_EDITOR
#include "PackageTools.h"
#include "Logging/MessageLog.h"
#endif

#if WITH_UNREAL_DEVELOPER_TOOLS
#include "MessageLogModule.h"
#endif
