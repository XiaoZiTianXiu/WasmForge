// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/UnrealMathUtility.h"

/**
 * The window stream's wire format: frames of one shared asset-editor window (and the popups over it) to a client,
 * and the client's mouse and keyboard input back. TCP on 127.0.0.1, one listener per editor, little-endian.
 *
 * Finding it: the editor's registry entry (UnrealCanvasEditorRegistry.h) carries the port as windowSharePort, 0 or
 * absent while no stream runs; the stream starts with the first OpenAssetEditorInCard and the entry is rewritten
 * then. The MCP tools return the port too. A window id is the tools' windowId, the decimal string of the u32 here.
 *
 * Client to editor:
 *   Hello:    0xC3, once, before anything else: the client sends input messages.
 *   Request:  0x01 asks for the next frame of the selected window (long-poll: answered once per new frame).
 *   Message:  [0xE0][len:u16][body], only after 0xC3. Body: [kind:u8][seq:u32][mods:u16][payload] (EInputKind).
 *             A message of an unknown kind is skipped by its length.
 *   A client sends SelectWindow before its first request. Without one it sees the newest share, which changes as
 *   shares open and close, so it would never see its own window's closed block.
 *   A client may send Configure (kind 10) at any time after 0xC3, as often as what it wants changes. A client that
 *   never sends one gets the bytes an editor that does not know Configure sends: every frame with pixels, no size or
 *   shared texture sub-block. Sending [flags = 0][pixel_fps = 255] is not the same: that client is configured, so it
 *   gets the size sub-block, frame ids of its own, and frames without pixels when only the window's state changed.
 *
 * Editor to client, per request, the viewport stream's frame block:
 *   [0x02][version:u8 = 2][frame_id:u32][W:u32][H:u32][len:u32 = W*H*4][RGBA bytes][flags:u8]
 *   flags 0x80: the editor reads this client's input messages (the client sent 0xC3).
 *   flags 0x40: a window block follows: [window_len:u32][window_len bytes]. This editor always sets it.
 *   A frame without pixels, W = H = len = 0 and no RGBA bytes, carries only the flags and the window block. Only a
 *   client that sent Configure gets one: when the window's state changed (cursor, size, DPI, shared texture) and its
 *   pixel_fps holds the pixels back, or the pixels have not changed. A closed frame always carries pixels.
 *
 * The window block, byte offsets from its start:
 *    0  window_id:u32
 *    4  state:u8           0 open, 1 closed: the window's last frame, which also carries the closed sub-block
 *    5  applied_seq:u32    the last input message applied before the frame was drawn (0 before any)
 *    9  applied_time:f64   when it was applied
 *   17  copy_time:f64      when the window's pixels were copied from the GPU
 *   25  publish_time:f64   when the frame was composited
 *   33  layers:u8          windows composited: the share's window and the popups over it
 *   34  cursor:u8          the cursor sub-block's shape again, for readers of the fixed part only
 *   35  sub-blocks, back to back to the end of the window block: [tag:u8][len:u16][len bytes of body], in any
 *       order. A reader skips a tag it does not know by len, and reads a known body only as far as it knows it:
 *       a later version may append fields to a body, never change the ones before them.
 *   Times are FPlatformTime::Seconds() on the editor's clock. Fields 0-34 never change.
 *
 *   tag 0x01, closed: [reason:u8] (EClosedReason). Only in the window's last frame. The editor sends nothing more
 *             for the window, so the client stops asking; the pixels are the window's last picture (kept 60 s for a
 *             client that asks again, then 1x1). A request for a window id the editor does not share is answered
 *             with one 1x1 frame carrying this block (NotShared). The connection closing without one means the
 *             editor went away (it crashed or was killed); a quitting editor sends EditorQuitting first.
 *   tag 0x02, cursor: [shape:u8] (ECursorShape). In every frame: the pointer shape the editor wants over the
 *             window, Default while the pointer is over another shared window. A frame goes out when only the
 *             cursor changed, with the same pixels (without them for a client that sent Configure).
 *   tag 0x03, size: [width:u32][height:u32][dpi:f32]. In every frame to a client that sent Configure: the window's
 *             size in pixels now, and the UI's scale (ResizeSharedWindow's dpiScale). Input positions are in that
 *             size. Right after a resize a frame's pixels can still be the old size, until the window is drawn at
 *             the new one. A frame without pixels still says how big the window is.
 *   tag 0x04, shared texture: [flags:u8][name_len:u16][name: name_len bytes of UTF-8]. Present while the window is
 *             published as a SharedMemoryMedia texture under that unique name for a client that asked (Configure's
 *             ConfigureSharedTextureFlag); absent, the client draws the frames' pixels itself. The name is the same
 *             for the window's whole life, resizes included. flags SharedTexturePausedFlag: the texture is not being
 *             updated for now (a modal dialog or a slow task holds the engine's frame), so the client draws the
 *             pixels until the flag clears. Never in a closed frame: publishing stops when the window closes.
 *
 *   Example, the last frame of window 3 closed by CloseSharedWindow, pointer over a text field: window_len = 43, then
 *   03 00 00 00 | 01 | <applied_seq> | <3 x f64> | <layers> | 02 | 02 01 00 02 | 01 01 00 01
 *   To a client that sent Configure, the same frame also carries 03 0C 00 <width:u32> <height:u32> <dpi:f32>.
 *
 * frame_id counts the frames of one window. A frame identical to the window's previous one, pixels and cursor, is
 * not sent again: a still window answers no request until something changes. To a client that sent Configure it goes
 * up with every frame it is sent, with or without pixels, and may skip numbers; it never goes back, also across a
 * client that configures after its first frames, or reconnects.
 *
 * In a frame without pixels, applied_seq, the three times and layers are those of the window's latest composited
 * picture, which the client may not have been sent.
 */
