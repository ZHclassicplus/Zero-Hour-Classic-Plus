/* Command & Conquer Generals Zero Hour - GPL-3.0-or-later */
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
#ifndef CAMERA_SCROLL_CLOCK_H
#define CAMERA_SCROLL_CLOCK_H

#include <stdint.h>

// Sample once per render tick, even when the camera is stationary. Each view owns its clock.
class CameraScrollClock
{
public:
	CameraScrollClock() : m_previousTime(0.0), m_started(false) {}

	// (G297) in fractions of a millisecond: at 170 pictures a second a whole one is a sixth of the way between two
	float sample(double now, int tickMilliseconds)
	{
		const double elapsed = now > m_previousTime ? now - m_previousTime : 0.0;
		m_previousTime = now;
		if (!m_started)
		{
			m_started = true;
			return 0.0f;
		}
		const float factor = (float)(elapsed / (double)tickMilliseconds);
		return factor > 3.0f ? 3.0f : factor;
	}

private:
	double m_previousTime;
	bool m_started;
};

#endif
