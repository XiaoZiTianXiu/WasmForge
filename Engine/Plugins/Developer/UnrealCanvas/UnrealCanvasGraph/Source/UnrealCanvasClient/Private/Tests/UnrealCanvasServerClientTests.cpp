// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasServerClient.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * Two layers, tested separately on purpose.
 *
 * The pure parts (URL joining, canvas-list parsing) run everywhere, every time. The part that needs
 * a live server SKIPS with an explanation when nothing answers -- a networked test that
 * fails on a developer machine with no server running teaches people to ignore failures, which
 * costs more than the coverage is worth.
 */
namespace
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasServerClientUrlTest, "UnrealCanvas.ServerClient.Url", UnrealCanvasTest::Flags)

bool FUnrealCanvasServerClientUrlTest::RunTest(const FString&)
{
	FUnrealCanvasServerClient& Client = FUnrealCanvasServerClient::Get();
	const FString Original = Client.GetBaseUrl();
	ON_SCOPE_EXIT { Client.SetBaseUrl(Original); };

	Client.SetBaseUrl(TEXT("http://localhost:7777"));
	TestEqual(TEXT("plain base URL is kept as-is"), Client.GetBaseUrl(), TEXT("http://localhost:7777"));
	TestEqual(TEXT("path joins"), Client.BuildUrl(TEXT("/api/canvases")), TEXT("http://localhost:7777/api/canvases"));

	// The server binds an ephemeral port when 7777 is taken, and whoever pushes that URL in is
	// as likely to include a trailing slash as not. Both spellings must produce the same request:
	// "//api/canvases" is a 404, and a 404 here reads like a missing route rather than a typo.
	Client.SetBaseUrl(TEXT("http://localhost:53412/"));
	TestEqual(TEXT("trailing slash stripped"), Client.GetBaseUrl(), TEXT("http://localhost:53412"));
	TestEqual(TEXT("no doubled slash"), Client.BuildUrl(TEXT("/api/canvases")), TEXT("http://localhost:53412/api/canvases"));

	Client.SetBaseUrl(TEXT("http://localhost:7777///"));
	TestEqual(TEXT("repeated trailing slashes stripped"), Client.GetBaseUrl(), TEXT("http://localhost:7777"));

	// A caller who forgets the leading slash gets a working URL, not "…7777api/canvases", which
	// surfaces as a DNS failure naming a host nobody typed.
	TestEqual(TEXT("missing leading slash tolerated"), Client.BuildUrl(TEXT("api/canvases")), TEXT("http://localhost:7777/api/canvases"));

	// The launcher's push (UnrealCanvasBridge's ready event) adopts — UNLESS the URL
	// was pinned on the command line or in the environment, in which case the
	// pin wins. Which branch runs depends on how THIS session was launched, so
	// both are asserted relative to that fact rather than assuming a rig.
	Client.SetBaseUrl(TEXT("http://localhost:7777"));
	Client.AdoptLaunchedServerUrl(TEXT("http://localhost:59999/"));
	if (Client.HasExplicitBaseUrl())
	{
		TestEqual(TEXT("an explicit -UnrealCanvasServerUrl= outranks the launcher's push"),
			Client.GetBaseUrl(), TEXT("http://localhost:7777"));
	}
	else
	{
		TestEqual(TEXT("without an explicit pin, the launched server's URL is adopted (slash stripped)"),
			Client.GetBaseUrl(), TEXT("http://localhost:59999"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasServerClientCanvasListTest, "UnrealCanvas.ServerClient.CanvasList", UnrealCanvasTest::Flags)

bool FUnrealCanvasServerClientCanvasListTest::RunTest(const FString&)
{
	const FString Payload = TEXT(R"JSON(
	{
	  "canvases": [
	    { "canvasId": "alpha", "name": "Alpha", "updatedAtMs": 1750000000000, "visibility": "public",  "canChangeVisibility": true  },
	    { "canvasId": "beta",  "name": "",      "updatedAtMs": null,          "visibility": "private", "canChangeVisibility": false },
	    { "name": "no id here" },
	    "not an object"
	  ]
	})JSON");

	TArray<FUnrealCanvasBoardListItem> Canvases;
	FText Error;
	TestTrue(TEXT("list parses"), FUnrealCanvasServerClient::ParseCanvasList(ParseObject(Payload), Canvases, Error));

	// Two of the four rows are unusable: one has no id (nothing to open) and one is not an object.
	// Both are skipped rather than surfaced, so a picker never shows a row that fails on click.
	TestEqual(TEXT("unusable rows are skipped"), Canvases.Num(), 2);
	if (Canvases.Num() != 2)
	{
		return false;
	}

	TestEqual(TEXT("id"), Canvases[0].CanvasId, TEXT("alpha"));
	TestEqual(TEXT("name"), Canvases[0].Name, TEXT("Alpha"));
	TestTrue(TEXT("mtime present"), Canvases[0].UpdatedAtMs.IsSet());
	TestEqual(TEXT("mtime value"), Canvases[0].UpdatedAtMs.GetValue(), static_cast<uint64>(1750000000000));
	TestFalse(TEXT("public canvas is not private"), Canvases[0].bPrivate);
	TestTrue(TEXT("visibility is changeable"), Canvases[0].bCanChangeVisibility);

	// A null mtime means "unreadable", not "1970". Storing 0 would render as a real date and quietly
	// sort every such canvas to the bottom of a by-modified list.
	TestFalse(TEXT("null mtime stays unset"), Canvases[1].UpdatedAtMs.IsSet());
	TestEqual(TEXT("empty name falls back to the id"), Canvases[1].Name, TEXT("beta"));
	TestTrue(TEXT("private canvas is flagged"), Canvases[1].bPrivate);
	TestFalse(TEXT("visibility is not changeable"), Canvases[1].bCanChangeVisibility);

	// A response missing the array entirely is an error, not an empty list: "no canvases" and
	// "the server answered with something else" must not look the same to a picker.
	TArray<FUnrealCanvasBoardListItem> Unused;
	FText MissingError;
	TestFalse(TEXT("missing canvases array is rejected"),
		FUnrealCanvasServerClient::ParseCanvasList(ParseObject(TEXT(R"({"ok":true})")), Unused, MissingError));
	TestFalse(TEXT("rejection explains itself"), MissingError.IsEmpty());

	// An empty list is a legitimate answer and must parse as success with zero rows.
	TArray<FUnrealCanvasBoardListItem> Empty;
	FText EmptyError;
	TestTrue(TEXT("empty list parses"),
		FUnrealCanvasServerClient::ParseCanvasList(ParseObject(TEXT(R"({"canvases":[]})")), Empty, EmptyError));
	TestEqual(TEXT("empty list is empty"), Empty.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasServerClientStorageRootsTest, "UnrealCanvas.ServerClient.StorageRoots", UnrealCanvasTest::Flags)

bool FUnrealCanvasServerClientStorageRootsTest::RunTest(const FString&)
{
	// Order is the whole assertion. The server reads layer 0 first and falls through, so a result the
	// overlay shadows must be found in the overlay -- reversing this list silently serves stale bytes,
	// which looks exactly like a caching bug and is nothing of the kind.
	const FString Stacked = TEXT(R"JSON(
	{
	  "storage": {
	    "root": "D:/primary",
	    "overrideDisableOverlays": false,
	    "layers": [
	      { "index": 0, "path": "D:/primary", "mode": "primary",      "reachable": true  },
	      { "index": 1, "path": "L:/shared",  "mode": "write-through","reachable": true  }
	    ]
	  }
	})JSON");

	TArray<FString> Roots;
	FText Error;
	TestTrue(TEXT("stacked storage parses"), FUnrealCanvasServerClient::ParseStorageRoots(ParseObject(Stacked), Roots, Error));
	TestEqual(TEXT("both layers kept"), Roots.Num(), 2);
	if (Roots.Num() == 2)
	{
		TestEqual(TEXT("primary is searched first"), Roots[0], TEXT("D:/primary"));
		TestEqual(TEXT("overlay is searched second"), Roots[1], TEXT("L:/shared"));
	}

	// An unreachable overlay is dropped, not carried: every lookup against it would stall on a dead
	// network path, and a viewer that hangs is worse than one that reports a missing file.
	const FString Unreachable = TEXT(R"JSON(
	{
	  "storage": {
	    "root": "D:/primary",
	    "layers": [
	      { "index": 0, "path": "D:/primary", "reachable": true  },
	      { "index": 1, "path": "L:/gone",    "reachable": false }
	    ]
	  }
	})JSON");

	TArray<FString> Reachable;
	TestTrue(TEXT("partially reachable stack parses"),
		FUnrealCanvasServerClient::ParseStorageRoots(ParseObject(Unreachable), Reachable, Error));
	TestEqual(TEXT("only the reachable layer survives"), Reachable.Num(), 1);
	if (Reachable.Num() == 1)
	{
		TestEqual(TEXT("survivor is the primary"), Reachable[0], TEXT("D:/primary"));
	}

	// With overlays disabled the server reads layer 0 only, so this client must too. Reading deeper
	// than the server does would show the user files no generation could ever write back to.
	const FString Disabled = TEXT(R"JSON(
	{
	  "storage": {
	    "root": "D:/primary",
	    "overrideDisableOverlays": true,
	    "layers": [
	      { "index": 0, "path": "D:/primary", "reachable": true },
	      { "index": 1, "path": "L:/shared",  "reachable": true }
	    ]
	  }
	})JSON");

	TArray<FString> Primary;
	TestTrue(TEXT("overlay-disabled stack parses"),
		FUnrealCanvasServerClient::ParseStorageRoots(ParseObject(Disabled), Primary, Error));
	TestEqual(TEXT("overlays are not searched"), Primary.Num(), 1);
	if (Primary.Num() == 1)
	{
		TestEqual(TEXT("layer 0 only"), Primary[0], TEXT("D:/primary"));
	}

	// A server predating the layer stack reports a bare root. It still has to work.
	TArray<FString> Legacy;
	TestTrue(TEXT("bare root parses"),
		FUnrealCanvasServerClient::ParseStorageRoots(ParseObject(TEXT(R"({"storage":{"root":"D:/only"}})")), Legacy, Error));
	TestEqual(TEXT("bare root is the single search path"), Legacy.Num(), 1);
	if (Legacy.Num() == 1)
	{
		TestEqual(TEXT("bare root value"), Legacy[0], TEXT("D:/only"));
	}

	// The failure cases must be distinguishable, because they lead somewhere different: a stack whose
	// every layer is down is a mount to fix, and a response with no storage block is a server to
	// question. Both currently surface verbatim in the canvas browser's status line.
	TArray<FString> None;
	FText AllDownError;
	TestFalse(TEXT("all-unreachable stack is rejected"),
		FUnrealCanvasServerClient::ParseStorageRoots(
			ParseObject(TEXT(R"({"storage":{"root":"D:/p","layers":[{"path":"L:/gone","reachable":false}]}})")),
			None, AllDownError));
	TestTrue(TEXT("all-unreachable says so"), AllDownError.ToString().Contains(TEXT("unreachable")));

	FText NoBlockError;
	TestFalse(TEXT("response with no storage block is rejected"),
		FUnrealCanvasServerClient::ParseStorageRoots(ParseObject(TEXT(R"({"projectId":"x"})")), None, NoBlockError));
	TestTrue(TEXT("missing block says so"), NoBlockError.ToString().Contains(TEXT("storage")));

	// Developer mode: /api/project is `null`, and the store is named by /api/config/paths instead.
	// One root and no stack is the complete answer there -- the layer stack is configured by the
	// project config, so a server without one cannot have overlays to miss.
	TArray<FString> DevRoots;
	FText DevError;
	TestTrue(TEXT("developer-mode paths response parses"),
		FUnrealCanvasServerClient::ParseStorageRootFromPaths(
			ParseObject(TEXT(R"({"storageProjectRoot":"D:/dev/_default","pythonPath":null})")), DevRoots, DevError));
	TestEqual(TEXT("developer mode yields exactly one root"), DevRoots.Num(), 1);
	if (DevRoots.Num() == 1)
	{
		TestEqual(TEXT("developer-mode root value"), DevRoots[0], TEXT("D:/dev/_default"));
	}

	// An empty string is the shape this fails in if the server ever stops filling the field, and it
	// must not be mistaken for a valid root -- "" resolves relative to the working directory.
	TArray<FString> DevNone;
	FText DevMissingError;
	TestFalse(TEXT("empty developer-mode root is rejected"),
		FUnrealCanvasServerClient::ParseStorageRootFromPaths(
			ParseObject(TEXT(R"({"storageProjectRoot":""})")), DevNone, DevMissingError));
	TestFalse(TEXT("empty developer-mode root explains itself"), DevMissingError.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasServerClientLiveTest, "UnrealCanvas.ServerClient.Live", UnrealCanvasTest::Flags)

bool FUnrealCanvasServerClientLiveTest::RunTest(const FString&)
{
	FUnrealCanvasServerClient& Client = FUnrealCanvasServerClient::Get();

	// The manifest route is the cheapest thing on the server and the one this editor cannot start
	// without, so it doubles as the reachability probe.
	const FUnrealCanvasResponse Probe = Client.GetJsonBlocking(TEXT("/api/meta/node-kinds"), 5.f);

	if (Probe.Error == EUnrealCanvasRequestError::Unreachable)
	{
		AddInfo(FString::Printf(
			TEXT("SKIP: no server at %ls. Start one (npm run dev:server) or set UNREALCANVAS_SERVER_URL / -UnrealCanvasServerUrl= to check the live routes."),
			*Client.GetBaseUrl()));
		return true;
	}

	if (!TestTrue(TEXT("GET /api/meta/node-kinds succeeded"), Probe.bSuccess))
	{
		AddError(Probe.ErrorText.ToString());
		// A 404 from a server that answered is a specific, common and confusing situation: this
		// machine usually has several servers up at once, and only one of them is built from
		// the branch that has this route. Reading a bare "404 no such route" here sends the next
		// person looking for a bug in the route.
		if (Probe.StatusCode == 404)
		{
			AddError(FString::Printf(
				TEXT("%ls answered but has no node-kind manifest route -- it predates Phase R.3. Point -UnrealCanvasServerUrl= / UNREALCANVAS_SERVER_URL at a server built from this branch."),
				*Client.GetBaseUrl()));
		}
		return false;
	}

	// Reachable but serving a manifest this build refuses is a REAL failure, not a skip: it means
	// the two halves of the contract have drifted, which is the whole reason the version is pinned.
	FUnrealCanvasNodeKindManifest Manifest;
	FText ParseError;
	if (!TestTrue(TEXT("served manifest parses"), Manifest.ParseFromJson(Probe.Body, ParseError)))
	{
		AddError(ParseError.ToString());
		return false;
	}
	TestEqual(TEXT("served schema version matches this build"),
		Manifest.GetSchemaVersion(), FUnrealCanvasNodeKindManifest::SupportedSchemaVersion);
	TestTrue(TEXT("manifest has kinds"), Manifest.GetKinds().Num() > 0);

	const FUnrealCanvasResponse List = Client.GetJsonBlocking(TEXT("/api/canvases"), 10.f);
	if (TestTrue(TEXT("GET /api/canvases succeeded"), List.bSuccess))
	{
		TArray<FUnrealCanvasBoardListItem> Canvases;
		FText ListError;
		if (TestTrue(TEXT("live canvas list parses"), FUnrealCanvasServerClient::ParseCanvasList(List.Json, Canvases, ListError)))
		{
			AddInfo(FString::Printf(TEXT("Live server: %d kinds, %d canvas(es)."), Manifest.GetKinds().Num(), Canvases.Num()));

			// Fetching a real document proves the raw body survives the trip, which is what the
			// round-trip contract rests on. An empty store is fine -- there is just nothing to check.
			if (Canvases.Num() > 0)
			{
				const FUnrealCanvasResponse Doc = Client.GetJsonBlocking(
					FString::Printf(TEXT("/api/canvas/%s"), *Canvases[0].CanvasId), 15.f);
				if (TestTrue(TEXT("GET /api/canvas/{id} succeeded"), Doc.bSuccess))
				{
					TestTrue(TEXT("document body is non-empty"), Doc.Body.Len() > 0);
					TestTrue(TEXT("document has a nodes array"), Doc.Json.IsValid() && Doc.Json->HasField(TEXT("nodes")));
					AddInfo(FString::Printf(TEXT("Fetched canvas '%ls': %d bytes."), *Canvases[0].CanvasId, Doc.Body.Len()));
				}
			}
		}
		else
		{
			AddError(ListError.ToString());
		}
	}
	else
	{
		AddError(List.ErrorText.ToString());
	}

	// The storage block is parsed against the live server rather than only against a fixture: the
	// fixture asserts the ordering rule, but only the real response proves this build and this server
	// still agree on the shape of it. A machine with no project configured is a legitimate answer.
	const FUnrealCanvasResponse Project = Client.GetJsonBlocking(TEXT("/api/project"), 15.f);
	if (Project.bSuccess)
	{
		TArray<FString> Roots;
		FText RootsError;
		if (TestTrue(TEXT("live storage block parses"),
			FUnrealCanvasServerClient::ParseStorageRoots(Project.Json, Roots, RootsError)))
		{
			AddInfo(FString::Printf(TEXT("Storage roots (read order): %ls"), *FString::Join(Roots, TEXT(" | "))));
		}
		else
		{
			AddError(RootsError.ToString());
		}
	}
	else if (Project.StatusCode == 200)
	{
		// Developer mode: `null` project, real store. Not a skip -- the store is exactly as readable as
		// it is with a project configured, and this is the mode most of this machine's servers run in,
		// so the fallback path is the one that actually gets exercised day to day.
		const FUnrealCanvasResponse Paths = Client.GetJsonBlocking(TEXT("/api/config/paths"), 15.f);
		if (TestTrue(TEXT("GET /api/config/paths succeeded (no active project)"), Paths.bSuccess))
		{
			TArray<FString> Roots;
			FText RootsError;
			if (TestTrue(TEXT("developer-mode storage root parses"),
				FUnrealCanvasServerClient::ParseStorageRootFromPaths(Paths.Json, Roots, RootsError)))
			{
				// Asserted rather than just logged: a root that is reported but not on disk resolves
				// nothing, and that failure otherwise shows up much later as empty node bodies.
				TestTrue(TEXT("developer-mode storage root exists on disk"),
					!Roots.IsEmpty() && IFileManager::Get().DirectoryExists(*Roots[0]));
				AddInfo(FString::Printf(
					TEXT("Storage root (developer mode, no project): %ls"), *FString::Join(Roots, TEXT(" | "))));
			}
			else
			{
				AddError(RootsError.ToString());
			}
		}
		else
		{
			AddError(Paths.ErrorText.ToString());
		}
	}
	else
	{
		AddError(Project.ErrorText.ToString());
	}

	// A 404 must arrive as an HTTP status with the server's own words, never as "unreachable" --
	// those two lead a user to completely different places.
	const FUnrealCanvasResponse Missing = Client.GetJsonBlocking(TEXT("/api/canvas/definitely-not-a-canvas"), 5.f);
	TestFalse(TEXT("missing canvas fails"), Missing.bSuccess);
	TestEqual(TEXT("missing canvas is an HTTP status, not unreachable"),
		static_cast<int32>(Missing.Error), static_cast<int32>(EUnrealCanvasRequestError::HttpStatus));
	TestEqual(TEXT("missing canvas is a 404"), Missing.StatusCode, 404);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
