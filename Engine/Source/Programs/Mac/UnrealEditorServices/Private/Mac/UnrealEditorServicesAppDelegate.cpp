// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealEditorServicesAppDelegate.h"
#include "DesktopPlatformModule.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

// Everything inside POSIX sh single quotes is literal, so only the quote character itself needs handling.
static NSString* EscapeShellArgument(NSString* Argument)
{
	return [NSString stringWithFormat:@"'%@'", [Argument stringByReplacingOccurrencesOfString:@"'" withString:@"'\\''"]];
}

static NSURL* GetFileURLFromPasteboard(NSPasteboard* PBoard)
{
	NSArray<NSURL*>* FileURLs = [PBoard readObjectsForClasses:@[[NSURL class]] options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
	return [FileURLs firstObject];
}

static NSWorkspaceOpenConfiguration* MakeOpenConfiguration(NSArray<NSString*>* Arguments, BOOL bNewInstance)
{
	NSWorkspaceOpenConfiguration* Configuration = [NSWorkspaceOpenConfiguration configuration];
	Configuration.arguments = Arguments;
	Configuration.createsNewApplicationInstance = bNewInstance;
	return Configuration;
}

static void PresentErrorMessage(NSString* Message)
{
	[NSApp activate];
	[NSApp presentError:[NSError errorWithDomain:NSCocoaErrorDomain code:NSExecutableLoadError userInfo:@{ NSLocalizedDescriptionKey: Message }]];
}

@implementation FUnrealEditorServicesAppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)Notification
{
	[NSApp setServicesProvider:self];
}

- (NSBundle*)defaultAppForUProjectFile:(NSURL*)FileURL
{
	NSBundle* FileDefaultAppBundle = NULL;
	NSURL* FileDefaultAppURL = [[NSWorkspace sharedWorkspace] URLForApplicationToOpenURL:FileURL];
	if (FileDefaultAppURL)
	{
		FileDefaultAppBundle = [NSBundle bundleWithURL:FileDefaultAppURL];

		if (![self isAppValidForUProjectFiles:FileDefaultAppBundle])
		{
			FileDefaultAppBundle = NULL;
		}
	}
	return FileDefaultAppBundle;
}

- (NSBundle*)defaultAppForUProjectFiles
{
	NSBundle* GlobalDefaultAppBundle = NULL;
	UTType* UProjectType = [UTType typeWithFilenameExtension:@"uproject"];
	NSURL* GlobalDefaultAppURL = UProjectType ? [[NSWorkspace sharedWorkspace] URLForApplicationToOpenContentType:UProjectType] : nil;
	if (GlobalDefaultAppURL)
	{
		GlobalDefaultAppBundle = [NSBundle bundleWithURL:GlobalDefaultAppURL];

		if (![self isAppValidForUProjectFiles:GlobalDefaultAppBundle])
		{
			GlobalDefaultAppBundle = NULL;
		}
	}
	return GlobalDefaultAppBundle;
}

- (NSBundle*)recommendedAppForUProjectFile:(NSURL*)FileURL
{
	FString EngineAssociation;
	if (!FDesktopPlatformModule::Get()->GetEngineIdentifierForProject([FileURL path], EngineAssociation))
	{
		EngineAssociation = TEXT("4.0");
	}

	TMap<FString, FString> Installations;
	FDesktopPlatformModule::Get()->EnumerateEngineInstallations(Installations);
	for (TMap<FString, FString>::TConstIterator Iter(Installations); Iter; ++Iter)
	{
		if (Iter.Key() == EngineAssociation)
		{
			FString BundlePath = Iter.Value() / TEXT("Engine/Binaries/Mac/UnrealEditor.app");
			return [NSBundle bundleWithPath:BundlePath.GetNSString()];
		}
	}

	return [NSBundle mainBundle];
}

- (NSString*)defaultEngineForUProjectFile:(NSURL*)FileURL
{
	NSString* FileDefaultEnginePath = [self enginePathForAppBundle:[self defaultAppForUProjectFile:FileURL]];
	NSString* GlobalDefaultEnginePath = [self enginePathForAppBundle:[self defaultAppForUProjectFiles]];
	if (!FileDefaultEnginePath || [FileDefaultEnginePath isEqualToString:GlobalDefaultEnginePath])
	{
		FileDefaultEnginePath = [self enginePathForAppBundle:[self recommendedAppForUProjectFile:FileURL]];
	}
	return FileDefaultEnginePath;
}

