// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/InteropUtils.h"

#include "Animation/AnimCurveUtils.h"
#include "Animation/AnimCurveTypes.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

namespace UE::UAF
{
	template<typename AttributeType>
	static void CopyNonBoneValuesByName(const FPoseValueBundle& Input, FPoseValueBundle& Output)
	{
		const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<AttributeType>();
		TBoundValueMap<AttributeType>* OutputBound = Output.GetBoundValueMaps().Find<AttributeType>(MappingKey);
		TUnboundValueMap<AttributeType>* OutputUnbound = Output.GetUnboundValueMaps().Find<AttributeType>();

		// Input values replace target defaults before bound input takes priority.
		if (OutputBound != nullptr && OutputUnbound != nullptr)
		{
			const FTypedSetSchema& OutputSet = OutputBound->GetTypedSet();
			for (auto It = OutputUnbound->CreateConstIterator(); It; ++It)
			{
				const FAttributeSetIndex OutputIndex = OutputSet.FindIndex(It.GetName());
				if (OutputIndex.IsValid())
				{
					OutputBound->SetValue(OutputIndex, *It.GetValue());
				}
			}
		}

		if (const TBoundValueMap<AttributeType>* InputBound = Input.GetBoundValueMaps().Find<AttributeType>(MappingKey))
		{
			const FTypedSetSchema& InputSet = InputBound->GetTypedSet();
			const int32 NumValues = FMath::Min(InputBound->Num(), InputSet.Num());
			for (int32 Index = 0; Index < NumValues; ++Index)
			{
				const FAttributeSetIndex InputIndex(Index);
				const FName Name = InputSet.GetName(InputIndex);
				const AttributeType Value = InputBound->GetValue(InputIndex);
				const FAttributeSetIndex OutputIndex = OutputBound != nullptr
					? OutputBound->GetTypedSet().FindIndex(Name) : FAttributeSetIndex();
				if (OutputIndex.IsValid())
				{
					OutputBound->SetValue(OutputIndex, Value);
				}
				else
				{
					if (OutputUnbound == nullptr)
					{
						OutputUnbound = Output.GetUnboundValueMaps().FindOrAdd<AttributeType>();
					}
					if (AttributeType* ExistingValue = OutputUnbound->Find(Name))
					{
						*ExistingValue = Value;
					}
					else
					{
						OutputUnbound->Add(Name, Value);
					}
				}
			}
		}
	}

	void CopyNonBoneValues(const FPoseValueBundle& Input, FPoseValueBundle& Output)
	{
		if (&Input == &Output)
		{
			return;
		}

		// Keep all unbound data without changing its type or allocator.
		Output.GetUnboundValueMaps() = Input.GetUnboundValueMaps();
		CopyNonBoneValuesByName<FFloatAnimationAttribute>(Input, Output);
		CopyNonBoneValuesByName<FTransformAnimationAttribute>(Input, Output);
		CopyNonBoneValuesByName<FIntegerAnimationAttribute>(Input, Output);
		CopyNonBoneValuesByName<FVectorAnimationAttribute>(Input, Output);
		CopyNonBoneValuesByName<FQuaternionAnimationAttribute>(Input, Output);
	}

	template<class BoneContainerType>
	static void ConvertBonesImpl(const BoneContainerType& Input, FPoseValueBundle& Output)
	{
		checkf(!Output.IsEmpty(), TEXT("Output must be initialized for conversion to be performed."));
		checkf(Input.IsAdditive() == Output.GetValueSpace().IsAdditive(), TEXT("Input and output mismatch on whether they are additive or not."));

		if (TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Output.FindBoneTransforms())
		{
			const FTypedSetSchema& TypedSet = BoneTransforms->GetTypedSet();
			const FReferencePose& RefPose = Input.GetRefPose();
			const int32 NumLODBones = Input.GetNumBones();

			for (int32 LODBoneIndex = 0; LODBoneIndex < NumLODBones; ++LODBoneIndex)
			{
				const int32 SkeletonBoneIndex = RefPose.GetSkeletonBoneIndexFromLODBoneIndex(LODBoneIndex);
				const FAttributeBindingIndex BoneBindingIndex = FAttributeBindingIndex(FSkeletonPoseBoneIndex(SkeletonBoneIndex));
				if (BoneBindingIndex.IsValid())
				{
					const FAttributeSetIndex BoneSetIndex = TypedSet.GetIndex(BoneBindingIndex);
					if (BoneSetIndex.IsValid())
					{
						BoneTransforms->SetValue(BoneSetIndex, FBoneTransformAnimationAttribute{ Input.LocalTransformsView[LODBoneIndex] });
					}
				}
			}
		}
	}

