// settings of the mod, its own tab next to the BestClient Light ones
#include <base/str.h>

#include <engine/shared/config.h>

#include <game/client/components/menus.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/ui.h>
#include <game/client/ui_scrollregion.h>

void CMenus::RenderSettingsBestClientLightMod(CUIRect MainView)
{
	const float LineSize = 22.0f;
	const float Margin = 10.0f;

	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);

	CUIRect Left, Right, Row;
	MainView.VSplitMid(&Left, &Right, Margin * 2.0f);

	const auto &&Headline = [&](CUIRect &Column, const char *pText) {
		Column.HSplitTop(Margin, nullptr, &Column);
		Column.HSplitTop(LineSize, &Row, &Column);
		s_ScrollRegion.AddRect(Row);
		Ui()->DoLabel(&Row, pText, 16.0f, TEXTALIGN_ML);
		Column.HSplitTop(4.0f, nullptr, &Column);
	};
	const auto &&Check = [&](CUIRect &Column, int *pValue, const char *pText) {
		Column.HSplitTop(LineSize, &Row, &Column);
		s_ScrollRegion.AddRect(Row);
		if(DoButton_CheckBox(pValue, pText, *pValue, &Row))
			*pValue ^= 1;
	};
	const auto &&Slider = [&](CUIRect &Column, int *pValue, const char *pText, int Min, int Max) {
		Column.HSplitTop(LineSize, &Row, &Column);
		s_ScrollRegion.AddRect(Row);
		Ui()->DoScrollbarOption(pValue, pValue, &Row, pText, Min, Max);
	};
	const auto &&Button = [&](CUIRect &Column, CButtonContainer *pId, const char *pText, bool Active) {
		Column.HSplitTop(LineSize, &Row, &Column);
		s_ScrollRegion.AddRect(Row);
		Column.HSplitTop(4.0f, nullptr, &Column);
		return DoButton_Menu(pId, pText, Active, &Row);
	};

	Headline(Left, "Avoid freeze");
	Check(Left, &g_Config.m_TcAvoid, "Включить avoid");
	Check(Left, &g_Config.m_TcAvoidHook, "Сам хукает");
	Check(Left, &g_Config.m_TcAvoidJump, "Сам прыгает");
	Check(Left, &g_Config.m_TcAvoidRelease, "Может отпустить твой хук");
	Check(Left, &g_Config.m_TcAvoidKeepTee, "Не трогать хук на игроках");
	Check(Left, &g_Config.m_TcAvoidDeath, "Обходить смерть");
	Check(Left, &g_Config.m_TcAvoidPing, "Учитывать пинг");
	Slider(Left, &g_Config.m_TcAvoidMove, "Направление (0 нет, 1 стоп, 2 разворот)", 0, 2);
	Slider(Left, &g_Config.m_TcAvoidHookMin, "Мин. держать хук", 0, 30);
	Slider(Left, &g_Config.m_TcAvoidHookHold, "Макс. держать хук", 2, 500);
	Slider(Left, &g_Config.m_TcAvoidFov, "FOV хука", 10, 360);
	Slider(Left, &g_Config.m_TcAvoidRays, "Лучи хука", 8, 48);
	Slider(Left, &g_Config.m_TcAvoidTicks, "Тиков вперёд", 2, 40);
	Slider(Left, &g_Config.m_TcAvoidReact, "Запас реакции", 1, 40);
	Slider(Left, &g_Config.m_TcAvoidHookDelay, "Пауза между хуками", 0, 50);
	Slider(Left, &g_Config.m_TcAvoidMargin, "Запас хитбокса", 0, 14);

	Headline(Left, "Лазер анфриз");
	Check(Left, &g_Config.m_TcUnfreeze, "Включить анфриз");
	Check(Left, &g_Config.m_TcUnfreezeOthers, "Размораживать других");
	Check(Left, &g_Config.m_TcUnfreezeSwitch, "Сам доставать лазер");
	Slider(Left, &g_Config.m_TcUnfreezeFov, "FOV лазера", 10, 360);
	Slider(Left, &g_Config.m_TcUnfreezeRays, "Лучи лазера", 36, 720);
	Slider(Left, &g_Config.m_TcUnfreezeAhead, "Стрелять за сколько тиков до фриза", 4, 60);

	Headline(Right, "Сам держится / едет");
	static CButtonContainer s_HoldButton, s_LeftButton, s_RightButton;
	const bool Online = Client()->State() == IClient::STATE_ONLINE;
	const auto &&Auto = [&](CButtonContainer *pId, const char *pText, int Mode) {
		if(Button(Right, pId, pText, g_Config.m_TcAuto == Mode))
		{
			g_Config.m_TcAuto = g_Config.m_TcAuto == Mode ? 0 : Mode;
			// back to the game right away
			if(g_Config.m_TcAuto && Online)
				SetActive(false);
		}
	};
	Auto(&s_HoldButton, "Держать позицию", 1);
	Auto(&s_LeftButton, "Ехать влево", 2);
	Auto(&s_RightButton, "Ехать вправо", 3);
	static CButtonContainer s_TouchButton;
	static bool s_Added = false;
	if(Button(Right, &s_TouchButton, s_Added ? "Кнопки добавлены" : "Добавить кнопки на экран", false))
		s_Added = GameClient()->m_TouchControls.AddModButtons();

	Headline(Right, "Экран");
	Check(Right, &g_Config.m_TcHudWatermark, "Плашка сверху");
	static CLineInput s_TitleInput(g_Config.m_TcHudTitle, sizeof(g_Config.m_TcHudTitle));
	Right.HSplitTop(LineSize, &Row, &Right);
	s_ScrollRegion.AddRect(Row);
	Ui()->DoEditBox(&s_TitleInput, &Row, 12.0f);
	Right.HSplitTop(4.0f, nullptr, &Right);
	Check(Right, &g_Config.m_TcHudList, "Список справа");
	Slider(Right, &g_Config.m_TcHudListY, "Высота списка", 0, 90);
	Slider(Right, &g_Config.m_TcHudListSize, "Размер списка", 4, 16);

	Headline(Right, "Атмосфера");
	Check(Right, &g_Config.m_TcFx, "Частицы и кубики");
	Check(Right, &g_Config.m_TcFxRainbow, "Разноцветные");
	Slider(Right, &g_Config.m_TcFxCubes, "Кубиков", 0, 60);
	Slider(Right, &g_Config.m_TcFxDots, "Частиц", 0, 200);
	Slider(Right, &g_Config.m_TcFxAlpha, "Яркость", 5, 100);

	Headline(Right, "Ресурс-пак");
	static CButtonContainer s_aPackButtons[4];
	const char *apPacks[4][2] = {{"default", "Обычный"}, {"neon", "Неон"}, {"sakura", "Сакура"}, {"gold", "Золото"}};
	for(int i = 0; i < 4; i++)
	{
		if(Button(Right, &s_aPackButtons[i], apPacks[i][1], str_comp(g_Config.m_ClAssetGame, apPacks[i][0]) == 0))
		{
			str_copy(g_Config.m_ClAssetGame, apPacks[i][0]);
			str_copy(g_Config.m_ClAssetParticles, apPacks[i][0]);
			GameClient()->LoadGameSkin(apPacks[i][0]);
			GameClient()->LoadParticlesSkin(apPacks[i][0]);
		}
	}

	s_ScrollRegion.End();
}
