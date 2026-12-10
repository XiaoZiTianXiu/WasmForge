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
	TEST_CASE("UAF.ValueRuntime.Transformers.FloatAttribute", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
		FUAFSetGuid SetBGuid = SetCollection->FindSetGuid(TEXT("SetB"));
		FUAFSetGuid SetCGuid = SetCollection->FindSetGuid(TEXT("SetC"));

		SetBinding->AddAttributeToSet(TEXT("AttrA"), FFloatAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrB"), FFloatAnimationAttribute::StaticStruct(), SetBGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrC"), FFloatAnimationAttribute::StaticStruct(), SetCGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");
		const FNamedSetSchema& SetB = *Schema->FindNamedSet("SetB");
		const FNamedSetSchema& SetC = *Schema->FindNamedSet("SetC");

		// Overwrite
		{
			INFO("Overwrite");
			// 0.25 weight
			{
				FTransformerUnaryTest<FFloatAnimationAttribute, false> FloatTest;
				FloatTest.AttributeName = "AttrA";
				FloatTest.Input.Value = 5.0f;
				FloatTest.ApplyTransformer = [](const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FOverwrite::Apply(TransformerMap, InputValues, 0.25f, OutputValues);
					};
				FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Overwrite - 0.25 weight - expected to produce a value but received none");
						}

						constexpr float ExpectedValue = 0.25f * 5.0f;
						if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
						{
							return FString::Format(TEXT("Overwrite - 0.25 weight - expected {0}, Received {1}"), { ExpectedValue, Result->Value });
						}

						return TOptional<FString>();
					};

				FloatTest.Run(SetA);
			}
		}

		// Accumulate
		{
			INFO("Accumulate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FAccumulate, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
				FloatTest.AttributeName = "AttrA";
				FloatTest.InputA.Value = 5.0f;
				FloatTest.InputB.Value = 8.0f;
				FloatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FAccumulate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Accumulate - 0.25 weight - expected to produce a value but received none");
						}
						constexpr float ExpectedValue = 5.0f + (0.25f * 8.0f);
						if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
						{
							return FString::Format(TEXT("Accumulate - 0.25 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				FloatTest.Run(SetA);
			}
		}

		// Interpolate
		{
			INFO("Interpolate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FInterpolate, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
				FloatTest.AttributeName = "AttrA";
				FloatTest.InputA.Value = 5.0f;
				FloatTest.InputB.Value = 8.0f;
				FloatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FInterpolate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Interpolate - 0.25 weight -expected to produce a value but received none");
						}
						constexpr float ExpectedValue = (0.75f * 5.0f) + (0.25f * 8.0f);
						if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
						{
							return FString::Format(TEXT("Interpolate - 0.25 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				FloatTest.Run(SetA);
			}
		}

		// Layer
		{
			INFO("Layer");
			// Value in base but not in layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
					FloatTest.AttributeName = "AttrA";
					FloatTest.WeightB = 0.25f;
					FloatTest.InputA = FFloatAnimationAttribute({ 5.0f });
					FloatTest.InputB.Reset();
					FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 1 - expected to produce a value but received none");
							}

							constexpr float ExpectedValue = 5.0f;
							if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
							{
								return FString::Format(TEXT("Layer - 0.25 weight, case 1 - expected {0}, received {1}"), { ExpectedValue, Result->Value });
							}

							return TOptional<FString>();
						};

					FloatTest.Run(SetA, SetB);
				}
			}

			// Value in layer but not in base
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
					FloatTest.AttributeName = "AttrC";
					FloatTest.WeightB = 0.25f;
					FloatTest.InputA.Reset();
					FloatTest.InputB = FFloatAnimationAttribute({ 8.0f });
					FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
						{
							if (Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 2 - expected to not produce a value but received one");
							}

							return TOptional<FString>();
						};

					FloatTest.Run(SetB, SetC);
				}
			}

			// Value in both base and layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
					FloatTest.AttributeName = "AttrB";
					FloatTest.WeightB = 0.25f;
					FloatTest.InputA = FFloatAnimationAttribute({ 5.0f });
					FloatTest.InputB = FFloatAnimationAttribute({ 8.0f });
					FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 3 - expected to produce a value but received none");
							}

							constexpr float ExpectedValue = (0.75f * 5.0f) + (0.25F * 8.0f);
							if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
							{
								return FString::Format(TEXT("Layer - 0.25 weight, case 3 - expected {0}, received {1}"), { ExpectedValue, Result->Value });
							}

							return TOptional<FString>();
						};

					FloatTest.Run(SetA, SetB);
				}
			}
		}

		// Make Additive Space
		{
			INFO("MakeAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FFloatAnimationAttribute, EInplaceTransformationSupport::Disallow> FloatTest;
				FloatTest.AttributeName = "AttrA";
				FloatTest.InputA.Value = 5.0f;
				FloatTest.InputB.Value = 8.0f;
				FloatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FMakeAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, OutputValues);
					};
				FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("MakeAdditiveSpace - expected to produce a value but received none");
						}
						constexpr float ExpectedValue = 8.0f - 5.0f;
						if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
						{
							return FString::Format(TEXT("MakeAdditiveSpace - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				FloatTest.Run(SetA);
			}
		}

		// Apply Additive Space
		{
			INFO("ApplyAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
				FloatTest.AttributeName = "AttrA";
				FloatTest.InputA.Value = 5.0f;
				FloatTest.InputB.Value = 8.0f;
				FloatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 0.25 weight - expected to produce a value but received none");
						}
						constexpr float ExpectedValue = 5.0f + (0.25f * 8.0f);
						if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
						{
							return FString::Format(TEXT("ApplyAdditiveSpace - 0.25 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				FloatTest.Run(SetA);
			}

			// 1.5 weight extrapolates the additive
			// Per-value weights take a different code path for bound values, the unbound path uses the default weight
			for (const bool bUsePerValueWeights : { false, true })
			{
				INFO("PerValueWeights=" << bUsePerValueWeights);

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FFloatAnimationAttribute, EInplaceTransformationSupport::Allow> FloatTest;
				FloatTest.AttributeName = "AttrA";
				FloatTest.InputA.Value = 5.0f;
				FloatTest.InputB.Value = 8.0f;
				FloatTest.ApplyTransformer = [bUsePerValueWeights](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						if (bUsePerValueWeights)
						{
							FValueBundleHeap PerValueWeights(InputAValues.GetNamedSet());
							const FAttributeMappingKey WeightMappingKey = FAttributeMappingKey::MakeFromTo(FFloatAnimationAttribute::StaticStruct(), FFloatAnimationAttribute::StaticStruct());
							PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(WeightMappingKey)->FillWithValue(FFloatAnimationAttribute{ 1.5f });
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, PerValueWeights, 1.5f, OutputValues);
						}
						else
						{
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.5f, OutputValues);
						}
					};
				FloatTest.IsExpectedResult = [&](TOptional<FFloatAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.5 weight - expected to produce a value but received none");
						}
						constexpr float ExpectedValue = 5.0f + (1.5f * 8.0f);
						if (!FMath::IsNearlyEqual(Result->Value, ExpectedValue))
						{
							return FString::Format(TEXT("ApplyAdditiveSpace - 1.5 weight - expected {0}, received {1}"), { ExpectedValue, Result->Value });
						}
						return TOptional<FString>();
					};

				FloatTest.Run(SetA);
			}
		}

		// Normalize
		// Nothing to do
	}
}
