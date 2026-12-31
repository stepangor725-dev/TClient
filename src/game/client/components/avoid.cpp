#include "avoid.h"

#include <engine/shared/config.h>

#include <game/collision.h>
#include <game/mapitems.h>
#include <game/teamscore.h>

#include <algorithm>
#include <cmath>

// corners of the freeze box and of the death box around a position, as map indices
using CAvoidArea = std::array<int, 4>;

static CAvoidArea AreaAt(const CCollision *pCollision, vec2 Pos)
{
	const float Freeze = g_Config.m_TcAvoidMargin;
	// the server tests death at a third of the hitbox
	const float Death = CCharacterCore::PhysicalSize() / 3.0f + Freeze;
	return {
		pCollision->GetPureMapIndex(Pos - vec2(Freeze, Freeze)),
		pCollision->GetPureMapIndex(Pos + vec2(Freeze, Freeze)),
		pCollision->GetPureMapIndex(Pos - vec2(Death, Death)),
		pCollision->GetPureMapIndex(Pos + vec2(Death, Death))};
}

static bool IsBadArea(const CCollision *pCollision, const CAvoidArea &Area)
{
	const int Width = pCollision->GetWidth();
	for(int Box = 0; Box < (g_Config.m_TcAvoidDeath ? 2 : 1); Box++)
	{
		const int First = Area[Box * 2];
		const int Last = Area[Box * 2 + 1];
		const int Across = Last % Width - First % Width;
		for(const int Index : {First, Last, First + Across, Last - Across})
		{
			for(const int Tile : {pCollision->GetTileIndex(Index), pCollision->GetFrontTileIndex(Index)})
			{
				if(Box == 0 ? (Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE) : Tile == TILE_DEATH)
					return true;
			}
		}
	}
	return false;
}

// runs Core with Input held, returns the number of ticks it stays out of bad tiles
int CAvoid::Sim(CCharacterCore &Core, const CNetObj_PlayerInput &Input, int Ticks)
{
	// tiles are only looked up again when the tee reaches new ones
	CAvoidArea Checked = {-1, -1, -1, -1};
	for(int Tick = 0; Tick < Ticks; Tick++)
	{
		m_Budget--;
		const vec2 Previous = Core.m_Pos;
		Core.m_Input = Input;
		Core.Tick(true);
		Core.Move();
		Core.Quantize();

		const int Steps = (int)(distance(Previous, Core.m_Pos) / 4.0f) + 1;
		for(int Step = 1; Step <= Steps; Step++)
		{
			const CAvoidArea Area = AreaAt(m_pCollision, mix(Previous, Core.m_Pos, Step / (float)Steps));
			if(Area == Checked)
				continue;
			if(IsBadArea(m_pCollision, Area))
				return Tick;
			Checked = Area;
		}
	}
	return Ticks;
}

// a plan is safe if holding it, or holding the hook for a while and letting go, survives
bool CAvoid::PlanSafe(const CCharacterCore &From, const SPlan &Plan)
{
	CCharacterCore Core = From;
	const int Safe = Sim(Core, Plan.m_Input, m_Ticks);
	if(Safe >= m_Ticks)
		return !Plan.m_Hook || Core.m_HookState == HOOK_GRABBED;
	if(!Plan.m_Hook)
		return false;

	// short tap: let go before the hook drags the tee into something
	const int Hold = std::min(Safe - 1, m_Ticks / 2);
	if(Hold < 2)
		return false;
	Core = From;
	Sim(Core, Plan.m_Input, Hold);
	if(Core.m_HookState != HOOK_GRABBED)
		return false;
	CNetObj_PlayerInput Release = Plan.m_Input;
	Release.m_Hook = 0;
	return Sim(Core, Release, m_Ticks - Hold) >= m_Ticks - Hold;
}

// can the tee still be saved after Delay more ticks of Input, using the first Plans plans?
bool CAvoid::CanRecover(const CCharacterCore &From, const CNetObj_PlayerInput &Input, int Delay, int Plans)
{
	CCharacterCore Core = From;
	if(Sim(Core, Input, Delay) < Delay)
		return false;

	// carrying on is the first way out, then the one that worked last time, then the rest
	CCharacterCore Same = Core;
	if(Sim(Same, Input, m_Ticks) >= m_Ticks)
		return true;
	for(int i = -1; i < Plans && m_Budget > 0; i++)
	{
		const int Index = i < 0 ? m_LastPlan : i;
		if(Index < 0 || Index >= Plans || (i >= 0 && Index == m_LastPlan))
			continue;
		const SPlan &Plan = m_aPlans[Index];
		// a new hook needs the button to be up first
		if(Plan.m_Hook && Core.m_HookState != HOOK_IDLE)
		{
			if(Input.m_Hook && !g_Config.m_TcAvoidRelease)
				continue;
			CCharacterCore Released = Core;
			CNetObj_PlayerInput Up = Input;
			Up.m_Hook = 0;
			if(Sim(Released, Up, 1) < 1 || !PlanSafe(Released, Plan))
				continue;
		}
		else if(!PlanSafe(Core, Plan))
		{
			continue;
		}
		m_LastPlan = Index;
		return true;
	}
	return false;
}

