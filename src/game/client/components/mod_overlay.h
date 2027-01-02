#ifndef GAME_CLIENT_COMPONENTS_MOD_OVERLAY_H
#define GAME_CLIENT_COMPONENTS_MOD_OVERLAY_H

#include <base/color.h>
#include <base/vmath.h>

#include <game/client/component.h>

#include <array>

// flying cubes and dots between the background and the tees
class CModBackdrop : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }
	void OnRender() override;

private:
	static constexpr int MAX_CUBES = 60;
	static constexpr int MAX_DOTS = 200;

	struct SBit
	{
		vec2 m_Pos; // 0..1 of the screen
		vec2 m_Vel; // screens per second
		float m_Size;
		float m_Angle;
		float m_Spin;
		float m_Depth; // how much it follows the camera
		float m_Hue;
	};

	void Fill();

	std::array<SBit, MAX_CUBES> m_aCubes;
	std::array<SBit, MAX_DOTS> m_aDots;
	bool m_Filled = false;
};

// title on top, enabled functions on the right, notices
class CModHud : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }
	void OnRender() override;

private:
	void RenderTitle(float Width);
	void RenderList(float Width, float Height);
	void RenderNotice(float Width);
	// text with a running rainbow, one color per letter
	void RainbowText(float x, float y, float Size, const char *pText, float Shift);
};

#endif
