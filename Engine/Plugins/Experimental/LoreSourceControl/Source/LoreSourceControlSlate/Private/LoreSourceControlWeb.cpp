// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlWeb.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlatformHttp.h"
#include "WebBrowserModule.h"
#include "IWebBrowserSingleton.h"
#include "IWebBrowserSchemeHandler.h"

namespace LoreSourceControlWeb
{

static const FString CustomSchemePrefix = TEXT("lorefs");
static const FString CustomSchemeHost = TEXT("localhost");
static const FString CustomSchemeUrl = TEXT("lorefs://localhost/");

static const FString Content404 = TEXT("<html><head><title>404 Not Found</title></head><body><h1>Not Found</h1><p>The requested resource was not found.</p></body></html>");

static TSharedPtr<IWebBrowserSchemeHandlerFactory> SchemeHandlerFactory;

/** Custom Scheme handler */
class FLoreWebBrowserSchemeHandler
	: public IWebBrowserSchemeHandler
{
public:
	FLoreWebBrowserSchemeHandler(const FString& InDataRoot)
		: DataRoot(InDataRoot)
	{
	}

public:

	/**
	 * Process an incoming request.
	 */
	virtual bool ProcessRequest(const FString& InVerb, const FString& InUrl, const FSimpleDelegate& InOnHeadersReady)
	{
		MimeType = FPlatformHttp::GetMimeType(InUrl);

		if (ensure(InUrl.StartsWith(CustomSchemeUrl)))
		{
			const FString RelativePath = InUrl.RightChop(CustomSchemeUrl.Len());
			const FString AbsolutePath = FPaths::Combine(DataRoot, RelativePath);

			if (ensure(FFileHelper::LoadFileToArray(FileData, *AbsolutePath)))
			{
				StatusCode = 200;
			}
			else
			{
				StatusCode = 404;

				const int32 Utf8Length = FPlatformString::ConvertedLength<UTF8CHAR>(*Content404, Content404.Len());
				FileData.SetNumUninitialized(Utf8Length);
				FPlatformString::Convert((UTF8CHAR*)FileData.GetData(), FileData.Num(), *Content404, Content404.Len());
			}

			BytesLeft = FileData.Num();
		}

		InOnHeadersReady.Execute();

		return FileData.Num() > 0;
	}

	/**
	 * Retrieves the headers for this request.
	 */
	virtual void GetResponseHeaders(IHeaders& OutHeaders)
	{
		OutHeaders.SetStatusCode(StatusCode);
		OutHeaders.SetMimeType(*MimeType);
		OutHeaders.SetContentLength(FileData.Num());
	}

	/**
	 * Retrieves the data for this request.
	 */
	virtual bool ReadResponse(uint8* OutBytes, int32 InBytesToRead, int32& InBytesRead, const FSimpleDelegate& InOnMoreDataReady)
	{
		if (BytesLeft > 0)
		{
			const int32 BytesOffset = FileData.Num() - BytesLeft;
			const int32 BytesToReturn = FMath::Min(BytesLeft, InBytesToRead);

			memcpy(OutBytes, FileData.GetData() + BytesOffset, BytesToReturn);

			BytesLeft -= BytesToReturn;
			InBytesRead = BytesToReturn;
			return true;
		}
		else
		{
			InBytesToRead = 0;
			return false;
		}
	}

	/**
	 * Called if the request should be canceled.
	 */
	virtual void Cancel()
	{
	}

protected:
	FString DataRoot;
	FString MimeType;

	int32 StatusCode = 0;
	int32 BytesLeft = 0;

	TArray<uint8> FileData;
};

/** Custom Scheme handler factory */
class FLoreWebBrowserSchemeHandlerFactory
	: public IWebBrowserSchemeHandlerFactory
{
public:
	FLoreWebBrowserSchemeHandlerFactory()
		: DataRoot()
	{
		if (TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("LoreSourceControl")))
		{
			DataRoot = Plugin->GetBaseDir();
		}
		else
		{
			DataRoot = FPaths::RootDir() / TEXT("Engine") / TEXT("Plugins") / TEXT("Experimental") / TEXT("LoreSourceControl");
		}

		DataRoot = FPaths::ConvertRelativePathToFull(DataRoot / TEXT("Content") / TEXT("BranchExplorer"));
	}

public:

	/**
	 * Instantiates an appropriate handler for the given request details.
	 */
	virtual TUniquePtr<IWebBrowserSchemeHandler> Create(FString InVerb, FString InUrl)
	{
		if (InVerb == TEXT("GET"))
		{
			return MakeUnique< FLoreWebBrowserSchemeHandler>(DataRoot);
		}
		return nullptr;
	}

protected:
	FString DataRoot;
};

bool RegisterUrcFileSystemCustomScheme()
{
	if (!SchemeHandlerFactory.IsValid())
	{
		TSharedPtr<FLoreWebBrowserSchemeHandlerFactory> NewSchemeHandlerFactory = MakeShared<FLoreWebBrowserSchemeHandlerFactory>();

		IWebBrowserSingleton* WebBrowserSingleton = IWebBrowserModule::Get().GetSingleton();
		if (ensure(WebBrowserSingleton != nullptr))
		{
			if (!WebBrowserSingleton->RegisterSchemeHandlerFactory(CustomSchemePrefix, CustomSchemeHost, NewSchemeHandlerFactory.Get()))
			{
				return false;
			}

			SchemeHandlerFactory = NewSchemeHandlerFactory;
		}
	}

	return true;
}

void UnregisterUrcFileSystemCustomScheme()
{
	if (SchemeHandlerFactory.IsValid())
	{
		if (IWebBrowserModule::IsAvailable())
		{
			IWebBrowserSingleton* WebBrowserSingleton = IWebBrowserModule::Get().GetSingleton();
			if (WebBrowserSingleton != nullptr)
			{
				WebBrowserSingleton->UnregisterSchemeHandlerFactory(SchemeHandlerFactory.Get());
			}
		}

		SchemeHandlerFactory.Reset();
	}
}

}