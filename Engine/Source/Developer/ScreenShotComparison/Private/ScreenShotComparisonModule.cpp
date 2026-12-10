// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ScreenShotComparisonModule.cpp: Implements the FScreenShotComparisonModule class.
=============================================================================*/

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Interfaces/IScreenShotComparisonModule.h"
#include "Widgets/SScreenShotBrowser.h"

static const FName ScreenShotComparisonName("ScreenShotComparison");


/**
 * Implements the ScreenShotComparison module.
 */
class FScreenShotComparisonModule
	: public IScreenShotComparisonModule
{
public:
	virtual TSharedRef<class SWidget> CreateScreenShotComparison( const IScreenShotManagerRef& ScreenShotManager ) override
	{
		return SNew(SScreenShotBrowser, ScreenShotManager);
	}

};


IMPLEMENT_MODULE(FScreenShotComparisonModule, ScreenShotComparison);
