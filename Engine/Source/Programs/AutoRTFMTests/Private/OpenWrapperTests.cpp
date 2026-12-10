// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutoRTFM.h"
#include "AutoRTFM/OpenWrapper.h"
#include "AutoRTFM/Testing.h"
#include "Catch2Includes.h"

TEST_CASE("OpenWrapper")
{
	struct FObject
	{
		FObject()
		{
			REQUIRE(!AutoRTFM::IsClosed());
		}
		FObject(const FObject&)
		{
			REQUIRE(!AutoRTFM::IsClosed());
		}
		FObject(FObject&&)
		{
			REQUIRE(!AutoRTFM::IsClosed());
		}
		FObject& operator=(const FObject&)
		{
			REQUIRE(!AutoRTFM::IsClosed());
			return *this;
		}
		FObject& operator=(FObject&&)
		{
			REQUIRE(!AutoRTFM::IsClosed());
			return *this;
		}
		~FObject()
		{
			REQUIRE(!AutoRTFM::IsClosed());
		}
	};

	FObject Object;
	AutoRTFM::Testing::Commit([&]
	{
		AutoRTFM::TOpenWrapper WrapperA{Object};
		AutoRTFM::TOpenWrapper WrapperB{std::move(WrapperA)};
		AutoRTFM::TOpenWrapper WrapperC = WrapperB;
		AutoRTFM::TOpenWrapper WrapperD = std::move(WrapperC);
	});
}
