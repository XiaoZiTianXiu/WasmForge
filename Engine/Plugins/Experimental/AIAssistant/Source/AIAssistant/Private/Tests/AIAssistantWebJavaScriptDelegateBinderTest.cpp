// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "UObject/Object.h"
#include "UObject/Package.h"

#include "AIAssistantTestFlags.h"
#include "AIAssistantFakeWebJavaScriptDelegateBinder.h"
#include "AIAssistantWebJavaScriptDelegateBinder.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

const FString ObjectName(TEXT("ObjectToBind"));

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantWebJavaScriptDelegateBinderTestBindUnbind,
	"AIAssistant.Assistant.WebJavaScriptDelegateBinder.BindUnbind",
	AIAssistantTest::Flags);

bool FAIAssistantWebJavaScriptDelegateBinderTestBindUnbind::RunTest(
	const FString& UnusedParameters)
{
	UObject* Object = GetTransientPackage();
	FFakeWebJavaScriptDelegateBinder Binder;
	Binder.BindUObject(ObjectName, Object);
	(void)TestEqual(TEXT("NumberOfBoundObjects"), 1, Binder.BoundObjects.Num());
	Binder.UnbindUObject(ObjectName, Object);
	(void)TestEqual(TEXT("NumberOfBoundObjects"), 0, Binder.BoundObjects.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantScopedWebJavaScriptDelegateBinderTestBindUnbind,
	"AIAssistant.Assistant.ScopedWebJavaScriptDelegateBinder.BindUnbind",
	AIAssistantTest::Flags);

bool FAIAssistantScopedWebJavaScriptDelegateBinderTestBindUnbind::RunTest(
	const FString& UnusedParameters)
{
	UObject* Object = GetTransientPackage();
	FFakeWebJavaScriptDelegateBinder Binder;
	{
		FScopedWebJavaScriptDelegateBinder ScopedBinder(Binder, ObjectName, Object);
		(void)TestEqual(TEXT("NumberOfBoundObjects"), 1, Binder.BoundObjects.Num());
	}
	(void)TestEqual(TEXT("NumberOfBoundObjects"), 0, Binder.BoundObjects.Num());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
