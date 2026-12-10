// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	BuildPatchServices.h: BuildPatchServices module public header file.
=============================================================================*/

#pragma once

/* Boilerplate
 *****************************************************************************/

#include "Misc/MonolithicHeaderBoilerplate.h"
MONOLITHIC_HEADER_BOILERPLATE()

/* Dependencies
*****************************************************************************/
#include "Core.h"
#include "Modules/ModuleManager.h"

/* Private includes
*****************************************************************************/
#include "BuildPatchVerify.h"
#include "BuildPatchSettings.h"
#include "BuildPatchState.h"
#include "Interfaces/IBuildInstaller.h"
#include "Interfaces/IBuildManifest.h"
#include "Interfaces/IBuildPatchServicesModule.h"

