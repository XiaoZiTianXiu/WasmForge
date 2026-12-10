// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/PCGTestsCommon.h"
#include "Data/PCGPointArrayData.h"
#include "Data/DataView/PCGDataView.h"
#include "Data/DataView/PCGDataViewNativeJsonConverters.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "Utils/PCGValueRange.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/ValueOrError.h"

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGDataViewJsonConverterElementRangeTest, FPCGTestBaseClass, "Plugins.PCG.DataView.Json.ElementRange", PCGTestsCommon::TestFlags)

bool FPCGDataViewJsonConverterElementRangeTest::RunTest(const FString& Parameters)
{
	struct FRangeTestCase
	{
		bool bUseElementRange;
		int32 StartIndex;
		int32 EndIndex;
		int32 FirstElement;
		int32 NumElements;
	};

	constexpr int32 NumPoints = 4;

	const FRangeTestCase RangeTestCases[] =
	{
		{false, 1, 3, 0, 4},
		{true, 0, 4, 0, 4},
		{true, 1, 3, 1, 2},
		{true, 0, 100, 0, 4},
		{true, -2, 2, 0, 2},
		{true, 2, 2, 2, 0},
		{true, 3, 1, 3, 0},
		{true, 10, 20, 4, 0},
		{true, 0, -1, 0, 0},
	};

	UTEST_FALSE(TEXT("Element range is disabled by default"), FPCGDataViewJsonParameters().bUseElementRange);

	UPCGPointArrayData* PointData = NewObject<UPCGPointArrayData>();
	PointData->SetNumPoints(NumPoints);
	TPCGValueRange<int32> Seeds = PointData->GetSeedValueRange();
	for (int32 Index = 0; Index < NumPoints; ++Index)
	{
		Seeds[Index] = Index;
	}

	FPCGDataView DataView;
	DataView.ViewedData = PointData;
	DataView.Selection.bAllAttributes = false;
	DataView.Selection.Attributes.Add(FPCGAttributePropertySelector::CreateSelectorFromString<FPCGAttributePropertySelector>(TEXT("$Seed")));

	const UPCGDataViewJsonConverter* Converter = GetDefault<UPCGDataViewJsonConverter>();

	for (const EPCGDataViewAttributeLayout Layout : {EPCGDataViewAttributeLayout::ByElement, EPCGDataViewAttributeLayout::ByAttribute})
	{
		for (const FRangeTestCase& Range : RangeTestCases)
		{
			FInstancedStruct ConverterParameters;
			ConverterParameters.InitializeAs<FPCGDataViewJsonParameters>();
			FPCGDataViewJsonParameters& JsonParameters = ConverterParameters.GetMutable<FPCGDataViewJsonParameters>();
			JsonParameters.AttributeLayout = Layout;
			JsonParameters.bUseElementRange = Range.bUseElementRange;
			JsonParameters.StartIndex = Range.StartIndex;
			JsonParameters.EndIndex = Range.EndIndex;

			const FString Description = FString::Printf(TEXT("Layout %d, range %s [%d, %d)"), static_cast<int32>(Layout), Range.bUseElementRange ? TEXT("on") : TEXT("off"), Range.StartIndex, Range.EndIndex);

			TValueOrError<FInstancedStruct, FText> Result = Converter->SerializeToTargetStruct(DataView, ConverterParameters);
			UTEST_FALSE(Description + TEXT(" serializes"), Result.HasError());
			const TSharedPtr<FJsonObject> Json = Result.GetValue().Get<FPCGDataViewJsonOutput>().JsonObject;
			UTEST_TRUE(Description + TEXT(" has a Json object"), Json.IsValid());
			if (Json == nullptr)
			{
				return false;
			}

			UTEST_EQUAL(Description + TEXT(" totalElements presence"), Json->HasField(TEXT("totalElements")), Range.bUseElementRange);
			if (Range.bUseElementRange)
			{
				UTEST_EQUAL(Description + TEXT(" totalElements"), Json->GetIntegerField(TEXT("totalElements")), NumPoints);
			}

			if (Layout == EPCGDataViewAttributeLayout::ByAttribute)
			{
				// The seed values are the only array field. Its key carries the resolved selector, which may include a domain prefix.
				const TArray<TSharedPtr<FJsonValue>>* SeedValues = nullptr;
				for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : Json->Values)
				{
					if (Field.Value->Type == EJson::Array)
					{
						SeedValues = &Field.Value->AsArray();
					}
				}

				UTEST_NOT_NULL(Description + TEXT(" has a seed array"), SeedValues);
				if (SeedValues == nullptr)
				{
					return false;
				}

				UTEST_EQUAL(Description + TEXT(" seed count"), SeedValues->Num(), Range.NumElements);
				for (int32 Index = 0; Index < Range.NumElements; ++Index)
				{
					UTEST_EQUAL(Description + TEXT(" seed value"), (*SeedValues)[Index]->AsString(), FString::FromInt(Range.FirstElement + Index));
				}
			}
			else
			{
				for (int32 Index = 0; Index < NumPoints; ++Index)
				{
					const FString ElementKey = FString::Printf(TEXT("element_%d"), Index);
					const TSharedPtr<FJsonObject>* Element = nullptr;
					const bool bPresent = Json->TryGetObjectField(ElementKey, Element);
					const bool bExpected = Index >= Range.FirstElement && Index < Range.FirstElement + Range.NumElements;
					UTEST_EQUAL(Description + TEXT(" ") + ElementKey, bPresent, bExpected);

					if (bPresent)
					{
						UTEST_EQUAL(Description + TEXT(" ") + ElementKey + TEXT(" field count"), (*Element)->Values.Num(), 1);
						for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : (*Element)->Values)
						{
							UTEST_EQUAL(Description + TEXT(" ") + ElementKey + TEXT(" seed"), Field.Value->AsString(), FString::FromInt(Index));
						}
					}
				}
			}
		}
	}

	return true;
}
