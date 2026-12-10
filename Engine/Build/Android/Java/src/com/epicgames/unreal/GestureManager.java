// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

package com.epicgames.unreal;

import android.content.Context;
import android.view.GestureDetector;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;

/**
 * Manages Android gesture recognition and forwards events to C++ via JNI.
 * Wraps GestureDetector, ScaleGestureDetector, and a custom RotationGestureDetector.
 */
public class GestureManager implements
		GestureDetector.OnGestureListener,
		ScaleGestureDetector.OnScaleGestureListener,
		RotationGestureDetector.OnRotationGestureListener
{
	private static final Logger Log = new Logger("UE", "GestureManager");

	// Gesture types (must match EGestureEvent in GenericApplicationMessageHandler.h)
	private static final int GESTURE_NONE      = 0;
	private static final int GESTURE_SCROLL    = 1;
	private static final int GESTURE_MAGNIFY   = 2;
	private static final int GESTURE_SWIPE     = 3;
	private static final int GESTURE_ROTATE    = 4;
	private static final int GESTURE_LONGPRESS = 5;
	private static final int GESTURE_PAN       = 6;
	private static final int GESTURE_TAP       = 7;
	private static final int GESTURE_FLICK     = 8;

	private static native void nativeGestureBegin(int deviceId, int gestureType, float deltaX, float deltaY);
	private static native void nativeGestureUpdate(int deviceId, int gestureType, float deltaX, float deltaY);
	private static native void nativeGestureEnd(int deviceId, int gestureType, float deltaX, float deltaY);

	private final GestureDetector gestureDetector;
	private final ScaleGestureDetector scaleGestureDetector;
	private final RotationGestureDetector rotationGestureDetector;

	private boolean bIsPanning = false;
	private boolean bIsLongPressing = false;

	/** Android device ID of the most recent MotionEvent, forwarded to C++ for input device mapping. */
	private int lastDeviceId = 0;

	/** Current pointer count from the most recent MotionEvent, used to gate single-finger gestures. */
	private int lastPointerCount = 0;

	public GestureManager(Context context)
	{
		gestureDetector = new GestureDetector(context, this);
		gestureDetector.setIsLongpressEnabled(true);

		scaleGestureDetector = new ScaleGestureDetector(context, this);
		scaleGestureDetector.setQuickScaleEnabled(false);
		rotationGestureDetector = new RotationGestureDetector(this);
	}

	/** Feed a MotionEvent from GameActivity.onTouchEvent. */
	public void onTouchEvent(MotionEvent event)
	{
		lastDeviceId = event.getDeviceId();
		lastPointerCount = event.getPointerCount();

		// Two-finger detectors first so they get priority. Both ScaleGestureDetector
		// and RotationGestureDetector can fire simultaneously (matching iOS behavior).
		scaleGestureDetector.onTouchEvent(event);
		rotationGestureDetector.onTouchEvent(event);

		// Only feed GestureDetector (single-finger: tap, pan, fling, long press) when
		// no two-finger gesture is active, to prevent it from interfering with pinch/rotate.
		if (!scaleGestureDetector.isInProgress() && !rotationGestureDetector.isInProgress())
		{
			gestureDetector.onTouchEvent(event);
		}

		int action = event.getActionMasked();

		// End single-finger gestures when a second finger arrives, so they don't
		// overlap with pinch/rotate.
		if (action == MotionEvent.ACTION_POINTER_DOWN)
		{
			if (bIsPanning)
			{
				bIsPanning = false;
				nativeGestureEnd(lastDeviceId, GESTURE_PAN, 0.0f, 0.0f);
			}
			if (bIsLongPressing)
			{
				bIsLongPressing = false;
				nativeGestureEnd(lastDeviceId, GESTURE_LONGPRESS, 0.0f, 0.0f);
			}
		}

		if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)
		{
			if (bIsPanning)
			{
				bIsPanning = false;
				nativeGestureEnd(lastDeviceId, GESTURE_PAN, 0.0f, 0.0f);
			}
			if (bIsLongPressing)
			{
				bIsLongPressing = false;
				nativeGestureEnd(lastDeviceId, GESTURE_LONGPRESS, 0.0f, 0.0f);
			}
		}
	}

	// --- GestureDetector.OnGestureListener ---

	@Override
	public boolean onDown(MotionEvent e)
	{
		return true;
	}

	@Override
	public void onShowPress(MotionEvent e)
	{
	}

	@Override
	public boolean onSingleTapUp(MotionEvent e)
	{
		if (lastPointerCount != 1)
		{
			return false;
		}

		nativeGestureBegin(lastDeviceId, GESTURE_TAP, e.getX(), e.getY());
		return true;
	}

	@Override
	public boolean onScroll(MotionEvent e1, MotionEvent e2, float distanceX, float distanceY)
	{
		// Pan is single-finger only
		if (e2.getPointerCount() != 1)
		{
			return false;
		}

		if (!bIsPanning)
		{
			if (bIsLongPressing)
			{
				bIsLongPressing = false;
				nativeGestureEnd(lastDeviceId, GESTURE_LONGPRESS, 0.0f, 0.0f);
			}
			bIsPanning = true;
			nativeGestureBegin(lastDeviceId, GESTURE_PAN, distanceX, distanceY);
		}
		else
		{
			nativeGestureUpdate(lastDeviceId, GESTURE_PAN, distanceX, distanceY);
		}

		return true;
	}

	@Override
	public boolean onFling(MotionEvent e1, MotionEvent e2, float velocityX, float velocityY)
	{
		if (lastPointerCount != 1)
		{
			return false;
		}

		// End Pan before Flick so the engine doesn't see overlapping gestures.
		// GestureDetector fires onFling from inside onTouchEvent(ACTION_UP),
		// before our ACTION_UP handler has a chance to end Pan.
		if (bIsPanning)
		{
			bIsPanning = false;
			nativeGestureEnd(lastDeviceId, GESTURE_PAN, 0.0f, 0.0f);
		}

		nativeGestureBegin(lastDeviceId, GESTURE_FLICK, velocityX, velocityY);
		return true;
	}

	@Override
	public void onLongPress(MotionEvent e)
	{
		if (lastPointerCount != 1)
		{
			return;
		}

		bIsLongPressing = true;
		nativeGestureBegin(lastDeviceId, GESTURE_LONGPRESS, e.getX(), e.getY());
	}

	// --- ScaleGestureDetector.OnScaleGestureListener ---

	@Override
	public boolean onScaleBegin(ScaleGestureDetector detector)
	{
		float scaleFactor = detector.getScaleFactor();
		nativeGestureBegin(lastDeviceId, GESTURE_MAGNIFY, scaleFactor, 0.0f);
		return true;
	}

	@Override
	public boolean onScale(ScaleGestureDetector detector)
	{
		float scaleFactor = detector.getScaleFactor();
		nativeGestureUpdate(lastDeviceId, GESTURE_MAGNIFY, scaleFactor, 0.0f);
		return true;
	}

	@Override
	public void onScaleEnd(ScaleGestureDetector detector)
	{
		float scaleFactor = detector.getScaleFactor();
		nativeGestureEnd(lastDeviceId, GESTURE_MAGNIFY, scaleFactor, 0.0f);
	}

	// --- RotationGestureDetector.OnRotationGestureListener ---

	@Override
	public boolean onRotationBegin(RotationGestureDetector detector)
	{
		nativeGestureBegin(lastDeviceId, GESTURE_ROTATE, detector.getCumulativeRotation(), 0.0f);
		return true;
	}

	@Override
	public boolean onRotation(RotationGestureDetector detector)
	{
		nativeGestureUpdate(lastDeviceId, GESTURE_ROTATE, detector.getCumulativeRotation(), 0.0f);
		return true;
	}

	@Override
	public void onRotationEnd(RotationGestureDetector detector)
	{
		nativeGestureEnd(lastDeviceId, GESTURE_ROTATE, detector.getCumulativeRotation(), 0.0f);
	}
}