namespace UE::UnrealCanvasBridge::WindowShare
{
	inline constexpr uint8 RequestByte = 0x01;
	inline constexpr uint8 InputHello = 0xC3;
	inline constexpr uint8 MessageTag = 0xE0;
	inline constexpr uint8 WindowBlockFlag = 0x40;
	inline constexpr uint8 InputAcceptedFlag = 0x80;
	inline constexpr uint8 FrameProto = 0x02;
	inline constexpr uint8 FrameProtoVersion = 2;

	/** The window block's fixed part, before its sub-blocks. */
	inline constexpr int32 WindowBlockFixedBytes = 35;
	inline constexpr uint8 ClosedBlockTag = 0x01;
	inline constexpr uint8 CursorBlockTag = 0x02;
	inline constexpr uint8 SizeBlockTag = 0x03;
	inline constexpr uint8 SharedTextureBlockTag = 0x04;
	/** Bit 0 of the shared texture sub-block's flags. */
	inline constexpr uint8 SharedTexturePausedFlag = 0x01;
	/** Bit 0 of Configure's flags: publish the window as a shared texture for this client. */
	inline constexpr uint8 ConfigureSharedTextureFlag = 0x01;
	/** Configure's pixel_fps meaning every frame: what a client that never sends Configure gets. */
	inline constexpr uint8 EveryFramePixelFps = 255;

	/**
	 * When pixels are next due at a pixel_fps of 1-254, after a frame due at Due (0 for a first one) went at Now. Frames
	 * come only with the editor's ticks, so waiting a whole interval from each would round every interval up to a tick:
	 * this keeps the average at PixelFps, with no two frames closer than half an interval. A schedule that fell more
	 * than an interval behind (a stall) starts again from Now rather than catching up in a burst.
	 */
	inline double NextPixelsDueTime(double Due, double Now, uint8 PixelFps)
	{
		const double Interval = 1.0 / FMath::Max<int32>(PixelFps, 1);
		return Due > 0.0 && Due + Interval > Now ? FMath::Max(Due + Interval, Now + Interval * 0.5) : Now + Interval;
	}

	/** [kind][seq][mods]. */
	inline constexpr int32 MessageBodyHeaderBytes = 1 + 4 + 2;
	inline constexpr int32 MaxMessageBodyBytes = 1024;

	/** Why a shared window ended, in its closed block. */
	enum class EClosedReason : uint8
	{
		/** The editor does not share this window id: it never opened here, or it closed long ago. */
		NotShared = 0,
		/** CloseSharedWindow (or the UnrealCanvas.WindowShare.Close console command) closed it. */
		Requested = 1,
		/** The asset editor closed inside Unreal: from its own menu, a script, or anything else that closes editors. */
		EditorClosed = 2,
		/** The asset was deleted. */
		AssetDeleted = 3,
		/** The editor is quitting. */
		EditorQuitting = 4,
		/** The share's window was destroyed while its editor was open. */
		WindowClosed = 5,
	};

	/**
	 * The pointer shape over a shared window, in its cursor block: Slate's EMouseCursor, numbered here so the wire
	 * does not change with the engine's enum. The CSS cursor a browser shows for each is in brackets. A value a
	 * reader does not know shows as Default.
	 */
	enum class ECursorShape : uint8
	{
		/** No cursor (none), as while a viewport is being flown with the right mouse button. */
		None = 0,
		/** The arrow (default). */
		Default = 1,
		/** Text insertion beam (text). */
		TextEditBeam = 2,
		/** (ew-resize) */
		ResizeLeftRight = 3,
		/** (ns-resize) */
		ResizeUpDown = 4,
		/** (nwse-resize) */
		ResizeSouthEast = 5,
		/** (nesw-resize) */
		ResizeSouthWest = 6,
		/** Four-way move (move). */
		CardinalCross = 7,
		/** (crosshair) */
		Crosshairs = 8,
		/** (pointer) */
		Hand = 9,
		/** (grab) */
		GrabHand = 10,
		/** (grabbing) */
		GrabHandClosed = 11,
		/** (not-allowed) */
		SlashedCircle = 12,
		/** Colour picker (crosshair). */
		EyeDropper = 13,
		/** A widget drawn as the cursor, which the stream does not carry (default). */
		Custom = 14,
	};