// is the player's hook on another tee, or about to reach one?
bool CAvoid::HooksTee(const SEnv &Env, const CNetObj_PlayerInput &Input) const
{
	if(!g_Config.m_TcAvoidKeepTee || !Input.m_Hook)
		return false;
	const CCharacterCore &Char = *Env.m_pChar;
	if(Char.HookedPlayer() != -1)
		return true;
	if(Char.m_HookState == HOOK_GRABBED)
		return false;

	const bool Flying = Char.m_HookState == HOOK_FLYING;
	const vec2 Dir = Flying ? Char.m_HookDir : normalize(vec2(Input.m_TargetX, Input.m_TargetY));
	const vec2 From = Flying ? Char.m_HookPos : Char.m_Pos;
	const float Length = Char.m_Tuning.m_HookLength - (Flying ? distance(Char.m_Pos, Char.m_HookPos) : 0.0f);
	for(int i = 0; i < Env.m_NumTees; i++)
	{
		const vec2 Rel = Env.m_pTees[i] - From;
		const float Along = dot(Rel, Dir);
		if(Along < 0.0f || Along > Length)
			continue;
		// a bit wider than the tee, they move while the hook flies
		if(distance(Rel, Dir * Along) > CCharacterCore::PhysicalSize() + 8.0f)
			continue;
		vec2 Hit, Before;
		if(!m_pCollision->IntersectLine(From, Env.m_pTees[i], &Hit, &Before))
			return true;
	}
	return false;
}

