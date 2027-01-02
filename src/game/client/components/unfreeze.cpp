#include "unfreeze.h"

#include <engine/shared/config.h>

#include <game/collision.h>
#include <game/mapitems.h>
#include <game/teamscore.h>

#include <algorithm>
#include <cmath>

bool CUnfreeze::IsFreeze(const CCollision *pCollision, vec2 Pos) const
{
	const int Index = pCollision->GetPureMapIndex(Pos);
	for(const int Tile : {pCollision->GetTileIndex(Index), pCollision->GetFrontTileIndex(Index)})
	{
		if(Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE)
			return true;
	}
	return false;
}

// the input is followed until the tee freezes, from then on it does nothing
void CUnfreeze::PredictOwn(const SEnv &Env, const CNetObj_PlayerInput &Input, int Ticks, SPath &Path) const
{
	CWorldCore World;
	if(Env.m_pSwitchers)
		World.m_vSwitchers = *Env.m_pSwitchers;
	CCharacterCore Core = *Env.m_pChar;
	Core.SetCoreWorld(&World, Env.m_pCollision, Env.m_pTeams);
	Core.m_Tuning.m_PlayerCollision = 0;
	Core.m_Tuning.m_PlayerHooking = 0;

	CNetObj_PlayerInput Current = Input;
	bool Frozen = false;
	Path.m_Ticks = std::min(Ticks, MAX_TICKS);
	Path.m_aPos[0] = Core.m_Pos;
	Path.m_aWaiting[0] = false;
	Path.m_FreezeTick = -1;
	bool FlewOut = false;
	for(int Tick = 1; Tick < Path.m_Ticks; Tick++)
	{
		Core.m_Input = Current;
		Core.Tick(true);
		Core.Move();
		Core.Quantize();
		const bool OnFreeze = IsFreeze(Env.m_pCollision, Core.m_Pos);
		if(OnFreeze && !Frozen)
		{
			Frozen = true;
			Path.m_FreezeTick = Tick;
			Current.m_Direction = 0;
			Current.m_Jump = 0;
			Current.m_Hook = 0;
		}
		Path.m_aPos[Tick] = Core.m_Pos;
		const int Index = Env.m_pCollision->GetPureMapIndex(Core.m_Pos);
		// flying into an unfreeze, no shot needed for that
		FlewOut |= Frozen && (Env.m_pCollision->GetTileIndex(Index) == TILE_UNFREEZE || Env.m_pCollision->GetFrontTileIndex(Index) == TILE_UNFREEZE);
		// unfrozen inside a freeze tile would freeze again at once
		Path.m_aWaiting[Tick] = Frozen && !OnFreeze;
	}
	if(FlewOut)
		Path.m_FreezeTick = -1;
}

// same steps as CLaser in the prediction
float CUnfreeze::Try(const SEnv &Env, const SPath &Path, vec2 Dir, int Delay, int &Bounce) const
{
	const CTuningParams &Tuning = Env.m_pChar->m_Tuning;
	const float Radius = CCharacterCore::PhysicalSize();
	vec2 Pos = Env.m_pChar->m_Pos;
	float Energy = Tuning.m_LaserReach;
	const int BounceNum = std::min((int)Tuning.m_LaserBounceNum, MAX_BOUNCES);

	for(Bounce = 0; Bounce <= BounceNum && Energy > 0.0f; Bounce++)
	{
		const int Tick = Bounce * Delay;
		if(Tick >= Path.m_Ticks)
			break;
		vec2 To = Pos + Dir * Energy;
		vec2 Coltile;
		const int Wall = Env.m_pCollision->IntersectLineTeleWeapon(Pos, To, &Coltile, &To);

		// the first tee on the way stops the beam
		float First = -1.0f;
		float Miss = 0.0f;
		bool Saves = false;
		const auto &&Check = [&](vec2 Tee, bool Frozen) {
			vec2 Closest;
			if(!closest_point_on_line(Pos, To, Tee, Closest))
				return;
			const float Distance = distance(Tee, Closest);
			if(Distance >= Radius)
				return;
			const float Along = distance(Pos, Closest);
			if(First >= 0.0f && Along >= First)
				return;
			First = Along;
			Miss = Distance;
			Saves = Frozen;
		};
		for(int i = 0; i < Env.m_NumTees; i++)
			Check(Env.m_pTees[i].m_Pos, Env.m_pTees[i].m_Frozen);
		// the own beam only hits its owner after a bounce
		if(Bounce > 0)
			Check(Path.m_aPos[Tick], Path.m_aWaiting[Tick]);
		if(First >= 0.0f)
			return Saves ? Miss : -1.0f;
		if(!Wall)
			break;

		const vec2 From = Pos;
		Pos = To;
		vec2 NewPos = Pos;
		vec2 NewDir = Dir * 4.0f;
		Env.m_pCollision->MovePoint(&NewPos, &NewDir, 1.0f, nullptr);
		Pos = NewPos;
		Dir = normalize(NewDir);
		const float Length = distance(From, Pos);
		if(Length == 0.0f)
			break;
		Energy -= Length + Tuning.m_LaserBounceCost;
	}
	return -1.0f;
}

bool CUnfreeze::Aim(const SEnv &Env, const CNetObj_PlayerInput &Input, vec2 &Target) const
{
	if(Env.m_pChar->m_FreezeEnd != 0)
		return false;

	// ticks between two pieces of the beam, as CLaser::Tick counts them
	const int Delay = (int)(50 * Env.m_pChar->m_Tuning.m_LaserBounceDelay / 1000.0f) + 1;
	SPath Path;
	PredictOwn(Env, Input, std::max(1, Delay * MAX_BOUNCES + 1), Path);

	bool OwnNeeds = false;
	if(Env.m_ForSelf && Path.m_FreezeTick >= 0 && Path.m_FreezeTick <= Env.m_Ahead)
	{
		for(int Bounce = 1; Bounce * Delay < Path.m_Ticks; Bounce++)
			OwnNeeds |= Path.m_aWaiting[Bounce * Delay];
	}
	// the beam must not count as a save of the own tee then, it still blocks
	if(!OwnNeeds)
		Path.m_aWaiting.fill(false);
	bool OthersNeed = false;
	for(int i = 0; i < Env.m_NumTees; i++)
		OthersNeed |= Env.m_pTees[i].m_Frozen;
	if(!OwnNeeds && !OthersNeed)
		return false;

	const float Center = std::atan2((float)Input.m_TargetY, (float)Input.m_TargetX);
	const float Step = 2.0f * pi / g_Config.m_TcUnfreezeRays;
	const float HalfFov = g_Config.m_TcUnfreezeFov * pi / 360.0f;

	// the quickest rescue, and of those the most central hit
	int BestBounce = MAX_BOUNCES + 1;
	float BestMiss = 0.0f;
	for(int i = 0; i < g_Config.m_TcUnfreezeRays; i++)
	{
		const float Offset = ((i + 1) / 2) * Step;
		if(Offset > HalfFov + 0.001f)
			break;
		const vec2 Dir = direction(Center + (i % 2 ? Offset : -Offset));
		int Bounce = 0;
		const float Miss = Try(Env, Path, Dir, Delay, Bounce);
		// leave room for the prediction being a bit off
		if(Miss < 0.0f || Miss > CCharacterCore::PhysicalSize() * 0.85f)
			continue;
		if(Bounce < BestBounce || (Bounce == BestBounce && Miss < BestMiss))
		{
			BestBounce = Bounce;
			BestMiss = Miss;
			Target = Dir;
		}
	}
	return BestBounce <= MAX_BOUNCES;
}
