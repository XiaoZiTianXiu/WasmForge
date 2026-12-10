// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AttributeTypes.h"
#include "Animation/AttributeBlendOperator.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "AnimationRuntime.h"
#include "EngineLogs.h"
#include "Misc/DelayedAutoRegister.h"
#include "Animation/AnimationSettings.h"
#include "StructUtils/UserDefinedStruct.h"

namespace UE
{
	namespace Anim
	{
		TArray<TWeakObjectPtr<const UScriptStruct>> AttributeTypes::RegisteredTypes;
		TArray<TUniquePtr<IAttributeBlendOperator>> AttributeTypes::Operators;
		TMap<TWeakObjectPtr<const UScriptStruct>, IAttributeBlendOperator*> AttributeTypes::OperatorMap;
		TArray<TWeakObjectPtr<const UScriptStruct>> AttributeTypes::InterpolatableTypes;
		AttributeTypes::FOnAttributeTypesChanged AttributeTypes::OnAttributeTypesChangedDelegate;

		struct FAttributeTypeRegistrar
		{
			static void RegisterBuiltInTypes()
			{
				AttributeTypes::RegisterType<FFloatAnimationAttribute>();
				AttributeTypes::RegisterType<FIntegerAnimationAttribute>();
				AttributeTypes::RegisterType<FStringAnimationAttribute>();
				AttributeTypes::RegisterType<FTransformAnimationAttribute>();
				AttributeTypes::RegisterType<FVectorAnimationAttribute>();
				AttributeTypes::RegisterType<FQuaternionAnimationAttribute>();

				AttributeTypes::RegisterType<FNonBlendableQuaternionAnimationAttribute>();
				AttributeTypes::RegisterType<FNonBlendableVectorAnimationAttribute>();
				AttributeTypes::RegisterType<FNonBlendableTransformAnimationAttribute>();
				AttributeTypes::RegisterType<FNonBlendableFloatAnimationAttribute>();
				AttributeTypes::RegisterType<FNonBlendableIntegerAnimationAttribute>();
			}

			static void RegisterUserDefinedStructTypes()
			{
				for (const TSoftObjectPtr<UUserDefinedStruct>& UserDefinedStruct : UAnimationSettings::Get()->UserDefinedStructAttributes)
				{
					AttributeTypes::RegisterNonBlendableType(UserDefinedStruct.LoadSynchronous());
				}
			}
		};

		static FDelayedAutoRegisterHelper DelayedBuiltInTypesInitializationHelper(EDelayedRegisterRunPhase::PreObjectSystemReady, []()
		{
			FAttributeTypeRegistrar::RegisterBuiltInTypes();
		});
		
		static FDelayedAutoRegisterHelper DelayedUserDefinedStructTypesInitializationHelper(EDelayedRegisterRunPhase::EndOfEngineInit, []()
		{
			FAttributeTypeRegistrar::RegisterUserDefinedStructTypes();
		});

		bool AttributeTypes::RegisterNonBlendableType(const UScriptStruct* InScriptStruct)
		{
			if (!InScriptStruct)
			{
				return false;
			}
				
			if (IsTypeRegistered(InScriptStruct))
			{
				return false;
			}
				
			AttributeTypes::RegisteredTypes.Add(InScriptStruct);
			IAttributeBlendOperator* RawOp = AttributeTypes::Operators.Add_GetRef(MakeUnique<FNonBlendableAttributeBlendOperator>(InScriptStruct)).Get();
			AttributeTypes::OperatorMap.Add(InScriptStruct, RawOp);

			LogTypeRegistration(InScriptStruct, false, false, true, true);
			OnAttributeTypesChangedDelegate.Broadcast(InScriptStruct, true);

			return true;
		}

		void AttributeTypes::LogTypeRegistration(const UScriptStruct* InScriptStruct, bool bIsBlendable, bool bRequiresNormalization, bool bStepInterpolate, bool bCustomOperator)
		{
			UE_LOGF(LogAnimation, Verbose, "Registered attribute type %ls (%ls operator): blendable %d, normalization %d, step-interpolate %d, destructor %d, POD %d",
				*InScriptStruct->GetName(),
				bCustomOperator ? TEXT("custom") : TEXT("default"),
				bIsBlendable,
				bRequiresNormalization,
				bStepInterpolate,
				(InScriptStruct->StructFlags & STRUCT_NoDestructor) == 0,
				(InScriptStruct->StructFlags & STRUCT_IsPlainOldData) != 0);
		}

		void AttributeTypes::RemoveRegisteredType(const UScriptStruct* InScriptStruct)
		{
			if (UObjectInitialized())
			{
				const int32 Index = AttributeTypes::RegisteredTypes.IndexOfByKey(InScriptStruct);
				if (Index != INDEX_NONE)
				{
					AttributeTypes::RegisteredTypes.RemoveAtSwap(Index);
					AttributeTypes::Operators.RemoveAtSwap(Index);
					AttributeTypes::OperatorMap.Remove(InScriptStruct);
					AttributeTypes::InterpolatableTypes.Remove(InScriptStruct);
				}
			}
		}

		void AttributeTypes::UnregisterType(const UScriptStruct* InScriptStruct)
		{
			RemoveRegisteredType(InScriptStruct);
			OnAttributeTypesChangedDelegate.Broadcast(InScriptStruct, false);
		}
	}
}

