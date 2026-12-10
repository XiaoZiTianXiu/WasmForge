// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeScriptUtils.h"
#include "LandscapeEditTypes.h"
#include "LandscapeLayerInfoObject.h"
#include "Math/IntPoint.h"
#include "Math/IntVector.h"
#include "Math/Plane.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "Misc/AutomationTest.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLandscapeScriptUtilsValueRangeTest,
	"Landscape.ScriptUtils.ValueRange",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FLandscapeScriptUtilsValueRangeTest::RunTest(const FString& Parameters)
{
	// The predicates under test are the building blocks of the RaiseIf functions
	using namespace UE::Landscape::Private;

	UTEST_TRUE("Float in range", IsValueInRange(0.5f, 0.0f, 1.0f));
	UTEST_TRUE("Float on bounds", IsValueInRange(1.0f, 0.0f, 1.0f) && IsValueInRange(0.0f, 0.0f, 1.0f));
	UTEST_FALSE("Float above range", IsValueInRange(1.5f, 0.0f, 1.0f));
	UTEST_FALSE("Float NaN", IsFiniteValue(std::numeric_limits<float>::quiet_NaN()));
	UTEST_FALSE("Double infinity", IsFiniteValue(std::numeric_limits<double>::infinity()));
	UTEST_TRUE("Integer is finite", IsFiniteValue(int32(7)));
	UTEST_TRUE("Integer in range", IsValueInRange(int32(7), 0, 10));
	UTEST_FALSE("Integer below range", IsValueInRange(int32(-1), 0, 10));

	UTEST_TRUE("Vector in range", IsValueInRange(FVector(5.0, 5.0, 5.0), FVector::ZeroVector, FVector(10.0)));
	UTEST_FALSE("Vector one component above range", IsValueInRange(FVector(5.0, 11.0, 5.0), FVector::ZeroVector, FVector(10.0)));
	UTEST_FALSE("Vector one component below range", IsValueInRange(FVector(5.0, -1.0, 5.0), FVector::ZeroVector, FVector(10.0)));
	// Assigned after construction: the vector constructor has its own NaN diagnostic, which logs an error in Debug builds
	FVector VectorWithInfiniteComponent = FVector::ZeroVector;
	VectorWithInfiniteComponent.Y = std::numeric_limits<double>::infinity();
	UTEST_FALSE("Vector with infinite component", IsFiniteValue(VectorWithInfiniteComponent));
	UTEST_FALSE("Vector equal to the maximum of inverted bounds", IsValueInRange(FVector::ZeroVector, FVector(1.0), FVector::ZeroVector));
	UTEST_FALSE("Float equal to the maximum of inverted bounds", IsValueInRange(0.0f, 1.0f, 0.0f));
	UTEST_TRUE("Vector2D in range", IsValueInRange(FVector2D(1.0, 2.0), FVector2D::ZeroVector, FVector2D(10.0)));
	UTEST_TRUE("Vector4 in range", IsValueInRange(FVector4(1.0, 2.0, 3.0, 4.0), FVector4(0.0, 0.0, 0.0, 0.0), FVector4(10.0, 10.0, 10.0, 10.0)));
	UTEST_TRUE("IntVector in range", IsValueInRange(FIntVector(1, 2, 3), FIntVector::ZeroValue, FIntVector(10)));
	UTEST_FALSE("IntPoint above range", IsValueInRange(FIntPoint(11, 2), FIntPoint::ZeroValue, FIntPoint(10)));

	// The W component is assigned after construction: the plane constructor has its own NaN diagnostic
	FPlane PlaneWithInfiniteW(0.0, 0.0, 1.0, 0.0);
	PlaneWithInfiniteW.W = std::numeric_limits<double>::infinity();
	UTEST_TRUE("Plane is finite", IsFiniteValue(FPlane(0.0, 0.0, 1.0, 5.0)));
	UTEST_FALSE("Plane with infinite W", IsFiniteValue(PlaneWithInfiniteW));
	UTEST_TRUE("Plane in range", IsValueInRange(FPlane(0.5, 0.5, 0.5, 0.5), FPlane(0.0, 0.0, 0.0, 0.0), FPlane(1.0, 1.0, 1.0, 1.0)));
	UTEST_FALSE("Plane with W above range", IsValueInRange(FPlane(0.5, 0.5, 0.5, 5.0), FPlane(0.0, 0.0, 0.0, 0.0), FPlane(1.0, 1.0, 1.0, 1.0)));
	UTEST_FALSE("Plane with W below range", IsValueInRange(FPlane(0.5, 0.5, 0.5, -5.0), FPlane(0.0, 0.0, 0.0, 0.0), FPlane(1.0, 1.0, 1.0, 1.0)));
	UTEST_FALSE("Plane with X above range", IsValueInRange(FPlane(5.0, 0.5, 0.5, 0.5), FPlane(0.0, 0.0, 0.0, 0.0), FPlane(1.0, 1.0, 1.0, 1.0)));

	UTEST_TRUE("Color is finite", IsFiniteValue(FLinearColor::Red));
	UTEST_FALSE("Color with NaN component", IsFiniteValue(FLinearColor(0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f, 1.0f)));
	UTEST_FALSE("Color with infinite alpha", IsFiniteValue(FLinearColor(0.0f, 0.0f, 0.0f, std::numeric_limits<float>::infinity())));
	UTEST_TRUE("Quat is finite", IsFiniteValue(FQuat::Identity));
	UTEST_TRUE("Rotator is finite", IsFiniteValue(FRotator::ZeroRotator));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLandscapeScriptUtilsRaiseIfTest,
	"Landscape.ScriptUtils.RaiseIf",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FLandscapeScriptUtilsRaiseIfTest::RunTest(const FString& Parameters)
{
	using namespace UE::Landscape;

	const float NaN = std::numeric_limits<float>::quiet_NaN();

	UTEST_FALSE("Finite quat does not raise", RaiseIfNotFinite(FQuat::Identity, TEXTVIEW("InRotation")));
	UTEST_FALSE("Integer does not raise", RaiseIfNotFinite(int32(3), TEXTVIEW("InLODIndex")));
	UTEST_FALSE("Float in range does not raise", RaiseIfNotInRange(0.5f, 0, 1, TEXTVIEW("InOpacity")));
	UTEST_FALSE("Float on bound does not raise", RaiseIfNotInRange(1.0f, 0, 1, TEXTVIEW("InOpacity")));
	UTEST_FALSE("Integer in range does not raise", RaiseIfNotInRange(int32(3), 0, 7, TEXTVIEW("InLODIndex")));
	UTEST_FALSE("Vector in range does not raise",
		RaiseIfNotInRange(FVector(1.0, 2.0, 3.0), FVector::ZeroVector, FVector(10.0), TEXTVIEW("InScale")));

	// There is no script frame here, so each raise is an error in the log. A logged error counts against one expected pattern only,
	// so every pattern is a whole message.
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InOpacity) Value: nan is not finite"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InOpacity) Value: 1.5, valid range: [0.0, 1.0]"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InScale) Value: X=1.000 Y=11.000 Z=3.000, valid range: ["), EAutomationExpectedErrorFlags::Contains, 1);

	UTEST_TRUE("NaN raises", RaiseIfNotFinite(NaN, TEXTVIEW("InOpacity")));
	UTEST_TRUE("NaN raises once from the range check", RaiseIfNotInRange(NaN, 0, 1, TEXTVIEW("InOpacity")));
	UTEST_TRUE("Float above range raises", RaiseIfNotInRange(1.5f, 0, 1, TEXTVIEW("InOpacity")));
	UTEST_TRUE("Vector with one component above range raises",
		RaiseIfNotInRange(FVector(1.0, 11.0, 3.0), FVector::ZeroVector, FVector(10.0), TEXTVIEW("InScale")));

	UTEST_FALSE("Float on minimum does not raise", RaiseIfLessThan(0.0f, 0, TEXTVIEW("InFalloff")));
	UTEST_FALSE("Integer on maximum does not raise", RaiseIfGreaterThan(int32(7), 7, TEXTVIEW("InLODCount")));
	UTEST_FALSE("Vector above minimum does not raise", RaiseIfLessThan(FVector(1.0, 2.0, 3.0), FVector::ZeroVector, TEXTVIEW("InExtent")));
	UTEST_FALSE("Vector on minimum does not raise", RaiseIfLessThan(FVector::ZeroVector, FVector::ZeroVector, TEXTVIEW("InExtent")));
	UTEST_FALSE("Vector on maximum does not raise", RaiseIfGreaterThan(FVector(10.0), FVector(10.0), TEXTVIEW("InExtent")));
	UTEST_FALSE("IntPoint inside bounds does not raise",
		RaiseIfLessThan(FIntPoint(1, 2), FIntPoint::ZeroValue, TEXTVIEW("InSize")) || RaiseIfGreaterThan(FIntPoint(1, 2), FIntPoint(10), TEXTVIEW("InSize")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InFalloff) Value: -0.5, minimum: 0.0"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InFalloff) Value: nan is not finite"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InLODCount) Value: 8, maximum: 7"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InExtent) Value: X=1.000 Y=-2.000 Z=3.000, minimum: "), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InExtent) Value: X=1.000 Y=12.000 Z=3.000, maximum: "), EAutomationExpectedErrorFlags::Contains, 1);

	// Each of these arguments raises twice, with a message whose value text is not worth pinning down
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InRadius) Value: "), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InSize) Value: "), EAutomationExpectedErrorFlags::Contains, 2);

	UTEST_TRUE("Float below minimum raises", RaiseIfLessThan(-0.5f, 0, TEXTVIEW("InFalloff")));
	UTEST_TRUE("Infinity raises from the minimum check", RaiseIfLessThan(std::numeric_limits<float>::infinity(), 0, TEXTVIEW("InRadius")));
	UTEST_TRUE("Negative infinity raises from the maximum check", RaiseIfGreaterThan(-std::numeric_limits<float>::infinity(), 1, TEXTVIEW("InRadius")));
	UTEST_TRUE("IntPoint with one component below minimum raises", RaiseIfLessThan(FIntPoint(1, -1), FIntPoint::ZeroValue, TEXTVIEW("InSize")));
	UTEST_TRUE("IntPoint with one component above maximum raises", RaiseIfGreaterThan(FIntPoint(1, 11), FIntPoint(10), TEXTVIEW("InSize")));
	UTEST_TRUE("NaN raises once from the minimum check", RaiseIfLessThan(NaN, 0, TEXTVIEW("InFalloff")));
	UTEST_TRUE("Integer above maximum raises", RaiseIfGreaterThan(int32(8), 7, TEXTVIEW("InLODCount")));
	UTEST_TRUE("Vector with one component below minimum raises",
		RaiseIfLessThan(FVector(1.0, -2.0, 3.0), FVector::ZeroVector, TEXTVIEW("InExtent")));
	UTEST_TRUE("Vector with one component above maximum raises",
		RaiseIfGreaterThan(FVector(1.0, 12.0, 3.0), FVector(10.0), TEXTVIEW("InExtent")));

	UTEST_FALSE("Different enum value does not raise",
		RaiseIfEqual(ELandscapeToolTargetType::Heightmap, ELandscapeToolTargetType::Invalid, TEXTVIEW("InType")));
	UTEST_FALSE("Different integer does not raise", RaiseIfEqual(int32(3), INDEX_NONE, TEXTVIEW("InLayerIndex")));
	UTEST_FALSE("Same integer does not raise", RaiseIfNotEqual(int32(4), 4, TEXTVIEW("InChannelCount")));
	UTEST_FALSE("Same vector does not raise", RaiseIfNotEqual(FVector::OneVector, FVector(1.0), TEXTVIEW("InScale")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InType) Value: Invalid is not allowed"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InLayerIndex) Value: -1 is not allowed"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InChannelCount) Value: 3, expected: 4"), EAutomationExpectedErrorFlags::Contains, 1);

	UTEST_TRUE("Same enum value raises",
		RaiseIfEqual(ELandscapeToolTargetType::Invalid, ELandscapeToolTargetType::Invalid, TEXTVIEW("InType")));
	UTEST_TRUE("Same integer raises", RaiseIfEqual(int32(INDEX_NONE), INDEX_NONE, TEXTVIEW("InLayerIndex")));
	UTEST_TRUE("Different integer raises", RaiseIfNotEqual(int32(3), 4, TEXTVIEW("InChannelCount")));

	ULandscapeLayerInfoObject* Object = NewObject<ULandscapeLayerInfoObject>();
	const ULandscapeLayerInfoObject* ConstObject = Object;
	const TObjectPtr<ULandscapeLayerInfoObject> ObjectPtr = Object;
	const TWeakObjectPtr<ULandscapeLayerInfoObject> WeakObjectPtr = Object;
	AddExpectedErrorPlain(TEXT("is not in the editor world. PIE and preview worlds are not supported."), EAutomationExpectedErrorFlags::Contains, 2);
	UTEST_TRUE("Object that is in no world raises", RaiseIfNotEditorWorld(Object));
	UTEST_TRUE("Null object raises", RaiseIfNotEditorWorld(nullptr));

	UTEST_FALSE("Pointer to an object does not raise", RaiseIfNull(Object, TEXTVIEW("InLayerInfo")));
	UTEST_FALSE("Pointer to a const object does not raise", RaiseIfNull(ConstObject, TEXTVIEW("InLayerInfo")));
	UTEST_FALSE("TObjectPtr to an object does not raise", RaiseIfNull(ObjectPtr, TEXTVIEW("InLayerInfo")));
	UTEST_FALSE("TWeakObjectPtr to an object does not raise", RaiseIfNull(WeakObjectPtr, TEXTVIEW("InLayerInfo")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InLayerInfo) Value: None is not allowed"), EAutomationExpectedErrorFlags::Contains, 3);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InDestroyedLayerInfo) Value: None is not allowed"), EAutomationExpectedErrorFlags::Contains, 1);

	const ULandscapeLayerInfoObject* NullObject = nullptr;
	UTEST_TRUE("Null pointer raises", RaiseIfNull(NullObject, TEXTVIEW("InLayerInfo")));
	UTEST_TRUE("Null TObjectPtr raises", RaiseIfNull(TObjectPtr<ULandscapeLayerInfoObject>(), TEXTVIEW("InLayerInfo")));
	UTEST_TRUE("Null TWeakObjectPtr raises", RaiseIfNull(TWeakObjectPtr<ULandscapeLayerInfoObject>(), TEXTVIEW("InLayerInfo")));

	// A destroyed object is only seen as null through a weak pointer : the other two still hold its address until it is garbage collected
	Object->MarkAsGarbage();
	UTEST_TRUE("TWeakObjectPtr to a destroyed object raises", RaiseIfNull(WeakObjectPtr, TEXTVIEW("InDestroyedLayerInfo")));
	UTEST_FALSE("Pointer to a destroyed object does not raise", RaiseIfNull(Object, TEXTVIEW("InDestroyedLayerInfo")));

	return true;
}

