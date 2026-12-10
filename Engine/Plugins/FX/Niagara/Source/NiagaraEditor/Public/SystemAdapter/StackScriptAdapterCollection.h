// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SystemAdapter/AdapterShared.h"

namespace UE::Niagara
{
	class FStackScriptAdapter;

	class IStackScriptAdapterOwner
	{
	public:
		virtual ~IStackScriptAdapterOwner() = default;

		virtual int32 GetNumScripts() const = 0;
		virtual TSharedRef<FStackScriptAdapter> GetScriptAt(int32 Index) = 0;
	};

	class FStackScriptAdapterCollection
	{
	public:
		void Initialize(TSharedRef<IStackScriptAdapterOwner> InScriptOwner);

		NIAGARAEDITOR_API int32 Num() const;

		NIAGARAEDITOR_API TSharedRef<FStackScriptAdapter> operator[](int32 Index) const;

	private:
		TWeakPtr<IStackScriptAdapterOwner> ScriptOwnerWeak;
	};

	class FScriptSharedRefCollection : public TSharedRefCollectionBase<FStackScriptAdapter, FStackScriptAdapter, FStackScriptAdapterCollection>
	{
	};
	
	class FScriptConstSharedRefCollection : public TSharedRefCollectionBase<FStackScriptAdapter, const FStackScriptAdapter, FStackScriptAdapterCollection>
	{
	};

} // namespace UE::Niagara