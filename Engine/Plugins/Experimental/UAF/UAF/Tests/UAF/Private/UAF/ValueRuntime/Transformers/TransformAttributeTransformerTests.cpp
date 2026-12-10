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
	TEST_CASE("UAF.ValueRuntime.Transformers.TransformAttribute", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding({});
		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
		FUAFSetGuid SetBGuid = SetCollection->FindSetGuid(TEXT("SetB"));
		FUAFSetGuid SetCGuid = SetCollection->FindSetGuid(TEXT("SetC"));

		SetBinding->AddAttributeToSet(TEXT("AttrA"), FTransformAnimationAttribute::StaticStruct(), SetAGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrB"), FTransformAnimationAttribute::StaticStruct(), SetBGuid);
		SetBinding->AddAttributeToSet(TEXT("AttrC"), FTransformAnimationAttribute::StaticStruct(), SetCGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");
		const FNamedSetSchema& SetB = *Schema->FindNamedSet("SetB");
		const FNamedSetSchema& SetC = *Schema->FindNamedSet("SetC");

		const FTransform TransformValueA(FQuat::Identity, FVector(100.0f, 200.0f, 300.0f), FVector::OneVector);
		const FTransform TransformValueB(FQuat(0.0f, 1.0f, 0.0f, 0.0f), FVector(400.0f, 500.0f, 600.0f), FVector(2.0f, 2.0f, 2.0f));

		// Overwrite
		{
			INFO("Overwrite");
			// 0.25 weight
			{
				FTransformerUnaryTest<FTransformAnimationAttribute, false> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.Input.Value = TransformValueA;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FOverwrite::Apply(TransformerMap, InputValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Overwrite - 0.25 weight - expected to produce a value but received none");
						}

						const FTransform ExpectedValue = TransformValueA * ScalarRegister(0.25f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("Overwrite - 0.25 weight - expected %s, Received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}
		}

		// Accumulate
		{
			INFO("Accumulate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FAccumulate, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = TransformValueA;
				TransformTest.InputB.Value = TransformValueB;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FAccumulate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Accumulate - 0.25 weight - expected to produce a value but received none");
						}

						const FTransform ExpectedValue = TransformValueA + (TransformValueB * ScalarRegister(0.25f));
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("Accumulate - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}
		}

		// Interpolate
		{
			INFO("Interpolate");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FInterpolate, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = TransformValueA;
				TransformTest.InputB.Value = TransformValueB;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FInterpolate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Interpolate - 0.25 weight - expected to produce a value but received none");
						}

						FTransform ExpectedValue = TransformValueA;
						ExpectedValue.BlendWith(TransformValueB, 0.25f);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("Interpolate - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}
		}

		// Layer
		{
			INFO("Layer");
			// Value in layer but not in base
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
					TransformTest.AttributeName = "AttrC";
					TransformTest.WeightB = 0.25f;
					TransformTest.InputA.Reset();
					TransformTest.InputB = FTransformAnimationAttribute({ TransformValueB });
					TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
						{
							if (Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 2 - expected to not produce a value but received one");
							}

							return TOptional<FString>();
						};

					TransformTest.Run(SetB, SetC);
				}
			}

			// Value in both base and layer
			{
				// Weight 0.25
				{
					FTransformerBinaryTest<Transformers::FLayer, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
					TransformTest.AttributeName = "AttrB";
					TransformTest.WeightB = 0.25f;
					TransformTest.InputA = FTransformAnimationAttribute({ TransformValueA });
					TransformTest.InputB = FTransformAnimationAttribute({ TransformValueB });
					TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 3 - expected to produce a value but received none");
							}

							FTransform ExpectedValue = TransformValueA;
							ExpectedValue.BlendWith(TransformValueB, 0.25f);
							if (!ExpectedValue.Equals(Result->Value))
							{
								return FString::Printf(TEXT("Layer - 0.25 weight, case 3 - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
							}

							return TOptional<FString>();
						};

					TransformTest.Run(SetA, SetB);
				}
			}
		}

		// Make Additive Space
		{
			INFO("MakeAdditiveSpace");
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FTransformAnimationAttribute, EInplaceTransformationSupport::Disallow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = TransformValueA;
				TransformTest.InputB.Value = TransformValueB;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FMakeAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, OutputValues);
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("MakeAdditiveSpace - expected to produce a value but received none");
						}

						FTransform ExpectedValue = TransformValueB;
						FAnimationRuntime::ConvertTransformToAdditive(ExpectedValue, TransformValueA);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("MakeAdditiveSpace - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}
		}

		// Apply Additive Space
		{
			INFO("ApplyAdditiveSpace");
			// 0.25 weight
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = TransformValueA;
				TransformTest.InputB.Value = TransformValueB;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 0.25 weight - expected to produce a value but received none");
						}

						FTransform ExpectedValue = TransformValueA;
						FTransform::BlendFromIdentityAndAccumulate(ExpectedValue, TransformValueB, ScalarRegister(0.25f));
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}

			// 1.0 weight adds the full additive
			{
				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = TransformValueA;
				TransformTest.InputB.Value = TransformValueB;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.0f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.0 weight - expected to produce a value but received none");
						}

						if (!Result->Value.IsRotationNormalized())
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.0 weight - expected a normalized rotation, received %s"), *Result->Value.GetRotation().ToString());
						}

						const FQuat ExpectedRotation = TransformValueB.GetRotation() * TransformValueA.GetRotation();
						const FVector ExpectedTranslation = TransformValueA.GetTranslation() + TransformValueB.GetTranslation();
						const FVector ExpectedScale = TransformValueA.GetScale3D() * (FVector::OneVector + TransformValueB.GetScale3D());
						const FTransform ExpectedValue(ExpectedRotation, ExpectedTranslation, ExpectedScale);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.0 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}

			// 1.5 weight extrapolates the rotation, translation, and scale of the additive
			// Per-value weights take a different code path for bound values, the unbound path uses the default weight
			for (const bool bUsePerValueWeights : { false, true })
			{
				INFO("PerValueWeights=" << bUsePerValueWeights);

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = TransformValueA;
				TransformTest.InputB.Value = TransformValueB;
				TransformTest.ApplyTransformer = [bUsePerValueWeights](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						if (bUsePerValueWeights)
						{
							FValueBundleHeap PerValueWeights(InputAValues.GetNamedSet());
							const FAttributeMappingKey WeightMappingKey = FAttributeMappingKey::MakeFromTo(FTransformAnimationAttribute::StaticStruct(), FFloatAnimationAttribute::StaticStruct());
							PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(WeightMappingKey)->FillWithValue(FFloatAnimationAttribute{ 1.5f });
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, PerValueWeights, 1.5f, OutputValues);
						}
						else
						{
							Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.5f, OutputValues);
						}
					};
				TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.5 weight - expected to produce a value but received none");
						}

						if (!Result->Value.IsRotationNormalized())
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.5 weight - expected a normalized rotation, received %s"), *Result->Value.GetRotation().ToString());
						}

						// The additive rotates 180 degrees around Y, the 1.5 weight scales the angle to 270 degrees
						const FQuat ExpectedRotation = FQuat(FVector::YAxisVector, 1.5 * UE_DOUBLE_PI) * TransformValueA.GetRotation();
						const FVector ExpectedTranslation = TransformValueA.GetTranslation() + 1.5 * TransformValueB.GetTranslation();
						const FVector ExpectedScale = TransformValueA.GetScale3D() * (FVector::OneVector + 1.5 * TransformValueB.GetScale3D());
						const FTransform ExpectedValue(ExpectedRotation, ExpectedTranslation, ExpectedScale);
						if (!ExpectedValue.Equals(Result->Value))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.5 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}
		}

		// Normalize
		{
			INFO("Normalize");
			FTransformerUnaryTest<FTransformAnimationAttribute, true> TransformTest;
			TransformTest.AttributeName = "AttrA";
			TransformTest.Input.Value = FTransform(FQuat(0.2f, 0.5f, 0.3f, 0.1f), FVector(100.0f, 50.0f, 25.0f), FVector(1.0f));
			TransformTest.ApplyTransformer = [](FValueBundleHeap& InputValues)
				{
					const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
					Transformers::FNormalize::Apply(TransformerMap, InputValues);
				};
			TransformTest.IsExpectedResult = [&](TOptional<FTransformAnimationAttribute> Result) -> TOptional<FString>
				{
					if (!Result.IsSet())
					{
						return FString("Normalize - expected to produce a value but received none");
					}

					FTransform ExpectedValue = FTransform(FQuat(0.2f, 0.5f, 0.3f, 0.1f), FVector(100.0f, 50.0f, 25.0f), FVector(1.0f));
					ExpectedValue.NormalizeRotation();
					if (!ExpectedValue.Equals(Result->Value))
					{
						return FString::Format(TEXT("Normalize - expected {0}, Received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
					}

					return TOptional<FString>();
				};

			TransformTest.Run(SetA);
		}
	}
}
