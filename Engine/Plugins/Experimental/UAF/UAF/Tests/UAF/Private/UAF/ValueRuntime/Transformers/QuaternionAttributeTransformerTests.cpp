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
#include "UAF/ValueRuntime/Transformers/Normalize.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{
	TEST_CASE("UAF.ValueRuntime.Transformers.QuaternionAttribute", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
		FUAFSetGuid SetBGuid = SetCollection->FindSetGuid(TEXT("SetB"));
		FUAFSetGuid SetCGuid = SetCollection->FindSetGuid(TEXT("SetC"));

		SetBinding->AddAttributeToSet(TEXT("AttrA"), FQuaternionAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrB"), FQuaternionAnimationAttribute::StaticStruct(), SetBGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrC"), FQuaternionAnimationAttribute::StaticStruct(), SetCGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");
		const FNamedSetSchema& SetB = *Schema->FindNamedSet("SetB");
		const FNamedSetSchema& SetC = *Schema->FindNamedSet("SetC");

		const FQuat QuatValueA = FQuat(0.0f, 1.0f, 2.0f, 0.0f);
		const FQuat QuatValueB = FQuat(0.0f, 1.0f, 0.0f, 1.0f);

		// Overwrite
		{
			INFO("Overwrite");
			// 0.25 weight
			{
				FTransformerUnaryTest<FQuaternionAnimationAttribute, false> QuatTest;
				QuatTest.AttributeName = "AttrA";
				QuatTest.Input.Value = QuatValueA;
				QuatTest.ApplyTransformer = [](const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FOverwrite::Apply(TransformerMap, InputValues, 0.25f, OutputValues);
					};
				QuatTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Overwrite - 0.25 weight - expected to produce a value but received none");
						}

						const FQuat ExpectedValue(0.0f, 0.25f, 0.5f, 0.0f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("Overwrite - 0.25 weight - expected %s, Received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
						}

						return TOptional<FString>();
					};

				QuatTest.Run(SetA);
			}
		}

		// Accumulate
		{
			INFO("Accumulate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FAccumulate, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Allow> QuatTest;
				QuatTest.AttributeName = "AttrA";
				QuatTest.InputA.Value = QuatValueA;
				QuatTest.InputB.Value = QuatValueB;
				QuatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FAccumulate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				QuatTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Accumulate - 0.25 weight - expected to produce a value but received none");
						}
						const FQuat ExpectedValue(0.0f, 1.25f, 2.0f, 0.25f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("Accumulate - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
						}
						return TOptional<FString>();
					};

				QuatTest.Run(SetA);
			}
		}

		// Interpolate
		{
			INFO("Interpolate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FInterpolate, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Allow> QuatTest;
				QuatTest.AttributeName = "AttrA";
				QuatTest.InputA.Value = QuatValueA;
				QuatTest.InputB.Value = QuatValueB;
				QuatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FInterpolate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				QuatTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Interpolate - 0.25 weight - expected to produce a value but received none");
						}
						const FQuat ExpectedValue = FQuat::FastLerp(QuatValueA, QuatValueB, 0.25f).GetNormalized();
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("Interpolate - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
						}
						return TOptional<FString>();
					};

				QuatTest.Run(SetA);
			}
		}

		// Layer
		{
			INFO("Layer");
			// Value in layer but not in base
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Allow> QuatTest;
					QuatTest.AttributeName = "AttrC";
					QuatTest.WeightB = 0.25f;
					QuatTest.InputA.Reset();
					QuatTest.InputB = FQuaternionAnimationAttribute({ QuatValueB });
					QuatTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
						{
							if (Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 2 - expected to not produce a value but received one");
							}

							return TOptional<FString>();
						};

					QuatTest.Run(SetB, SetC);
				}
			}

			// Value in both base and layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Allow> QuatTest;
					QuatTest.AttributeName = "AttrB";
					QuatTest.WeightB = 0.25f;
					QuatTest.InputA = FQuaternionAnimationAttribute({ QuatValueA });
					QuatTest.InputB = FQuaternionAnimationAttribute({ QuatValueB });
					QuatTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 3 - expected to produce a value but received none");
							}

							// = (1-0.25)*FQuat(0,0,0,1) + 0.25*FQuat(0,0,1,0) = FQuat(0,0,0.25,0.75)
							const FQuat ExpectedValue = FQuat::FastLerp(QuatValueA, QuatValueB, 0.25f).GetNormalized();
							if (!ExpectedValue.Equals(Result->Value))
							{
								return FString::Printf(TEXT("Layer - 0.25 weight, case 3 - expected %s, received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
							}

							return TOptional<FString>();
						};

					QuatTest.Run(SetA, SetB);
				}
			}
		}

		// Make Additive Space
		{
			INFO("MakeAdditiveSpace");
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Disallow> QuatTest;
				QuatTest.AttributeName = "AttrA";
				QuatTest.InputA.Value = QuatValueA;
				QuatTest.InputB.Value = QuatValueB;
				QuatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FMakeAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, OutputValues);
					};
				QuatTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("MakeAdditiveSpace - expected to produce a value but received none");
						}
						const FQuat ExpectedValue = (QuatValueB * QuatValueA.Inverse()).GetNormalized();
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("MakeAdditiveSpace - expected %s, received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
						}
						return TOptional<FString>();
					};

				QuatTest.Run(SetA);
			}
		}

		// Apply Additive Space
		{
			INFO("ApplyAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Allow> QuatTest;
				QuatTest.AttributeName = "AttrA";
				QuatTest.InputA.Value = QuatValueA;
				QuatTest.InputB.Value = QuatValueB;
				QuatTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				QuatTest.IsExpectedResult = [QuatValueA, QuatValueB](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 0.25 weight - expected to produce a value but received none");
						}
						const FQuat WeightedRotation = FQuat::FastLerp(FQuat::Identity, QuatValueB, 0.25f);
						const FQuat ExpectedValue = (WeightedRotation * QuatValueA).GetNormalized();
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
						}
						return TOptional<FString>();
					};

				QuatTest.Run(SetA);
			}

			// 1.5 weight extrapolates the additive, the rotation angle scales exactly
			// Per-value weights take a different code path for bound values, the unbound path uses the default weight
			for (const bool bUsePerValueWeights : { false, true })
			{
				INFO("PerValueWeights=" << bUsePerValueWeights);

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FQuaternionAnimationAttribute, EInplaceTransformationSupport::Allow> QuatTest;
				QuatTest.AttributeName = "AttrA";
				QuatTest.InputA.Value = QuatValueA;
				QuatTest.InputB.Value = QuatValueB;
				QuatTest.ApplyTransformer = [bUsePerValueWeights](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						if (bUsePerValueWeights)
						{
							FValueBundleHeap PerValueWeights(InputAValues.GetNamedSet());
							const FAttributeMappingKey WeightMappingKey = FAttributeMappingKey::MakeFromTo(FQuaternionAnimationAttribute::StaticStruct(), FFloatAnimationAttribute::StaticStruct());
							PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(WeightMappingKey)->FillWithValue(FFloatAnimationAttribute{ 1.5f });
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, PerValueWeights, 1.5f, OutputValues);
						}
						else
						{
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.5f, OutputValues);
						}
					};
				QuatTest.IsExpectedResult = [QuatValueA, QuatValueB](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.5 weight - expected to produce a value but received none");
						}
						// The additive rotates 90 degrees around Y, the 1.5 weight scales the angle to 135 degrees
						const FQuat WeightedRotation(FVector::YAxisVector, 0.75 * UE_DOUBLE_PI);
						const FQuat ExpectedValue = (WeightedRotation * QuatValueA).GetNormalized();
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.5 weight - expected %s, received %s"), *ExpectedValue.ToString(), *Result->Value.ToString());
						}
						return TOptional<FString>();
					};

				QuatTest.Run(SetA);
			}
		}

		// Normalize
		{
			INFO("Normalize");
			FTransformerUnaryTest<FQuaternionAnimationAttribute, true> BoneTransformTest;
			BoneTransformTest.AttributeName = "AttrA";
			BoneTransformTest.Input.Value = FQuat(0.2f, 0.5f, 0.3f, 0.1f);
			BoneTransformTest.ApplyTransformer = [](FValueBundleHeap& InputValues)
				{
					const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
					Transformers::FNormalize::Apply(TransformerMap, InputValues);
				};
			BoneTransformTest.IsExpectedResult = [&](TOptional<FQuaternionAnimationAttribute> Result) -> TOptional<FString>
				{
					if (!Result.IsSet())
					{
						return FString("Normalize - expected to produce a value but received none");
					}
					const FQuat ExpectedValue = FQuat(0.2f, 0.5f, 0.3f, 0.1f).GetNormalized();
					if (!ExpectedValue.Equals(Result->Value))
					{
						return FString::Format(TEXT("Normalize - expected {0}, Received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
					}

					return TOptional<FString>();
				};

			BoneTransformTest.Run(SetA);
		}
	}
}