#if WITH_METADATA

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLandscapeScriptUtilsPropertyClampTest,
	"Landscape.ScriptUtils.PropertyClamp",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FLandscapeScriptUtilsPropertyClampTest::RunTest(const FString& Parameters)
{
	using namespace UE::Landscape;

	const UClass* Class = ULandscapeLayerInfoObject::StaticClass();
	// Hardness is clamped to [0, 1], the tiling only has a minimum of 0.01 and the color mask has no clamp metadata
	const FName Hardness = ULandscapeLayerInfoObject::GetHardnessMemberName();
	const FName Tiling = ULandscapeLayerInfoObject::GetSplineFalloffModulationTilingMemberName();
	const FName ColorMask = ULandscapeLayerInfoObject::GetSplineFalloffModulationColorMaskMemberName();

	UTEST_FALSE("In range does not raise", RaiseIfNotInPropertyRange(Class, Hardness, 0.5f, TEXTVIEW("InHardness")));
	UTEST_FALSE("On bounds does not raise", RaiseIfNotInPropertyRange(Class, Hardness, 0.0f, TEXTVIEW("InHardness"))
		|| RaiseIfNotInPropertyRange(Class, Hardness, 1.0f, TEXTVIEW("InHardness")));
	UTEST_FALSE("Float on a minimum that is not exact in binary does not raise",
		RaiseIfNotInPropertyRange(Class, Tiling, 0.01f, TEXTVIEW("InTiling")));
	UTEST_FALSE("No maximum does not raise", RaiseIfNotInPropertyRange(Class, Tiling, 1.0e9f, TEXTVIEW("InTiling")));
	UTEST_FALSE("No clamp metadata does not raise", RaiseIfNotInPropertyRange(Class, ColorMask, 1000, TEXTVIEW("InColorMask")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InHardness) Value: 1.5, valid range: [0.0, 1.0]"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InHardness) Value: -0.5, valid range: [0.0, 1.0]"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InTiling) Value: 0.0, minimum: 0.01"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InHardness) Value: nan is not finite"), EAutomationExpectedErrorFlags::Contains, 1);

	UTEST_TRUE("Above maximum raises", RaiseIfNotInPropertyRange(Class, Hardness, 1.5f, TEXTVIEW("InHardness")));
	UTEST_TRUE("Below minimum raises", RaiseIfNotInPropertyRange(Class, Hardness, -0.5f, TEXTVIEW("InHardness")));
	UTEST_TRUE("Below a minimum with no maximum raises", RaiseIfNotInPropertyRange(Class, Tiling, 0.0f, TEXTVIEW("InTiling")));
	UTEST_TRUE("NaN raises", RaiseIfNotInPropertyRange(Class, Hardness, std::numeric_limits<float>::quiet_NaN(), TEXTVIEW("InHardness")));

	// Hardness is private, so the member pointer overload is reached through the script setter that uses it
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InHardness) Value: 2.0, valid range: [0.0, 1.0]"), EAutomationExpectedErrorFlags::Contains, 1);
	ULandscapeLayerInfoObject* LayerInfo = NewObject<ULandscapeLayerInfoObject>();
	LayerInfo->SetHardness_Script(0.25f, /*bInModify = */false);
	UTEST_EQUAL("Member pointer finds the property and accepts a value in range", LayerInfo->GetHardness(), 0.25f);
	LayerInfo->SetHardness_Script(2.0f, /*bInModify = */false);
	UTEST_EQUAL("Member pointer finds the property and rejects a value out of range", LayerInfo->GetHardness(), 0.25f);

	// The other properties validated by member pointer are private too, so each is reached through its script setter
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InWeight) Value: 1.5, valid range: [0.0, 1.0]"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InTiling) Value: 0.009, minimum: 0.01"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InBias) Value: -1.0, minimum: 0.0"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InScale) Value: -1.0, minimum: 0.0"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Arg] (InColor) Value: "), EAutomationExpectedErrorFlags::Contains, 1);

	LayerInfo->SetMinimumCollisionRelevanceWeight_Script(0.5f, /*bInModify = */false);
	LayerInfo->SetMinimumCollisionRelevanceWeight_Script(1.5f, /*bInModify = */false);
	UTEST_EQUAL("Minimum collision relevance weight keeps the last value in range", LayerInfo->GetMinimumCollisionRelevanceWeight(), 0.5f);

	LayerInfo->SetSplineFalloffModulationTiling_Script(0.01f, /*bInModify = */false);
	LayerInfo->SetSplineFalloffModulationTiling_Script(0.009f, /*bInModify = */false);
	UTEST_EQUAL("Tiling keeps the last value in range", LayerInfo->GetSplineFalloffModulationTiling(), 0.01f);

	LayerInfo->SetSplineFalloffModulationBias_Script(0.0f, /*bInModify = */false);
	LayerInfo->SetSplineFalloffModulationBias_Script(-1.0f, /*bInModify = */false);
	UTEST_EQUAL("Bias keeps the last value in range", LayerInfo->GetSplineFalloffModulationBias(), 0.0f);

	LayerInfo->SetSplineFalloffModulationScale_Script(1.0e30f, /*bInModify = */false);
	LayerInfo->SetSplineFalloffModulationScale_Script(-1.0f, /*bInModify = */false);
	UTEST_EQUAL("Scale has no maximum and keeps the last value in range", LayerInfo->GetSplineFalloffModulationScale(), 1.0e30f);

	LayerInfo->SetLayerUsageDebugColor_Script(FLinearColor::Red, /*bInModify = */false);
	LayerInfo->SetLayerUsageDebugColor_Script(FLinearColor(0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f, 1.0f), /*bInModify = */false);
	UTEST_TRUE("A color with a non-finite component is rejected", LayerInfo->GetLayerUsageDebugColor() == FLinearColor::Red);

	return true;
}

#endif // WITH_METADATA

#endif // WITH_DEV_AUTOMATION_TESTS
