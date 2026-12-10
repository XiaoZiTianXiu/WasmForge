// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/Transformers/Extrapolate.h"

#include "UAF/ValueRuntime/IteratorUtils.h"

#include <type_traits>

namespace UE::UAF::Transformers
{
	FName FExtrapolateTowards::TransformerName = TEXT("UAF::Transformers::ExtrapolateTowards");

	void FExtrapolateTowards::Apply(
		const FValueTransformerMapPtr& TransformerMap, 
		const FValueBundle& PrevSource, 
		const FValueBundle& CurrSource, 
		const FValueBundle& PrevTarget,
		const FValueBundle& CurrTarget,
		const FExtrapolateTowardsSettings& Settings,
		FValueBundle& Output)
	{
		// Named sets must match as it ensures that our inputs have the same sizes/shapes
		checkf(&PrevSource.GetNamedSet() == &CurrSource.GetNamedSet(), TEXT("All input collections must use the same named set"));
		checkf(&PrevSource.GetNamedSet() == &PrevTarget.GetNamedSet(), TEXT("All input collections must use the same named set"));
		checkf(&PrevSource.GetNamedSet() == &CurrTarget.GetNamedSet(), TEXT("All input collections must use the same named set"));
		checkf(PrevSource.GetValueSpace() == CurrSource.GetValueSpace(), TEXT("All input collections must have matching value spaces: [%s] != [%s]"), *PrevSource.GetValueSpace().ToString(), *CurrSource.GetValueSpace().ToString());
		checkf(PrevSource.GetValueSpace() == PrevTarget.GetValueSpace(), TEXT("All input collections must have matching value spaces: [%s] != [%s]"), *PrevSource.GetValueSpace().ToString(), *PrevTarget.GetValueSpace().ToString());
		checkf(PrevSource.GetValueSpace() == CurrTarget.GetValueSpace(), TEXT("All input collections must have matching value spaces: [%s] != [%s]"), *PrevSource.GetValueSpace().ToString(), *CurrTarget.GetValueSpace().ToString());
		checkf(&PrevSource != &Output && &CurrSource != &Output && &PrevTarget != &Output && &CurrTarget != &Output, TEXT("Inputs must not be the same as output"));

		const FValueTransformerList* TransformerList = TransformerMap->Find(TransformerName);
		if (TransformerList == nullptr)
		{
			// No transformer implementations have been registered
			return;
		}

		// Reset output collection
		Output.Reset(CurrSource.GetNamedSet());
		Output.SetValueSpace(CurrSource.GetValueSpace());

		// Bound value maps
		{
			FBoundMapCollection& OutputMaps = Output.GetBoundValueMaps();

			OuterJoinBy(
				FValueTransformerListWithBoundMapCollectionJoinOp(),
				[Settings, &OutputMaps](FRawTransformerFunc Transformer, const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget)
				{
					// Only produce values if they are in CurrSource 
					if (CurrSource)
					{
						// If values are also in PrevSource use transformer
						if (Transformer && PrevSource)
						{
							// Transform our matching pair
							FBoundValueMap* OutputMap = nullptr;

							FTransformBoundValueMapFunc TypedTransformer = reinterpret_cast<FTransformBoundValueMapFunc>(Transformer);
							(*TypedTransformer)(PrevSource, CurrSource, PrevTarget, CurrTarget, Settings, OutputMap, OutputMaps.GetAllocator());

							checkf(OutputMap != nullptr, TEXT("Transformer function is responsible for allocating an output buffer"));
							checkf(OutputMap->GetAllocator() == OutputMaps.GetAllocator(), TEXT("Transformer function is responsible for allocating using the output allocator"));
							OutputMaps.Append(OutputMap);
						}
						else
						{
							// Either no transformer was found or not present in PrevSource for this value type, so copy from CurrSource
							OutputMaps.Append(CurrSource->Duplicate(OutputMaps.GetAllocator()));
						}
					}
				},
				TransformerList->CreateBoundValueMapTransformerIterator(),
				PrevSource.GetBoundValueMaps().CreateConstIterator(),
				CurrSource.GetBoundValueMaps().CreateConstIterator(),
				PrevTarget.GetBoundValueMaps().CreateConstIterator(),
				CurrTarget.GetBoundValueMaps().CreateConstIterator());
		}

		// Name/value maps
		{
			FUnboundMapCollection& OutputMaps = Output.GetUnboundValueMaps();

			OuterJoinBy(
				FValueTransformerListWithUnboundMapCollectionJoinOp(),
				[Settings, &OutputMaps](FRawTransformerFunc Transformer, const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget)
				{
					// Only produce values if they are in CurrSource 
					if (CurrSource)
					{
						// If values are also in PrevSource use transformer
						if (Transformer && PrevSource)
						{
							// Transform our matching pair
							FUnboundValueMap* OutputMap = nullptr;

							FTransformUnboundValueMapFunc TypedTransformer = reinterpret_cast<FTransformUnboundValueMapFunc>(Transformer);
							(*TypedTransformer)(PrevSource, CurrSource, PrevTarget, CurrTarget, Settings, OutputMap, OutputMaps.GetAllocator());

							checkf(OutputMap != nullptr, TEXT("Transformer function is responsible for allocating an output buffer"));
							checkf(OutputMap->GetAllocator() == OutputMaps.GetAllocator(), TEXT("Transformer function is responsible for allocating using the output allocator"));
							OutputMaps.Append(OutputMap);
						}
						else
						{
							// Either no transformer was found or not present in PrevSource for this value type, so copy from CurrSource
							OutputMaps.Append(CurrSource->Duplicate(OutputMaps.GetAllocator()));
						}
					}
				},
				TransformerList->CreateUnboundValueMapTransformerIterator(),
				PrevSource.GetUnboundValueMaps().CreateConstIterator(),
				CurrSource.GetUnboundValueMaps().CreateConstIterator(),
				PrevTarget.GetUnboundValueMaps().CreateConstIterator(),
				CurrTarget.GetUnboundValueMaps().CreateConstIterator());
		}
	}

	namespace Private
	{
		template<typename T>
		static inline UE::Math::TVector<T> VectorDivMax(const T X, const UE::Math::TVector<T>& W, const float Epsilon = UE_SMALL_NUMBER)
		{
			return UE::Math::TVector<T>(
				X / FMath::Max(W.X, Epsilon),
				X / FMath::Max(W.Y, Epsilon),
				X / FMath::Max(W.Z, Epsilon));
		}

