// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "TransformerTestUtil.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UAF/ValueRuntime/Transformers/Accumulate.h"
#include "UAF/ValueRuntime/Transformers/AdditiveSpace.h"
#include "UAF/ValueRuntime/Transformers/Interpolate.h"
#include "UAF/ValueRuntime/Transformers/Overwrite.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	TEST_CASE("UAF.ValueRuntime.Transformers.IntegerAttribute", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
		FUAFSetGuid SetBGuid = SetCollection->FindSetGuid(TEXT("SetB"));
		FUAFSetGuid SetCGuid = SetCollection->FindSetGuid(TEXT("SetC"));

		SetBinding->AddAttributeToSet(TEXT("AttrA"), FIntegerAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrB"), FIntegerAnimationAttribute::StaticStruct(), SetBGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrC"), FIntegerAnimationAttribute::StaticStruct(), SetCGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");
		const FNamedSetSchema& SetB = *Schema->FindNamedSet("SetB");
		const FNamedSetSchema& SetC = *Schema->FindNamedSet("SetC");

		// Overwrite
		{
			INFO("Overwrite");
			// 0.25 weight
			{
				FTransformerUnaryTest<FIntegerAnimationAttribute, false> IntegerTest;
				IntegerTest.AttributeName = "AttrA";
				IntegerTest.Input.Value = 5;
				IntegerTest.ApplyTransformer = [](const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FOverwrite::Apply(TransformerMap, InputValues, 0.25f, OutputValues);
					};
				IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Overwrite - 0.25 weight - expected to produce a value but received none");
						}

						constexpr int32 ExpectedValue = static_cast<int32>(0.25f * 5);
						if (Result->Value != ExpectedValue)
						{
							return FString::Format(TEXT("Overwrite - 0.25 weight - expected {0}, Received {1}"), { ExpectedValue, Result->Value });
						}

						return TOptional<FString>();
					};

				IntegerTest.Run(SetA);
			}
		}

		// Accumulate
		{
			INFO("Accumulate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FAccumulate, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
				IntegerTest.AttributeName = "AttrA";
				IntegerTest.InputA.Value = 5;
				IntegerTest.InputB.Value = 8;
				IntegerTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FAccumulate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Accumulate - 0.25 weight - expected to produce a value but received none");
						}
						constexpr int32 ExpectedValue = static_cast<int32>(5 + (0.25 * 8));
						if (Result->Value != ExpectedValue)
						{
							return FString::Format(TEXT("Accumulate - 0.25 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				IntegerTest.Run(SetA);
			}
		}

		// Interpolate
		{
			INFO("Interpolate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FInterpolate, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
				IntegerTest.AttributeName = "AttrA";
				IntegerTest.InputA.Value = 5;
				IntegerTest.InputB.Value = 8;
				IntegerTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FInterpolate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Interpolate - 0.25 weight -expected to produce a value but received none");
						}
						constexpr int32 ExpectedValue = static_cast<int32>((0.75 * 5) + (0.25 * 8));
						if (Result->Value != ExpectedValue)
						{
							return FString::Format(TEXT("Interpolate - 0.25 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				IntegerTest.Run(SetA);
			}
		}

		// Layer
		{
			INFO("Layer");
			// Value in base but not in layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
					IntegerTest.AttributeName = "AttrA";
					IntegerTest.WeightB = 0.25f;
					IntegerTest.InputA = FIntegerAnimationAttribute({ 5 });
					IntegerTest.InputB.Reset();
					IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 1 - expected to produce a value but received none");
							}

							constexpr int32 ExpectedValue = 5;
							if (Result->Value != ExpectedValue)
							{
								return FString::Format(TEXT("Layer - 0.25 weight, case 1 - expected {0}, received {1}"), { ExpectedValue, Result->Value });
							}

							return TOptional<FString>();
						};

					IntegerTest.Run(SetA, SetB);
				}
			}

			// Value in layer but not in base
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
					IntegerTest.AttributeName = "AttrC";
					IntegerTest.WeightB = 0.25f;
					IntegerTest.InputA.Reset();
					IntegerTest.InputB = FIntegerAnimationAttribute({ 8 });
					IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
						{
							if (Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 2 - expected to not produce a value but received one");
							}

							return TOptional<FString>();
						};

					IntegerTest.Run(SetB, SetC);
				}
			}

			// Value in both base and layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
					IntegerTest.AttributeName = "AttrB";
					IntegerTest.WeightB = 0.25f;
					IntegerTest.InputA = FIntegerAnimationAttribute({ 5 });
					IntegerTest.InputB = FIntegerAnimationAttribute({ 8 });
					IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 3 - expected to produce a value but received none");
							}

							constexpr int32 ExpectedValue = static_cast<int32>((0.75f * 5) + (0.25F * 8));
							if (Result->Value != ExpectedValue)
							{
								return FString::Format(TEXT("Layer - 0.25 weight, case 3 - expected {0}, received {1}"), { ExpectedValue, Result->Value });
							}

							return TOptional<FString>();
						};

					IntegerTest.Run(SetA, SetB);
				}
			}
		}

		// Make Additive Space
		{
			INFO("MakeAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FIntegerAnimationAttribute, EInplaceTransformationSupport::Disallow> IntegerTest;
				IntegerTest.AttributeName = "AttrA";
				IntegerTest.InputA.Value = 5;
				IntegerTest.InputB.Value = 8;
				IntegerTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FMakeAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, OutputValues);
					};
				IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("MakeAdditiveSpace - expected to produce a value but received none");
						}
						constexpr int32 ExpectedValue = 8 - 5;
						if (Result->Value != ExpectedValue)
						{
							return FString::Format(TEXT("MakeAdditiveSpace - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				IntegerTest.Run(SetA);
			}
		}

		// Apply Additive Space
		{
			INFO("ApplyAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
				IntegerTest.AttributeName = "AttrA";
				IntegerTest.InputA.Value = 5;
				IntegerTest.InputB.Value = 8;
				IntegerTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 0.25 weight - expected to produce a value but received none");
						}
						constexpr int32 ExpectedValue = 5 + static_cast<int32>(0.25f * 8);
						if (Result->Value != ExpectedValue)
						{
							return FString::Format(TEXT("ApplyAdditiveSpace - 0.25 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				IntegerTest.Run(SetA);
			}

			// 1.5 weight extrapolates the additive
			// Per-value weights take a different code path for bound values, the unbound path uses the default weight
			for (const bool bUsePerValueWeights : { false, true })
			{
				INFO("PerValueWeights=" << bUsePerValueWeights);

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FIntegerAnimationAttribute, EInplaceTransformationSupport::Allow> IntegerTest;
				IntegerTest.AttributeName = "AttrA";
				IntegerTest.InputA.Value = 5;
				IntegerTest.InputB.Value = 8;
				IntegerTest.ApplyTransformer = [bUsePerValueWeights](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						if (bUsePerValueWeights)
						{
							FValueBundleHeap PerValueWeights(InputAValues.GetNamedSet());
							const FAttributeMappingKey WeightMappingKey = FAttributeMappingKey::MakeFromTo(FIntegerAnimationAttribute::StaticStruct(), FFloatAnimationAttribute::StaticStruct());
							PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(WeightMappingKey)->FillWithValue(FFloatAnimationAttribute{ 1.5f });
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, PerValueWeights, 1.5f, OutputValues);
						}
						else
						{
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.5f, OutputValues);
						}
					};
				IntegerTest.IsExpectedResult = [&](TOptional<FIntegerAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.5 weight - expected to produce a value but received none");
						}
						constexpr int32 ExpectedValue = 5 + static_cast<int32>(1.5f * 8);
						if (Result->Value != ExpectedValue)
						{
							return FString::Format(TEXT("ApplyAdditiveSpace - 1.5 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				IntegerTest.Run(SetA);
			}
		}

		// Normalize
		// Nothing to do
	}
}
