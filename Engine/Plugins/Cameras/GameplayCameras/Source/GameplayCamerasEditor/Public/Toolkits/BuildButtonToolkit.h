// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/ScriptInterface.h"

class FUICommandInfo;
class IHasCameraBuildStatus;
struct FSlateIcon;
struct FToolMenuEntry;

namespace UE::Cameras
{

/**
 * A utility toolkit for have a "Build" toolbar button that features a different
 * icon based on the target asset's build status.
 */
class FBuildButtonToolkit : public TSharedFromThis<FBuildButtonToolkit>
{
public:

	FBuildButtonToolkit();
	FBuildButtonToolkit(TScriptInterface<IHasCameraBuildStatus> InTarget);

	void SetTarget(TScriptInterface<IHasCameraBuildStatus> InTarget);

	FToolMenuEntry MakeToolbarButton(TSharedPtr<FUICommandInfo> InCommand);

private:

	FSlateIcon GetBuildButtonIcon() const;
	FText GetBuildButtonTooltip() const;

private:

	TScriptInterface<IHasCameraBuildStatus> Target;
};

}  // namespace UE::Cameras