- (IBAction)onCancelButtonPressed:(id)Sender
{
	[NSApp stopModalWithCode:NSModalResponseCancel];
	[Window close];
}

- (IBAction)onOKButtonPressed:(id)Sender
{
	[NSApp stopModalWithCode:NSModalResponseOK];
	[Window close];
}

- (FString)showEngineSelectionWindowForURL:(NSURL*)FileURL
{
	TMap<FString, FString> Installations;
	FDesktopPlatformModule::Get()->EnumerateEngineInstallations(Installations);
	if (Installations.Num() == 0)
	{
		FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, TEXT("Unreal Engine is not installed"), TEXT("Error"));
		return TEXT("");
	}

	NSString* GlobalDefaultEnginePath = [self enginePathForAppBundle:[self defaultAppForUProjectFiles]];
	NSString* RecommendedEnginePath = [self enginePathForAppBundle:[self recommendedAppForUProjectFile:FileURL]];
	NSString* SelectedEnginePath = [self defaultEngineForUProjectFile:FileURL];

	NSMenu* SubMenu = [NSMenu new];
	NSMenuItem* SelectedItem = NULL;

	if (GlobalDefaultEnginePath)
	{
		SelectedItem = [self addEnginePath:GlobalDefaultEnginePath toEditorMenu:SubMenu withDescription:@"(default)"];
	}

	if (GlobalDefaultEnginePath)
	{
		[SubMenu addItem:[NSMenuItem separatorItem]];
	}

	for (TMap<FString, FString>::TConstIterator Iter(Installations); Iter; ++Iter)
	{
		NSString* EnginePath = Iter.Value().GetNSString();
		if (![EnginePath isEqualToString:GlobalDefaultEnginePath])
		{
			NSMenuItem* MenuItem = [self addEnginePath:EnginePath toEditorMenu:SubMenu withDescription:[EnginePath isEqualToString:RecommendedEnginePath] ? @"(recommended)" : NULL];
			if ([EnginePath isEqualToString:SelectedEnginePath])
			{
				SelectedItem = MenuItem;
			}
		}
	}

	Window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 433, 102) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];

	NSPopUpButton* EditorMenu = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(18, 58, 398, 26) pullsDown:NO];
	[EditorMenu setMenu:SubMenu];
	[EditorMenu selectItem:SelectedItem];

	NSButton* OKButton = [NSButton new];
	[OKButton setButtonType:NSButtonTypeMomentaryLight];
	[OKButton setTitle:@"OK"];
	[OKButton setFrame:NSMakeRect(337, 13, 82, 32)];
	[OKButton setImagePosition:NSNoImage];
	[OKButton setBezelStyle:NSBezelStylePush];
	[OKButton setFont:[NSFont systemFontOfSize:0]];
	[OKButton setAction:@selector(onOKButtonPressed:)];
	[OKButton setTarget:self];

	NSButton* CancelButton = [NSButton new];
	[CancelButton setButtonType:NSButtonTypeMomentaryLight];
	[CancelButton setTitle:@"Cancel"];
	[CancelButton setFrame:NSMakeRect(255, 13, 82, 32)];
	[CancelButton setImagePosition:NSNoImage];
	[CancelButton setBezelStyle:NSBezelStylePush];
	[CancelButton setFont:[NSFont systemFontOfSize:0]];
	[CancelButton setAction:@selector(onCancelButtonPressed:)];
	[CancelButton setTarget:self];

	[[Window contentView] addSubview:EditorMenu];
	[[Window contentView] addSubview:OKButton];
	[[Window contentView] addSubview:CancelButton];

	[Window setTitle:@"Choose Unreal Editor..."];
	[Window setRestorable:NO];
	[Window disableSnapshotRestoration];

	[Window center];
	[NSApp activateIgnoringOtherApps:YES];

	NSInteger Result = [NSApp runModalForWindow:Window];
	if (Result == NSModalResponseOK)
	{
		SelectedEnginePath = (NSString*)[[EditorMenu selectedItem] representedObject];
		for (TMap<FString, FString>::TConstIterator Iter(Installations); Iter; ++Iter)
		{
			if ([Iter.Value().GetNSString() isEqualToString:SelectedEnginePath])
			{
				return Iter.Key();
			}
		}
	}

	return TEXT("");
}

