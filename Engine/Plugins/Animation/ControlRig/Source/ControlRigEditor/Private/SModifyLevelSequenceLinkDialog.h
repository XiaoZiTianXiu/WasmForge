// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "LevelSequenceAnimSequenceLink.h"

DECLARE_DELEGATE_OneParam(FModifyLevelSequenceLinkDelegate, const FLevelSequenceAnimSequenceLinkItem&);

struct ModifyLevelSequenceLinkDialog
{
	static void ShowDialog(const FLevelSequenceAnimSequenceLinkItem& InLinkItem, FModifyLevelSequenceLinkDelegate InDelegate);
};
