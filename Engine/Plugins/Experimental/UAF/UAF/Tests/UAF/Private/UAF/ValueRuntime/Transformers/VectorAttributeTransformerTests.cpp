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
	TEST_CASE("UAF.ValueRuntime.Transformers.VectorAttribute", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid("SetA");
		FUAFSetGuid SetBGuid = SetCollection->FindSetGuid("SetB");
		FUAFSetGuid SetCGuid = SetCollection->FindSetGuid("SetC");

		SetBinding->AddAttributeToSet(TEXT("AttrA"), FVectorAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrB"), FVectorAnimationAttribute::StaticStruct(), SetBGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrC"), FVectorAnimationAttribute::StaticStruct(), SetCGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");
		const FNamedSetSchema& SetB = *Schema->FindNamedSet("SetB");
		const FNamedSetSchema& SetC = *Schema->FindNamedSet("SetC");

		// Overwrite
		{
			INFO("Overwrite");
			// 0.25 weight
			{
				FTransformerUnaryTest<FVectorAnimationAttribute, false> VectorTest;
				VectorTest.AttributeName = "AttrA";
				VectorTest.Input.Value = FVector(1.0f, 2.0f, 3.0f);
				VectorTest.ApplyTransformer = [](const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FOverwrite::Apply(TransformerMap, InputValues, 0.25f, OutputValues);
					};
				VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Overwrite - 0.25 weight - expected to produce a value but received none");
						}

						const FVector ExpectedValue = FVector(1.0f, 2.0f, 3.0f) * 0.25f;
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Format(TEXT("Overwrite - 0.25 weight - expected {0}, Received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}

						return TOptional<FString>();
					};

				VectorTest.Run(SetA);
			}
		}

		// Accumulate
		{
			INFO("Accumulate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FAccumulate, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
				VectorTest.AttributeName = "AttrA";
				VectorTest.InputA.Value = FVector(1.0f, 2.0f, 3.0f);
				VectorTest.InputB.Value = FVector(4.0f, 5.0f, 6.0f);
				VectorTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FAccumulate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Accumulate - 0.25 weight - expected to produce a value but received none");
						}
						const FVector ExpectedValue = FVector(1.0f, 2.0f, 3.0f) + 0.25f * FVector(4.0f, 5.0f, 6.0f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Format(TEXT("Accumulate - 0.25 weight - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}
						return TOptional<FString>();
					};

				VectorTest.Run(SetA);
			}
		}

		// Interpolate
		{
			INFO("Interpolate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FInterpolate, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
				VectorTest.AttributeName = "AttrA";
				VectorTest.InputA.Value = FVector(1.0f, 2.0f, 3.0f);
				VectorTest.InputB.Value = FVector(4.0f, 5.0f, 6.0f);
				VectorTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FInterpolate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Interpolate - 0.25 weight -expected to produce a value but received none");
						}

						const FVector ExpectedValue = 0.75f * FVector(1.0f, 2.0f, 3.0f) + 0.25f * FVector(4.0f, 5.0f, 6.0f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Format(TEXT("Interpolate - 0.25 weight - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}

						return TOptional<FString>();
					};

				VectorTest.Run(SetA);
			}
		}

		// Layer
		{
			INFO("Layer");
			// Value in base but not in layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
					VectorTest.AttributeName = "AttrA";
					VectorTest.WeightB = 0.25f;
					VectorTest.InputA = FVectorAnimationAttribute({ FVector(1.0f, 2.0f, 3.0f) });
					VectorTest.InputB.Reset();
					VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 1 - expected to produce a value but received none");
							}

							const FVector ExpectedValue = FVector(1.0f, 2.0f, 3.0f);
							if (!ExpectedValue.Equals(Result->Value))
							{
								return FString::Format(TEXT("Layer - 0.25 weight, case 1 - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
							}

							return TOptional<FString>();
						};

					VectorTest.Run(SetA, SetB);
				}
			}

			// Value in layer but not in base
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
					VectorTest.AttributeName = "AttrC";
					VectorTest.WeightB = 0.25f;
					VectorTest.InputA.Reset();
					VectorTest.InputB = FVectorAnimationAttribute({ FVector(1.0f, 2.0f, 3.0f) });
					VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
						{
							if (Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 2 - expected to not produce a value but received one");
							}

							return TOptional<FString>();
						};

					VectorTest.Run(SetB, SetC);
				}
			}

			// Value in both base and layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
					VectorTest.AttributeName = "AttrB";
					VectorTest.WeightB = 0.25f;
					VectorTest.InputA = FVectorAnimationAttribute({ FVector(1.0f, 2.0f, 3.0f) });
					VectorTest.InputB = FVectorAnimationAttribute({ FVector(4.0f, 5.0f, 6.0f) });
					VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 3 - expected to produce a value but received none");
							}

							const FVector ExpectedValue = 0.75f * FVector(1.0f, 2.0f, 3.0f) + 0.25f * FVector(4.0f, 5.0f, 6.0f);
							if (!ExpectedValue.Equals(Result->Value))
							{
								return FString::Format(TEXT("Layer - 0.25 weight, case 3 - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
							}

							return TOptional<FString>();
						};

					VectorTest.Run(SetA, SetB);
				}
			}
		}

		// Make Additive Space
		{
			INFO("MakeAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FVectorAnimationAttribute, EInplaceTransformationSupport::Disallow> VectorTest;
				VectorTest.AttributeName = "AttrA";
				VectorTest.InputA = FVectorAnimationAttribute({ FVector(1.0f, 2.0f, 3.0f) });
				VectorTest.InputB = FVectorAnimationAttribute({ FVector(4.0f, 5.0f, 6.0f) });
				VectorTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FMakeAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, OutputValues);
					};
				VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("MakeAdditiveSpace - expected to produce a value but received none");
						}

						const FVector ExpectedValue = FVector(4.0f, 5.0f, 6.0f) - FVector(1.0f, 2.0f, 3.0f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Format(TEXT("MakeAdditiveSpace - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}

						return TOptional<FString>();
					};

				VectorTest.Run(SetA);
			}
		}

		// Apply Additive Space
		{
			INFO("ApplyAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
				VectorTest.AttributeName = "AttrA";
				VectorTest.InputA = FVectorAnimationAttribute({ FVector(1.0f, 2.0f, 3.0f) });
				VectorTest.InputB = FVectorAnimationAttribute({ FVector(4.0f, 5.0f, 6.0f) });
				VectorTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 0.25 weight - expected to produce a value but received none");
						}

						const FVector ExpectedValue = FVector(1.0f, 2.0f, 3.0f) + 0.25f * FVector(4.0f, 5.0f, 6.0f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Format(TEXT("ApplyAdditiveSpace - 0.25 weight - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}

						return TOptional<FString>();
					};

				VectorTest.Run(SetA);
			}

			// 1.5 weight extrapolates the additive
			// Per-value weights take a different code path for bound values, the unbound path uses the default weight
			for (const bool bUsePerValueWeights : { false, true })
			{
				INFO("PerValueWeights=" << bUsePerValueWeights);

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FVectorAnimationAttribute, EInplaceTransformationSupport::Allow> VectorTest;
				VectorTest.AttributeName = "AttrA";
				VectorTest.InputA = FVectorAnimationAttribute({ FVector(1.0f, 2.0f, 3.0f) });
				VectorTest.InputB = FVectorAnimationAttribute({ FVector(4.0f, 5.0f, 6.0f) });
				VectorTest.ApplyTransformer = [bUsePerValueWeights](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						if (bUsePerValueWeights)
						{
							FValueBundleHeap PerValueWeights(InputAValues.GetNamedSet());
							const FAttributeMappingKey WeightMappingKey = FAttributeMappingKey::MakeFromTo(FVectorAnimationAttribute::StaticStruct(), FFloatAnimationAttribute::StaticStruct());
							PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(WeightMappingKey)->FillWithValue(FFloatAnimationAttribute{ 1.5f });
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, PerValueWeights, 1.5f, OutputValues);
						}
						else
						{
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.5f, OutputValues);
						}
					};
				VectorTest.IsExpectedResult = [&](TOptional<FVectorAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.5 weight - expected to produce a value but received none");
						}
						const FVector ExpectedValue = FVector(1.0f, 2.0f, 3.0f) + 1.5f * FVector(4.0f, 5.0f, 6.0f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Format(TEXT("ApplyAdditiveSpace - 1.5 weight - expected {0}, received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}
						return TOptional<FString>();
					};

				VectorTest.Run(SetA);
			}
		}
	}
}
