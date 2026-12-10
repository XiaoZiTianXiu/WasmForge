// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

package com.epicgames.unreal;

import android.view.MotionEvent;

/**
 * Custom two-finger rotation gesture detector.
 * Android does not provide a built-in rotation detector, so this tracks the
 * angle between two pointers and reports cumulative rotation in degrees.
 *
 * A rotation slop prevents spurious rotation events from static two-finger
 * touches or gestures that are primarily pinch. Begin is deferred until
 * cumulative rotation exceeds the slop threshold.
 */
public class RotationGestureDetector
{
	public interface OnRotationGestureListener
	{
		boolean onRotationBegin(RotationGestureDetector detector);
		boolean onRotation(RotationGestureDetector detector);
		void onRotationEnd(RotationGestureDetector detector);
	}

	private static final float DEFAULT_ROTATION_SLOP_DEGREES = 10.0f;

	private final OnRotationGestureListener listener;
	private float rotationSlopDegrees = DEFAULT_ROTATION_SLOP_DEGREES;
	private float startAngle;
	private float cumulativeRotation;
	private boolean bIsTracking;
	private boolean bIsInProgress;

	public RotationGestureDetector(OnRotationGestureListener listener)
	{
		this.listener = listener;
	}

	public float getCumulativeRotation() { return cumulativeRotation; }
	public boolean isInProgress()        { return bIsInProgress; }

	/** Set the minimum accumulated rotation in degrees before the gesture begins. */
	public void setRotationSlop(float degrees) { rotationSlopDegrees = degrees; }

	/** Get the current rotation slop in degrees. */
	public float getRotationSlop() { return rotationSlopDegrees; }

	public boolean onTouchEvent(MotionEvent event)
	{
		switch (event.getActionMasked())
		{
			case MotionEvent.ACTION_POINTER_DOWN:
				if (event.getPointerCount() == 2)
				{
					startAngle = clampAxis(computeAngle(event));
					cumulativeRotation = 0.0f;
					bIsTracking = true;
				}
				break;

			case MotionEvent.ACTION_MOVE:
				if (bIsTracking && event.getPointerCount() >= 2)
				{
					cumulativeRotation = clampAxis(computeAngle(event)) - startAngle;
					// Normalize to [-180, 180] to handle the 0/360 boundary.
					if (cumulativeRotation > 180.0f)
					{
						cumulativeRotation -= 360.0f;
					}
					else if (cumulativeRotation < -180.0f) 
					{
						cumulativeRotation += 360.0f;
					}

					if (!bIsInProgress)
					{
						if (Math.abs(cumulativeRotation) >= rotationSlopDegrees)
						{
							bIsInProgress = listener.onRotationBegin(this);
						}
					}
					else
					{
						listener.onRotation(this);
					}
				}
				break;

			case MotionEvent.ACTION_POINTER_UP:
			case MotionEvent.ACTION_UP:
			case MotionEvent.ACTION_CANCEL:
				if (bIsInProgress)
				{
					bIsInProgress = false;
					listener.onRotationEnd(this);
				}
				bIsTracking = false;
				break;
		}
		return true;
	}

	/** Clamp angle to [0, 360). Equivalent to FRotator::ClampAxis. */
	private static float clampAxis(float angle)
	{
		angle = angle % 360.0f;
		if (angle < 0.0f)
		{
			angle += 360.0f;
		}
		return angle;
	}

	private static float computeAngle(MotionEvent event)
	{
		float dx = event.getX(0) - event.getX(1);
		float dy = event.getY(0) - event.getY(1);
		return (float) Math.toDegrees(Math.atan2(dy, dx));
	}
}
