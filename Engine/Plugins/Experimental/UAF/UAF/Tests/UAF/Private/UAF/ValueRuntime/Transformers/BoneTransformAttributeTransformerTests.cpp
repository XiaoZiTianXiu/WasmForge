// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "TransformerTestUtil.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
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
	TEST_CASE("UAF.ValueRuntime.Transformers.BoneTransformAttribute", "[UAF][unit][MustPass]")
	{
		ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

		TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = BuildSetBinding([](TNonNullPtr<USkeleton> Skeleton)
			{
				// Not terribly clean, we cast away the 'const' to modify the skeleton
				FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
				FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

				SkeletonModifier.Add(FMeshBoneInfo(TEXT("AttrA"), TEXT("AttrA"), INDEX_NONE), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("AttrB"), TEXT("AttrB"), 0), FTransform::Identity);
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("AttrC"), TEXT("AttrC"), 0), FTransform::Identity);

				// When our modifier is destroyed here, it will rebuild the skeleton
			});

		REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
		const UAbstractSkeletonSetCollection* SetCollection = SetBinding->GetSetCollection();

		FUAFSetGuid SetAGuid = SetCollection->FindSetGuid(TEXT("SetA"));
		FUAFSetGuid SetBGuid = SetCollection->FindSetGuid(TEXT("SetB"));
		FUAFSetGuid SetCGuid = SetCollection->FindSetGuid(TEXT("SetC"));

		SetBinding->AddBoneToSet(TEXT("AttrA"), SetAGuid);
		SetBinding->AddBoneToSet(TEXT("AttrB"), SetBGuid);
		SetBinding->AddBoneToSet(TEXT("AttrC"), SetCGuid);

		const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
		const FNamedSetSchema& SetA = *Schema->FindNamedSet("SetA");
		const FNamedSetSchema& SetB = *Schema->FindNamedSet("SetB");
		const FNamedSetSchema& SetC = *Schema->FindNamedSet("SetC");

		const FTransform TransformValueA(FQuat::Identity, FVector(100.0, 200.0, 300.0), FVector(31.04, 123.3, 0.133));
		const FTransform TransformValueB(FQuat(0.0, 1.0, 0.0, 0.0), FVector(400.0, 500.0, 600.0), FVector(2.31, 12.14, 0.145));

		// Each transformer is exercised against every bone transform storage format (transform type x float precision)
		// to validate that the format-specific getter/setter paths are correct.
		// Inputs and expected results are passed through SanitizeForFormat so they only carry scale a given format can
		// represent (otherwise storing them would ensure - see TransformSetter) and so the expectation matches the scale
		// the format's getter returns. VQV/Float64 is the lossless reference: it is the only format where the bound and
		// unbound paths agree, so the unbound path is validated only there (it is format-agnostic and always lossless).
		const EBoneTransformType LosslessFormat = EBoneTransformType::VQVd;

		// For Float32 formats the transformer computes in single precision while the expectation is computed in double
		// precision, so a slightly looser tolerance absorbs the rounding difference. A real arithmetic bug for these
		// magnitudes is far larger than this tolerance.
		auto ToleranceFor = [](EBoneTransformType TransformType) -> float
			{
				return TransformType == EBoneTransformType::VQSf || TransformType == EBoneTransformType::VQVf ? 1.0e-3f : 1.0e-4f;
			};

		// Overwrite
		{
			INFO("Overwrite");
			// 0.25 weight
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerUnaryTest<FBoneTransformAnimationAttribute, false> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.Input.Value = SanitizeForFormat(TransformType, TransformValueA);
				TransformTest.MakeInputBoundMap = MakeBoneTransformMapFactory(TransformType);
				TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FOverwrite::Apply(TransformerMap, InputValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Overwrite - 0.25 weight - expected to produce a value but received none");
						}

						// Output format equals the input format, so both the input and the result use TransformType
						const FTransform Computed = SanitizeForFormat(TransformType, TransformValueA) * ScalarRegister(0.25f);
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, Computed);
						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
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
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerBinaryTest<Transformers::FAccumulate, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = SanitizeForFormat(TransformType, TransformValueA);
				TransformTest.InputB.Value = SanitizeForFormat(TransformType, TransformValueB);
				TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
				TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
				TransformTest.bValidateUnbound = TransformType == LosslessFormat;
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FAccumulate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Accumulate - 0.25 weight - expected to produce a value but received none");
						}

						// Both inputs share Format, so the output format is Max(Format, Format) == Format
						const FTransform Computed = SanitizeForFormat(TransformType, TransformValueA) + (SanitizeForFormat(TransformType, TransformValueB) * ScalarRegister(0.25f));
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, Computed);
						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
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
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerBinaryTest<Transformers::FInterpolate, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = SanitizeForFormat(TransformType, TransformValueA);
				TransformTest.InputB.Value = SanitizeForFormat(TransformType, TransformValueB);
				TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
				TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
				TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FInterpolate::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Interpolate - 0.25 weight - expected to produce a value but received none");
						}

						FTransform Computed = SanitizeForFormat(TransformType, TransformValueA);
						Computed.BlendWith(SanitizeForFormat(TransformType, TransformValueB), 0.25f);
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, Computed);
						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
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
				for (EBoneTransformType TransformType : AllBoneTransformTypes())
				{
					INFO("TransformType=" << static_cast<int32>(TransformType));

					FTransformerBinaryTest<Transformers::FLayer, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
					TransformTest.AttributeName = "AttrC";
					TransformTest.WeightB = 0.25f;
					TransformTest.InputA.Reset();
					TransformTest.InputB = FBoneTransformAnimationAttribute({ SanitizeForFormat(TransformType, TransformValueB) });
					TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
					TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
					TransformTest.IsExpectedResult = [&](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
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
				for (EBoneTransformType TransformType : AllBoneTransformTypes())
				{
					INFO("TransformType=" << static_cast<int32>(TransformType));

					FTransformerBinaryTest<Transformers::FLayer, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
					TransformTest.AttributeName = "AttrB";
					TransformTest.WeightB = 0.25f;
					TransformTest.InputA = FBoneTransformAnimationAttribute({ SanitizeForFormat(TransformType, TransformValueA) });
					TransformTest.InputB = FBoneTransformAnimationAttribute({ SanitizeForFormat(TransformType, TransformValueB) });
					TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
					TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
					TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
					TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
						{
							if (!Result.IsSet())
							{
								return FString("Layer - 0.25 weight, case 3 - expected to produce a value but received none");
							}

							FTransform Computed = SanitizeForFormat(TransformType, TransformValueA);
							Computed.BlendWith(SanitizeForFormat(TransformType, TransformValueB), 0.25f);
							const FTransform ExpectedValue = SanitizeForFormat(TransformType, Computed);
							if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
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
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Disallow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = SanitizeForFormat(TransformType, TransformValueA);
				TransformTest.InputB.Value = SanitizeForFormat(TransformType, TransformValueB);
				TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
				TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
				TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FMakeAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, OutputValues);
					};
				TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("MakeAdditiveSpace - expected to produce a value but received none");
						}

						FTransform Computed = SanitizeForFormat(TransformType, TransformValueB);
						FAnimationRuntime::ConvertTransformToAdditive(Computed, SanitizeForFormat(TransformType, TransformValueA));
						// The output is an additive transform, so VQ uses the additive default scale
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, Computed);
						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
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
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = SanitizeForFormat(TransformType, TransformValueA);
				TransformTest.InputB.Value = SanitizeForFormat(TransformType, TransformValueB);
				TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
				TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
				TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 0.25f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 0.25 weight - expected to produce a value but received none");
						}

						FTransformAnimationAttribute TransformAttribute(SanitizeForFormat(TransformType, TransformValueA));
						TransformAttribute.Accumulate(FTransformAnimationAttribute(SanitizeForFormat(TransformType, TransformValueB)), 0.25f, EAdditiveAnimationType::AAT_LocalSpaceBase);
						// Applying an additive produces a regular local-space pose, so VQ uses the non-additive default scale
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, TransformAttribute.Value);
						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 0.25 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}

			// 1.0 weight adds the full additive
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
				TransformTest.AttributeName = "AttrA";
				TransformTest.InputA.Value = SanitizeForFormat(TransformType, TransformValueA);
				TransformTest.InputB.Value = SanitizeForFormat(TransformType, TransformValueB);
				TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
				TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
				TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
				TransformTest.ApplyTransformer = [](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
					{
						const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.0f, OutputValues);
					};
				TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("ApplyAdditiveSpace - 1.0 weight - expected to produce a value but received none");
						}

						if (!Result->Value.IsRotationNormalized())
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.0 weight - expected a normalized rotation, received %s"), *Result->Value.GetRotation().ToString());
						}

						const FTransform BaseValue = SanitizeForFormat(TransformType, TransformValueA);
						const FTransform AdditiveValue = SanitizeForFormat(TransformType, TransformValueB);
						const FQuat ExpectedRotation = AdditiveValue.GetRotation() * BaseValue.GetRotation();
						const FVector ExpectedTranslation = BaseValue.GetTranslation() + AdditiveValue.GetTranslation();
						const FVector ExpectedScale = BaseValue.GetScale3D() * (FVector::OneVector + AdditiveValue.GetScale3D());
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, FTransform(ExpectedRotation, ExpectedTranslation, ExpectedScale));
						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
						{
							return FString::Printf(TEXT("ApplyAdditiveSpace - 1.0 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
						}

						return TOptional<FString>();
					};

				TransformTest.Run(SetA);
			}

			// 1.5 weight extrapolates the rotation, translation, and scale of the additive, on the bound and unbound paths
			// Per-value weights take a different code path for bound values, the unbound path uses the default weight
			for (const bool bUsePerValueWeights : { false, true })
			{
				for (EBoneTransformType TransformType : AllBoneTransformTypes())
				{
					INFO("TransformType=" << static_cast<int32>(TransformType) << " PerValueWeights=" << bUsePerValueWeights);

					FTransformerBinaryTest<Transformers::FMakeAdditiveSpace, FBoneTransformAnimationAttribute, EInplaceTransformationSupport::Allow> TransformTest;
					TransformTest.AttributeName = "AttrA";
					TransformTest.InputA.Value = SanitizeForFormat(TransformType, TransformValueA);
					TransformTest.InputB.Value = SanitizeForFormat(TransformType, TransformValueB);
					TransformTest.MakeInputBoundMapA = MakeBoneTransformMapFactory(TransformType);
					TransformTest.MakeInputBoundMapB = MakeBoneTransformMapFactory(TransformType);
					TransformTest.bValidateUnbound = (TransformType == LosslessFormat);
					TransformTest.ApplyTransformer = [bUsePerValueWeights](const FValueBundleHeap& InputAValues, const FValueBundleHeap& InputBValues, FValueBundleHeap& OutputValues)
						{
							const_cast<FValueBundleHeap&>(InputBValues).SetValueSpace(FValueSpace(EValueSpaceType::Local, true));

							const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
							if (bUsePerValueWeights)
							{
								FValueBundleHeap PerValueWeights(InputAValues.GetNamedSet());
								const FAttributeMappingKey WeightMappingKey = FAttributeMappingKey::MakeFromTo(FBoneTransformAnimationAttribute::StaticStruct(), FFloatAnimationAttribute::StaticStruct());
								PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(WeightMappingKey)->FillWithValue(FFloatAnimationAttribute{ 1.5f });
								Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, PerValueWeights, 1.5f, OutputValues);
							}
							else
							{
								Transformers::FApplyAdditiveSpace::Apply(TransformerMap, InputAValues, InputBValues, 1.5f, OutputValues);
							}
						};
					TransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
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
							const FTransform BaseValue = SanitizeForFormat(TransformType, TransformValueA);
							const FTransform AdditiveValue = SanitizeForFormat(TransformType, TransformValueB);
							const FQuat ExpectedRotation = FQuat(FVector::YAxisVector, 1.5 * UE_DOUBLE_PI) * BaseValue.GetRotation();
							const FVector ExpectedTranslation = BaseValue.GetTranslation() + 1.5 * AdditiveValue.GetTranslation();
							const FVector ExpectedScale = BaseValue.GetScale3D() * (FVector::OneVector + 1.5 * AdditiveValue.GetScale3D());
							const FTransform ExpectedValue = SanitizeForFormat(TransformType, FTransform(ExpectedRotation, ExpectedTranslation, ExpectedScale));
							if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
							{
								return FString::Printf(TEXT("ApplyAdditiveSpace - 1.5 weight - expected %s, received %s"), *ExpectedValue.ToHumanReadableString(), *Result->Value.ToHumanReadableString());
							}

							return TOptional<FString>();
						};

					TransformTest.Run(SetA);
				}
			}
		}

		// Normalize
		{
			INFO("Normalize");
			const FTransform NormalizeInput(FQuat(0.2f, 0.5f, 0.3f, 0.1f), FVector(100.0f, 50.0f, 25.0f), FVector(1.0f));
			for (EBoneTransformType TransformType : AllBoneTransformTypes())
			{
				INFO("TransformType=" << static_cast<int32>(TransformType));

				FTransformerUnaryTest<FBoneTransformAnimationAttribute, true> BoneTransformTest;
				BoneTransformTest.AttributeName = "AttrA";
				BoneTransformTest.Input.Value = SanitizeForFormat(TransformType, NormalizeInput);
				BoneTransformTest.MakeInputBoundMap = MakeBoneTransformMapFactory(TransformType);
				BoneTransformTest.bValidateUnbound = (TransformType == LosslessFormat);
				BoneTransformTest.ApplyTransformer = [](FValueBundleHeap& InputValues)
					{
						const auto& TransformerMap = FValueRuntimeRegistry::Get().GetTransformerMap();
						Transformers::FNormalize::Apply(TransformerMap, InputValues);
					};
				BoneTransformTest.IsExpectedResult = [&, TransformType](TOptional<FBoneTransformAnimationAttribute> Result) -> TOptional<FString>
					{
						if (!Result.IsSet())
						{
							return FString("Normalize - expected to produce a value but received none");
						}

						// Normalize operates in-place, so the input and output both use Format
						FTransform Computed = SanitizeForFormat(TransformType, NormalizeInput);
						Computed.NormalizeRotation();
						const FTransform ExpectedValue = SanitizeForFormat(TransformType, Computed);

						if (!ExpectedValue.Equals(Result->Value, ToleranceFor(TransformType)))
						{
							return FString::Format(TEXT("Normalize - expected {0}, Received {1}"), { ExpectedValue.ToString(), Result->Value.ToString() });
						}

						return TOptional<FString>();
					};

				BoneTransformTest.Run(SetA);
			}
		}
	}
}