- (NSString*)findEngineForUProjectFile:(NSURL*)FileURL
{
	// First, check if this file is associated to a specific build in Finder. If it is, we use this build no matter what's set in .uproject's EngineAssociation
	NSString* FileDefaultEnginePath = [self enginePathForAppBundle:[self defaultAppForUProjectFile:FileURL]];
	NSString* GlobalDefaultEnginePath = [self enginePathForAppBundle:[self defaultAppForUProjectFiles]];
	if (FileDefaultEnginePath && ![FileDefaultEnginePath isEqualToString:GlobalDefaultEnginePath] && [[NSFileManager defaultManager] fileExistsAtPath:FileDefaultEnginePath])
	{
		return FileDefaultEnginePath;
	}

	TMap<FString, FString> Installations;
	FDesktopPlatformModule::Get()->EnumerateEngineInstallations(Installations);

	// Now, read EngineAssociation from .uproject file and use the build that the project is associated with if it's installed
	FString EngineAssociation;
	if (FDesktopPlatformModule::Get()->GetEngineIdentifierForProject([FileURL path], EngineAssociation))
	{
		for (TMap<FString, FString>::TConstIterator Iter(Installations); Iter; ++Iter)
		{
			if (Iter.Key() == EngineAssociation)
			{
				return Iter.Value().GetNSString();
			}
		}
	}

	// The build this file is associated with is not installed, so ask user to select one
	FString EngineID = [self showEngineSelectionWindowForURL:FileURL];
	if (!EngineID.IsEmpty())
	{
		return Installations[EngineID].GetNSString();
	}

	return nil;
}

- (BOOL)application:(NSApplication*)Application openFile:(NSString*)Filename
{
	NSURL* FileURL = [NSURL fileURLWithPath:Filename];
	NSString* EnginePath = [self findEngineForUProjectFile:FileURL];
	if (EnginePath)
	{
		NSURL* EditorBundleURL = [NSURL fileURLWithPath:[EnginePath stringByAppendingPathComponent:@"Engine/Binaries/Mac/UnrealEditor.app"]];
		BOOL bIsDirectory = NO;
		if ([[NSFileManager defaultManager] fileExistsAtPath:[EditorBundleURL path] isDirectory:&bIsDirectory] && bIsDirectory)
		{
			[self launchApplicationAtURL:EditorBundleURL withArguments:@[[FileURL path]] newInstance:YES onLaunched:nil];
			return YES;
		}
	}

	return NO;
}

- (void)launchGameService:(NSPasteboard *)PBoard userData:(NSString *)UserData error:(NSString **)Error
{
	NSString* UnrealError = NULL;

	NSURL* FileURL = GetFileURLFromPasteboard(PBoard);
	if (FileURL)
	{
		NSString* EnginePath = [self findEngineForUProjectFile:FileURL];
		if (EnginePath)
		{
			NSURL* EditorBundleURL = [NSURL fileURLWithPath:[EnginePath stringByAppendingPathComponent:@"Engine/Binaries/Mac/UnrealEditor.app"]];
			BOOL bIsDirectory = NO;
			if ([[NSFileManager defaultManager] fileExistsAtPath:[EditorBundleURL path] isDirectory:&bIsDirectory] && bIsDirectory)
			{
				[self launchApplicationAtURL:EditorBundleURL withArguments:@[[FileURL path], @"-game"] newInstance:YES onLaunched:nil];
			}
			else
			{
				UnrealError = @"No application to open the project file available.";
			}
		}
	}
	else
	{
		UnrealError = @"No valid project file selected.";
	}

	if (Error)
	{
		*Error = UnrealError;
	}
}

// Launches without blocking. OnLaunched runs on the main queue after a successful launch; failures are shown to the user.
- (void)launchApplicationAtURL:(NSURL*)AppURL withArguments:(NSArray<NSString*>*)Arguments newInstance:(BOOL)bNewInstance onLaunched:(void (^)(NSRunningApplication* Application))OnLaunched
{
	[[NSWorkspace sharedWorkspace] openApplicationAtURL:AppURL configuration:MakeOpenConfiguration(Arguments, bNewInstance) completionHandler:^(NSRunningApplication* Application, NSError* Error)
	{
		dispatch_async(dispatch_get_main_queue(), ^
		{
			if (!Application)
			{
				PresentErrorMessage(Error ? [Error localizedDescription] : @"Failed to launch the application.");
			}
			else if (OnLaunched)
			{
				OnLaunched(Application);
			}
		});
	}];
}

