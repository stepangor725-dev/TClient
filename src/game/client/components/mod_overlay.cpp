#include "mod_overlay.h"

#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/gameclient.h>

#include <cmath>
#include <random>

static bool ModVisible(const IClient *pClient)
{
	return pClient->State() == IClient::STATE_ONLINE || pClient->State() == IClient::STATE_DEMOPLAYBACK;
}

static float Seconds()
{
	return (float)((time_get() % (time_freq() * 3600)) / (double)time_freq());
}

static ColorRGBA Rainbow(float Hue, float Alpha)
{
	ColorRGBA Color = color_cast<ColorRGBA>(ColorHSLA(Hue - std::floor(Hue), 0.85f, 0.65f));
	Color.a = Alpha;
	return Color;
}

static float Wrap(float Value)
{
	return Value - std::floor(Value);
}

void CModBackdrop::Fill()
{
	std::mt19937 Rng(20270102);
	const auto &&Random = [&](float From, float To) { return std::uniform_real_distribution<float>(From, To)(Rng); };
	const auto &&Make = [&](float MinSize, float MaxSize) {
		SBit Bit;
		Bit.m_Pos = vec2(Random(0.0f, 1.0f), Random(0.0f, 1.0f));
		Bit.m_Vel = vec2(Random(-0.015f, 0.015f), Random(-0.035f, -0.008f));
		Bit.m_Size = Random(MinSize, MaxSize);
		Bit.m_Angle = Random(0.0f, 2.0f * pi);
		Bit.m_Spin = Random(-1.2f, 1.2f);
		Bit.m_Depth = Random(0.15f, 0.55f);
		Bit.m_Hue = Random(0.0f, 1.0f);
		return Bit;
	};
	for(SBit &Cube : m_aCubes)
		Cube = Make(3.5f, 9.0f);
	for(SBit &Dot : m_aDots)
		Dot = Make(0.7f, 2.2f);
	m_Filled = true;
}

void CModBackdrop::OnRender()
{
	if(!g_Config.m_TcFx || !ModVisible(Client()))
		return;
	if(!m_Filled)
		Fill();

	const CScreenRect Screen = Graphics()->GetScreen();
	const float Height = 300.0f;
	const float Width = Height * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(Width, Height);
	Graphics()->TextureClear();

	const float Time = Seconds();
	const vec2 Camera = GameClient()->m_Camera.m_Center;
	const float Alpha = g_Config.m_TcFxAlpha / 100.0f;
	const auto &&Place = [&](const SBit &Bit) {
		const float x = Wrap(Bit.m_Pos.x + Bit.m_Vel.x * Time - Camera.x * Bit.m_Depth / 2000.0f);
		const float y = Wrap(Bit.m_Pos.y + Bit.m_Vel.y * Time - Camera.y * Bit.m_Depth / 1200.0f);
		// a margin, so nothing pops up in the middle of the edge
		return vec2(x * (Width + 20.0f) - 10.0f, y * (Height + 20.0f) - 10.0f);
	};
	const auto &&ColorOf = [&](const SBit &Bit) {
		return g_Config.m_TcFxRainbow ? Rainbow(Bit.m_Hue + Time * 0.05f, Alpha) : ColorRGBA(1.0f, 1.0f, 1.0f, Alpha);
	};

	const int NumDots = std::clamp(g_Config.m_TcFxDots, 0, MAX_DOTS);
	Graphics()->QuadsBegin();
	for(int i = 0; i < NumDots; i++)
	{
		const SBit &Dot = m_aDots[i];
		const vec2 Pos = Place(Dot);
		Graphics()->SetColor(ColorOf(Dot));
		IGraphics::CQuadItem Quad(Pos.x, Pos.y, Dot.m_Size, Dot.m_Size);
		Graphics()->QuadsDraw(&Quad, 1);
	}
	Graphics()->QuadsEnd();

	const int NumCubes = std::clamp(g_Config.m_TcFxCubes, 0, MAX_CUBES);
	Graphics()->LinesBegin();
	for(int i = 0; i < NumCubes; i++)
	{
		const SBit &Cube = m_aCubes[i];
		const vec2 Pos = Place(Cube);
		const float Yaw = Cube.m_Angle + Cube.m_Spin * Time;
		const float Pitch = Cube.m_Angle * 0.7f + Cube.m_Spin * Time * 0.6f;
		std::array<vec2, 8> aCorners;
		for(int c = 0; c < 8; c++)
		{
			const float X = c & 1 ? 1.0f : -1.0f;
			const float Y = c & 2 ? 1.0f : -1.0f;
			const float Z = c & 4 ? 1.0f : -1.0f;
			const float Xr = X * std::cos(Yaw) - Z * std::sin(Yaw);
			const float Zr = X * std::sin(Yaw) + Z * std::cos(Yaw);
			const float Yr = Y * std::cos(Pitch) - Zr * std::sin(Pitch);
			aCorners[c] = Pos + vec2(Xr, Yr) * (Cube.m_Size * 0.5f);
		}
		Graphics()->SetColor(ColorOf(Cube));
		for(int c = 0; c < 8; c++)
		{
			for(const int Bit : {1, 2, 4})
			{
				if(c & Bit)
					continue;
				IGraphics::CLineItem Line(aCorners[c].x, aCorners[c].y, aCorners[c | Bit].x, aCorners[c | Bit].y);
				Graphics()->LinesDraw(&Line, 1);
			}
		}
	}
	Graphics()->LinesEnd();

	Graphics()->MapScreen(Screen);
}

