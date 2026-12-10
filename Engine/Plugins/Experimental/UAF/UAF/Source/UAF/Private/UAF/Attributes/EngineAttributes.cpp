// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Attributes/EngineAttributes.h"

#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"
#include "UAF/ValueRuntime/Transformers/Accumulate.h"
#include "UAF/ValueRuntime/Transformers/AdditiveSpace.h"
#include "UAF/ValueRuntime/Transformers/Interpolate.h"
#include "UAF/ValueRuntime/Transformers/Layer.h"
#include "UAF/ValueRuntime/Transformers/Overwrite.h"
#include "UAF/ValueRuntime/Transformers/Normalize.h"
#include "UAF/ValueRuntime/Transformers/Extrapolate.h"
#include "UAF/ValueRuntime/Transformers/Inertialize.h"
#include "UAF/ValueRuntime/Transformers/Validate.h"

namespace UE::UAF
{
	void RegisterEngineAttributes()
	{
		FValueRuntimeRegistry& RuntimeRegistry = FValueRuntimeRegistry::Get();

		RuntimeRegistry.RegisterBoundValueMapInitializer<FFloatAnimationAttribute>();
		RuntimeRegistry.RegisterBoundValueMapInitializer<FIntegerAnimationAttribute>();
		RuntimeRegistry.RegisterBoundValueMapInitializer<FStringAnimationAttribute>();
		RuntimeRegistry.RegisterBoundValueMapInitializer<FBoneTransformAnimationAttribute>();
		RuntimeRegistry.RegisterBoundValueMapInitializer<FTransformAnimationAttribute>();
		RuntimeRegistry.RegisterBoundValueMapInitializer<FVectorAnimationAttribute>();
		RuntimeRegistry.RegisterBoundValueMapInitializer<FQuaternionAnimationAttribute>();

		RuntimeRegistry.RegisterUnboundValueMapInitializer<FFloatAnimationAttribute>();
		RuntimeRegistry.RegisterUnboundValueMapInitializer<FIntegerAnimationAttribute>();
		RuntimeRegistry.RegisterUnboundValueMapInitializer<FStringAnimationAttribute>();
		RuntimeRegistry.RegisterUnboundValueMapInitializer<FBoneTransformAnimationAttribute>();
		RuntimeRegistry.RegisterUnboundValueMapInitializer<FTransformAnimationAttribute>();
		RuntimeRegistry.RegisterUnboundValueMapInitializer<FVectorAnimationAttribute>();
		RuntimeRegistry.RegisterUnboundValueMapInitializer<FQuaternionAnimationAttribute>();

		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FAccumulate_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FAccumulate_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FAccumulate_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FAccumulate_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FAccumulate_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FAccumulate_QuaternionAttribute>();
		
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInterpolate_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInterpolate_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInterpolate_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInterpolate_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInterpolate_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInterpolate_QuaternionAttribute>();
		
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FLayer_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FLayer_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FLayer_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FLayer_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FLayer_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FLayer_QuaternionAttribute>();
		
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FMakeAdditiveSpace_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FMakeAdditiveSpace_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FMakeAdditiveSpace_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FMakeAdditiveSpace_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FMakeAdditiveSpace_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FMakeAdditiveSpace_QuaternionAttribute>();

		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FApplyAdditiveSpace_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FApplyAdditiveSpace_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FApplyAdditiveSpace_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FApplyAdditiveSpace_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FApplyAdditiveSpace_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FApplyAdditiveSpace_QuaternionAttribute>();
		
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FOverwrite_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FOverwrite_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FOverwrite_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FOverwrite_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FOverwrite_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FOverwrite_QuaternionAttribute>();
		
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FNormalize_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FNormalize_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FNormalize_QuaternionAttribute>();

#if UE_UAF_VALIDATE_MAPPED_VALUES
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FValidate_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FValidate_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FValidate_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FValidate_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FValidate_QuaternionAttribute>();
#endif

		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FExtrapolateTowards_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FExtrapolateTowards_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FExtrapolateTowards_IntegerAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FExtrapolateTowards_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FExtrapolateTowards_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FExtrapolateTowards_QuaternionAttribute>();

		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInertialize_BoneTransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInertialize_FloatAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInertialize_TransformAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInertialize_VectorAttribute>();
		RuntimeRegistry.RegisterValueTransformer<Transformers::Private::FInertialize_QuaternionAttribute>();
	}
}