- (BOOL)canControlTerminal
{
	// This will verify if we can access the terminal and ask the user if necessary
	NSAppleEventDescriptor* targetAppEventDescriptor = [NSAppleEventDescriptor descriptorWithBundleIdentifier:@"com.apple.terminal"];
	OSStatus status = AEDeterminePermissionToAutomateTarget(targetAppEventDescriptor.aeDesc, typeWildCard, typeWildCard, true);
	return (status == noErr);
}

- (void)generateXcodeProjectService:(NSPasteboard *)PBoard userData:(NSString *)UserData error:(NSString **)Error
{
	NSString* UnrealError = NULL;

	NSURL* FileURL = GetFileURLFromPasteboard(PBoard);
	if (FileURL)
	{
		NSString* EnginePath = [self findEngineForUProjectFile:FileURL];
		if (EnginePath)
		{
			// Check it's a code project
			FString SourceDir = FPaths::GetPath(FString([FileURL path])) / TEXT("Source");
			if(!IPlatformFile::GetPlatformPhysical().DirectoryExists(*SourceDir))
			{
				FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, TEXT("This project does not have any source code. You need to add C++ source files to the project from the Editor before you can generate project files."), TEXT("Error"));
				return;
			}

			NSString* ScriptPath = [EnginePath stringByAppendingPathComponent:@"Engine/Build/BatchFiles/Mac/GenerateProjectFiles.sh"];
			if (![[NSFileManager defaultManager] fileExistsAtPath:ScriptPath])
			{
				ScriptPath = [EnginePath stringByAppendingPathComponent:@"Engine/Build/BatchFiles/Mac/RocketGenerateProjectFiles.sh"];
			}

			if ([[NSFileManager defaultManager] fileExistsAtPath:ScriptPath])
			{
				NSURL* TerminalURL = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:@"com.apple.terminal"];
				if (TerminalURL)
				{
					// Terminal must be running before it can receive the script.
					[self launchApplicationAtURL:TerminalURL withArguments:@[] newInstance:NO onLaunched:^(NSRunningApplication* Terminal)
					{
						[self runProjectFilesScript:ScriptPath forProject:FileURL inTerminal:Terminal remainingChecks:100];
					}];
				}
				else
				{
					UnrealError = @"Failed to open Terminal while trying to generate project files.";
				}
			}
			else
			{
				UnrealError = @"No application to generate project files available.";
			}
		}
	}
	else
	{
		UnrealError = @"No valid project file selected.";
	}

	if (Error)
	{
		*Error = UnrealError;
	}
}

// Wait for Terminal readiness without blocking the main queue.
- (void)runProjectFilesScript:(NSString*)ScriptPath forProject:(NSURL*)FileURL inTerminal:(NSRunningApplication*)Terminal remainingChecks:(int32)RemainingChecks
{
	if ([Terminal isTerminated])
	{
		PresentErrorMessage(@"Terminal quit before project files could be generated.");
		return;
	}

	if (![Terminal isFinishedLaunching])
	{
		if (RemainingChecks <= 0)
		{
			PresentErrorMessage(@"Terminal took too long to launch, so project files were not generated.");
			return;
		}

		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^
		{
			[self runProjectFilesScript:ScriptPath forProject:FileURL inTerminal:Terminal remainingChecks:RemainingChecks - 1];
		});
		return;
	}

	NSString* ScriptError = [self runProjectFilesScript:ScriptPath forProject:FileURL];
	if (ScriptError)
	{
		PresentErrorMessage(ScriptError);
	}
}

