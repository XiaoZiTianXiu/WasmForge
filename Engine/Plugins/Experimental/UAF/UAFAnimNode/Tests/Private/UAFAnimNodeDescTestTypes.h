// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFAnimNodeDescTestTypes.generated.h"

// Descriptors for the interface query tests.
//
// These must be reflected types. A modifier and FUAFAnimNodeDescEx keep what they wrap in a TInstancedStruct,
// and thus each needs a true UScriptStruct. UHT reads only header files, and therefore these types cannot be in
// the .cpp file.

namespace UE::UAF::AnimNodeDescTests
{
	// Lightweight test interface used to validate FindInterface / Cast / CastChecked on descriptors
	struct ITestDescInterface
	{
		static constexpr FUAFAnimNodeDescInterfaceId InterfaceId = FUAFAnimNodeDescInterfaceId::MakeFromString(TEXT("UE::UAF::AnimNodeDescTests::ITestDescInterface"));

		virtual ~ITestDescInterface() = default;

		// Identifies which descriptor answered a query
		[[nodiscard]] virtual int32 GetTag() const = 0;
	};
}

// A descriptor that implements the test interface and wraps nothing
USTRUCT(meta = (Hidden))
struct FUAFTestInterfaceDesc : public UE::UAF::FUAFAnimNodeDesc
#if CPP
	, public UE::UAF::AnimNodeDescTests::ITestDescInterface
#endif
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Tag = 0;

	// FUAFAnimNodeDesc impl
	virtual void* GetInterface(UE::UAF::FUAFAnimNodeDescInterfaceId Id, UE::UAF::FUAFAnimNodeDescVisitorStack& VisitorStack) override
	{
		if (Id == UE::UAF::AnimNodeDescTests::ITestDescInterface::InterfaceId)
		{
			return static_cast<UE::UAF::AnimNodeDescTests::ITestDescInterface*>(this);
		}

		return FUAFAnimNodeDesc::GetInterface(Id, VisitorStack);
	}

	// ITestDescInterface impl
	virtual int32 GetTag() const override
	{
		return Tag;
	}
};

// A modifier that implements the test interface as well as wrapping Input, so a test can tell which of the two
// answered a query
USTRUCT(meta = (Hidden))
struct FUAFTestInterfaceModifierDesc : public UE::UAF::FUAFModifierAnimNodeDesc
#if CPP
	, public UE::UAF::AnimNodeDescTests::ITestDescInterface
#endif
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Tag = 0;

	// FUAFAnimNodeDesc impl
	virtual void* GetInterface(UE::UAF::FUAFAnimNodeDescInterfaceId Id, UE::UAF::FUAFAnimNodeDescVisitorStack& VisitorStack) override
	{
		if (Id == UE::UAF::AnimNodeDescTests::ITestDescInterface::InterfaceId)
		{
			return static_cast<UE::UAF::AnimNodeDescTests::ITestDescInterface*>(this);
		}

		return FUAFModifierAnimNodeDesc::GetInterface(Id, VisitorStack);
	}

	// ITestDescInterface impl
	virtual int32 GetTag() const override
	{
		return Tag;
	}
};

// A descriptor that wraps a FUAFAnimNodeDescEx and implements nothing
USTRUCT(meta = (Hidden))
struct FUAFTestDescExWrapperDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	UE::UAF::FUAFAnimNodeDescEx Input;

	// FUAFAnimNodeDesc impl
	virtual void* GetInterface(UE::UAF::FUAFAnimNodeDescInterfaceId Id, UE::UAF::FUAFAnimNodeDescVisitorStack& VisitorStack) override
	{
		Input.AddToVisitorStack(VisitorStack);

		return nullptr;
	}
};

// A descriptor that wraps a FUAFAnimNodeDescEx and implements the test interface as well: it answers for itself
// and wraps its input
USTRUCT(meta = (Hidden))
struct FUAFTestInterfaceDescExWrapperDesc : public UE::UAF::FUAFAnimNodeDesc
#if CPP
	, public UE::UAF::AnimNodeDescTests::ITestDescInterface
#endif
{
	GENERATED_BODY()

	UPROPERTY()
	UE::UAF::FUAFAnimNodeDescEx Input;

	UPROPERTY()
	int32 Tag = 0;

	// FUAFAnimNodeDesc impl
	virtual void* GetInterface(UE::UAF::FUAFAnimNodeDescInterfaceId Id, UE::UAF::FUAFAnimNodeDescVisitorStack& VisitorStack) override
	{
		if (Id == UE::UAF::AnimNodeDescTests::ITestDescInterface::InterfaceId)
		{
			return static_cast<UE::UAF::AnimNodeDescTests::ITestDescInterface*>(this);
		}

		Input.AddToVisitorStack(VisitorStack);

		return nullptr;
	}

	// ITestDescInterface impl
	virtual int32 GetTag() const override
	{
		return Tag;
	}
};