		template<typename T>
		static inline UE::Math::TVector<T> VectorInvExpApprox(const UE::Math::TVector<T>& V)
		{
			return UE::Math::TVector<T>(
				FMath::InvExpApprox(V.X),
				FMath::InvExpApprox(V.Y),
				FMath::InvExpApprox(V.Z));
		}

		template<typename T> requires(std::is_floating_point_v<T>)
		static inline T DecayExtrapolate(
			const T Value,
			const T Velocity,
			const float DecaySmoothingTime,
			const float Time)
		{
			if (FMath::Square(Velocity) > UE_SMALL_NUMBER)
			{
				return Value + DecaySmoothingTime * Velocity * ((T)1 - FMath::InvExpApprox(Time / FMath::Max(DecaySmoothingTime, UE_SMALL_NUMBER)));
			}
			else
			{
				return Value;
			}
		}

		template<typename T>
		static inline UE::Math::TVector<T> DecayExtrapolate(
			const UE::Math::TVector<T>& Translation,
			const UE::Math::TVector<T>& Velocity,
			const UE::Math::TVector<T>& DecaySmoothingTime,
			const float Time)
		{
			if (Velocity.SquaredLength() > UE_SMALL_NUMBER)
			{
				return Translation + DecaySmoothingTime * Velocity * (UE::Math::TVector<T>::OneVector - VectorInvExpApprox(VectorDivMax<T>(Time, DecaySmoothingTime)));
			}
			else
			{
				return Translation;
			}
		}

		template<typename T>
		static inline UE::Math::TQuat<T> DecayExtrapolate(
			const UE::Math::TQuat<T>& Rotation,
			const UE::Math::TVector<T>& Velocity,
			const UE::Math::TVector<T>& DecaySmoothingTime,
			const float Time)
		{
			if (Velocity.SquaredLength() > UE_SMALL_NUMBER)
			{
				return UE::Math::TQuat<T>::MakeFromRotationVector(DecaySmoothingTime * Velocity * (UE::Math::TVector<T>::OneVector - VectorInvExpApprox(VectorDivMax<T>(Time, DecaySmoothingTime)))) * Rotation;
			}
			else
			{
				return Rotation;
			}
		}

		template<typename T> requires(std::is_floating_point_v<T>)
		static inline T Extrapolate(
			const T PrevSource,
			const T CurrSource,
			const float DeltaTime,
			const float SmoothingTime,
			const float ExtrapolationTime)
		{
			return DecayExtrapolate(
				CurrSource,
				(CurrSource - PrevSource) / FMath::Max(DeltaTime, UE_SMALL_NUMBER),
				SmoothingTime,
				ExtrapolationTime);
		}

		template<typename T>
		static inline UE::Math::TVector<T> Extrapolate(
			const UE::Math::TVector<T>& PrevSource,
			const UE::Math::TVector<T>& CurrSource,
			const float DeltaTime,
			const float SmoothingTime,
			const float ExtrapolationTime)
		{
			return DecayExtrapolate(
				CurrSource, 
				(CurrSource - PrevSource) / FMath::Max(DeltaTime, UE_SMALL_NUMBER), 
				UE::Math::TVector<T>(SmoothingTime, SmoothingTime, SmoothingTime),
				ExtrapolationTime);
		}

		template<typename T>
		static inline UE::Math::TQuat<T> Extrapolate(
			const UE::Math::TQuat<T>& PrevSource,
			const UE::Math::TQuat<T>& CurrSource,
			const float DeltaTime,
			const float SmoothingTime,
			const float ExtrapolationTime)
		{
			return DecayExtrapolate(
				CurrSource,
				(CurrSource * PrevSource.Inverse()).GetShortestArcWith(UE::Math::TQuat<T>::Identity).ToRotationVector() / FMath::Max(DeltaTime, UE_SMALL_NUMBER),
				UE::Math::TVector<T>(SmoothingTime, SmoothingTime, SmoothingTime),
				ExtrapolationTime);
		}

		static inline FTransform ExtrapolateTransform(
			const FTransform& PrevSource,
			const FTransform& CurrSource,
			const float DeltaTime,
			const float SmoothingTime,
			const float ExtrapolationTime)
		{
			return FTransform(
				Extrapolate(PrevSource.GetRotation(), CurrSource.GetRotation(), DeltaTime, SmoothingTime, ExtrapolationTime),
				Extrapolate(PrevSource.GetLocation(), CurrSource.GetLocation(), DeltaTime, SmoothingTime, ExtrapolationTime),
				Extrapolate(PrevSource.GetScale3D(), CurrSource.GetScale3D(), DeltaTime, SmoothingTime, ExtrapolationTime));
		}

		template<class TransformType>
		static inline TransformType ExtrapolateTransform(
			const TransformType& PrevSource,
			const TransformType& CurrSource,
			const float DeltaTime,
			const float SmoothingTime,
			const float ExtrapolationTime)
		{
			const auto Rotation = Extrapolate(PrevSource.GetRotation(), CurrSource.GetRotation(), DeltaTime, SmoothingTime, ExtrapolationTime);
			const auto Translation = Extrapolate(PrevSource.GetLocation(), CurrSource.GetLocation(), DeltaTime, SmoothingTime, ExtrapolationTime);
			const auto Scale = Extrapolate(PrevSource.GetScale(), CurrSource.GetScale(), DeltaTime, SmoothingTime, ExtrapolationTime);

			return TransformType(Rotation, Translation, Scale);
		}

		template<typename T> requires(std::is_floating_point_v<T>)
		static inline T AdaptiveSmoothingTime(
			const T ForwardDifference,
			const float MinSmoothingTime,
			const float MaxSmoothingTime,
			const float Threshold)
		{
			return FMath::Clamp(Threshold / FMath::Max(FMath::Abs(ForwardDifference), UE_SMALL_NUMBER), MinSmoothingTime, MaxSmoothingTime);
		}

