// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Encoder/ITmvMediaMuxerFactory.h"
#include "ITmvMediaModule.h"
#include "Transcoder/TmvMediaTranscodeMuxer.h"

namespace UE::TmvMedia::Tests
{
	/** Muxer factory that only has a name. */
	class FTestMuxerFactory : public ITmvMediaMuxerFactory
	{
	public:
		explicit FTestMuxerFactory(FName InName)
			: Name(InName)
		{
		}

		//~ Begin ITmvMediaMuxerFactory
		virtual FName GetName() const override
		{
			return Name;
		}

		virtual FText GetDisplayName() const override
		{
			return FText::FromName(Name);
		}

		virtual TArray<FString> GetSupportedContainerFormats() const override
		{
			return {};
		}

		virtual FString GetFileExtension() const override
		{
			return TEXT("test");
		}

		virtual TSharedPtr<ITmvMediaMuxer, ESPMode::ThreadSafe> CreateMuxer() override
		{
			return nullptr;
		}
		//~ End ITmvMediaMuxerFactory

	private:
		FName Name;
	};
} // namespace UE::TmvMedia::Tests

TEST_CLASS(FTmvMediaTranscodeMuxerDefaultTests, "System.Plugins.TmvMedia.TranscodeMuxer")
{
	using FMuxerFactoryPtr = TSharedPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe>;

	const FName TmvMuxerFactoryName = TEXT("Tmv");

	ITmvMediaModule* TmvMediaModule = nullptr;

	/** The TMV factory registered before the test, re-registered after it. */
	FMuxerFactoryPtr RegisteredTmvFactory;

	/** Factories the test registers, unregistered after it. */
	TArray<FMuxerFactoryPtr> TestFactories;

	BEFORE_EACH()
	{
		TmvMediaModule = ITmvMediaModule::Get();
		ASSERT_THAT(IsNotNull(TmvMediaModule));

		RegisteredTmvFactory = UTmvMediaTranscodeMuxer::FindMuxerFactoryByName(TmvMuxerFactoryName);
		if (RegisteredTmvFactory)
		{
			TmvMediaModule->UnregisterMuxerFactory(RegisteredTmvFactory);
		}
	}

	AFTER_EACH()
	{
		if (TmvMediaModule)
		{
			for (const FMuxerFactoryPtr& TestFactory : TestFactories)
			{
				TmvMediaModule->UnregisterMuxerFactory(TestFactory);
			}
			if (RegisteredTmvFactory)
			{
				TmvMediaModule->RegisterMuxerFactory(RegisteredTmvFactory);
			}
		}
		TestFactories.Reset();
		RegisteredTmvFactory.Reset();
	}

	void RegisterTestFactory(FName InName)
	{
		FMuxerFactoryPtr TestFactory = MakeShared<UE::TmvMedia::Tests::FTestMuxerFactory, ESPMode::ThreadSafe>(InName);
		TmvMediaModule->RegisterMuxerFactory(TestFactory);
		TestFactories.Add(MoveTemp(TestFactory));
	}

	TEST_METHOD(TmvIsTheDefaultWhenRegisteredLast)
	{
		RegisterTestFactory(TEXT("TmvMediaTranscodeMuxerTestOther"));
		if (RegisteredTmvFactory)
		{
			TmvMediaModule->RegisterMuxerFactory(RegisteredTmvFactory);
			// Unregistered again in AFTER_EACH before it re-registers it.
			TestFactories.Add(RegisteredTmvFactory);
		}
		else
		{
			RegisterTestFactory(TmvMuxerFactoryName);
		}

		ASSERT_THAT(AreEqual(TmvMuxerFactoryName, UTmvMediaTranscodeMuxer::GetDefaultMuxerFactoryName()));
	}

	TEST_METHOD(FirstRegisteredIsTheDefaultWithoutTmv)
	{
		RegisterTestFactory(TEXT("TmvMediaTranscodeMuxerTestOther"));

		TArray<TWeakPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe>> MuxerFactories;
		TmvMediaModule->GetMuxerFactories(MuxerFactories);
		ASSERT_THAT(IsFalse(MuxerFactories.IsEmpty()));
		const FMuxerFactoryPtr FirstFactory = MuxerFactories[0].Pin();
		ASSERT_THAT(IsNotNull(FirstFactory.Get()));

		ASSERT_THAT(AreEqual(FirstFactory->GetName(), UTmvMediaTranscodeMuxer::GetDefaultMuxerFactoryName()));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