	void ConvertBones(const FLODPoseHeap& Input, FPoseValueBundle& Output)
	{
		ConvertBonesImpl(Input, Output);
	}

	void ConvertBones(const FLODPoseStack& Input, FPoseValueBundle& Output)
	{
		ConvertBonesImpl(Input, Output);
	}

	template<class BoneContainerType>
	static void ConvertBonesImpl(const FPoseValueBundle& Input, BoneContainerType& Output)
	{
		checkf(Output.GetNumBones() != 0, TEXT("Output must be initialized for conversion to be performed."));
		checkf(Output.IsAdditive() == Input.GetValueSpace().IsAdditive(), TEXT("Input and output mismatch on whether they are additive or not."));

		const FReferencePose& RefPose = Output.GetRefPose();

		if (const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Input.FindBoneTransforms())
		{
			const FTypedSetSchema& TypedSet = BoneTransforms->GetTypedSet();
			const int32 NumPoseLODBones = Output.GetNumBones();

			for (int32 LODBoneIndex = 0; LODBoneIndex < NumPoseLODBones; ++LODBoneIndex)
			{
				const int32 SkeletonBoneIndex = RefPose.GetSkeletonBoneIndexFromLODBoneIndex(LODBoneIndex);
				const FAttributeBindingIndex BoneBindingIndex = FAttributeBindingIndex(FSkeletonPoseBoneIndex(SkeletonBoneIndex));
				check(BoneBindingIndex.IsValid());

				const FAttributeSetIndex BoneSetIndex = TypedSet.GetIndex(BoneBindingIndex);
				if (BoneSetIndex.IsValid())
				{
					Output.LocalTransformsView[LODBoneIndex] = BoneTransforms->GetValue(BoneSetIndex).Value;
				}
				else
				{
					// This bone isn't present with the current named set, use the bind pose value instead
					Output.LocalTransformsView[LODBoneIndex] = RefPose.GetRefPoseTransform(LODBoneIndex);
				}
			}
		}
	}

	void ConvertBones(const FPoseValueBundle& Input, FLODPoseHeap& Output)
	{
		ConvertBonesImpl(Input, Output);
	}

	void ConvertBones(const FPoseValueBundle& Input, FLODPoseStack& Output)
	{
		ConvertBonesImpl(Input, Output);
	}

	template<class CurveContainerType>
	static void ConvertCurvesImpl(const CurveContainerType& Input, FPoseValueBundle& Output)
	{
		if (TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Output.FindFloatCurves())
		{
			const FTypedSetSchema& TypedSet = FloatCurves->GetTypedSet();
			TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = nullptr;

			Input.ForEachElement([FloatCurves, &TypedSet, &UnboundFloats, &Output](const auto& CurveElement)
				{
					const FAttributeSetIndex CurveSetIndex = TypedSet.FindIndex(CurveElement.Name);
					if (CurveSetIndex.IsValid())
					{
						FloatCurves->SetValue(CurveSetIndex, FFloatAnimationAttribute{ CurveElement.Value });
					}
					else
					{
						// Curve not in bound set, store as unbound so downstream consumers can still read it.
						if (UnboundFloats == nullptr)
						{
							UnboundFloats = Output.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
						}

						FFloatAnimationAttribute Attr;
						Attr.Value = CurveElement.Value;
						UnboundFloats->Add(CurveElement.Name, Attr);
					}
				});
		}
		else if (Input.Num() > 0)
		{
			// No bound float curve typed set at all (e.g. body mesh with no curve bindings).
			// Store all source curves as unbound floats so they survive the ValueBundle round-trip and downstream consumers can still read them.
			TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = Output.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
			UnboundFloats->Reset();

			Input.ForEachElement([UnboundFloats](const auto& CurveElement)
				{
					FFloatAnimationAttribute Attr;
					Attr.Value = CurveElement.Value;
					UnboundFloats->Add(CurveElement.Name, Attr);
				});
		}
	}

	void ConvertCurves(const FBlendedHeapCurve& Input, FPoseValueBundle& Output)
	{
		ConvertCurvesImpl(Input, Output);
	}

	void ConvertCurves(const FBlendedCurve& Input, FPoseValueBundle& Output)
	{
		ConvertCurvesImpl(Input, Output);
	}