		template<typename T>
		static inline UE::Math::TVector<T> AdaptiveSmoothingTime(
			const UE::Math::TVector<T> ForwardDifference,
			const float MinSmoothingTime,
			const float MaxSmoothingTime,
			const float Threshold)
		{
			return UE::Math::TVector<T>(
				FMath::Clamp(Threshold / FMath::Max(FMath::Abs(ForwardDifference.X), UE_SMALL_NUMBER), MinSmoothingTime, MaxSmoothingTime),
				FMath::Clamp(Threshold / FMath::Max(FMath::Abs(ForwardDifference.Y), UE_SMALL_NUMBER), MinSmoothingTime, MaxSmoothingTime),
				FMath::Clamp(Threshold / FMath::Max(FMath::Abs(ForwardDifference.Z), UE_SMALL_NUMBER), MinSmoothingTime, MaxSmoothingTime));
		}

		template<typename T>
		static inline UE::Math::TVector<T> ExtrapolateLocationTowards(
			const UE::Math::TVector<T>& PrevSource,
			const UE::Math::TVector<T>& CurrSource,
			const UE::Math::TVector<T>& PrevTarget,
			const UE::Math::TVector<T>& CurrTarget,
			const FExtrapolateTowardsSettings& Settings)
		{
			const UE::Math::TVector<T> SourceVelocity = ((CurrSource - PrevSource) / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER)).GetClampedToMaxSize(Settings.MaxLinearVelocity);
			const UE::Math::TVector<T> TargetVelocity = ((CurrTarget - PrevTarget) / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER)).GetClampedToMaxSize(Settings.MaxLinearVelocity);
			const UE::Math::TVector<T> SourceForward = SourceVelocity * Settings.MaxSmoothingTime + CurrSource;
			const UE::Math::TVector<T> TargetFoward = TargetVelocity * Settings.MaxSmoothingTime + CurrTarget;

