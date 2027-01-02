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

enum
{
	AREA_FREEZE = 1,
	AREA_DEEP = 2, // freeze an unfreeze tile does not end
	AREA_DEATH = 4,
};

static int BadKinds(const CCollision *pCollision, const CAvoidArea &Area)
{
	const int Width = pCollision->GetWidth();
	int Kinds = 0;
	for(int Box = 0; Box < (g_Config.m_TcAvoidDeath ? 2 : 1); Box++)
	{
		const int First = Area[Box * 2];
		const int Last = Area[Box * 2 + 1];
		const int Across = Last % Width - First % Width;
		for(const int Index : {First, Last, First + Across, Last - Across})
		{
			for(const int Tile : {pCollision->GetTileIndex(Index), pCollision->GetFrontTileIndex(Index)})
			{
				if(Box == 1)
					Kinds |= Tile == TILE_DEATH ? AREA_DEATH : 0;
				else if(Tile == TILE_FREEZE)
					Kinds |= AREA_FREEZE;
				else if(Tile == TILE_DFREEZE || Tile == TILE_LFREEZE)
					Kinds |= AREA_DEEP;
			}
		}
	}
	return Kinds;
}

static bool IsBadArea(const CCollision *pCollision, const CAvoidArea &Area)
{
	return BadKinds(pCollision, Area) != 0;
}

static bool IsUnfreeze(const CCollision *pCollision, vec2 Pos)
{
	const int Index = pCollision->GetPureMapIndex(Pos);
	return pCollision->GetTileIndex(Index) == TILE_UNFREEZE || pCollision->GetFrontTileIndex(Index) == TILE_UNFREEZE;
}

static bool OnGround(CCollision *pCollision, vec2 Pos)
{
	const float Half = CCharacterCore::PhysicalSize() / 2.0f;
	return pCollision->CheckPoint(Pos.x + Half, Pos.y + Half + 5) || pCollision->CheckPoint(Pos.x - Half, Pos.y + Half + 5);
}

