// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/MVVMFieldVariant.h"
#include "Types/MVVMObjectVariant.h"


namespace UE::MVVM
{

	/** */
	struct FFieldContext : private TPair<UE::MVVM::FObjectVariant, UE::MVVM::FMVVMFieldVariant>
	{
	public:
		using TPair<UE::MVVM::FObjectVariant, UE::MVVM::FMVVMFieldVariant>::TPair;

		const UE::MVVM::FObjectVariant& GetObjectVariant() const
		{
			return Get<0>();
		}
		const UE::MVVM::FMVVMFieldVariant& GetFieldVariant() const
		{
			return Get<1>();
		}
	};

	/** */
	struct FConstFieldContext : private TPair<UE::MVVM::FConstObjectVariant, UE::MVVM::FMVVMConstFieldVariant>
	{
	public:
		using TPair<UE::MVVM::FConstObjectVariant, UE::MVVM::FMVVMConstFieldVariant>::TPair;

		const UE::MVVM::FConstObjectVariant& GetObjectVariant() const
		{
			return Get<0>();
		}
		const UE::MVVM::FMVVMConstFieldVariant& GetFieldVariant() const
		{
			return Get<1>();
		}
	};

} //namespace