	template<class CurveContainerType>
	static void ConvertCurvesImpl(const FPoseValueBundle& Input, CurveContainerType& Output)
	{
		Output.Empty();

		// 1. Unbound value maps
		// Processed before bound maps so that bound values take priority on name collision.
		for (auto It = Input.GetUnboundValueMaps().CreateConstIterator(); It; ++It)
		{
			const FUnboundValueMap* Map = It.GetMap();
			const UScriptStruct* ValueType = Map->GetValueType();
			const int32 NumValues = Map->Num();

			if (const TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = Cast<FFloatAnimationAttribute>(Map))
			{
				// Unbound floats (e.g. facial curves not in the skeleton set binding) must be converted to animation curves.
				const auto GetNameFromIndex = [UnboundFloats](int32 CurveIndex)
					{
						return UnboundFloats->GetName(CurveIndex);
					};

				const auto GetValueFromIndex = [UnboundFloats](int32 CurveIndex)
					{
						return UnboundFloats->GetValue(CurveIndex).Value;
					};

				Anim::FCurveUtils::BuildSorted(Output, NumValues, GetNameFromIndex, GetValueFromIndex);
				break;
			}
		}

		// 2. Bound value maps (overwrites unbound on name collision)
		if (const TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Input.FindFloatCurves())
		{
			const FTypedSetSchema& TypedSet = FloatCurves->GetTypedSet();

			const auto GetNameFromIndex = [&TypedSet](int32 CurveIndex)
				{
					return TypedSet.GetName(FAttributeSetIndex(CurveIndex));
				};

			const auto GetValueFromIndex = [FloatCurves](int32 CurveIndex)
				{
					return FloatCurves->GetValue(FAttributeSetIndex(CurveIndex)).Value;
				};

			// Build bound floats into a temp and Combine into Output
			// Bound values override unbound on name collision, unbound-only curves are preserved
			CurveContainerType TempCurves;
			Anim::FCurveUtils::BuildSorted(TempCurves, FloatCurves->Num(), GetNameFromIndex, GetValueFromIndex);
			Output.Combine(TempCurves);
		}
	}

	void ConvertCurves(const FPoseValueBundle& Input, FBlendedHeapCurve& Output)
	{
		ConvertCurvesImpl(Input, Output);
	}

	void ConvertCurves(const FPoseValueBundle& Input, FBlendedCurve& Output)
	{
		ConvertCurvesImpl(Input, Output);
	}

	template<class AttributeContainerType>
	static void ConvertAttributesImpl(const AttributeContainerType& Input, FPoseValueBundle& Output)
	{
		const TConstArrayView<TWeakObjectPtr<UScriptStruct>> UniqueTypes = Input.GetUniqueTypes();

		const uint32 NumberOfTypes = UniqueTypes.Num();
		for (uint32 TypeIndex = 0; TypeIndex < NumberOfTypes; ++TypeIndex)
		{
			const TConstArrayView<Anim::FAttributeId> Keys = Input.GetIdentifiers(TypeIndex);
			const TConstArrayView<Anim::FAttributeReference> Values = Input.GetValuesView(TypeIndex);
			UScriptStruct* Type = UniqueTypes[TypeIndex].Get();

			if (FBoundValueMap* BoundValues = Output.GetBoundValueMaps().Find(FAttributeMappingKey::MakeFromTo(Type)))
			{
				// We have some bound values of this type
				FUnboundValueMap* UnboundValues = nullptr;

				const FTypedSetSchema& TypedSet =BoundValues->GetTypedSet();

				const int32 NumAttributes = Keys.Num();
				for (int32 AttributeIndex = 0; AttributeIndex < NumAttributes; AttributeIndex++)
				{
					const FName& AttributeName = Keys[AttributeIndex].GetName();

					const FAttributeSetIndex SetIndex = TypedSet.FindIndex(AttributeName);
					if (SetIndex.IsValid())
					{
						// This attribute is bound
						BoundValues->SetValueWithSetter(SetIndex,
							[&Values, AttributeIndex](const UScriptStruct* ValueType, uint8* OutValuePtr)
							{
								ValueType->CopyScriptStruct(OutValuePtr, Values[AttributeIndex].template GetPtr<void>());
							});
					}
					else
					{
						// This attribute is unbound
						if (UnboundValues == nullptr)
						{
							UnboundValues = Output.GetUnboundValueMaps().FindOrAdd(Type);
						}

						UnboundValues->AddWithSetter(AttributeName,
							[&Values, AttributeIndex](const UScriptStruct* ValueType, uint8* OutValuePtr)
							{
								ValueType->CopyScriptStruct(OutValuePtr, Values[AttributeIndex].template GetPtr<void>());
							});
					}
				}
			}
			else
			{
				// We have no bound values of this type
				FUnboundValueMap* UnboundValues = Output.GetUnboundValueMaps().FindOrAdd(Type);
				UnboundValues->Reset();

				const int32 NumAttributes = Keys.Num();
				for (int32 AttributeIndex = 0; AttributeIndex < NumAttributes; AttributeIndex++)
				{
					const FName& AttributeName = Keys[AttributeIndex].GetName();

					UnboundValues->AddWithSetter(AttributeName,
						[&Values, AttributeIndex](const UScriptStruct* ValueType, uint8* OutValuePtr)
						{
							ValueType->CopyScriptStruct(OutValuePtr, Values[AttributeIndex].template GetPtr<void>());
						});
				}
			}
		}
	}