			return DecayExtrapolate(
				CurrSource,
				SourceVelocity,
				AdaptiveSmoothingTime(SourceForward - TargetFoward, Settings.MinSmoothingTime, Settings.MaxSmoothingTime, Settings.LocationThreshold),
				Settings.ExtrapolationTime);
		}

		template<typename T>
		static inline UE::Math::TQuat<T> ExtrapolateRotationTowards(
			const UE::Math::TQuat<T>& PrevSource,
			const UE::Math::TQuat<T>& CurrSource,
			const UE::Math::TQuat<T>& PrevTarget,
			const UE::Math::TQuat<T>& CurrTarget,
			const FExtrapolateTowardsSettings& Settings)
		{
			const UE::Math::TVector<T> SourceVelocity = ((CurrSource * PrevSource.Inverse()).GetShortestArcWith(UE::Math::TQuat<T>::Identity).ToRotationVector() / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER)).GetClampedToMaxSize(FMath::DegreesToRadians(Settings.MaxAngularVelocity));
			const UE::Math::TVector<T> TargetVelocity = ((CurrTarget * PrevTarget.Inverse()).GetShortestArcWith(UE::Math::TQuat<T>::Identity).ToRotationVector() / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER)).GetClampedToMaxSize(FMath::DegreesToRadians(Settings.MaxAngularVelocity));
			const UE::Math::TQuat<T> SourceForward = UE::Math::TQuat<T>::MakeFromRotationVector(SourceVelocity * Settings.MaxSmoothingTime) * CurrSource;
			const UE::Math::TQuat<T> TargetFoward = UE::Math::TQuat<T>::MakeFromRotationVector(TargetVelocity * Settings.MaxSmoothingTime) * CurrTarget;
			const UE::Math::TVector<T> RotationDifference = (SourceForward * TargetFoward.Inverse()).GetShortestArcWith(UE::Math::TQuat<T>::Identity).ToRotationVector();

			return DecayExtrapolate(
				CurrSource,
				SourceVelocity,
				AdaptiveSmoothingTime(RotationDifference, Settings.MinSmoothingTime, Settings.MaxSmoothingTime, FMath::DegreesToRadians(Settings.RotationThreshold)),
				Settings.ExtrapolationTime);
		}

		// Mirrors TVector::GetClampedToMaxSize
		template<typename T>
		static inline T GetClampedToMaxSize(T Input, T MaxSize)
		{
			if (MaxSize < UE_KINDA_SMALL_NUMBER)
			{
				return 0;
			}

			const T InputSq = FMath::Square(Input);
			if (InputSq > FMath::Square(MaxSize))
			{
				const T Scale = MaxSize * FMath::InvSqrt(InputSq);
				return Input * Scale;
			}

			return Input;
		}

		template<typename T> requires(std::is_floating_point_v<T>)
		static inline T ExtrapolateScaleTowards(
			const T PrevSource,
			const T CurrSource,
			const T PrevTarget,
			const T CurrTarget,
			const FExtrapolateTowardsSettings& Settings)
		{
			const T SourceVelocity = GetClampedToMaxSize<T>((CurrSource - PrevSource) / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER), Settings.MaxScalarVelocity);
			const T TargetVelocity = GetClampedToMaxSize<T>((CurrTarget - PrevTarget) / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER), Settings.MaxScalarVelocity);
			const T SourceForward = SourceVelocity * Settings.MaxSmoothingTime + CurrSource;
			const T TargetFoward = TargetVelocity * Settings.MaxSmoothingTime + CurrTarget;

			return DecayExtrapolate(
				CurrSource,
				SourceVelocity,
				AdaptiveSmoothingTime(SourceForward - TargetFoward, Settings.MinSmoothingTime, Settings.MaxSmoothingTime, Settings.ScaleThreshold),
				Settings.ExtrapolationTime);
		}

		template<typename T>
		static inline UE::Math::TVector<T> ExtrapolateScaleTowards(
			const UE::Math::TVector<T>& PrevSource,
			const UE::Math::TVector<T>& CurrSource,
			const UE::Math::TVector<T>& PrevTarget,
			const UE::Math::TVector<T>& CurrTarget,
			const FExtrapolateTowardsSettings& Settings)
		{
			const UE::Math::TVector<T> SourceVelocity = ((CurrSource - PrevSource) / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER)).GetClampedToMaxSize(Settings.MaxScalarVelocity);
			const UE::Math::TVector<T> TargetVelocity = ((CurrTarget - PrevTarget) / FMath::Max(Settings.PoseDeltaTime, UE_SMALL_NUMBER)).GetClampedToMaxSize(Settings.MaxScalarVelocity);
			const UE::Math::TVector<T> SourceForward = SourceVelocity * Settings.MaxSmoothingTime + CurrSource;
			const UE::Math::TVector<T> TargetFoward = TargetVelocity * Settings.MaxSmoothingTime + CurrTarget;

			return DecayExtrapolate(
				CurrSource,
				SourceVelocity,
				AdaptiveSmoothingTime(SourceForward - TargetFoward, Settings.MinSmoothingTime, Settings.MaxSmoothingTime, Settings.ScaleThreshold),
				Settings.ExtrapolationTime);
		}

		static inline FTransform ExtrapolateTransformTowards(
			const FTransform& PrevSource,
			const FTransform& CurrSource,
			const FTransform& PrevTarget,
			const FTransform& CurrTarget,
			const FExtrapolateTowardsSettings& Settings)
		{
			return FTransform(
				ExtrapolateRotationTowards(PrevSource.GetRotation(), CurrSource.GetRotation(), PrevTarget.GetRotation(), CurrTarget.GetRotation(), Settings),
				ExtrapolateLocationTowards(PrevSource.GetLocation(), CurrSource.GetLocation(), PrevTarget.GetLocation(), CurrTarget.GetLocation(), Settings),
				ExtrapolateScaleTowards(PrevSource.GetScale3D(), CurrSource.GetScale3D(), PrevTarget.GetScale3D(), CurrTarget.GetScale3D(), Settings));
		}

		template<class TransformType>
		static inline TransformType ExtrapolateTransformTowards(
			const TransformType& PrevSource,
			const TransformType& CurrSource,
			const TransformType& PrevTarget,
			const TransformType& CurrTarget,
			const FExtrapolateTowardsSettings& Settings)
		{
			const auto Rotation = ExtrapolateRotationTowards(PrevSource.GetRotation(), CurrSource.GetRotation(), PrevTarget.GetRotation(), CurrTarget.GetRotation(), Settings);
			const auto Translation = ExtrapolateLocationTowards(PrevSource.GetLocation(), CurrSource.GetLocation(), PrevTarget.GetLocation(), CurrTarget.GetLocation(), Settings);
			const auto Scale = ExtrapolateScaleTowards(PrevSource.GetScale(), CurrSource.GetScale(), PrevTarget.GetScale(), CurrTarget.GetScale(), Settings);

			return TransformType(Rotation, Translation, Scale);
		}

		using FExtrapolateTransformsFun = void(*)(
			const TBoundValueMap<FBoneTransformAnimationAttribute>& PrevSource,
			const TBoundValueMap<FBoneTransformAnimationAttribute>& CurrSource,
			const TBoundValueMap<FBoneTransformAnimationAttribute>* PrevTarget,
			const TBoundValueMap<FBoneTransformAnimationAttribute>* CurrTarget,
			const FExtrapolateTowardsSettings& Settings,
			TBoundValueMap<FBoneTransformAnimationAttribute>& Output);

		template<class TransformType>
		static void ExtrapolateTransforms(
			const TBoundValueMap<FBoneTransformAnimationAttribute>& PrevSource,
			const TBoundValueMap<FBoneTransformAnimationAttribute>& CurrSource,
			const TBoundValueMap<FBoneTransformAnimationAttribute>* PrevTarget,
			const TBoundValueMap<FBoneTransformAnimationAttribute>* CurrTarget,
			const FExtrapolateTowardsSettings& Settings,
			TBoundValueMap<FBoneTransformAnimationAttribute>& Output)
		{
			const TransformType* PrevSourceTransforms = PrevSource.GetData<TransformType>();
			const TransformType* CurrSourceTransforms = CurrSource.GetData<TransformType>();
			
			const int32 NumTransforms = CurrSource.Num();

			TransformType* OutputTransforms = Output.GetData<TransformType>();
			const TransformType* OutputTransformsEnd = OutputTransforms + NumTransforms;

			if (PrevTarget && CurrTarget)
			{
				const TransformType* PrevTargetTransforms = PrevTarget->GetData<TransformType>();
				const TransformType* CurrTargetTransforms = CurrTarget->GetData<TransformType>();

				while (OutputTransforms < OutputTransformsEnd)
				{
					*OutputTransforms = ExtrapolateTransformTowards(
						*PrevSourceTransforms,
						*CurrSourceTransforms,
						*PrevTargetTransforms,
						*CurrTargetTransforms,
						Settings);

					PrevSourceTransforms++;
					CurrSourceTransforms++;
					PrevTargetTransforms++;
					CurrTargetTransforms++;
					OutputTransforms++;
				}
			}
			else
			{
				while (OutputTransforms < OutputTransformsEnd)
				{
					*OutputTransforms = ExtrapolateTransform(
						*PrevSourceTransforms,
						*CurrSourceTransforms,
						Settings.PoseDeltaTime,
						Settings.MinSmoothingTime,
						Settings.ExtrapolationTime);

					PrevSourceTransforms++;
					CurrSourceTransforms++;
					OutputTransforms++;
				}
			}
		}

		// Indexed by EBoneTransformType
		static const FExtrapolateTransformsFun ExtrapolateTransformsFunMap[NUM_BONE_TRANSFORM_TYPES] =
		{
			&ExtrapolateTransforms<FVQSTransformf>,
			&ExtrapolateTransforms<FVQSTransformd>,
			&ExtrapolateTransforms<FVQVTransformf>,
			&ExtrapolateTransforms<FVQVTransformd>,
		};

		void FExtrapolateTowards_BoneTransformAttribute::TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsPrevSource = CastChecked<FBoneTransformAnimationAttribute>(PrevSource);
			const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsCurrSource = CastChecked<FBoneTransformAnimationAttribute>(CurrSource);

			check(&BoneTransformsPrevSource->GetTypedSet() == &BoneTransformsCurrSource->GetTypedSet());
			check(BoneTransformsPrevSource->Num() == BoneTransformsCurrSource->Num());
			check(BoneTransformsPrevSource->GetTransformType() == BoneTransformsCurrSource->GetTransformType());
			check(OutputMap == nullptr);

			const TBoundValueMap<FBoneTransformAnimationAttribute>::FConstructArgs Args(BoneTransformsCurrSource->GetTypedSet(), BoneTransformsCurrSource->GetValueType(), OutputAllocator, BoneTransformsCurrSource->GetTransformType());
			OutputMap = MakeBoundValueMap<FBoneTransformAnimationAttribute>(Args);

			const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsPrevTarget = Cast<FBoneTransformAnimationAttribute>(PrevTarget);
			const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsCurrTarget = Cast<FBoneTransformAnimationAttribute>(CurrTarget);

			TBoundValueMap<FBoneTransformAnimationAttribute>* OutputBoneTransforms = CastChecked<FBoneTransformAnimationAttribute>(OutputMap);

			check(BoneTransformsPrevTarget == nullptr || &BoneTransformsPrevSource->GetTypedSet() == &BoneTransformsPrevTarget->GetTypedSet());
			check(BoneTransformsCurrTarget == nullptr || &BoneTransformsPrevSource->GetTypedSet() == &BoneTransformsCurrTarget->GetTypedSet());
			check(&BoneTransformsPrevSource->GetTypedSet() == &OutputBoneTransforms->GetTypedSet());
			check(BoneTransformsPrevTarget == nullptr || BoneTransformsPrevSource->Num() == BoneTransformsPrevTarget->Num());
			check(BoneTransformsCurrTarget == nullptr || BoneTransformsPrevSource->Num() == BoneTransformsCurrTarget->Num());
			check(BoneTransformsPrevSource->Num() == OutputBoneTransforms->Num());
			check(BoneTransformsPrevTarget == nullptr || BoneTransformsPrevSource->GetTransformType() == BoneTransformsPrevTarget->GetTransformType());
			check(BoneTransformsCurrTarget == nullptr || BoneTransformsPrevSource->GetTransformType() == BoneTransformsCurrTarget->GetTransformType());
			check(BoneTransformsPrevSource->GetTransformType() == OutputBoneTransforms->GetTransformType());
			checkf((uint32)BoneTransformsPrevSource->GetTransformType() < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected format value."));

			const FExtrapolateTransformsFun ImplFun = ExtrapolateTransformsFunMap[(uint8)BoneTransformsPrevSource->GetTransformType()];
			(*ImplFun)(*BoneTransformsPrevSource, *BoneTransformsCurrSource, BoneTransformsPrevTarget, BoneTransformsCurrTarget, Settings, *OutputBoneTransforms);
		}

		void FExtrapolateTowards_BoneTransformAttribute::TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			check(OutputMap == nullptr);

			const TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsPrevSource = CastChecked<FBoneTransformAnimationAttribute>(PrevSource);
			const TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsCurrSource = CastChecked<FBoneTransformAnimationAttribute>(CurrSource);
			TUnboundValueMap<FBoneTransformAnimationAttribute>* OutputBoneTransforms = MakeUnboundValueMap<FBoneTransformAnimationAttribute>(OutputAllocator);

			if (PrevTarget && CurrTarget)
			{
				const TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsPrevTarget = CastChecked<FBoneTransformAnimationAttribute>(PrevTarget);
				const TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneTransformsCurrTarget = CastChecked<FBoneTransformAnimationAttribute>(CurrTarget);

				OuterJoinBy(
					FUnboundValueMapJoinOp(),
					[OutputBoneTransforms, Settings](FName Name, const FBoneTransformAnimationAttribute* PrevSource, const FBoneTransformAnimationAttribute* CurrSource, const FBoneTransformAnimationAttribute* PrevTarget, const FBoneTransformAnimationAttribute* CurrTarget)
					{
						if (PrevSource && CurrSource && PrevTarget && CurrTarget)
						{
							FBoneTransformAnimationAttribute Attr; Attr.Value = ExtrapolateTransformTowards(PrevSource->Value, CurrSource->Value, PrevTarget->Value, CurrTarget->Value, Settings);
							OutputBoneTransforms->Append(Name, Attr);
						}
						else if (PrevSource && CurrSource)
						{
							FBoneTransformAnimationAttribute Attr; Attr.Value = ExtrapolateTransform(
								PrevSource->Value, 
								CurrSource->Value,
								Settings.PoseDeltaTime,
								Settings.MinSmoothingTime,
								Settings.ExtrapolationTime);

							OutputBoneTransforms->Append(Name, Attr);
						}
						else if (CurrSource)
						{
							OutputBoneTransforms->Append(Name, *CurrSource);
						}
					},
					BoneTransformsPrevSource->CreateConstIterator(),
					BoneTransformsCurrSource->CreateConstIterator(),
					BoneTransformsPrevTarget->CreateConstIterator(),
					BoneTransformsCurrTarget->CreateConstIterator());
			}
			else
			{
				OuterJoinBy(
					FUnboundValueMapJoinOp(),
					[OutputBoneTransforms, Settings](FName Name, const FBoneTransformAnimationAttribute* PrevSource, const FBoneTransformAnimationAttribute* CurrSource)
					{
						if (PrevSource && CurrSource)
						{
							FBoneTransformAnimationAttribute Attr; Attr.Value = ExtrapolateTransform(
								PrevSource->Value, 
								CurrSource->Value,
								Settings.PoseDeltaTime,
								Settings.MinSmoothingTime,
								Settings.ExtrapolationTime);

							OutputBoneTransforms->Append(Name, Attr);
						}
						else if (CurrSource)
						{
							OutputBoneTransforms->Append(Name, *CurrSource);
						}
					},
					BoneTransformsPrevSource->CreateConstIterator(),
					BoneTransformsCurrSource->CreateConstIterator());
			}

			OutputMap = OutputBoneTransforms;
		}

		void FExtrapolateTowards_FloatAttribute::TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			// For Float Attributes we do a simple extrapolation even for ExtrapolateTowards because we don't know what the value represents so we don't know the correct threshold.

			check(&PrevSource->GetTypedSet() == &CurrSource->GetTypedSet());
			check(PrevSource->Num() == CurrSource->Num());
			check(OutputMap == nullptr);

			const FBoundValueMap::FConstructArgs Args(CurrSource->GetTypedSet(), CurrSource->GetValueType(), OutputAllocator);
			OutputMap = MakeBoundValueMap<FFloatAnimationAttribute>(Args);

			const TBoundValueMap<FFloatAnimationAttribute>* FloatsPrevSource = CastChecked<FFloatAnimationAttribute>(PrevSource);
			const TBoundValueMap<FFloatAnimationAttribute>* FloatsCurrSource = CastChecked<FFloatAnimationAttribute>(CurrSource);
			TBoundValueMap<FFloatAnimationAttribute>* OutputFloats = CastChecked<FFloatAnimationAttribute>(OutputMap);

			const FFloatAnimationAttribute* FloatPtrPrevSource = FloatsPrevSource->GetData();
			const FFloatAnimationAttribute* FloatPtrCurrSource = FloatsCurrSource->GetData();
			FFloatAnimationAttribute* OutputFloatPtr = OutputFloats->GetData();
			const FFloatAnimationAttribute* FloatPtrCurrSourceEnd = FloatPtrCurrSource + FloatsCurrSource->Num();

			while (FloatPtrCurrSource < FloatPtrCurrSourceEnd)
			{
				OutputFloatPtr->Value = Extrapolate(
					FloatPtrPrevSource->Value,
					FloatPtrCurrSource->Value,
					Settings.PoseDeltaTime, 
					Settings.MinSmoothingTime, 
					Settings.ExtrapolationTime);

				FloatPtrCurrSource++;
				FloatPtrPrevSource++;
				OutputFloatPtr++;
			}
		}

		void FExtrapolateTowards_FloatAttribute::TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			// For Float Attributes we do a simple extrapolation even for ExtrapolateTowards because we don't know what the value represents so we don't know the correct threshold.

			check(OutputMap == nullptr);

			const TUnboundValueMap<FFloatAnimationAttribute>* FloatsPrevSource = CastChecked<FFloatAnimationAttribute>(PrevSource);
			const TUnboundValueMap<FFloatAnimationAttribute>* FloatsCurrSource = CastChecked<FFloatAnimationAttribute>(CurrSource);
			TUnboundValueMap<FFloatAnimationAttribute>* OutputFloats = MakeUnboundValueMap<FFloatAnimationAttribute>(OutputAllocator);

			OuterJoinBy(
				FUnboundValueMapJoinOp(),
				[OutputFloats, Settings](FName Name, const FFloatAnimationAttribute* PrevSource, const FFloatAnimationAttribute* CurrSource)
				{
					if (PrevSource && CurrSource)
					{
						FFloatAnimationAttribute Attr; Attr.Value = Extrapolate(
							PrevSource->Value, 
							CurrSource->Value, 
							Settings.PoseDeltaTime, 
							Settings.MinSmoothingTime,
							Settings.ExtrapolationTime);

						OutputFloats->Append(Name, Attr);
					}
					else if (CurrSource)
					{
						OutputFloats->Append(Name, *CurrSource);
					}
				},
				FloatsPrevSource->CreateConstIterator(),
				FloatsCurrSource->CreateConstIterator());

			OutputMap = OutputFloats;
		}

		void FExtrapolateTowards_IntegerAttribute::TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			// For Integer Attributes we do a simple copy from CurrSource
			check(OutputMap == nullptr);
			OutputMap = CurrSource->Duplicate(OutputAllocator);
		}

		void FExtrapolateTowards_IntegerAttribute::TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			// For Integer Attributes we do a simple copy from CurrSource
			check(OutputMap == nullptr);
			OutputMap = CurrSource->Duplicate(OutputAllocator);
		}

		void FExtrapolateTowards_TransformAttribute::TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			check(&PrevSource->GetTypedSet() == &CurrSource->GetTypedSet());
			check(PrevSource->Num() == CurrSource->Num());
			check(OutputMap == nullptr);

			const FBoundValueMap::FConstructArgs Args(CurrSource->GetTypedSet(), CurrSource->GetValueType(), OutputAllocator);
			OutputMap = MakeBoundValueMap<FTransformAnimationAttribute>(Args);

			const TBoundValueMap<FTransformAnimationAttribute>* TransformsPrevSource = CastChecked<FTransformAnimationAttribute>(PrevSource);
			const TBoundValueMap<FTransformAnimationAttribute>* TransformsCurrSource = CastChecked<FTransformAnimationAttribute>(CurrSource);
			TBoundValueMap<FTransformAnimationAttribute>* OutputTransforms = CastChecked<FTransformAnimationAttribute>(OutputMap);

			const FTransformAnimationAttribute* TransformPtrPrevSource = TransformsPrevSource->GetData();
			const FTransformAnimationAttribute* TransformPtrCurrSource = TransformsCurrSource->GetData();
			FTransformAnimationAttribute* OutputTransformPtr = OutputTransforms->GetData();
			const FTransformAnimationAttribute* TransformPtrCurrSourceEnd = TransformPtrCurrSource + TransformsCurrSource->Num();

			if (PrevTarget && CurrTarget)
			{
				const TBoundValueMap<FTransformAnimationAttribute>* TransformsPrevTarget = CastChecked<FTransformAnimationAttribute>(PrevTarget);
				const TBoundValueMap<FTransformAnimationAttribute>* TransformsCurrTarget = CastChecked<FTransformAnimationAttribute>(CurrTarget);

				const FTransformAnimationAttribute* TransformPtrPrevTarget = TransformsPrevTarget->GetData();
				const FTransformAnimationAttribute* TransformPtrCurrTarget = TransformsCurrTarget->GetData();

				while (TransformPtrCurrSource < TransformPtrCurrSourceEnd)
				{
					OutputTransformPtr->Value = ExtrapolateTransformTowards(
						TransformPtrPrevSource->Value,
						TransformPtrCurrSource->Value,
						TransformPtrPrevTarget->Value,
						TransformPtrCurrTarget->Value,
						Settings);

					TransformPtrCurrSource++;
					TransformPtrPrevSource++;
					TransformPtrPrevTarget++;
					TransformPtrCurrTarget++;
					OutputTransformPtr++;
				}
			}
			else
			{
				while (TransformPtrCurrSource < TransformPtrCurrSourceEnd)
				{
					OutputTransformPtr->Value = ExtrapolateTransform(
						TransformPtrPrevSource->Value,
						TransformPtrCurrSource->Value,
						Settings.PoseDeltaTime,
						Settings.MinSmoothingTime,
						Settings.ExtrapolationTime);

					TransformPtrCurrSource++;
					TransformPtrPrevSource++;
					OutputTransformPtr++;
				}
			}
		}

		void FExtrapolateTowards_TransformAttribute::TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			check(OutputMap == nullptr);

			const TUnboundValueMap<FTransformAnimationAttribute>* TransformsPrevSource = CastChecked<FTransformAnimationAttribute>(PrevSource);
			const TUnboundValueMap<FTransformAnimationAttribute>* TransformsCurrSource = CastChecked<FTransformAnimationAttribute>(CurrSource);
			TUnboundValueMap<FTransformAnimationAttribute>* OutputTransforms = MakeUnboundValueMap<FTransformAnimationAttribute>(OutputAllocator);

			if (PrevTarget && CurrTarget)
			{
				const TUnboundValueMap<FTransformAnimationAttribute>* TransformsPrevTarget = CastChecked<FTransformAnimationAttribute>(PrevTarget);
				const TUnboundValueMap<FTransformAnimationAttribute>* TransformsCurrTarget = CastChecked<FTransformAnimationAttribute>(CurrTarget);

				OuterJoinBy(
					FUnboundValueMapJoinOp(),
					[OutputTransforms, Settings](FName Name, const FTransformAnimationAttribute* PrevSource, const FTransformAnimationAttribute* CurrSource, const FTransformAnimationAttribute* PrevTarget, const FTransformAnimationAttribute* CurrTarget)
					{
						if (PrevSource && CurrSource && PrevTarget && CurrTarget)
						{
							FTransformAnimationAttribute Attr; Attr.Value = ExtrapolateTransformTowards(PrevSource->Value, CurrSource->Value, PrevTarget->Value, CurrTarget->Value, Settings);
							OutputTransforms->Append(Name, Attr);
						}
						else if (PrevSource && CurrSource)
						{
							FTransformAnimationAttribute Attr; Attr.Value = ExtrapolateTransform(
								PrevSource->Value, 
								CurrSource->Value,
								Settings.PoseDeltaTime,
								Settings.MinSmoothingTime,
								Settings.ExtrapolationTime);

							OutputTransforms->Append(Name, Attr);
						}
						else if (CurrSource)
						{
							OutputTransforms->Append(Name, *CurrSource);
						}
					},
					TransformsPrevSource->CreateConstIterator(),
					TransformsCurrSource->CreateConstIterator(),
					TransformsPrevTarget->CreateConstIterator(),
					TransformsCurrTarget->CreateConstIterator());
			}
			else
			{
				OuterJoinBy(
					FUnboundValueMapJoinOp(),
					[OutputTransforms, Settings](FName Name, const FTransformAnimationAttribute* PrevSource, const FTransformAnimationAttribute* CurrSource)
					{
						if (PrevSource && CurrSource)
						{
							FTransformAnimationAttribute Attr; Attr.Value = ExtrapolateTransform(
								PrevSource->Value, 
								CurrSource->Value,
								Settings.PoseDeltaTime,
								Settings.MinSmoothingTime,
								Settings.ExtrapolationTime);

							OutputTransforms->Append(Name, Attr);
						}
						else if (CurrSource)
						{
							OutputTransforms->Append(Name, *CurrSource);
						}
					},
					TransformsPrevSource->CreateConstIterator(),
					TransformsCurrSource->CreateConstIterator());
			}

			OutputMap = OutputTransforms;
		}

		void FExtrapolateTowards_VectorAttribute::TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			// For Vector Attributes we do a simple extrapolation even for ExtrapolateTowards because we don't know what the value represents so we don't know the correct threshold.

			check(&PrevSource->GetTypedSet() == &CurrSource->GetTypedSet());
			check(PrevSource->Num() == CurrSource->Num());
			check(OutputMap == nullptr);

			const FBoundValueMap::FConstructArgs Args(CurrSource->GetTypedSet(), CurrSource->GetValueType(), OutputAllocator);
			OutputMap = MakeBoundValueMap<FVectorAnimationAttribute>(Args);

			const TBoundValueMap<FVectorAnimationAttribute>* VectorsPrevSource = CastChecked<FVectorAnimationAttribute>(PrevSource);
			const TBoundValueMap<FVectorAnimationAttribute>* VectorsCurrSource = CastChecked<FVectorAnimationAttribute>(CurrSource);
			TBoundValueMap<FVectorAnimationAttribute>* OutputVectors = CastChecked<FVectorAnimationAttribute>(OutputMap);

			const FVectorAnimationAttribute* VectorPtrPrevSource = VectorsPrevSource->GetData();
			const FVectorAnimationAttribute* VectorPtrCurrSource = VectorsCurrSource->GetData();
			FVectorAnimationAttribute* OutputVectorPtr = OutputVectors->GetData();
			const FVectorAnimationAttribute* VectorPtrCurrSourceEnd = VectorPtrCurrSource + VectorsCurrSource->Num();

			while (VectorPtrCurrSource < VectorPtrCurrSourceEnd)
			{
				OutputVectorPtr->Value = Extrapolate(
					VectorPtrPrevSource->Value,
					VectorPtrCurrSource->Value,
					Settings.PoseDeltaTime, 
					Settings.MinSmoothingTime, 
					Settings.ExtrapolationTime);

				VectorPtrCurrSource++;
				VectorPtrPrevSource++;
				OutputVectorPtr++;
			}
		}

		void FExtrapolateTowards_VectorAttribute::TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			// For Vector Attributes we do a simple extrapolation even for ExtrapolateTowards because we don't know what the value represents so we don't know the correct threshold.

			check(OutputMap == nullptr);

			const TUnboundValueMap<FVectorAnimationAttribute>* VectorsPrevSource = CastChecked<FVectorAnimationAttribute>(PrevSource);
			const TUnboundValueMap<FVectorAnimationAttribute>* VectorsCurrSource = CastChecked<FVectorAnimationAttribute>(CurrSource);
			TUnboundValueMap<FVectorAnimationAttribute>* OutputVectors = MakeUnboundValueMap<FVectorAnimationAttribute>(OutputAllocator);

			OuterJoinBy(
				FUnboundValueMapJoinOp(),
				[OutputVectors, Settings](FName Name, const FVectorAnimationAttribute* PrevSource, const FVectorAnimationAttribute* CurrSource)
				{
					if (PrevSource && CurrSource)
					{
						FVectorAnimationAttribute Attr; Attr.Value = Extrapolate(
							PrevSource->Value, 
							CurrSource->Value, 
							Settings.PoseDeltaTime, 
							Settings.MinSmoothingTime, 
							Settings.ExtrapolationTime);

						OutputVectors->Append(Name, Attr);
					}
					else if (CurrSource)
					{
						OutputVectors->Append(Name, *CurrSource);
					}
				},
				VectorsPrevSource->CreateConstIterator(),
				VectorsCurrSource->CreateConstIterator());

			OutputMap = OutputVectors;
		}

		void FExtrapolateTowards_QuaternionAttribute::TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			check(&PrevSource->GetTypedSet() == &CurrSource->GetTypedSet());
			check(PrevSource->Num() == CurrSource->Num());
			check(OutputMap == nullptr);

			const FBoundValueMap::FConstructArgs Args(CurrSource->GetTypedSet(), CurrSource->GetValueType(), OutputAllocator);
			OutputMap = MakeBoundValueMap<FQuaternionAnimationAttribute>(Args);

			const TBoundValueMap<FQuaternionAnimationAttribute>* QuaternionsPrevSource = CastChecked<FQuaternionAnimationAttribute>(PrevSource);
			const TBoundValueMap<FQuaternionAnimationAttribute>* QuaternionsCurrSource = CastChecked<FQuaternionAnimationAttribute>(CurrSource);
			TBoundValueMap<FQuaternionAnimationAttribute>* OutputQuaternions = CastChecked<FQuaternionAnimationAttribute>(OutputMap);

			const FQuaternionAnimationAttribute* QuaternionPtrPrevSource = QuaternionsPrevSource->GetData();
			const FQuaternionAnimationAttribute* QuaternionPtrCurrSource = QuaternionsCurrSource->GetData();
			FQuaternionAnimationAttribute* OutputQuaternionPtr = OutputQuaternions->GetData();
			const FQuaternionAnimationAttribute* QuaternionPtrCurrSourceEnd = QuaternionPtrCurrSource + QuaternionsCurrSource->Num();

			if (PrevTarget && CurrTarget)
			{
				const TBoundValueMap<FQuaternionAnimationAttribute>* QuaternionsPrevTarget = CastChecked<FQuaternionAnimationAttribute>(PrevTarget);
				const TBoundValueMap<FQuaternionAnimationAttribute>* QuaternionsCurrTarget = CastChecked<FQuaternionAnimationAttribute>(CurrTarget);

				const FQuaternionAnimationAttribute* QuaternionPtrPrevTarget = QuaternionsPrevTarget->GetData();
				const FQuaternionAnimationAttribute* QuaternionPtrCurrTarget = QuaternionsCurrTarget->GetData();

				while (QuaternionPtrCurrSource < QuaternionPtrCurrSourceEnd)
				{
					OutputQuaternionPtr->Value = ExtrapolateRotationTowards(
						QuaternionPtrPrevSource->Value,
						QuaternionPtrCurrSource->Value,
						QuaternionPtrPrevTarget->Value,
						QuaternionPtrCurrTarget->Value,
						Settings);

					QuaternionPtrCurrSource++;
					QuaternionPtrPrevSource++;
					QuaternionPtrPrevTarget++;
					QuaternionPtrCurrTarget++;
					OutputQuaternionPtr++;
				}
			}
			else
			{
				while (QuaternionPtrCurrSource < QuaternionPtrCurrSourceEnd)
				{
					OutputQuaternionPtr->Value = Extrapolate(
						QuaternionPtrPrevSource->Value,
						QuaternionPtrCurrSource->Value,
						Settings.PoseDeltaTime, 
						Settings.MinSmoothingTime, 
						Settings.ExtrapolationTime);

					QuaternionPtrCurrSource++;
					QuaternionPtrPrevSource++;
					OutputQuaternionPtr++;
				}
			}
		}

		void FExtrapolateTowards_QuaternionAttribute::TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator)
		{
			check(OutputMap == nullptr);

			const TUnboundValueMap<FQuaternionAnimationAttribute>* QuaternionsPrevSource = CastChecked<FQuaternionAnimationAttribute>(PrevSource);
			const TUnboundValueMap<FQuaternionAnimationAttribute>* QuaternionsCurrSource = CastChecked<FQuaternionAnimationAttribute>(CurrSource);
			TUnboundValueMap<FQuaternionAnimationAttribute>* OutputQuaternions = MakeUnboundValueMap<FQuaternionAnimationAttribute>(OutputAllocator);

			if (PrevTarget && CurrTarget)
			{
				const TUnboundValueMap<FQuaternionAnimationAttribute>* QuaternionsPrevTarget = CastChecked<FQuaternionAnimationAttribute>(PrevTarget);
				const TUnboundValueMap<FQuaternionAnimationAttribute>* QuaternionsCurrTarget = CastChecked<FQuaternionAnimationAttribute>(CurrTarget);

				OuterJoinBy(
					FUnboundValueMapJoinOp(),
					[OutputQuaternions, Settings](FName Name, const FQuaternionAnimationAttribute* PrevSource, const FQuaternionAnimationAttribute* CurrSource, const FQuaternionAnimationAttribute* PrevTarget, const FQuaternionAnimationAttribute* CurrTarget)
					{
						if (PrevSource && CurrSource && PrevTarget && CurrTarget)
						{
							FQuaternionAnimationAttribute Attr; Attr.Value = ExtrapolateRotationTowards(PrevSource->Value, CurrSource->Value, PrevTarget->Value, CurrTarget->Value, Settings);
							OutputQuaternions->Append(Name, Attr);
						}
						else if (PrevSource && CurrSource)
						{
							FQuaternionAnimationAttribute Attr; Attr.Value = Extrapolate(PrevSource->Value, CurrSource->Value, Settings.PoseDeltaTime, Settings.MinSmoothingTime, Settings.ExtrapolationTime);
							OutputQuaternions->Append(Name, Attr);
						}
						else if (CurrSource)
						{
							OutputQuaternions->Append(Name, *CurrSource);
						}
					},
					QuaternionsPrevSource->CreateConstIterator(),
					QuaternionsCurrSource->CreateConstIterator(),
					QuaternionsPrevTarget->CreateConstIterator(),
					QuaternionsCurrTarget->CreateConstIterator());
			}
			else
			{
				OuterJoinBy(
					FUnboundValueMapJoinOp(),
					[OutputQuaternions, Settings](FName Name, const FQuaternionAnimationAttribute* PrevSource, const FQuaternionAnimationAttribute* CurrSource)
					{
						if (PrevSource && CurrSource)
						{
							FQuaternionAnimationAttribute Attr; Attr.Value = Extrapolate(PrevSource->Value, CurrSource->Value, Settings.PoseDeltaTime, Settings.MinSmoothingTime, Settings.ExtrapolationTime);
							OutputQuaternions->Append(Name, Attr);
						}
						else if (CurrSource)
						{
							OutputQuaternions->Append(Name, *CurrSource);
						}
					},
					QuaternionsPrevSource->CreateConstIterator(),
					QuaternionsCurrSource->CreateConstIterator());
			}

			OutputMap = OutputQuaternions;
		}
	}
}