	enum class EInputKind : uint8
	{
		/** x:f32, y:f32 in frame pixels. */
		MouseMove = 1,
		/** x, y, button:u8 (0 left, 1 right, 2 middle, 3 thumb 1, 4 thumb 2). */
		MouseDown = 2,
		MouseUp = 3,
		/** The second press of a double click, in place of its MouseDown. */
		MouseDoubleClick = 4,
		/** x, y, delta:f32 in wheel notches, positive away from the user. */
		MouseWheel = 5,
		/** repeat:u8, then the DOM KeyboardEvent.code as UTF-8 ("KeyZ", "Enter") or an FKey name. */
		KeyDown = 6,
		KeyUp = 7,
		/** codepoint:u32, a committed character. */
		Char = 8,
		/** window_id:u32: frames and later input of this client go to that share. 0 is the newest share. */
		SelectWindow = 9,
		/**
		 * flags:u8, pixel_fps:u8. What this client wants of the frames from now on. flags ConfigureSharedTextureFlag:
		 * publish the window as a shared texture and name it in the frames. pixel_fps: 0 sends frames without pixels
		 * only, 1-254 frames with pixels at most that many times a second, 255 every frame with pixels. Frames for a
		 * change of state (cursor, size, shared texture) go out at once either way.
		 */
		Configure = 10,
	};

	/** Modifier bits of a message, as the browser reports them at the time of the event. */
	enum class EInputModifier : uint16
	{
		LeftShift = 1 << 0,
		RightShift = 1 << 1,
		LeftControl = 1 << 2,
		RightControl = 1 << 3,
		LeftAlt = 1 << 4,
		RightAlt = 1 << 5,
		LeftCommand = 1 << 6,
		RightCommand = 1 << 7,
		CapsLock = 1 << 8,
	};

	struct FWindowInput
	{
		/** The share the input goes to; 0 until the editor resolves it to the newest share. */
		uint32 ShareId = 0;
		EInputKind Kind = EInputKind::MouseMove;
		uint32 Seq = 0;
		uint16 Modifiers = 0;
		float X = 0.0f;
		float Y = 0.0f;
		uint8 Button = 0;
		float WheelDelta = 0.0f;
		bool bRepeat = false;
		uint32 Character = 0;
		FString Code;
		/** FPlatformTime::Seconds() when the stream read it. */
		double ReceivedTime = 0.0;
	};

	/** One client's side of the stream: hello, the waiting request, the selected window and input not yet read whole. */
	class FClientChannel
	{
	public:
		static constexpr int32 MaxHeldBytes = 8192;

		int32 GetFreeBytes() const
		{
			return MaxHeldBytes - HeldBytes.Num();
		}

		/** Reads Bytes after any held ones; whole input messages go to OutInputs. A request that arrives while one
		 *  waits is held, with everything after it, until the waiting one is answered. */
		void Receive(TConstArrayView<uint8> Bytes, double Now, TArray<FWindowInput>& OutInputs);

		void ClearPendingRequest()
		{
			bPendingRequest = false;
		}

		bool HasPendingRequest() const
		{
			return bPendingRequest;
		}

		bool SendsInput() const
		{
			return bSendsInput;
		}

		/** 0 for the newest share. */
		uint32 GetSelectedShare() const
		{
			return SelectedShare;
		}

		/** Whether the client sent Configure; until it does it is served exactly as before Configure existed. */
		bool IsConfigured() const
		{
			return bConfigured;
		}

		bool WantsSharedTexture() const
		{
			return bWantsSharedTexture;
		}

		/** EveryFramePixelFps until the client configures otherwise. */
		uint8 GetPixelFps() const
		{
			return PixelFps;
		}

		/** Counts the Configures that changed what the client wants: a client is sent a frame after each, since the
		 *  shared texture sub-block or the pixels it gets may change with no change of the window. */
		uint32 GetConfigureCount() const
		{
			return ConfigureCount;
		}

	private:
		void ReadMessage(TConstArrayView<uint8> Body, double Now, TArray<FWindowInput>& OutInputs);

		TArray<uint8> HeldBytes;
		uint32 SelectedShare = 0;
		bool bPendingRequest = false;
		bool bSendsInput = false;
		bool bConfigured = false;
		bool bWantsSharedTexture = false;
		uint8 PixelFps = EveryFramePixelFps;
		uint32 ConfigureCount = 0;
	};
}
