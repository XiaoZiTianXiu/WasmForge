// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PerforceSourceControlChangelist.h"

static const int32 DEFAULT_CHANGELIST_NUMBER = -1;
const FPerforceSourceControlChangelist FPerforceSourceControlChangelist::DefaultChangelist(DEFAULT_CHANGELIST_NUMBER);

FPerforceSourceControlChangelist::FPerforceSourceControlChangelist()
	: ChangelistNumber(DEFAULT_CHANGELIST_NUMBER)
	, bInitialized(false)
{
}