bool CAvoid::Run(const SEnv &Env, CNetObj_PlayerInput &Input)
{
	m_pCollision = Env.m_pCollision;
	if(Env.m_pChar->m_IsInFreeze || IsBadArea(m_pCollision, AreaAt(m_pCollision, Env.m_pChar->m_Pos)))
	{
		m_Holding = false;
		return false;
	}

	const int Now = Env.m_Tick;
	// the tick counter starts over on a new server
	if(Now < m_ThrowTick || Now < m_ReleaseTick)
		Reset();
	m_pCollision = Env.m_pCollision;

	const CNetObj_PlayerInput Wanted = Input;
	const auto &&Release = [&]() {
		if(m_Holding)
			m_ReleaseTick = Now;
		m_Holding = false;
	};
	if(Wanted.m_Hook || !g_Config.m_TcAvoidHook || Now - m_ThrowTick >= g_Config.m_TcAvoidHookHold)
		Release();

	m_Ticks = g_Config.m_TcAvoidTicks + Env.m_ExtraTicks;
	m_Budget = g_Config.m_TcAvoidBudget;

	CWorldCore World;
	if(Env.m_pSwitchers)
		World.m_vSwitchers = *Env.m_pSwitchers;
	CCharacterCore Own = *Env.m_pChar;
	Own.SetCoreWorld(&World, m_pCollision, Env.m_pTeams);
	// other tees are not simulated, so skip the loops over them
	Own.m_Tuning.m_PlayerCollision = 0;
	Own.m_Tuning.m_PlayerHooking = 0;

	const bool OnTee = HooksTee(Env, Wanted);
	if(OnTee)
	{
		// hooking a tee doesn't pull the own one, so the hook must not catch a wall here
		Own.SetHookedPlayer(-1);
		Own.m_HookState = HOOK_RETRACTED;
	}

	// plans ordered by how much they differ from what the player presses
	std::array<std::pair<int, CNetObj_PlayerInput>, 18> aKeys;
	int NumKeys = 0;
	for(int Direction = -1; Direction <= 1; Direction++)
	{
		// 0 keeps the direction, 1 may only stop, 2 may also turn
		if(Direction != Wanted.m_Direction && (g_Config.m_TcAvoidMove == 0 || (g_Config.m_TcAvoidMove == 1 && Direction != 0)))
			continue;
		for(int Jump = 0; Jump <= 1; Jump++)
		{
			// cancelling the player's own jump is always fine
			if(!g_Config.m_TcAvoidJump && Jump && !Wanted.m_Jump)
				continue;
			for(int Hook = 0; Hook <= 1; Hook++)
			{
				const bool Ours = m_Holding && Hook;
				if(!Ours && Hook != (Wanted.m_Hook ? 1 : 0) && !(Hook == 0 && g_Config.m_TcAvoidRelease && !OnTee))
					continue;
				CNetObj_PlayerInput Key = Wanted;
				Key.m_Direction = Direction;
				Key.m_Jump = Jump;
				Key.m_Hook = Hook;
				if(Ours)
				{
					Key.m_TargetX = m_TargetX;
					Key.m_TargetY = m_TargetY;
				}
				const int HookCost = m_Holding ? (Hook ? 0 : 1) : 2 * (Hook != (Wanted.m_Hook ? 1 : 0));
				const int TurnCost = Wanted.m_Direction != 0 && Direction == -Wanted.m_Direction ? 2 : 0;
				aKeys[NumKeys++] = {2 * absolute(Direction - Wanted.m_Direction) + 4 * (Jump != (Wanted.m_Jump ? 1 : 0)) + HookCost + TurnCost, Key};
			}
		}
	}
	std::stable_sort(aKeys.begin(), aKeys.begin() + NumKeys, [](const auto &Left, const auto &Right) { return Left.first < Right.first; });

	m_NumPlans = 0;
	for(int i = 0; i < NumKeys; i++)
		m_aPlans[m_NumPlans++] = {aKeys[i].second, false};

	// new hooks: inside the fov, the ones closest to the player's aim first
	const bool MayHook = g_Config.m_TcAvoidHook && !OnTee && !(Wanted.m_Fire & 1) && !m_Holding &&
			     Now - m_ReleaseTick >= g_Config.m_TcAvoidHookDelay;
	if(MayHook)
	{
		const int Rays = std::min(g_Config.m_TcAvoidRays, MAX_RAYS);
		const float Aim = std::atan2((float)Wanted.m_TargetY, (float)Wanted.m_TargetX);
		const float Step = 2.0f * pi / Rays;
		const float HalfFov = g_Config.m_TcAvoidFov * pi / 360.0f;
		for(int i = 0; i < Rays; i++)
		{
			const float Offset = ((i + 1) / 2) * Step;
			if(Offset > HalfFov + 0.001f)
				break;
			const vec2 Target = direction(Aim + (i % 2 ? Offset : -Offset)) * 256.0f;
			CNetObj_PlayerInput Hook = Wanted;
			Hook.m_Hook = 1;
			Hook.m_TargetX = (int)Target.x;
			Hook.m_TargetY = (int)Target.y;
			m_aPlans[m_NumPlans++] = {Hook, true};
		}
	}

	const auto &&Hold = [&]() {
		CNetObj_PlayerInput Keep = Wanted;
		Keep.m_Hook = 1;
		Keep.m_TargetX = m_TargetX;
		Keep.m_TargetY = m_TargetY;
		return Keep;
	};

	// a hook that was just thrown needs a few ticks before it pulls
	if(m_Holding && Now - m_ThrowTick < g_Config.m_TcAvoidHookMin)
	{
		const CNetObj_PlayerInput Keep = Hold();
		if(CanRecover(Own, Keep, 1, m_NumPlans))
		{
			Input = Keep;
			return true;
		}
	}

	// stay out of the way while the player can still be saved later,
	// an own hook is let go a bit more carefully to not throw it again right away
	const int Delay = g_Config.m_TcAvoidReact + (m_Holding ? 3 : 0);
	if(CanRecover(Own, Wanted, Delay, m_NumPlans))
	{
		Release();
		return false;
	}

	// the smallest change that keeps the tee savable: first one that the keys alone
	// can carry on from, then a new hook, then anything that a later hook can save.
	// The cheap checks go first, so they are not starved of the budget
	const auto &&Use = [&](const CNetObj_PlayerInput &Chosen) {
		if(m_Holding && !Chosen.m_Hook)
			Release();
		Input = Chosen;
		return true;
	};
	for(int i = 0; i < NumKeys && m_Budget > 0; i++)
	{
		if(CanRecover(Own, m_aPlans[i].m_Input, 1, NumKeys))
			return Use(m_aPlans[i].m_Input);
	}
	for(int i = NumKeys; i < m_NumPlans && m_Budget > 0 && Own.m_HookState == HOOK_IDLE; i++)
	{
		if(!PlanSafe(Own, m_aPlans[i]))
			continue;
		m_Holding = true;
		m_TargetX = m_aPlans[i].m_Input.m_TargetX;
		m_TargetY = m_aPlans[i].m_Input.m_TargetY;
		m_ThrowTick = Now;
		Input = m_aPlans[i].m_Input;
		return true;
	}
	for(int i = 0; i < NumKeys && m_Budget > 0 && m_NumPlans > NumKeys; i++)
	{
		if(CanRecover(Own, m_aPlans[i].m_Input, 1, m_NumPlans))
			return Use(m_aPlans[i].m_Input);
	}

	// nothing left to try: leave the player alone
	Release();
	return false;
}