void CModHud::RainbowText(float x, float y, float Size, const char *pText, float Shift)
{
	const float Time = Seconds();
	int Letter = 0;
	while(*pText)
	{
		const int Bytes = str_utf8_forward(pText, 0);
		char aLetter[8];
		str_truncate(aLetter, sizeof(aLetter), pText, Bytes);
		TextRender()->TextColor(Rainbow(Shift + Letter * 0.045f - Time * 0.35f, 1.0f));
		TextRender()->Text(x, y, Size, aLetter);
		x += TextRender()->TextWidth(Size, aLetter);
		pText += Bytes;
		Letter++;
	}
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}

// "BestClient Light ||||" in the middle of the top edge, the game timer goes below it
void CModHud::RenderTitle(float Width)
{
	const float Size = 7.0f;
	const float TextWidth = TextRender()->TextWidth(Size, g_Config.m_TcHudTitle);
	const float BarsWidth = 11.0f;
	const float BoxWidth = TextWidth + BarsWidth + 11.0f;
	const float x = (Width - BoxWidth) / 2.0f;

	Graphics()->TextureClear();
	Graphics()->DrawRect(x, 0.5f, BoxWidth, 10.5f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.45f), IGraphics::CORNER_ALL, 3.0f);
	TextRender()->Text(x + 4.0f, 2.0f, Size, g_Config.m_TcHudTitle);

	// connection bars by ping
	int Ping = 0;
	if(GameClient()->m_Snap.m_pLocalInfo)
		Ping = GameClient()->m_Snap.m_pLocalInfo->m_Latency;
	const int Lit = Ping < 60 ? 4 : (Ping < 120 ? 3 : (Ping < 200 ? 2 : 1));
	Graphics()->TextureClear();
	for(int i = 0; i < 4; i++)
	{
		const float Height = 2.0f + i * 1.5f;
		Graphics()->DrawRect(x + TextWidth + 7.0f + i * 2.6f, 9.0f - Height, 1.7f, Height,
			ColorRGBA(1.0f, 1.0f, 1.0f, i < Lit ? 0.95f : 0.25f), IGraphics::CORNER_NONE, 0.0f);
	}
}

// everything that is switched on, on the right edge
void CModHud::RenderList(float Width, float Height)
{
	const char *apNames[8];
	int Num = 0;
	if(g_Config.m_TcAvoid)
		apNames[Num++] = "Avoid freeze";
	if(g_Config.m_TcUnfreeze)
		apNames[Num++] = "Laser unfreeze";
	if(g_Config.m_TcAuto == 1)
		apNames[Num++] = "Hold position";
	else if(g_Config.m_TcAuto == 2)
		apNames[Num++] = "Auto left";
	else if(g_Config.m_TcAuto == 3)
		apNames[Num++] = "Auto right";
	if(g_Config.m_BclInputs != 0)
		apNames[Num++] = "Inputs";

	const float Size = g_Config.m_TcHudListSize;
	float y = Height * g_Config.m_TcHudListY / 100.0f;
	for(int i = 0; i < Num; i++)
	{
		const float TextWidth = TextRender()->TextWidth(Size, apNames[i]);
		const float x = Width - TextWidth - 7.0f;
		Graphics()->TextureClear();
		Graphics()->DrawRect(x - 3.0f, y, TextWidth + 8.0f, Size + 5.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.6f), IGraphics::CORNER_L, 3.0f);
		// a thin bar on the edge in the color of the row
		Graphics()->DrawRect(Width - 2.0f, y, 2.0f, Size + 5.0f, Rainbow(i * 0.12f - Seconds() * 0.35f, 1.0f), IGraphics::CORNER_NONE, 0.0f);
		RainbowText(x, y + 1.5f, Size, apNames[i], i * 0.12f);
		y += Size + 7.0f;
	}
}

void CModHud::RenderNotice(float Width)
{
	const CControls &Controls = GameClient()->m_Controls;
	if(Controls.m_aNotice[0] == '\0' || time_get() > Controls.m_NoticeEnd)
		return;
	const float Size = 11.0f;
	const float TextWidth = TextRender()->TextWidth(Size, Controls.m_aNotice);
	const float x = (Width - TextWidth) / 2.0f;
	Graphics()->TextureClear();
	Graphics()->DrawRect(x - 6.0f, 58.0f, TextWidth + 12.0f, Size + 8.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.65f), IGraphics::CORNER_ALL, 4.0f);
	RainbowText(x, 61.0f, Size, Controls.m_aNotice, 0.0f);
}

void CModHud::OnRender()
{
	if(!ModVisible(Client()) || !GameClient()->m_Snap.m_pGameInfoObj || !g_Config.m_ClShowhud)
		return;

	const CScreenRect Screen = Graphics()->GetScreen();
	const float Height = 300.0f;
	const float Width = Height * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(Width, Height);

	if(g_Config.m_TcHudWatermark)
		RenderTitle(Width);
	if(g_Config.m_TcHudList)
		RenderList(Width, Height);
	RenderNotice(Width);

	Graphics()->MapScreen(Screen);
}
