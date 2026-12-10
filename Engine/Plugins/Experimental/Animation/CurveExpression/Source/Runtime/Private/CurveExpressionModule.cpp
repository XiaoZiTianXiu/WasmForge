// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveExpressionModule.h"

#include "Modules/ModuleManager.h"


namespace UE::CurveExpression
{

class FModule : public IModuleInterface
{
public:
	virtual void StartupModule() override {}
	virtual void ShutdownModule() override {}
};

}

DEFINE_LOG_CATEGORY(LogCurveExpression);

IMPLEMENT_MODULE(UE::CurveExpression::FModule, CurveExpression)