- (NSString*)runProjectFilesScript:(NSString*)ScriptPath forProject:(NSURL*)FileURL
{
	if (![self canControlTerminal])
	{
		return @"Didn't have permission to tell Terminal to generate project files.";
	}

	NSString* FullFolderPath = [[ScriptPath stringByDeletingLastPathComponent] stringByResolvingSymlinksInPath];
	NSString* FullScriptPath = [ScriptPath stringByResolvingSymlinksInPath];
	NSString* Command = [NSString stringWithFormat:@"cd %@ \n sh %@ -project=%@ -game\n logout\n", EscapeShellArgument(FullFolderPath), EscapeShellArgument(FullScriptPath), EscapeShellArgument([FileURL path])];

	const char* UTF8Script = [Command UTF8String];

	const char *TerminalBundleID = "com.apple.terminal";

	// Build event
	AppleEvent Event, Reply;
	OSStatus Status = AEBuildAppleEvent(kAECoreSuite, kAEDoScript,
							typeApplicationBundleID,
							TerminalBundleID, strlen(TerminalBundleID),
							kAutoGenerateReturnID,
							kAnyTransactionID,
							&Event, NULL,
							// utf8(@) takes a byte count, which exceeds the NSString length for non-ASCII paths.
							"'----':utf8(@)", strlen(UTF8Script),
							UTF8Script);
	if (Status == noErr)
	{
		// Send event and check for any Apple Event Manager errors
		Status = AESendMessage(&Event, &Reply, kAENoReply, kAEDefaultTimeout);
		AEDisposeDesc(&Event);
	}
	return (Status == noErr) ? nil : @"Couldn't tell Terminal to generate project files.";
}

- (NSMenuItem*)addEnginePath:(NSString*)EnginePath toEditorMenu:(NSMenu*)Menu withDescription:(NSString*)Suffix
{
	NSFileManager* FileManager = [NSFileManager defaultManager];
	const bool bIsPerforceBuild = [FileManager fileExistsAtPath:[EnginePath stringByAppendingPathComponent:@"Engine/Build/PerforceBuild.txt"]];
	const bool bIsSourceDistribution = [FileManager fileExistsAtPath:[EnginePath stringByAppendingPathComponent:@"Engine/Build/SourceDistribution.txt"]];

	NSString* EditorDescription = NULL;
	if (bIsPerforceBuild)
	{
		EditorDescription = @"Perforce Build";
	}
	else if (bIsSourceDistribution)
	{
		EditorDescription = @"Source Build";
	}
	else
	{
		EditorDescription = @"Binary Build";
		NSBundle* EditorBundle = [NSBundle bundleWithPath:[EnginePath stringByAppendingPathComponent:@"Engine/Binaries/Mac/UnrealEditor.app"]];
		if (EditorBundle)
		{
			EditorDescription = (NSString*)[[EditorBundle infoDictionary] objectForKey:@"CFBundleVersion"];
		}
	}
	if (Suffix && [Suffix length] > 0)
	{
		EditorDescription = [EditorDescription stringByAppendingString:[NSString stringWithFormat:@" %@", Suffix]];
	}
	EditorDescription = [EditorDescription stringByAppendingString:[@" at " stringByAppendingString:EnginePath]];

	NSMenuItem* MenuItem = [NSMenuItem new];
	[MenuItem setTitle:EditorDescription];
	[MenuItem setRepresentedObject:EnginePath];
	[Menu addItem:MenuItem];

	return MenuItem;
}

- (BOOL)isAppValidForUProjectFiles:(NSBundle*)AppBundle
{
	return AppBundle && ([[AppBundle bundleIdentifier] isEqualToString:@"com.epicgames.UnrealEditor"] || [[AppBundle bundleIdentifier] isEqualToString:@"com.epicgames.UnrealEditorServices"])
					 && [[[AppBundle bundlePath] stringByDeletingLastPathComponent] hasSuffix:@"Engine/Binaries/Mac"]
					 && [[AppBundle bundlePath] rangeOfString:@".app/Contents/UE"].location == NSNotFound;
}

- (NSString*)enginePathForAppBundle:(NSBundle*)AppBundle
{
	return AppBundle ? [[[[[AppBundle bundlePath] stringByDeletingLastPathComponent] stringByDeletingLastPathComponent] stringByDeletingLastPathComponent] stringByDeletingLastPathComponent] : NULL;
}

- (void)switchUnrealEngineVersionService:(NSPasteboard *)PBoard userData:(NSString *)UserData error:(NSString **)Error
{
	NSURL* FileURL = GetFileURLFromPasteboard(PBoard);
	if (FileURL)
	{
		FString EngineID = [self showEngineSelectionWindowForURL:FileURL];
		if (!EngineID.IsEmpty() && !FDesktopPlatformModule::Get()->SetEngineIdentifierForProject([FileURL path], EngineID))
		{
			FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, TEXT("Couldn't set association for project. Check the file is writeable."), TEXT("Error"));
		}
	}
}

@end
