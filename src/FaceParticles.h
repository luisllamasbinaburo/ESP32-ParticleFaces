/***************************************************
Copyright (c) 2020-2026 Luis Llamas
(www.luisllamas.es)

This program is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License as published by
the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License along with this program.  If not, see <http://www.gnu.org/licenses
****************************************************/

#ifndef _FACEPARTICLES_h
#define _FACEPARTICLES_h

#include <Arduino.h>

#include "FaceCanvas.h"
#include "FacePalettes.h"

/**
 * 1 bit per pixel FaceCanvas. The eyes are drawn here, with the same geometry as
 * always, and the particles use it as the shape they have to fill.
 *
 * It also remembers the bounding box of what was drawn in each region (one per
 * eye), so random points inside the shape can be found quickly.
 */
class MaskCanvas : public FaceCanvas
{
public:
	struct Region
	{
		int16_t X0, Y0, X1, Y1; // inclusive. Empty when X1 < X0
		bool IsEmpty() const { return X1 < X0 || Y1 < Y0; }
	};

	~MaskCanvas();

	bool Begin(int16_t width, int16_t height);

	int16_t Width = 0;
	int16_t Height = 0;

	// Everything drawn with a non-zero color from now on grows region "index"
	void BeginRegion(uint8_t index);
	const Region& GetRegion(uint8_t index) const { return _regions[index]; }

	bool Get(int16_t x, int16_t y) const
	{
		if (x < 0 || y < 0 || x >= Width || y >= Height) return false;
		const int32_t i = (int32_t)y * Width + x;
		return (_bits[i >> 3] >> (i & 7)) & 1;
	}

	void clear(uint16_t color) override;
	void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override;
	void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color) override;
	void flush() override {}

private:
	void HLine(int32_t x, int32_t y, int32_t w, bool on);

	uint8_t* _bits = nullptr;
	Region _regions[2];
	uint8_t _region = 0;
};

/**
 * The particles that make up the eyes.
 *
 * Every particle has a "home", a random pixel inside the shape of its eye, and is
 * pulled towards it by a damped spring. When the eye changes shape (an emotion, a
 * blink, looking around) homes that are left outside the shape are moved to a nearby
 * point inside, and the particles fly there: that is the transition. Particles also
 * live a short time and are reborn somewhere else, so the eyes twinkle.
 *
 * Colours come from a 64 colour palette: calm particles use the lower part, fast
 * ones (and the brightest sparks) the upper part.
 */
class FaceParticles
{
public:
	~FaceParticles();

	// Number of particles. 0 = automatic: Density * eye area. Read it after the first frame to see the result
	uint16_t Count = 0;
	// Particles per pixel of eye when Count is automatic
	float Density = 0.30f;

	const uint16_t* Palette = FacePalettes::Plasma;

	// Physics, per step (a step is StepMs milliseconds, independent of the frame rate)
	float Stiffness = 0.16f;  // pull towards home
	float Damping = 0.72f;    // fraction of speed kept
	float Jitter = 0.20f;     // random kick, makes them shimmer
	uint8_t MinLife = 25;     // steps
	uint8_t MaxLife = 70;
	uint16_t StepMs = 16;

	// Percentage of particles born on the outline of the eye: higher = sharper shapes
	uint8_t EdgePercent = 30;

	// One in SparkEvery particles is born as a bright spark, the rest are dimmer embers
	uint8_t SparkEvery = 6;

	// Palette index added per pixel/step of speed: fast particles get hotter colours
	float SpeedToColor = 12.0f;

	// Dim halo around the brightest particles. Looks great on colour screens, turn it off on small OLEDs
	bool Glow = true;

	// Fading dots behind particles that fly (transitions, looking around)
	bool Trails = true;

	// Write the particles straight into the canvas memory when it allows it (see
	// FaceCanvas::frameBuffer). Much faster than drawPixel. Turn it off if colours look wrong
	bool DirectDraw = true;

	// 1 or 2 pixels. 2 suits big screens (eyes of 60 px or more)
	uint8_t Size = 1;

	MaskCanvas Mask;

	// Allocates the mask and the particles. Called by Face on the first frame
	bool Begin(int16_t width, int16_t height, uint16_t eyeSize);
	bool IsReady() const { return _particles != nullptr; }

	// Moves the particles towards the current shape of the mask
	void Update(unsigned long nowMs);

	void Draw(FaceCanvas& canvas);

private:
	struct Particle
	{
		float X, Y;
		float VX, VY;
		int16_t HomeX, HomeY;
		uint8_t Life;
		uint8_t TotalLife;
		uint8_t Tone;
		uint8_t Eye;
		uint8_t DrawFlags;  // worked out once per frame by Draw
		uint16_t DrawColor;
	};

	static constexpr uint8_t DRAW_VISIBLE = 1;
	static constexpr uint8_t DRAW_BIG = 2;

	void Step(Particle& p);
	void Respawn(Particle& p);
	bool FindHome(Particle& p, uint8_t candidates, bool onEdge = false);
	uint16_t ColorOf(const Particle& p, uint16_t& brightness) const;

	uint32_t Random();
	int32_t Random(int32_t max) { return max <= 0 ? 0 : (int32_t)(Random() % (uint32_t)max); }

	static uint16_t Dim(uint16_t color, uint16_t brightness);

	Particle* _particles = nullptr;
	uint16_t _allocated = 0;
	unsigned long _lastMs = 0;
	bool _started = false;
	uint32_t _rng = 0x9E3779B9;
	float _kick = 0; // Jitter scaled for 16 bit random numbers
};

#endif