// where does the player's input alone lead?
CAvoid::EOutcome CAvoid::Follow(const CCharacterCore &From, const CNetObj_PlayerInput &Input)
{
	CCharacterCore Core = From;
	CNetObj_PlayerInput Current = Input;
	bool Air = !OnGround(m_pCollision, Core.m_Pos);
	bool Frozen = false;
	for(int Tick = 0; Tick < FOLLOW_TICKS; Tick++)
	{
		const vec2 Previous = Core.m_Pos;
		Core.m_Input = Current;
		Core.Tick(true);
		Core.Move();
		Core.Quantize();

		const int Steps = (int)(distance(Previous, Core.m_Pos) / 4.0f) + 1;
		for(int Step = 1; Step <= Steps; Step++)
		{
			const vec2 Pos = mix(Previous, Core.m_Pos, Step / (float)Steps);
			const int Kinds = BadKinds(m_pCollision, AreaAt(m_pCollision, Pos));
			if(Kinds & (AREA_DEATH | AREA_DEEP))
				return EOutcome::OPEN;
			if(Kinds && !Frozen)
			{
				// a frozen tee only flies on
				Frozen = true;
				Current.m_Direction = 0;
				Current.m_Jump = 0;
				Current.m_Hook = 0;
			}
			if(Frozen && IsUnfreeze(m_pCollision, Pos))
				return EOutcome::UNFREEZE;
		}

		if(!Frozen)
		{
			if(!OnGround(m_pCollision, Core.m_Pos))
				Air = true;
			else if(Air)
				// safe ground counts if the keys can keep the tee alive there
			{
				// the keys alone have to be enough there, going on or stopping
				CNetObj_PlayerInput Stop = Input;
				Stop.m_Direction = 0;
				Stop.m_Jump = 0;
				CCharacterCore GoOn = Core;
				CCharacterCore Stay = Core;
				return Sim(GoOn, Input, STAND_TICKS) >= STAND_TICKS || Sim(Stay, Stop, STAND_TICKS) >= STAND_TICKS ? EOutcome::LANDS : EOutcome::OPEN;
			}
		}
	}
	return EOutcome::OPEN;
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

// holds an act for one segment, false if the tee dies on the way
bool CAvoid::Apply(CCharacterCore &Core, const SAct &Act, bool Continued)
{
	int Ticks = SEGMENT;
	if(Act.m_Hook && !Continued && Core.m_HookState != HOOK_IDLE)
	{
		// the button has to be up before a new hook
		CNetObj_PlayerInput Up = Act.m_Input;
		Up.m_Hook = 0;
		if(Sim(Core, Up, 1) < 1)
			return false;
		Ticks--;
	}
	if(Sim(Core, Act.m_Input, Ticks) < Ticks)
		return false;
	// a hook that catches nothing is not a way out
	return !Act.m_Hook || Continued || Core.m_HookState == HOOK_GRABBED;
}

// is there a row of inputs that keeps the tee alive for Depth more segments?
// Carry is the input that is already held, Last the act it came from
bool CAvoid::Survives(const CCharacterCore &From, const CNetObj_PlayerInput &Carry, int Last, int Depth)
{
	if(Depth <= 0)
		return true;

	// carrying on first, then what saved last time, then everything else
	const int Hint = m_aHint[Depth];
	for(int i = -2; i < m_NumActs && m_Budget > 0; i++)
	{
		const int Index = i == -2 ? -1 : (i == -1 ? Hint : i);
		if(i >= -1 && (Index < 0 || Index >= m_NumActs || Index == Last || (i >= 0 && Index == Hint)))
			continue;

		CCharacterCore Core = From;
		if(Index < 0)
		{
			if(Sim(Core, Carry, SEGMENT) < SEGMENT)
				continue;
		}
		else if(!Apply(Core, m_aActs[Index], false))
		{
			continue;
		}
		if(Survives(Core, Index < 0 ? Carry : m_aActs[Index].m_Input, Index < 0 ? Last : Index, Depth - 1))
		{
			if(Index >= 0)
				m_aHint[Depth] = Index;
			return true;
		}
	}
	return false;
}

// can the tee still be saved after Delay more ticks of Input?
bool CAvoid::CanRecover(const CCharacterCore &From, const CNetObj_PlayerInput &Input, int Delay)
{
	CCharacterCore Core = From;
	if(Sim(Core, Input, Delay) < Delay)
		return false;
	return Survives(Core, Input, -1, m_Segments);
}

// is there a tee where a hook from here goes?
bool CAvoid::TeeOnWay(const SEnv &Env, vec2 From, vec2 Dir, float Length, float Radius, float Cone) const
{
	for(int i = 0; i < Env.m_NumTees; i++)
	{
		const vec2 Rel = Env.m_pTees[i] - From;
		const float Along = dot(Rel, Dir);
		if(Along < 0.0f || Along > Length)
			continue;
		// within Radius of the ray or within the cone
		const float Off = distance(Rel, Dir * Along);
		if(Off > Radius && Off > Along * Cone)
			continue;
		vec2 Hit, Before;
		if(!m_pCollision->IntersectLine(From, Env.m_pTees[i], &Hit, &Before))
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
	// wide: they move, and aiming on a touch screen is rough (about 20 degrees)
	const float Size = CCharacterCore::PhysicalSize();
	return TeeOnWay(Env, From, Dir, Length, Size + (Flying ? 28.0f : 8.0f), Flying ? 0.0f : 0.36f);
}

bool CAvoid::Run(const SEnv &Env, CNetObj_PlayerInput &Input)
{
	const bool UserHook = Input.m_Hook;
	const bool Changed = Plan(Env, Input);
	m_UserHook = UserHook;
	m_SentHook = Input.m_Hook;
	return Changed;
}

bool CAvoid::Plan(const SEnv &Env, CNetObj_PlayerInput &Input)
{
	m_pCollision = Env.m_pCollision;
	m_Doomed = false;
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
	// the button is still down from our own hook, his press would never throw one:
	// it has to go up for a tick first
	if(Wanted.m_Hook && !m_UserHook && m_SentHook)
		m_Waiting = true;
	if(!Wanted.m_Hook || !m_SentHook || Env.m_pChar->m_HookState == HOOK_IDLE)
		m_Waiting = false;
	if(Wanted.m_Hook || !g_Config.m_TcAvoidHook || Now - m_ThrowTick >= g_Config.m_TcAvoidHookHold)
		Release();

	m_Segments = std::clamp((g_Config.m_TcAvoidTicks + Env.m_ExtraTicks + SEGMENT - 1) / SEGMENT, 1, MAX_SEGMENTS);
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

	// his hook goes out as soon as that does not get him killed, at a tee right away
	if(m_Waiting)
	{
		CCharacterCore Swap = Own;
		CNetObj_PlayerInput Up = Wanted;
		Up.m_Hook = 0;
		m_Budget = g_Config.m_TcAvoidBudget;
		const bool AtTee = g_Config.m_TcAvoidKeepTee && TeeOnWay(Env, Own.m_Pos, normalize(vec2(Wanted.m_TargetX, Wanted.m_TargetY)), Own.m_Tuning.m_HookLength, CCharacterCore::PhysicalSize() + 8.0f, 0.36f);
		if(AtTee || (Sim(Swap, Up, 1) == 1 && CanRecover(Swap, Wanted, SWAP_TICKS)))
		{
			m_Waiting = false;
			Release();
			Input = Up;
			return true;
		}
	}

	// once our hook is out the aim does not matter to it, so it stays his
	const bool Thrown = Env.m_pChar->m_HookState != HOOK_IDLE && Now - m_ThrowTick > AIM_TICKS;
	const auto &&OwnAim = [&](CNetObj_PlayerInput &Key) {
		if(Thrown)
			return;
		Key.m_TargetX = m_TargetX;
		Key.m_TargetY = m_TargetY;
	};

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
					OwnAim(Key);
				// cutting his hook comes after everything that keeps it
				const int HookCost = m_Holding ? (Hook ? 0 : 1) : (Hook == (Wanted.m_Hook ? 1 : 0) ? 0 : (Wanted.m_Hook ? 20 : 2));
				const int TurnCost = Wanted.m_Direction != 0 && Direction == -Wanted.m_Direction ? 2 : 0;
				// jumping is tried before stopping him
				aKeys[NumKeys++] = {5 * absolute(Direction - Wanted.m_Direction) + 4 * (Jump != (Wanted.m_Jump ? 1 : 0)) + HookCost + TurnCost, Key};
			}
		}
	}
	std::stable_sort(aKeys.begin(), aKeys.begin() + NumKeys, [](const auto &Left, const auto &Right) { return Left.first < Right.first; });

	m_NumActs = 0;
	for(int i = 0; i < NumKeys; i++)
		m_aActs[m_NumActs++] = {aKeys[i].second, false};

	// hooks: inside the fov, the ones closest to the player's aim first
	const auto &&AddHooks = [&](int Rays) {
		const float Aim = std::atan2((float)Wanted.m_TargetY, (float)Wanted.m_TargetX);
		const float Step = 2.0f * pi / Rays;
		const float HalfFov = g_Config.m_TcAvoidFov * pi / 360.0f;
		for(int i = 0; i < Rays && m_NumActs < MAX_ACTS; i++)
		{
			const float Offset = ((i + 1) / 2) * Step;
			if(Offset > HalfFov + 0.001f)
				break;
			const vec2 Target = direction(Aim + (i % 2 ? Offset : -Offset)) * 256.0f;
			// a hook that ends up on another tee doesn't save and gets in their way
			if(TeeOnWay(Env, Own.m_Pos, normalize(Target), Own.m_Tuning.m_HookLength, CCharacterCore::PhysicalSize() + 8.0f, 0.0f))
				continue;
			CNetObj_PlayerInput Hook = Wanted;
			Hook.m_Hook = 1;
			Hook.m_TargetX = (int)Target.x;
			Hook.m_TargetY = (int)Target.y;
			m_aActs[m_NumActs++] = {Hook, true};
		}
	};
	// for the ways out later a few directions are enough
	const bool Hooks = g_Config.m_TcAvoidHook && !OnTee;
	if(Hooks)
		AddHooks(12);

	// on the way into an unfreeze or onto safe ground there is nothing to hook for
	m_Budget = g_Config.m_TcAvoidBudget;
	const EOutcome Outcome = Follow(Own, Wanted);
	if(Outcome == EOutcome::UNFREEZE)
	{
		Release();
		return false;
	}
	const bool Lands = Outcome == EOutcome::LANDS;

	const auto &&Hold = [&]() {
		CNetObj_PlayerInput Keep = Wanted;
		Keep.m_Hook = 1;
		OwnAim(Keep);
		return Keep;
	};

	const int Horizon = m_Segments * SEGMENT;
	// one long hook instead of many clicks: an own hook stays while it is safe
	// and the player's input alone still isn't, steering with the keys if that helps
	if(m_Holding)
	{
		// let go only once there is no need for a new hook soon: the player is safe
		// for a long while, or has swung past the anchor on the way where he steers
		bool Done = Lands;
		if(!Done && Now - m_ThrowTick >= g_Config.m_TcAvoidHookMin)
		{
			CCharacterCore Alone = Own;
			m_Budget = g_Config.m_TcAvoidBudget;
			Done = Sim(Alone, Wanted, RELEASE_TICKS) >= RELEASE_TICKS;
			const bool Behind = Env.m_pChar->m_HookState == HOOK_GRABBED &&
					    Wanted.m_Direction * (Env.m_pChar->m_HookPos.x - Env.m_pChar->m_Pos.x) < -96.0f;
			if(!Done && Behind)
				Done = CanRecover(Own, Wanted, g_Config.m_TcAvoidReact + 1);
		}
		if(!Done)
		{
			for(int i = 0; i < NumKeys; i++)
			{
				const CNetObj_PlayerInput &Key = m_aActs[i].m_Input;
				if(!Key.m_Hook)
					continue;
				m_Budget = g_Config.m_TcAvoidBudget / 4;
				if(!CanRecover(Own, Key, 1))
					continue;
				Input = Key;
				return true;
			}
			// no sure way out found, letting go must not make it worse
			CCharacterCore Kept = Own;
			CCharacterCore Freed = Own;
			if(Sim(Kept, Hold(), Horizon) > Sim(Freed, Wanted, Horizon) + 2)
			{
				Input = Hold();
				CCharacterCore Check = Own;
				m_Doomed = Sim(Check, Hold(), Horizon) < Horizon;
				return true;
			}
		}
		Release();
	}

	// stay out of the way while the player can still be saved later, an own hook
	// is let go a bit more carefully to not throw it again right away
	const int Delay = g_Config.m_TcAvoidReact;
	m_Budget = g_Config.m_TcAvoidBudget / 2;
	if(CanRecover(Own, Wanted, Delay))
	{
		Release();
		return false;
	}

	// the smallest change that keeps the tee savable, a hook later counts too,
	// so avoid only throws one now when the keys are not enough
	for(int i = 0; i < NumKeys; i++)
	{
		m_Budget = g_Config.m_TcAvoidBudget / 8;
		// the own hook is gone at this point
		if(m_aActs[i].m_Input.m_Hook && !Wanted.m_Hook)
			continue;
		if(!CanRecover(Own, m_aActs[i].m_Input, 1))
			continue;
		if(Wanted.m_Hook && !m_aActs[i].m_Input.m_Hook)
		{
			// cutting it can wait as long as there is still a way out a tick later
			m_Budget = g_Config.m_TcAvoidBudget / 4;
			if(CanRecover(Own, Wanted, 1))
				return false;
		}
		Input = m_aActs[i].m_Input;
		return true;
	}

	const bool MayThrow = Hooks && !Lands && !(Wanted.m_Fire & 1) && !m_Holding &&
			      Now - m_ReleaseTick >= g_Config.m_TcAvoidHookDelay && Own.m_HookState == HOOK_IDLE;
	if(MayThrow)
	{
		const int Later = m_NumActs;
		AddHooks(std::min(g_Config.m_TcAvoidRays, MAX_RAYS));
		const int Total = m_NumActs;
		m_NumActs = Later;
		m_Budget = g_Config.m_TcAvoidBudget;
		// the hook that can stay the longest needs the fewest new clicks, but only
		// as long as there is still a way out when it is let go
		const int Enough = std::min(g_Config.m_TcAvoidHookHold, 60);
		int Top = -1;
		int Throw = -1;
		// a player who steers nowhere must not be carried sideways: then the hooks
		// closest to straight up are tried first and the first decent one is taken
		const bool Idle = Wanted.m_Direction == 0;
		std::array<int, MAX_RAYS> aOrder;
		const int NumOrder = std::min(Total - Later, MAX_RAYS);
		for(int i = 0; i < NumOrder; i++)
			aOrder[i] = Later + i;
		if(Idle)
		{
			const auto &&Sideways = [&](int Index) {
				const CNetObj_PlayerInput &Hook = m_aActs[Index].m_Input;
				// downward hooks come after all upward ones
				return absolute(Hook.m_TargetX) + (Hook.m_TargetY > 0 ? 1000 : 0);
			};
			std::stable_sort(aOrder.begin(), aOrder.begin() + NumOrder, [&](int Left, int Right) { return Sideways(Left) < Sideways(Right); });
		}
		const int GoodEnough = Idle ? 2 * SEGMENT : Enough;
		for(int n = 0; n < NumOrder && m_Budget > 0 && (!Idle || Top < GoodEnough); n++)
		{
			const int i = aOrder[n];
			CCharacterCore Core = Own;
			if(!Apply(Core, m_aActs[i], false))
				continue;
			CNetObj_PlayerInput Up = m_aActs[i].m_Input;
			Up.m_Hook = 0;
			int Held = -1;
			for(int Ticks = SEGMENT; Ticks <= Enough; Ticks += SEGMENT)
			{
				CCharacterCore Off = Core;
				if(!Survives(Off, Up, -1, m_Segments - 1) && !Survives(Core, m_aActs[i].m_Input, -1, m_Segments - 1))
					break;
				Held = Ticks;
				if(Sim(Core, m_aActs[i].m_Input, SEGMENT) < SEGMENT)
					break;
			}
			// going somewhere: of the hooks that last, the one that takes him forward and up
			int Score = Held;
			if(!Idle && Held >= 2 * SEGMENT)
			{
				CCharacterCore Ride = Core;
				const int Left = m_Budget;
				Sim(Ride, m_aActs[i].m_Input, RIDE_TICKS);
				m_Budget = Left;
				const float Forward = (Ride.m_Pos.x - Own.m_Pos.x) * Wanted.m_Direction;
				const float Rise = Own.m_Pos.y - Ride.m_Pos.y;
				Score = 1000 + std::min(Held, 4 * SEGMENT) * 4 + (int)(Forward + Rise);
			}
			if(Score > Top)
			{
				Top = Score;
				Throw = i;
			}
		}
		if(Throw >= 0)
		{
			m_Holding = true;
			m_TargetX = m_aActs[Throw].m_Input.m_TargetX;
			m_TargetY = m_aActs[Throw].m_Input.m_TargetY;
			m_ThrowTick = Now;
			Input = m_aActs[Throw].m_Input;
			return true;
		}
	}

	// nothing is safe for the whole look ahead: take what lasts longest
	m_Budget = g_Config.m_TcAvoidBudget;
	int Best = -1;
	int BestAct = -1;
	CCharacterCore Core = Own;
	const int Wait = Sim(Core, Wanted, Horizon);
	for(int i = 0; i < m_NumActs; i++)
	{
		if((m_aActs[i].m_Hook && !MayThrow) || (m_aActs[i].m_Input.m_Hook && !Wanted.m_Hook && !m_aActs[i].m_Hook))
			continue;
		Core = Own;
		const int Safe = Sim(Core, m_aActs[i].m_Input, Horizon);
		if(Safe > Best)
		{
			Best = Safe;
			BestAct = i;
		}
	}
	m_Doomed = std::max(Best, Wait) < Horizon;
	// nothing else helps: turning around is still better than freezing
	if(m_Doomed && g_Config.m_TcAvoidMove < 2 && Wanted.m_Direction != 0)
	{
		CNetObj_PlayerInput Turn = Wanted;
		Turn.m_Direction = -Wanted.m_Direction;
		for(int Jump = 0; Jump <= 1; Jump++)
		{
			Turn.m_Jump = Jump;
			m_Budget = g_Config.m_TcAvoidBudget / 4;
			if(CanRecover(Own, Turn, 1))
			{
				m_Doomed = false;
				Input = Turn;
				return true;
			}
		}
	}
	if(BestAct >= 0 && Best > Wait + 2)
	{
		const CNetObj_PlayerInput &Chosen = m_aActs[BestAct].m_Input;
		if(m_aActs[BestAct].m_Hook)
		{
			m_Holding = true;
			m_TargetX = Chosen.m_TargetX;
			m_TargetY = Chosen.m_TargetY;
			m_ThrowTick = Now;
		}
		else if(m_Holding && !Chosen.m_Hook)
		{
			Release();
		}
		Input = Chosen;
		return true;
	}

	// nothing helps: leave the player alone
	Release();
	return false;
}