	void ConvertAttributes(const Anim::FStackAttributeContainer& Input, FPoseValueBundle& Output)
	{
		ConvertAttributesImpl(Input, Output);
	}

	void ConvertAttributes(const Anim::FHeapAttributeContainer& Input, FPoseValueBundle& Output)
	{
		ConvertAttributesImpl(Input, Output);
	}

	void ConvertAttributes(const Anim::FMeshAttributeContainer& Input, FPoseValueBundle& Output)
	{
		ConvertAttributesImpl(Input, Output);
	}

	template<class AttributeContainerType>
	static void ConvertAttributesImpl(const FPoseValueBundle& Input, AttributeContainerType& Output)
	{
		// Attributes should no longer be attached to bones in UAF
		// Attributes should have unique names instead
		// Attach to root for now for backwards compatibility
		const FCompactPoseBoneIndex RootCompactPoseBoneIndex(0);

		Output.Empty();

		// 1. Unbound value maps
		// Processed before bound maps so that bound values take priority on name collision.
		for (auto It = Input.GetUnboundValueMaps().CreateConstIterator(); It; ++It)
		{
			const FUnboundValueMap* Map = It.GetMap();
			const UScriptStruct* ValueType = Map->GetValueType();
			const int32 NumValues = Map->Num();

			if (const TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = Cast<FFloatAnimationAttribute>(Map))
			{
				// Maps to curves
			}
			else
			{
				for (int32 ValueIndex = 0; ValueIndex < NumValues; ++ValueIndex)
				{
					const UE::Anim::FAttributeId AttributeId(Map->GetName(ValueIndex), RootCompactPoseBoneIndex);

					uint8* AttributePtr = Output.FindOrAdd(ValueType, AttributeId);

					Map->GetValueWithGetter(ValueIndex, [AttributePtr](const UScriptStruct* ValueType_, const uint8* ValuePtr)
						{
							ValueType_->CopyScriptStruct(AttributePtr, ValuePtr);
						});
				}
			}
		}

		// 2. Bound value maps (overwrites unbound on name collision)
		for (auto It = Input.GetBoundValueMaps().CreateConstIterator(); It; ++It)
		{
			const FBoundValueMap* Map = It.GetMap();
			const FTypedSetSchema& TypedSet = Map->GetTypedSet();

			if (const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Cast<FBoneTransformAnimationAttribute>(Map))
			{
				// Maps to bones
			}
			else if (const TBoundValueMap<FFloatAnimationAttribute>* Floats = Cast<FFloatAnimationAttribute>(Map))
			{
				// Maps to curves
			}
			else
			{
				// Everything else, bound overwrites any unbound value with the same AttributeId.
				const UScriptStruct* ValueType = Map->GetValueType();
				const int32 NumAttributes = Map->Num();

				for (FAttributeSetIndex SetIndex(0); SetIndex < NumAttributes; ++SetIndex)
				{
					const UE::Anim::FAttributeId AttributeId(TypedSet.GetName(SetIndex), RootCompactPoseBoneIndex);

					uint8* AttributePtr = Output.FindOrAdd(ValueType, AttributeId);

					Map->GetValueWithGetter(SetIndex, [AttributePtr](const UScriptStruct* ValueType_, const uint8* ValuePtr)
						{
							ValueType_->CopyScriptStruct(AttributePtr, ValuePtr);
						});
				}
			}
		}
	}

	void ConvertAttributes(const FPoseValueBundle& Input, Anim::FStackAttributeContainer& Output)
	{
		ConvertAttributesImpl(Input, Output);
	}

	void ConvertAttributes(const FPoseValueBundle& Input, Anim::FHeapAttributeContainer& Output)
	{
		ConvertAttributesImpl(Input, Output);
	}

	void ConvertAttributes(const FPoseValueBundle& Input, Anim::FMeshAttributeContainer& Output)
	{
		ConvertAttributesImpl(Input, Output);
	}
}
