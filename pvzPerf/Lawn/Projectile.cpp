#include <climits>
#include "Board.h"
#include "Plant.h"
#include "Zombie.h"
#include "ZombieFlags.h"
#include "Cutscene.h"
#include "Projectile.h"
#include "PlantFlags.h"
#include "LawnApp.h"
#include "Resources.h"
#include "GameConstants.h"
#include "Sexy.TodLib/TodFoley.h"
#include "Sexy.TodLib/TodDebug.h"
#include "Sexy.TodLib/Reanimator.h"
#include "Sexy.TodLib/Attachment.h"
#include "Sexy.TodLib/EffectSystem.h"
#include "ProjectileResources.h"
#include "Sexy.TodLib/DefinitionImageRegion.h"
#include "Sexy.TodLib/generated/GeneratedDefinitions.h"
#include "graphics/RenderInterface.h"
#include "graphics/TextureSource.h"

namespace
{
constexpr float kStraightProjectileSpeed = 3.33f;
auto& gProjectileResources = GeneratedDefinitions::Projectiles;
static_assert((int)ProjectileType::NUM_PROJECTILES == 14);

std::int64_t ProjectileNow(const Projectile& projectile)
{
	const auto now = projectile.mBoard->mLevelTimeNs;
	if (now > INT64_MAX) throw std::overflow_error("projectile timestamp exceeds clock range");
	return static_cast<std::int64_t>(now);
}
// Between movement steps the native board updates torchwoods in plant slot order.
// Return the earliest projectile X at which another scan could convert this pea.
int CheckIntermediateTorchwoods(Projectile& pea, std::int64_t stepEndNs)
{
	int nextX = INT_MAX;
	const Rect hitBox = pea.GetProjectileRect();
	Plant* plant = nullptr;
	while (pea.mBoard->IteratePlants(plant))
	{
		if (plant->mSeedType != SeedType::SEED_TORCHWOOD || plant->mRow != pea.mRow ||
			plant->mPlantCol == pea.mHitTorchwoodGridX || !plant->IsInPlay() ||
			plant->mIsAsleep || plant->mSquished || plant->mOnBungeeState != PlantOnBungeeState::NOT_ON_BUNGEE)
			continue;

		const Rect torch = plant->GetPlantAttackRect(PlantWeapon::WEAPON_PRIMARY);
		const int gap = torch.mX + 10 - (hitBox.mX + hitBox.mWidth);
		if (gap > 0)
			nextX = std::min(nextX, static_cast<int>(pea.mX) + gap);
		else if (GetRectOverlap(torch, hitBox) >= 10)
		{
			if (pea.mProjectileType == ProjectileType::PROJECTILE_SNOWPEA)
			{
				pea.ConvertToFireball(plant->mPlantCol, stepEndNs);
				return INT_MAX;
			}
			pea.ConvertToSnowPea(plant->mPlantCol);
			nextX = pea.mX;
		}
	}
	return nextX;
}

int StarTurnAge(const Board& board)
{
	return board.mBackground == BackgroundType::BACKGROUND_3_POOL || board.mBackground == BackgroundType::BACKGROUND_4_FOG ? 56 : 64;
}
double ProjectileAge(const Projectile& projectile)
{
	return static_cast<double>(ReanimClock::Subtract(ProjectileNow(projectile), projectile.mCreationTimeNs)) /
		10'000'000.0;
}
}

void ProjectileLoadResources()
{
	GeneratedDefinitions::LoadProjectileImages();
}

void ProjectileFreeResources()
{
	GeneratedDefinitions::ReleaseProjectileImages();
}

static ProjectileDefinition gProjectileDefinition[] = {  //0x69F1C0
	{ ProjectileType::PROJECTILE_PEA,           20  },
	{ ProjectileType::PROJECTILE_SNOWPEA,       20  },
	{ ProjectileType::PROJECTILE_CABBAGE,       40  },
	{ ProjectileType::PROJECTILE_MELON,         80  },
	{ ProjectileType::PROJECTILE_PUFF,          20  },
	{ ProjectileType::PROJECTILE_WINTERMELON,   80  },
	{ ProjectileType::PROJECTILE_FIREBALL,      40  },
	{ ProjectileType::PROJECTILE_STAR,          40  },
	{ ProjectileType::PROJECTILE_SPIKE,         1   },
	{ ProjectileType::PROJECTILE_BASKETBALL,    75  },
	{ ProjectileType::PROJECTILE_KERNEL,        20  },
	{ ProjectileType::PROJECTILE_COBBIG,        300 },
	{ ProjectileType::PROJECTILE_BUTTER,        40  },
	{ ProjectileType::PROJECTILE_ZOMBIE_PEA,    20  }
};

Projectile::Projectile()
{
}

Projectile::~Projectile()
{
	AttachmentDie(mAttachmentID);
}

//0x46C730
void Projectile::ProjectileInitialize(int theX, int theY, BoardDrawPlacement thePlacement, int theRow, ProjectileType theProjectileType)
{
	int aGridX = mBoard->PixelToGridXKeepOnBoard(theX, theY);
	mProjectileType = theProjectileType;
	mPosX = theX;
	mPosY = theY;
	mPosZ = 0.0f;
	mVelX = kStraightProjectileSpeed;
	mVelY = 0.0f;
	mVelZ = 0.0f;
	mAccZ = 0.0f;
	mShadowY = mBoard->GridToPixelY(aGridX, theRow) + 67.0f;
	mHitTorchwoodGridX = -1;
	mMotionType = ProjectileMotion::MOTION_STRAIGHT;
	mRow = theRow;
	mCobTargetX = 0.0f;
	mDamageRangeFlags = 0;
	mDead = false;
	mAttachmentID = AttachmentID::ATTACHMENTID_NULL;
	mCobTargetRow = 0;
	mTargetZombieID = ZombieID::ZOMBIEID_NULL;
	mOnHighGround = mBoard->mGridSquareType[aGridX][theRow] == GridSquareType::GRIDSQUARE_HIGH_GROUND;
	// Raise the initial shadow on the left roof slope.
	if (mBoard->StageHasRoof() && theX < 480)
	{
		mShadowY -= 12.0f;
	}
	SetDrawPlacement(thePlacement);
	mRotation = 0.0f;
	mRotationSpeed = 0.0f;
	mWidth = mProjectileType == ProjectileType::PROJECTILE_COBBIG ?
		gProjectileResources.mProjectiles[mProjectileType].mSource.mWidth : 40;
	mHeight = mProjectileType == ProjectileType::PROJECTILE_COBBIG ?
		gProjectileResources.mProjectiles[mProjectileType].mSource.mHeight : 40;

	// B 形态 -> 常量表 kProjInitRows（原 9 支链合并；行序 = ProjectileType 枚举序
	// 0..13，NUM_PROJECTILES 锚定）。mSpeedLo/mSpeedHi 双 0 槽 = 原链不改角速度
	// （亦不消耗 RNG）；FIREBALL 断言在表外，COBBIG 尺寸来自编译后的源矩形；零槽 =
	// 原链不匹配。
	static constexpr struct {
		float mRotation;            // 初始角（mRandomRot 时忽略）
		float mSpeedLo;             // 角速度区间；双 0 = 不赋值
		float mSpeedHi;
		float mShadowDY;            // mShadowY 修正；0 = 不修正
		ParticleEffect mTrail;      // 附加尾迹粒子；PARTICLE_NONE = 无
		float mTrailOffX;
		float mTrailOffY;
		bool mRandomRot;            // 初始角随机取 [0,2PI)
		bool mFlipSpeed;            // 50% 概率角速度取反
	} kProjInitRows[(int)ProjectileType::NUM_PROJECTILES] = {
		{ 0.0f,              0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 0 PEA
		{ 0.0f,              0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_SNOWPEA_TRAIL, 8.0f, 13.0f, false, false },  // 1 SNOWPEA
		{ (float)(-7 * PI / 25), -0.08f, -0.02f,  0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 2 CABBAGE
		{ (float)(-2 * PI / 5),  -0.08f, -0.02f,  0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 3 MELON
		{ 0.0f,              0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_PUFFSHROOM_TRAIL, 13.0f, 13.0f, false, false },  // 4 PUFF
		{ (float)(-2 * PI / 5),  -0.08f, -0.02f,  0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 5 WINTERMELON
		{ 0.0f,              0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 6 FIREBALL
		{ 0.0f,              0.05f,  0.1f,  15.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, true  },  // 7 STAR
		{ 0.0f,              0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 8 SPIKE
		{ 0.0f,              0.05f,  0.1f,   0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, true,  false },  // 9 BASKETBALL
		{ 0.0f,             -0.2f,  -0.08f,  0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 10 KERNEL
		{ (float)(PI / 2),   0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 11 COBBIG
		{ (float)(-7 * PI / 25), -0.08f, -0.02f,  0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 12 BUTTER
		{ 0.0f,              0.0f,   0.0f,   0.0f, ParticleEffect::PARTICLE_NONE,       0.0f,  0.0f, false, false },  // 13 ZOMBIE_PEA
	};
	static_assert(sizeof(kProjInitRows) / sizeof(kProjInitRows[0]) == (int)ProjectileType::NUM_PROJECTILES,
		"kProjInitRows 槽位须与 ProjectileType 枚举同步");

	if ((unsigned)mProjectileType < sizeof(kProjInitRows) / sizeof(kProjInitRows[0]))
	{
		const auto& aRow = kProjInitRows[(int)mProjectileType];
		mRotation = aRow.mRandomRot ? RandRangeFloat(0.0f, 2 * PI) : aRow.mRotation;
		if (aRow.mSpeedLo != 0.0f || aRow.mSpeedHi != 0.0f)
		{
			mRotationSpeed = RandRangeFloat(aRow.mSpeedLo, aRow.mSpeedHi);
			if (aRow.mFlipSpeed && Rand(2) == 0)
			{
				mRotationSpeed = -mRotationSpeed;
			}
		}
		if (aRow.mShadowDY != 0.0f)
		{
			mShadowY += aRow.mShadowDY;
		}
		if (aRow.mTrail != ParticleEffect::PARTICLE_NONE)
		{
			TodParticleSystem* aParticle = mApp->AddTodParticle(mPosX + aRow.mTrailOffX, mPosY + aRow.mTrailOffY, BoardDrawPlacement::OnScreen(ScreenDrawPass::LawnTop, 1), aRow.mTrail, static_cast<std::int64_t>(mBoard->mLevelTimeNs));
			AttachParticle(mAttachmentID, aParticle, aRow.mTrailOffX, aRow.mTrailOffY);
		}
	}

	// 表外特例：FIREBALL 不应经 ProjectileInitialize 产生（原链内联断言）
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		TOD_ASSERT(false);
	}

	mCreationTimeNs = ProjectileNow(*this);
	mX = (int)mPosX;
	mY = (int)mPosY;
}

//0x46CAA0
Plant* Projectile::FindCollisionTargetPlant()
{
	Rect aProjectileRect = GetProjectileRect();

	Plant* aPlant = nullptr;
	while (mBoard->IteratePlants(aPlant))
	{
		if (aPlant->mRow != mRow)
			continue;

		if (mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
		{
			// 矮个名单 → PlantFlags::Short 位（2026-10-04 收编进类型标志字表
			// kPlantFlags 单一真相；原链裸 mSeedType 判定——模仿者不在名单
			// =同语义；改版加低矮植物 = PlantFlags.h 表行加位）。
			if ((PlantFlagsOf(aPlant->mSeedType) & PlantFlags::Short) != 0)
				continue;
		}

		Rect aPlantRect = aPlant->GetPlantRect();
		if (GetRectOverlap(aProjectileRect, aPlantRect) > 8)
		{
			if (mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
			{
				return mBoard->GetTopPlantAt(aPlant->mPlantCol, aPlant->mRow, PlantPriority::TOPPLANT_EATING_ORDER);
			}
			else
			{
				return mBoard->GetTopPlantAt(aPlant->mPlantCol, aPlant->mRow, PlantPriority::TOPPLANT_CATAPULT_ORDER);
			}
		}
	}

	return nullptr;
}

//0x46CC30
bool Projectile::PeaAboutToHitTorchwood()
{
	if (mMotionType != ProjectileMotion::MOTION_STRAIGHT)
		return false;

	if (mProjectileType != ProjectileType::PROJECTILE_PEA && mProjectileType != ProjectileType::PROJECTILE_SNOWPEA)
		return false;

	// 格桶链枚举（2026-10-03 第二批）：原为全池扫同行找火炬
	// （mSeedType==TORCHWOOD && mRow==mRow && !NotOnGround &&
	// mHitTorchwoodGridX!=mPlantCol + 矩形相交>10）——行过滤改本行
	// 9 格×4 层链全成员（含影子株=原池可见集），其余条件逐字保留：
	// 类型判定裸 mSeedType（模仿者火炬不认=原语义，4 层都查、判类型）。
	// 布尔结果，次序无关；火炬无玉米炮式双格注册，无去重问题。
	for (int aCol = 0; aCol < MAX_GRID_SIZE_X; aCol++)
	{
		for (int aLayer = 0; aLayer < PLANT_CELL_COUNT; aLayer++)
		{
            Plant* aPlant = mBoard->GetCellPlant(mRow, aCol, aLayer);
            while (aPlant != nullptr)
            {
                if (aPlant->mSeedType == SeedType::SEED_TORCHWOOD && !aPlant->NotOnGround() && mHitTorchwoodGridX != aPlant->mPlantCol)
                {
                    Rect aPlantAttackRect = aPlant->GetPlantAttackRect(PlantWeapon::WEAPON_PRIMARY);
                    Rect aProjectileRect = GetProjectileRect();
                    aProjectileRect.mX += 40;

                    if (GetRectOverlap(aPlantAttackRect, aProjectileRect) > 10)
                    {
                        return true;
                    }
                }
                aPlant = mBoard->NextCellPlant(aPlant, aCol);
            }
		}
	}

	return false;
}

//0x46CD40
Zombie* Projectile::FindCollisionTarget(double ageTicks)
{
	if (PeaAboutToHitTorchwood())  // ������桱��ԭ������δ����������ڲ���о�������
		return nullptr;

	Rect aProjectileRect = GetProjectileRect();
	Zombie* aBestZombie = nullptr;
	int aMinX = 0;

	Zombie* aZombie = nullptr;
	// 行段路径（2026-10-04 用户方案）：行段∪Boss 按槽位归并 = 原
	// (Boss||row==mRow) 过滤集的升序全序，评估序与全池扫逐字一致，
	// 主体链零改动
	while (mBoard->IterateZombiesInRow(mRow, aZombie))
	{
		if (aZombie->EffectedByDamage((unsigned int)mDamageRangeFlags))
		{
			if (aZombie->mZombiePhase == ZombiePhase::PHASE_SNORKEL_WALKING_IN_POOL && mPosZ <= 45.0f)
			{
				continue;
			}

			if (mProjectileType == ProjectileType::PROJECTILE_STAR && aZombie->mZombieType == ZombieType::ZOMBIE_DIGGER &&
				mVelX >= 0.0f && ageTicks < 25)
			{
				continue;
			}

			Rect aZombieRect = aZombie->GetZombieRect();
			if (GetRectOverlap(aProjectileRect, aZombieRect) >= 0)
			{
				const int aZombieX = static_cast<int>(aZombie->mX);
				if (aBestZombie == nullptr || aZombieX < aMinX)
				{
					aBestZombie = aZombie;
					aMinX = aZombieX;
				}
			}
		}
	}

	return aBestZombie;
}

//0x46CE80
void Projectile::CheckForCollision(std::int64_t ageNs)
{
	const double ageTicks = static_cast<double>(ageNs) / 10'000'000;
	if (mMotionType == ProjectileMotion::MOTION_PUFF && ageTicks >= 75)
	{
		Die();
		return;
	}

	if (mPosX > WIDE_BOARD_WIDTH || mPosX + mWidth < 0.0f)
	{
		Die();
		return;
	}

	if (mProjectileType == ProjectileType::PROJECTILE_STAR && (mPosY > 600.0f || mPosY < 40.0f))
	{
		Die();
		return;
	}

	if ((mProjectileType == ProjectileType::PROJECTILE_PEA || mProjectileType == ProjectileType::PROJECTILE_STAR) && static_cast<double>(mShadowY) - mPosY > 90.0)
	{
		return;
	}

	if (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER)
	{
		return;
	}

	if (mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
	{
		Plant* aPlant = FindCollisionTargetPlant();
		if (aPlant)
		{
			const auto impactTimeNs = ReanimClock::Add(mCreationTimeNs, ageNs);
			const ProjectileDefinition& aProjectileDef = GetProjectileDef();
			aPlant->mPlantHealth -= aProjectileDef.mDamage;
			aPlant->mEatenFlashEndTimeNs = std::max(aPlant->mEatenFlashEndTimeNs, ReanimClock::Add(impactTimeNs, 250'000'000));

			mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
			mApp->AddTodParticle(mPosX - 3.0f, mPosY + 17.0f, mDrawPlacement.Position().Shifted(1), ParticleEffect::PARTICLE_PEA_SPLAT, impactTimeNs);
			Die();
		}
		return;
	}

	if (mProjectileType != PROJECTILE_SPIKE)
		CheckZombieContact(ageNs);
}

void Projectile::CheckZombieContact(std::int64_t ageNs)
{
	Zombie* aZombie = FindCollisionTarget(static_cast<double>(ageNs) / 10'000'000);
	if (aZombie)
	{
		if (aZombie->mOnHighGround && CantHitHighGround())
		{
			return;
		}

		DoImpact(aZombie, ReanimClock::Add(mCreationTimeNs, ageNs));
	}
}

//0x46D090
bool Projectile::CantHitHighGround()
{
	if (mMotionType == ProjectileMotion::MOTION_BACKWARDS || mMotionType == ProjectileMotion::MOTION_HOMING)
		return false;

	return (
		mProjectileType == ProjectileType::PROJECTILE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		mProjectileType == ProjectileType::PROJECTILE_STAR ||
		mProjectileType == ProjectileType::PROJECTILE_PUFF ||
		mProjectileType == ProjectileType::PROJECTILE_FIREBALL
		) && !mOnHighGround;
}

//0x46D0D0
void Projectile::CheckForHighGround()
{
	float aShadowDelta = mShadowY - mPosY;

	if (mProjectileType == ProjectileType::PROJECTILE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		mProjectileType == ProjectileType::PROJECTILE_FIREBALL ||
		mProjectileType == ProjectileType::PROJECTILE_SPIKE ||
		mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		if (aShadowDelta < 28.0f)
		{
			DoImpact(nullptr);
			return;
		}
	}

	if (mProjectileType == ProjectileType::PROJECTILE_PUFF && aShadowDelta < 0.0f)
	{
		DoImpact(nullptr);
		return;
	}

	if (mProjectileType == ProjectileType::PROJECTILE_STAR && aShadowDelta < 23.0f)
	{
		DoImpact(nullptr);
		return;
	}

	if (CantHitHighGround())
	{
		const int aGridX = mBoard->PixelToGridXKeepOnBoard(static_cast<int>(mPosX) + 30, mPosY);
		if (mBoard->mGridSquareType[aGridX][mRow] == GridSquareType::GRIDSQUARE_HIGH_GROUND)
		{
			DoImpact(nullptr);
		}
	}
}

//0x46D1F0
bool Projectile::IsSplashDamage(Zombie* theZombie)
{
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && theZombie && theZombie->IsFireResistant())
		return false;

	return
		mProjectileType == ProjectileType::PROJECTILE_MELON ||
		mProjectileType == ProjectileType::PROJECTILE_WINTERMELON ||
		mProjectileType == ProjectileType::PROJECTILE_FIREBALL;
}

//0x46D230
unsigned int Projectile::GetDamageFlags(Zombie* theZombie)
{
	unsigned int aDamageFlags = 0U;

	if (IsSplashDamage(theZombie))
	{
		SetBit(aDamageFlags, (int)DamageFlags::DAMAGE_HITS_SHIELD_AND_BODY, true);
	}
	else if (mMotionType == ProjectileMotion::MOTION_LOBBED || mMotionType == ProjectileMotion::MOTION_BACKWARDS)
	{
		SetBit(aDamageFlags, (int)DamageFlags::DAMAGE_BYPASSES_SHIELD, true);
	}
	else if (mMotionType == ProjectileMotion::MOTION_STAR && mVelX < 0.0f)
	{
		SetBit(aDamageFlags, (int)DamageFlags::DAMAGE_BYPASSES_SHIELD, true);
	}

	if (mProjectileType == ProjectileType::PROJECTILE_SNOWPEA || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
	{
		SetBit(aDamageFlags, (int)DamageFlags::DAMAGE_FREEZE, true);
	}

	return aDamageFlags;
}

//0x46D2B0
bool Projectile::IsZombieHitBySplash(Zombie* theZombie, const Rect& theSplashRect)
{
	if (theZombie->mDead)
		return false;

	const bool isFireball = mProjectileType == ProjectileType::PROJECTILE_FIREBALL;
	const int aRowRadius = isFireball ? 0 : 1;
	if (!(ZombieFlagsOf(theZombie->mZombieType) & ZombieFlags::Boss) &&
		(theZombie->mRow < mRow - aRowRadius || theZombie->mRow > mRow + aRowRadius))
		return false;

	if (isFireball && theZombie->IsFireResistant())
		return false;

	return theZombie->EffectedByDamage((unsigned int)mDamageRangeFlags) &&
		GetRectOverlap(theSplashRect, theZombie->GetZombieRect()) >= 0;
}

//0x46D390
void Projectile::DoSplashDamage(Zombie* theZombie, std::int64_t impactTimeNs)
{
	const ProjectileDefinition& aProjectileDef = GetProjectileDef();

	int aZombiesGetSplashed = 0;
	Zombie* aZombie = nullptr;
	// Fireballs splash their own row. The row iterator also visits the boss.
	const bool isFireball = mProjectileType == ProjectileType::PROJECTILE_FIREBALL;
	Rect aSplashRect = GetProjectileRect();
	if (isFireball)
		aSplashRect.mWidth = 100;
	const int rowRadius = isFireball ? 0 : 1;
	while (mBoard->IterateZombiesInRowRange(mRow - rowRadius, mRow + rowRadius, aZombie))
	{
		if (aZombie != theZombie && IsZombieHitBySplash(aZombie, aSplashRect))
		{
			aZombiesGetSplashed++;
		}
	}

	int aOriginalDamage = aProjectileDef.mDamage;
	int aSplashDamage = aProjectileDef.mDamage / 3;
	int aMaxSplashDamageAmount = aOriginalDamage * 7;
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		aMaxSplashDamageAmount = aOriginalDamage;
	}
	int aSplashDamageAmount = aSplashDamage * aZombiesGetSplashed;
	if (aSplashDamageAmount > aMaxSplashDamageAmount)
	{
		//aSplashDamage *= aMaxSplashDamageAmount / aSplashDamage;
		aSplashDamage = aOriginalDamage * aMaxSplashDamageAmount / (aSplashDamageAmount * 3);
		aSplashDamage = std::max(aSplashDamage, 1);
	}

	const auto visualTimeNs = mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs;
	const auto animationTimeNs = mBoard->AnimationTimeDomain() == ReanimTimeDomain::Battle ? impactTimeNs : visualTimeNs;
	aZombie = nullptr;
	// Fire-resistant zombies are excluded by IsZombieHitBySplash.
	const unsigned int splashFlags = GetDamageFlags(nullptr);
	// Damage and its side effects follow pool slot order across all affected rows.
	while (isFireball ? mBoard->IterateZombiesInRow(mRow, aZombie) : mBoard->IterateZombies(aZombie))
	{
		if (IsZombieHitBySplash(aZombie, aSplashRect))
		{
			const int damage = aZombie == theZombie ? aOriginalDamage : aSplashDamage;
			aZombie->TakeDamage(impactTimeNs, visualTimeNs, animationTimeNs, damage, splashFlags);
		}
	}
}

//0x46D490
// GOTY @Patoke: 0x471B41
void Projectile::UpdateLobMotion(float motionTicks, std::int64_t ageNs)
{
	if (mProjectileType == ProjectileType::PROJECTILE_COBBIG && mPosZ < -700.0f)
	{
		mVelZ = 8.0f;
		mRow = mCobTargetRow;
		mPosX = mCobTargetX;
		const int column = mBoard->PixelToGridXKeepOnBoard(mCobTargetX, 0);
		mPosY = mBoard->GridToPixelY(column, mCobTargetRow);
		mShadowY = mPosY + 67.0f;
		mRotation = -PI / 2;
	}

	mVelZ += mAccZ * motionTicks;
	if (mApp->mGameMode == GameMode::GAMEMODE_LIMBO_HIGH_GRAVITY)
		mVelZ += mAccZ * motionTicks;
	mPosX += mVelX * motionTicks;
	mPosY += mVelY * motionTicks;
	mPosZ += mVelZ * motionTicks;

	const bool isRising = mVelZ < 0.0f;
	if (isRising && (mProjectileType == ProjectileType::PROJECTILE_BASKETBALL || mProjectileType == ProjectileType::PROJECTILE_COBBIG))
	{
		return;
	}
	if (ageNs > 200'000'000)
	{
		if (isRising)
		{
			return;
		}

		float aMinCollisionZ = 0.0f;

		// B 形态 -> 常量表 kProjMinCollisionZ（原 5 支链合并；行序 =
		// ProjectileType 枚举序 0..13，NUM_PROJECTILES 锚定；0 槽 = 原默认 0）
		static constexpr float kProjMinCollisionZ[(int)ProjectileType::NUM_PROJECTILES] = {
			0.0f,    // 0 PEA（原默认）
			0.0f,    // 1 SNOWPEA（原默认）
			-30.0f,  // 2 CABBAGE
			-35.0f,  // 3 MELON
			0.0f,    // 4 PUFF（原默认）
			-35.0f,  // 5 WINTERMELON（共体）
			0.0f,    // 6 FIREBALL（原默认）
			0.0f,    // 7 STAR（原默认）
			0.0f,    // 8 SPIKE（原默认）
			60.0f,   // 9 BASKETBALL
			-30.0f,  // 10 KERNEL（共体）
			-60.0f,  // 11 COBBIG
			-32.0f,  // 12 BUTTER
			0.0f,    // 13 ZOMBIE_PEA（原默认）
		};
		static_assert(sizeof(kProjMinCollisionZ) / sizeof(kProjMinCollisionZ[0]) == (int)ProjectileType::NUM_PROJECTILES,
			"kProjMinCollisionZ 槽位须与 ProjectileType 枚举同步");

		if ((unsigned)mProjectileType < sizeof(kProjMinCollisionZ) / sizeof(kProjMinCollisionZ[0]))
		{
			aMinCollisionZ = kProjMinCollisionZ[(int)mProjectileType];
		}
		if (mBoard->mPlantRow[mRow] == PlantRowType::PLANTROW_POOL)
		{
			aMinCollisionZ += 40.0f;
		}

		if (mPosZ <= aMinCollisionZ)
		{
			return;
		}
	}

	Plant* aPlant = nullptr;
	Zombie* aZombie = nullptr;
	if (mProjectileType == ProjectileType::PROJECTILE_BASKETBALL || mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
	{
		aPlant = FindCollisionTargetPlant();
	}
	else
	{
		aZombie = FindCollisionTarget(static_cast<double>(ageNs) / 10'000'000);
	}

	float aGroundZ = 80.0f;
	if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		aGroundZ = -40.0f;
	}
	bool hitGround = mPosZ > aGroundZ;
	if (aZombie == nullptr && aPlant == nullptr && !hitGround)
	{
		return;
	}

	const auto impactTimeNs = ReanimClock::Add(mCreationTimeNs, ageNs);
	if (aPlant)
	{
		Plant* aUmbrellaPlant = mBoard->FindUmbrellaPlant(aPlant->mPlantCol, aPlant->mRow);
		if (aUmbrellaPlant)
		{
			if (aUmbrellaPlant->mState == PlantState::STATE_UMBRELLA_REFLECTING)
			{
				mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
				auto aPlacement = BoardDrawPlacement::OnScreen(ScreenDrawPass::LawnTop, 2);
				mApp->AddTodParticle(mPosX + 20.0f, mPosY + 20.0f, aPlacement, ParticleEffect::PARTICLE_UMBRELLA_REFLECT, impactTimeNs);
				Die();
			}
			else if (aUmbrellaPlant->mState != PlantState::STATE_UMBRELLA_TRIGGERED)
			{
				mApp->PlayFoley(FoleyType::FOLEY_UMBRELLA);
				aUmbrellaPlant->DoSpecial(impactTimeNs, mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs, (mBoard->AnimationTimeDomain() == ReanimTimeDomain::Battle ? impactTimeNs : mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs));
			}
		}
		else
		{
			aPlant->mPlantHealth -= GetProjectileDef().mDamage;
			aPlant->mEatenFlashEndTimeNs = std::max(aPlant->mEatenFlashEndTimeNs, impactTimeNs + 250'000'000);
			mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
			Die();
		}
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		mBoard->KillAllZombiesInRadius(mRow, mPosX + 80, mPosY + 40, 115, 1, true, mDamageRangeFlags);
		DoImpact(nullptr, impactTimeNs);
	}
	else
	{
		DoImpact(aZombie, impactTimeNs);
	}
}

namespace
{
// Projectile::UpdateNormalMotion 分发表：表内匿名 lambda = 原 case 体逐句迁移；
// default（STRAIGHT/LOBBED/PUFF 直进）具名并被缺槽/越界复用。
using ProjMotionFn = void (*)(Projectile&, float, double);

// 原 else（无 case 的 0/1/5 型与表外值共用）
void ProjMotionDefault(Projectile& p, float ticks, double)
{
	p.mPosX += kStraightProjectileSpeed * ticks;
}

void UpdateHomingMotion(Projectile& p, float ticks, double ageTicks)
{
    Zombie* aZombie = p.mBoard->ZombieTryToGet(p.mTargetZombieID);
    if (aZombie && aZombie->EffectedByDamage((unsigned int)p.mDamageRangeFlags))
    {
        Rect aZombieRect = aZombie->GetZombieRect();
        SexyVector2 aTargetCenter(aZombie->ZombieTargetLeadX(static_cast<std::int64_t>(p.mBoard->mLevelTimeNs), 0.0f), aZombieRect.mY + aZombieRect.mHeight / 2);
        SexyVector2 aProjectileCenter(p.mPosX + p.mWidth / 2, p.mPosY + p.mHeight / 2);
        const SexyVector2 toTarget = (aTargetCenter - aProjectileCenter).Normalize();
        SexyVector2 motion(p.mVelX, p.mVelY);
        motion += toTarget * (0.001f * static_cast<float>(ageTicks) * ticks);
        motion = motion.Normalize() * 2.0f;
        p.mVelX = motion.x;
        p.mVelY = motion.y;
        p.mRotation = -atan2(p.mVelY, p.mVelX);
    }

    p.mPosY += p.mVelY * ticks;
    p.mPosX += p.mVelX * ticks;
    p.mShadowY += p.mVelY * ticks;
    p.mRow = p.mBoard->PixelToGridYKeepOnBoard(p.mPosX, p.mPosY);
}

// Indexed by ProjectileMotion.
constexpr ProjMotionFn kProjMotionCases[] = {
    &ProjMotionDefault,  // 0 MOTION_STRAIGHT（原 else）
    &ProjMotionDefault,  // 1 MOTION_LOBBED（原 else）
    // 原 case MOTION_THREEPEATER
    [](Projectile& p, float ticks, double)
    {
        p.mPosX += p.mVelX * ticks;
        p.mPosY += p.mVelY * ticks;
        p.mVelY *= std::max(0.0f, 1.0f - 0.03f * ticks);
        p.mShadowY += p.mVelY * ticks;
    },  // 2 MOTION_THREEPEATER
    // 原 case MOTION_BEE
    [](Projectile& p, float ticks, double ageTicks)
    {
        if (ageTicks < 60)
            p.mPosY -= 0.5f * ticks;
        p.mPosX += p.mVelX * ticks;
    },  // 3 MOTION_BEE
    // 原 case MOTION_BEE_BACKWARDS
    [](Projectile& p, float ticks, double ageTicks)
    {
        if (ageTicks < 60)
            p.mPosY -= 0.5f * ticks;
        p.mPosX -= std::fabs(p.mVelX) * ticks;
    },  // 4 MOTION_BEE_BACKWARDS
    &ProjMotionDefault,  // 5 MOTION_PUFF（原 else）
    // 原 case MOTION_BACKWARDS
    [](Projectile& p, float ticks, double)
    {
        p.mPosX -= std::fabs(p.mVelX) * ticks;
    },  // 6 MOTION_BACKWARDS
    // 原 case MOTION_STAR
    [](Projectile& p, float ticks, double ageTicks)
    {
        const double turnAge = StarTurnAge(*p.mBoard);
        const double step = ticks;
        const double straightTicks = std::clamp(ageTicks - turnAge, 0.0, step);
        const float starTicks = static_cast<float>(step - straightTicks);
        p.mPosX += p.mVelX * starTicks;
        p.mPosY += p.mVelY * starTicks;
        p.mShadowY += p.mVelY * starTicks;
        if (starTicks > 0.0f && p.mVelY != 0.0f)
            p.mRow = p.mBoard->PixelToGridYKeepOnBoard(p.mPosX, p.mPosY);

        if (straightTicks > 0.0)
        {
            p.mMotionType = ProjectileMotion::MOTION_STRAIGHT;
            p.mPosX += kStraightProjectileSpeed * static_cast<float>(straightTicks);
        }
    },  // 7 MOTION_STAR
    // 原 case MOTION_FLOAT_OVER
    [](Projectile& p, float ticks, double)
    {
        if (p.mVelZ < 0.0f)
        {
            p.mVelZ += 0.002f * ticks;
            p.mVelZ = std::min(p.mVelZ, 0.0f);
            p.mPosY += p.mVelZ * ticks;
            p.mRotation = 0.3f - 0.7f * p.mVelZ * PI * 0.25f;
        }
        p.mPosX += 0.4f * ticks;
    },  // 8 MOTION_FLOAT_OVER
    &UpdateHomingMotion,  // 9 MOTION_HOMING
};
static_assert(sizeof(kProjMotionCases) / sizeof(kProjMotionCases[0]) ==
    (int)ProjectileMotion::MOTION_HOMING + 1, "kProjMotionCases 槽位数须与 ProjectileMotion 枚举同步");

}  // namespace

//0x46D890
void Projectile::UpdateNormalMotion(float motionTicks, std::int64_t ageNs)
{
    const double ageTicks = static_cast<double>(ageNs) / 10'000'000;
    const float startX = mPosX, startY = mPosY, startShadowY = mShadowY;
    const unsigned aMotionIndex = static_cast<unsigned>(mMotionType);
    if (aMotionIndex <= static_cast<unsigned>(ProjectileMotion::MOTION_HOMING))
    {
        kProjMotionCases[aMotionIndex](*this, motionTicks, ageTicks);
    }
    else
    {
        ProjMotionDefault(*this, motionTicks, ageTicks);
    }

	if (mApp->mGameMode == GameMode::GAMEMODE_LIMBO_HIGH_GRAVITY)
	{
		mVelZ += (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER ? 0.004f : 0.2f) * motionTicks;
		mPosY += mVelZ * motionTicks;
	}

	if (mProjectileType != ProjectileType::PROJECTILE_SPIKE || mMotionType == ProjectileMotion::MOTION_HOMING)
	{
		CheckForCollision(ageNs);
		CheckForHighGround();
		return;
	}

	// Resolve spike contacts on legacy tick boundaries within this movement step.
	constexpr std::int64_t tick = 10'000'000;
	const auto age = ProjectileNow(*this) - mCreationTimeNs;
	const auto startAge = std::max<std::int64_t>(0, age - static_cast<std::int64_t>(Sexy::gUpdateIntervalNs));
	const float endX = mPosX, endY = mPosY, endShadowY = mShadowY;
	for (auto i = startAge / tick + 1; i <= age / tick && !mDead; ++i)
	{
		const float t = static_cast<float>(i * tick - startAge) / static_cast<float>(age - startAge);
		mPosX = std::lerp(startX, endX, t);
		mPosY = std::lerp(startY, endY, t);
		mShadowY = std::lerp(startShadowY, endShadowY, t);
		CheckForCollision(i * tick);
		if (!mDead)
			CheckForHighGround();
		// The hit box advances after collision tests at each 10 ms boundary.
		mX = static_cast<int>(mPosX);
		mY = static_cast<int>(static_cast<double>(mPosY) + mPosZ);
	}
	mPosX = endX;
	mPosY = endY;
	mShadowY = endShadowY;
}

//0x46DC70
void Projectile::UpdateMotion(float motionTicks, std::int64_t ageNs)
{
	const int oldRow = mRow;
	const float oldRoofY = mBoard->GetPosYBasedOnRow(mPosX, oldRow);
	if (mMotionType == ProjectileMotion::MOTION_LOBBED)
	{
		UpdateLobMotion(motionTicks, ageNs);
	}
	else
	{
		UpdateNormalMotion(motionTicks, ageNs);
	}

	const float roofDelta = mBoard->GetPosYBasedOnRow(mPosX, oldRow) - oldRoofY;
	if (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER)
		mPosY += roofDelta;
	if (mMotionType == ProjectileMotion::MOTION_LOBBED)
	{
		mPosY += roofDelta;
		mPosZ -= roofDelta;
	}
	mShadowY += roofDelta;

	if (mProjectileType != PROJECTILE_SPIKE || mMotionType == MOTION_LOBBED || mMotionType == MOTION_HOMING)
	{
		mX = static_cast<int>(mPosX);
		mY = static_cast<int>(static_cast<double>(mPosY) + mPosZ);
	}
}

//0x46DD30
void Projectile::PlayImpactSound(Zombie* theZombie)
{
	bool aPlayHelmSound = true;
	bool aPlaySplatSound = true;
	if (mProjectileType == ProjectileType::PROJECTILE_KERNEL)
	{
		mApp->PlayFoley(FoleyType::FOLEY_KERNEL_SPLAT);
		aPlayHelmSound = false;
		aPlaySplatSound = false;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_BUTTER)
	{
		mApp->PlayFoley(FoleyType::FOLEY_BUTTER);
		aPlaySplatSound = false;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && IsSplashDamage(theZombie))
	{
		mApp->PlayFoley(FoleyType::FOLEY_IGNITE);
		aPlayHelmSound = false;
		aPlaySplatSound = false;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_MELON || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
	{
		mApp->PlayFoley(FoleyType::FOLEY_MELONIMPACT);
		aPlaySplatSound = false;
	}

	if (aPlayHelmSound && theZombie)
	{
		if (theZombie->mHelmType == HELMTYPE_PAIL)
		{
			mApp->PlayFoley(FoleyType::FOLEY_SHIELD_HIT);
			aPlaySplatSound = false;
		}
		else if (theZombie->mHelmType == HELMTYPE_TRAFFIC_CONE || theZombie->mHelmType == HELMTYPE_DIGGER || theZombie->mHelmType == HELMTYPE_FOOTBALL)
		{
			mApp->PlayFoley(FoleyType::FOLEY_PLASTIC_HIT);
		}
	}

	if (aPlaySplatSound)
	{
		mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
	}
}

//0x46E000
void Projectile::DoImpact(Zombie* theZombie)
{
	DoImpact(theZombie, ProjectileNow(*this));
}

void Projectile::DoImpact(Zombie* theZombie, std::int64_t impactTimeNs)
{
	PlayImpactSound(theZombie);

	if (IsSplashDamage(theZombie))
	{
		if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && theZombie)
		{
			if (theZombie->mIceTrapEndTimeNs > impactTimeNs)
				theZombie->RemoveIceTrap(impactTimeNs);
			theZombie->mChilledEndTimeNs = ReanimClock::Add(impactTimeNs, 10'000'000'000LL);
			theZombie->UpdateAnimSpeed(impactTimeNs);
		}

		DoSplashDamage(theZombie, impactTimeNs);
	}
	else if (theZombie)
	{
		unsigned int aDamageFlags = GetDamageFlags(theZombie);
		theZombie->TakeDamage(impactTimeNs, mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs, (mBoard->AnimationTimeDomain() == ReanimTimeDomain::Battle ? impactTimeNs : mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs), GetProjectileDef().mDamage, aDamageFlags);
	}

	const float motionTicks = mMotionType == ProjectileMotion::MOTION_LOBBED ? 1.0f : static_cast<float>(Sexy::gUpdateTicks);
	const float aLastPosX = mPosX - mVelX * motionTicks;
	const float aLastPosY = mPosY + mPosZ - (mVelY + mVelZ) * motionTicks;
	ParticleEffect aEffect = ParticleEffect::PARTICLE_NONE;

	float aSplatPosX = mPosX + 12.0f;
	float aSplatPosY = mPosY + 12.0f;

	// B 形态 -> 常量表 kProjSplatRows（原 10 支链中 6 支同构溅落合并；行序 =
	// ProjectileType 枚举序 0..13，NUM_PROJECTILES 锚定）。mFromLastPos = true
	// 时以 aLastPos 为基绝对改写（原 CABBAGE/BUTTER 支），否则以默认 aSplatPos
	// 为基做增量；NONE 槽 = 表外特例或原链不溅落。
	static constexpr struct { ParticleEffect mEffect; float mOffX; float mOffY; bool mFromLastPos; } kProjSplatRows[(int)ProjectileType::NUM_PROJECTILES] = {
		{ ParticleEffect::PARTICLE_PEA_SPLAT,      -15.0f,   0.0f, false },  // 0 PEA
		{ ParticleEffect::PARTICLE_SNOWPEA_SPLAT, -15.0f,   0.0f, false },  // 1 SNOWPEA
		{ ParticleEffect::PARTICLE_CABBAGE_SPLAT, -38.0f,  23.0f, true  },  // 2 CABBAGE
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 3 MELON（表外直加）
		{ ParticleEffect::PARTICLE_PUFF_SPLAT,    -20.0f,   0.0f, false },  // 4 PUFF
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 5 WINTERMELON（表外直加）
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 6 FIREBALL（表外加火苗）
		{ ParticleEffect::PARTICLE_STAR_SPLAT,     0.0f,   0.0f, false },  // 7 STAR
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 8 SPIKE（原链不匹配）
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 9 BASKETBALL（原链不匹配）
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 10 KERNEL（原链不匹配）
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 11 COBBIG（表外爆记）
		{ ParticleEffect::PARTICLE_BUTTER_SPLAT, -20.0f,  63.0f, true  },  // 12 BUTTER（ApplyButter 见表外）
		{ ParticleEffect::PARTICLE_NONE,           0.0f,   0.0f, false },  // 13 ZOMBIE_PEA（原链不匹配）
	};
	static_assert(sizeof(kProjSplatRows) / sizeof(kProjSplatRows[0]) == (int)ProjectileType::NUM_PROJECTILES,
		"kProjSplatRows 槽位须与 ProjectileType 枚举同步");

	if ((unsigned)mProjectileType < sizeof(kProjSplatRows) / sizeof(kProjSplatRows[0]))
	{
		const auto& aRow = kProjSplatRows[(int)mProjectileType];
		if (aRow.mEffect != ParticleEffect::PARTICLE_NONE)
		{
			aEffect = aRow.mEffect;
			if (aRow.mFromLastPos)
			{
				aSplatPosX = aLastPosX + aRow.mOffX;
				aSplatPosY = aLastPosY + aRow.mOffY;
			}
			else
			{
				aSplatPosX += aRow.mOffX;
				aSplatPosY += aRow.mOffY;
			}
		}
	}

	// 表外特例：MELON/WINTERMELON 无条件直加溅落；COBBIG 爆记 + 爆米花 + 音效 +
	// 震屏；FIREBALL 溅射命中时加火苗 reanim；BUTTER 命中僵尸上黄油。
	if (mProjectileType == ProjectileType::PROJECTILE_MELON)
	{
		mApp->AddTodParticle(aLastPosX + 30.0f, aLastPosY + 30.0f, mDrawPlacement.Position().Shifted(1), ParticleEffect::PARTICLE_MELONSPLASH, impactTimeNs);
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
	{
		mApp->AddTodParticle(aLastPosX + 30.0f, aLastPosY + 30.0f, mDrawPlacement.Position().Shifted(1), ParticleEffect::PARTICLE_WINTERMELON, impactTimeNs);
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		auto aPlacement = BoardDrawPlacement::GroundRow(mCobTargetRow, GroundDrawPosition::kIce);
		mApp->AddTodParticle(mPosX + 80.0f, mPosY + 40.0f, aPlacement, ParticleEffect::PARTICLE_BLASTMARK, impactTimeNs);
		mApp->AddTodParticle(mPosX + 80.0f, mPosY + 40.0f, mDrawPlacement.Position().Shifted(1), ParticleEffect::PARTICLE_POPCORNSPLASH, impactTimeNs);
		mApp->PlaySample(SOUND_DOOMSHROOM);
		mBoard->mShakeCounter = 12;
		mBoard->mShakeAmountX = 3;
		mBoard->mShakeAmountY = -4;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		if (IsSplashDamage(theZombie))
		{
			Reanimation* aFireReanim = mApp->AddReanimation(mPosX + 38.0f, mPosY - 20.0f, mDrawPlacement.Position().Shifted(1), ReanimationType::REANIM_JALAPENO_FIRE, (mBoard && mBoard->AnimationTimeDomain() == ReanimTimeDomain::Battle ? impactTimeNs : mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs), (mBoard ? mBoard->AnimationTimeDomain() : ReanimTimeDomain::Visual));
			// The HD definition appends the looping row fire after this one-shot effect.
			aFireReanim->PlayReanim(ReanimTrackId::anim_done, ReanimLoopType::REANIM_PLAY_ONCE, 0, 24.0f);
			aFireReanim->mOverlayMatrix.m00 = 0.7f;
			aFireReanim->mOverlayMatrix.m11 = 0.4f;
		}
	}

	if (mProjectileType == ProjectileType::PROJECTILE_BUTTER && theZombie)
	{
		theZombie->ApplyButter(impactTimeNs);
	}

	if (aEffect != ParticleEffect::PARTICLE_NONE)
	{
		if (theZombie)
		{
			float aPosX = aSplatPosX + 52.0f - (theZombie->mX);
			float aPosY = aSplatPosY - (theZombie->mY);
			if (theZombie->mZombiePhase == ZombiePhase::PHASE_SNORKEL_WALKING_IN_POOL || theZombie->mZombiePhase == ZombiePhase::PHASE_DOLPHIN_WALKING_IN_POOL)
			{
				aPosY += 60.0f;
			}
			if (mMotionType == ProjectileMotion::MOTION_BACKWARDS)
			{
				aPosX -= 80.0f;
			}
			else if (mPosX > (theZombie->mX) + 40 && mMotionType != ProjectileMotion::MOTION_LOBBED)
			{
				aPosX -= 60.0f;
			}

			aPosY = ClampFloat(aPosY, 20.0f, 100.0f);
			theZombie->AddAttachedParticle(impactTimeNs, aPosX, aPosY, aEffect);
		}
		else
		{
			mApp->AddTodParticle(aSplatPosX, aSplatPosY, mDrawPlacement.Position().Shifted(1), aEffect, impactTimeNs);
		}
	}

	Die();
}

BoardDrawPlacement ProjectileDrawPlacement::Position() const
{
    using Stage = BoardDrawPlacement::Stage;
    const auto p = mRowOrScreenPass;
    switch (mPhase)
    {
    case ProjectileDrawPhase::Boundary: return {Stage::Boundary, p, mPosition};
    case ProjectileDrawPhase::Ground: return {Stage::Ground, p, mPosition};
    case ProjectileDrawPhase::LawnApproach: return {Stage::Approach, p, mPosition};
    case ProjectileDrawPhase::PlantLaunch: return {Stage::Plant, p, mPosition};
    case ProjectileDrawPhase::ZombieForeground: return {Stage::Zombie, p, mPosition};
    case ProjectileDrawPhase::Flight: return {Stage::PostFlight, p, 0};
    case ProjectileDrawPhase::PostFlight: return {Stage::PostFlight, p, mPosition};
    case ProjectileDrawPhase::ScreenForeground: return {Stage::Screen, p, mPosition};
    }
    return {Stage::Boundary, 0, 0};
}

void Projectile::RestoreLegacyPlacementOrder(int theOrder)
{
    SetDrawPlacement(BoardDrawPlacement::Decode(theOrder));
}

void Projectile::SetDrawPlacement(BoardDrawPlacement thePlacement)
{
    using Stage = BoardDrawPlacement::Stage;
    auto aPhase = ProjectileDrawPhase::Boundary;
    switch (thePlacement.mStage)
    {
    case Stage::Boundary: break;
    case Stage::Ground: aPhase = ProjectileDrawPhase::Ground; break;
    case Stage::Approach: aPhase = ProjectileDrawPhase::LawnApproach; break;
    case Stage::Plant: aPhase = ProjectileDrawPhase::PlantLaunch; break;
    case Stage::Zombie: aPhase = ProjectileDrawPhase::ZombieForeground; break;
    case Stage::PostFlight:
        aPhase = thePlacement.mPosition == 0 ? ProjectileDrawPhase::Flight : ProjectileDrawPhase::PostFlight;
        break;
    case Stage::Screen: aPhase = ProjectileDrawPhase::ScreenForeground; break;
    }
    mDrawPlacement = {aPhase, thePlacement.mPass, thePlacement.mPosition};
}

void Projectile::SetFlightDrawRow(int theRow)
{
    if (static_cast<unsigned>(theRow) < MAX_GRID_SIZE_Y)
        mDrawPlacement = {ProjectileDrawPhase::Flight, static_cast<std::uint8_t>(theRow), 0};
    else
        SetDrawPlacement(BoardDrawPlacement::LawnRow(theRow, BoardDrawPlacement::kProjectile));
}

//0x46E460
void Projectile::Update(bool sampleSpikeHits)
{
	if (mApp->mGameScene != GameScenes::SCENE_PLAYING && !mBoard->mCutScene->ShouldRunUpsellBoard())
	{
		// The battle clock is stationary here, but native projectile updates still age.
		mCreationTimeNs = ReanimClock::Subtract(mCreationTimeNs, static_cast<std::int64_t>(Sexy::gUpdateIntervalNs));
		if (mMotionType == ProjectileMotion::MOTION_STAR && ProjectileAge(*this) >= StarTurnAge(*mBoard) + 1)
			mMotionType = ProjectileMotion::MOTION_STRAIGHT;
		return;
	}
    const auto anOldPlacement = mDrawPlacement;
    const int anOldRow = mRow;

	// Delayed types retain their launch render order through native age 20.
	static constexpr bool kImmediateRender[] = {
		true,   // PROJECTILE_PEA          豌豆
		true,   // PROJECTILE_SNOWPEA      冰豌豆
		true,   // PROJECTILE_CABBAGE      卷心菜
		true,   // PROJECTILE_MELON        西瓜
		false,  // PROJECTILE_PUFF         孢子
		true,   // PROJECTILE_WINTERMELON  冰瓜
		false,  // PROJECTILE_FIREBALL     火豌豆
		false,  // PROJECTILE_STAR         星星
		false,  // PROJECTILE_SPIKE        尖刺
		false,  // PROJECTILE_BASKETBALL   篮球
		true,   // PROJECTILE_KERNEL       玉米粒
		true,   // PROJECTILE_COBBIG       玉米加农炮
		true,   // PROJECTILE_BUTTER       黄油
		true,   // PROJECTILE_ZOMBIE_PEA   僵尸豌豆
	};
	static_assert(sizeof(kImmediateRender) / sizeof(kImmediateRender[0]) == (int)ProjectileType::NUM_PROJECTILES,
		"直飞槽位须与 ProjectileType 枚举同步");
	constexpr std::int64_t tickNs = 10'000'000;
	const auto now = ProjectileNow(*this);
	// When spawned after the board clock advances, this update covers the creation step.
	if (mCreationTimeNs == now)
		mCreationTimeNs = ReanimClock::Subtract(now, static_cast<std::int64_t>(Sexy::gUpdateIntervalNs));
	const auto ageNs = ReanimClock::Subtract(now, mCreationTimeNs);
	const auto advance = [&](float ticks, std::int64_t stepAgeNs)
	{
		if (stepAgeNs >= (kImmediateRender[mProjectileType] ? 1 : 21) * tickNs)
			SetFlightDrawRow(mRow);
		mRotation += mRotationSpeed * ticks;
		UpdateMotion(ticks, stepAgeNs);
	};

	if (mMotionType == ProjectileMotion::MOTION_LOBBED ||
		mMotionType == ProjectileMotion::MOTION_THREEPEATER ||
		(mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA && mMotionType == ProjectileMotion::MOTION_BACKWARDS) ||
		(mProjectileType == ProjectileType::PROJECTILE_STAR &&
		 (mMotionType == ProjectileMotion::MOTION_STAR || mMotionType == ProjectileMotion::MOTION_STRAIGHT)) ||
		(mMotionType == ProjectileMotion::MOTION_HOMING && mProjectileType == ProjectileType::PROJECTILE_SPIKE))
	{
		// Gravity, vertical damping and steering feed the next native step.
		const auto previousAgeNs = std::max<std::int64_t>(0, ageNs - static_cast<std::int64_t>(Sexy::gUpdateIntervalNs));
		const auto firstTick = previousAgeNs / tickNs + 1;
		const auto lastTick = ageNs / tickNs;
		const bool crossesTorchwoods = mMotionType == ProjectileMotion::MOTION_THREEPEATER &&
			firstTick < lastTick && !mApp->IsWallnutBowlingLevel();
		int nextTorchX = INT_MIN;
		for (auto tick = firstTick; tick <= lastTick && !mDead; ++tick)
		{
			if (crossesTorchwoods && tick != firstTick && mX >= nextTorchX &&
				mProjectileType != ProjectileType::PROJECTILE_FIREBALL)
				nextTorchX = CheckIntermediateTorchwoods(*this, mCreationTimeNs + (tick - 1) * tickNs);
			advance(1.0f, tick * tickNs);
		}
	}
	else if (mMotionType == ProjectileMotion::MOTION_STRAIGHT &&
		(mPendingGatlingLaunch || (Sexy::gUpdateIntervalNs > tickNs &&
		 (mProjectileType == ProjectileType::PROJECTILE_PEA || mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		  mProjectileType == ProjectileType::PROJECTILE_FIREBALL))))
	{
		// The firing tick advances a new pea once, even if the host split that tick.
		auto cursor = mPendingGatlingLaunch ? 0 : std::max<std::int64_t>(0, ageNs - static_cast<std::int64_t>(Sexy::gUpdateIntervalNs));
		mPendingGatlingLaunch = false;
		const auto firstAge = cursor;
		int nextTorchX = INT_MIN;
		while (cursor < ageNs && !mDead)
		{
			const auto step = std::min(tickNs, ageNs - cursor);
			if (cursor != firstAge && mX >= nextTorchX && mProjectileType != ProjectileType::PROJECTILE_FIREBALL &&
				!mApp->IsWallnutBowlingLevel())
				nextTorchX = CheckIntermediateTorchwoods(*this, now - (ageNs - cursor - step));
			cursor += step;
			advance(static_cast<float>(step) / tickNs, cursor);
		}
	}
	else
	{
		advance(static_cast<float>(Sexy::gUpdateTicks), ageNs);
	}
	if (sampleSpikeHits && !mDead && mProjectileType == PROJECTILE_SPIKE &&
		mPosX <= WIDE_BOARD_WIDTH && mPosX + mWidth >= 0.0f)
	{
		mX = static_cast<int>(mPosX);
		mY = static_cast<int>(static_cast<double>(mPosY) + mPosZ);
		CheckZombieContact(ageNs);
	}
    if (mDrawPlacement != anOldPlacement || mRow != anOldRow)
        mBoard->RefreshProjectileDrawOrder(*this, anOldPlacement, anOldRow);
	AttachmentUpdateAndMoveAt(mAttachmentID, mPosX, mPosY + mPosZ,
		static_cast<std::int64_t>(mBoard->mLevelTimeNs), Sexy::gUpdateIntervalNs);
}

//0x46E540
void Projectile::Draw(Graphics* g)
{
	const auto& aVisual = gProjectileResources.mProjectiles[mProjectileType];
	float aScale = aVisual.mScale;
	if (mProjectileType == ProjectileType::PROJECTILE_PUFF)
	{
		aScale = TodAnimateCurveNs(0, 300'000'000,
			ReanimClock::Subtract(ProjectileNow(*this), mCreationTimeNs), 0.3f, 1.0f, Curves::Linear) *
			(aVisual.mScale / 0.3f);
	}

	bool aMirror = false;
	if (mMotionType == ProjectileMotion::MOTION_BEE_BACKWARDS)
	{
		aMirror = true;
	}

	if (aVisual.mSource.mWidth != 0)
	{
		const TextureRegion& aSrcRect = aVisual.mSource;
		const TextureSource aTexture{gProjectileResources.mTexture, 0};
		if (FloatApproxEqual(mRotation, 0.0f) && FloatApproxEqual(aScale, 1.0f))
		{
			float drawX = static_cast<int>(g->mTransX);
			float drawY = static_cast<int>(g->mTransY);
			if (mProjectileType == PROJECTILE_SPIKE)
			{
				drawX += static_cast<int>(mPosX) - mX;
				drawY += static_cast<int>(static_cast<double>(mPosY) + mPosZ) - mY;
			}
			SexyTransform2D aTransform;
			TodScaleRotateTransformMatrix(aTransform,
				drawX + aSrcRect.mWidth * 0.5f,
				drawY + aSrcRect.mHeight * 0.5f,
				0.0f, aMirror ? -1.0f : 1.0f, 1.0f);
			const Color& aColor = g->mColorizeImages ? g->mColor : Color::White;
			if (!g->mDestImage || !g->mDestImage->IsGpuDrawTarget())
				throw NonScreenDrawError(DrawOperation::StretchBlt);
			auto& aRender = *g->mDestImage->mRenderOwner;
			aRender.SelectDrawSurface(g->mDestImage);
			aRender.BltTransformed(aTexture, &g->mClipRect, aColor, g->mDrawMode,
				aSrcRect, aTransform, !g->mFastStretch, 0.0f, 0.0f, true);
		}
		else
		{
			// TodBltMatrix takes absolute coordinates; BeginDraw already translated g by mX/mY.
			float aOffsetX = mPosX - mX + aSrcRect.mWidth * 0.5f + g->mTransX;
			float aOffsetY = mPosZ + mPosY - mY + aSrcRect.mHeight * 0.5f + g->mTransY;
			SexyTransform2D aTransform;
			TodScaleRotateTransformMatrix(aTransform, aOffsetX, aOffsetY, mRotation, aScale, aScale);
			TodBltMatrix(g, aTexture, aTransform, g->mClipRect, Color::White, g->mDrawMode, aSrcRect);
		}
	}

	if (mAttachmentID != AttachmentID::ATTACHMENTID_NULL)
	{
		Graphics theParticleGraphics(*g);
		MakeParentGraphicsFrame(&theParticleGraphics);
		AttachmentDraw(mAttachmentID, &theParticleGraphics, false, mBoard ? static_cast<std::int64_t>(mBoard->mLevelTimeNs) : mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs);
	}
}

//0x46E8C0
void Projectile::DrawShadow(Graphics* g)
{
	int aShadowFrame = 0;
	float aScale = 1.0f;
	float aStretch = 1.0f;
	float aOffsetX = mPosX - mX;
	float aOffsetY = mPosY - mY;

	int aGridX = mBoard->PixelToGridXKeepOnBoard(mX, mY);
	bool isHighGround = false;
	if (mBoard->mGridSquareType[aGridX][mRow] == GridSquareType::GRIDSQUARE_HIGH_GROUND)
	{
		isHighGround = true;
	}
	if (mOnHighGround && !isHighGround)
	{
		aOffsetY += HIGH_GROUND_HEIGHT;
	}
	else if (!mOnHighGround && isHighGround)
	{
		aOffsetY -= HIGH_GROUND_HEIGHT;
	}

	if (mBoard->StageIsNight())
	{
		aShadowFrame = 1;
	}

	// 阴影参数：按 ProjectileType 槽位直查 {dx, dy, 缩放, 拉伸, 跳过}，行序 = 枚举序。
	// 孢子无影（skip）；缺省行 = 无修正。
	static constexpr struct { float mDX, mDY, mScale, mStretch; bool mSkip; } kShadowParams[] = {
		{  3,  0, 1.0f, 1.0f, false },  // PROJECTILE_PEA          豌豆
		{ -1,  0, 1.3f, 1.0f, false },  // PROJECTILE_SNOWPEA      冰豌豆
		{  3, 10, 1.6f, 1.0f, false },  // PROJECTILE_CABBAGE      卷心菜
		{  3, 10, 1.6f, 1.0f, false },  // PROJECTILE_MELON        西瓜
		{  0,  0, 1.0f, 1.0f, true  },  // PROJECTILE_PUFF         孢子（无影）
		{  3, 10, 1.6f, 1.0f, false },  // PROJECTILE_WINTERMELON  冰瓜
		{  0,  0, 1.4f, 1.0f, false },  // PROJECTILE_FIREBALL     火豌豆
		{  7,  0, 1.0f, 1.0f, false },  // PROJECTILE_STAR         星星
		{  0,  0, 1.0f, 1.0f, false },  // PROJECTILE_SPIKE        尖刺
		{  0,  0, 1.0f, 1.0f, false },  // PROJECTILE_BASKETBALL   篮球
		{  3, 10, 1.6f, 1.0f, false },  // PROJECTILE_KERNEL       玉米粒
		{ 57,  0, 1.0f, 3.0f, false },  // PROJECTILE_COBBIG       玉米加农炮
		{  3, 10, 1.6f, 1.0f, false },  // PROJECTILE_BUTTER       黄油
		{  3,  0, 1.0f, 1.0f, false },  // PROJECTILE_ZOMBIE_PEA   僵尸豌豆
	};
	static_assert(sizeof(kShadowParams) / sizeof(kShadowParams[0]) == (int)ProjectileType::NUM_PROJECTILES,
		"阴影槽位须与 ProjectileType 枚举同步");
	{
		const auto& aShadow = kShadowParams[mProjectileType];
		if (aShadow.mSkip)
			return;
		aOffsetX += aShadow.mDX;
		aOffsetY += aShadow.mDY;
		aScale = aShadow.mScale;
		aStretch = aShadow.mStretch;
	}

	if (mMotionType == ProjectileMotion::MOTION_LOBBED)
	{
		float aHeight = ClampFloat(-mPosZ, 0.0f, 200.0f);
		aScale *= 200.0f / (aHeight + 200.0f);
	}

	const TextureRegion& aSource = gProjectileResources.mShadows[aShadowFrame];
	const TextureSource aTexture{gProjectileResources.mTexture, 0};
	SexyTransform2D aTransform;
	TodScaleRotateTransformMatrix(aTransform,
		aOffsetX + g->mTransX + aSource.mWidth * 0.5f * aScale * aStretch,
		mShadowY - mPosY + aOffsetY + g->mTransY + aSource.mHeight * 0.5f * aScale,
		0.0f, aScale * aStretch, aScale);
	const Color& aColor = g->mColorizeImages ? g->mColor : Color::White;
	if (aScale * aStretch == 1.0f && aScale == 1.0f)
	{
		// The old unscaled shadow uses DrawImageF's linear sampling even
		// when the graphics object's transformed-image filter is nearest.
		if (!g->mDestImage || !g->mDestImage->IsGpuDrawTarget())
			throw NonScreenDrawError(DrawOperation::BltF);
		auto& aRender = *g->mDestImage->mRenderOwner;
		aRender.SelectDrawSurface(g->mDestImage);
		aRender.BltTransformed(aTexture, &g->mClipRect, aColor, g->mDrawMode,
			aSource, aTransform, true, 0.0f, 0.0f, true);
	}
	else
		TodBltMatrix(g, aTexture, aTransform, g->mClipRect, aColor, g->mDrawMode, aSource);
}

//0x46EB20
void Projectile::Die()
{
	// Spikes use the saved cob target row, initialized to zero and unused by their motion.
	if (mProjectileType == ProjectileType::PROJECTILE_SPIKE && mCobTargetRow < 63)
		++mCobTargetRow;
	else
		mDead = true;

	if (mAttachmentID == AttachmentID::ATTACHMENTID_NULL)
		return;

	if (mProjectileType == ProjectileType::PROJECTILE_PUFF || mProjectileType == ProjectileType::PROJECTILE_SNOWPEA)
	{
		const auto now = mBoard ? static_cast<std::int64_t>(mBoard->mLevelTimeNs) : mApp->mEffectSystem->mReanimationHolder->mVisualTimeNs;
		AttachmentCrossFade(mAttachmentID, ParticleEmitterName::fadeout, now);
		AttachmentDetach(mAttachmentID, std::max(mCreationTimeNs, now - static_cast<std::int64_t>(Sexy::gUpdateIntervalNs)), now);
	}
	else
	{
		AttachmentDie(mAttachmentID);
	}
}

//0x46EBC0

//0x46ECB0
void Projectile::ConvertToFireball(int theGridX, std::int64_t ownerNowNs)
{
	if (mHitTorchwoodGridX == theGridX)
		return;

	mProjectileType = ProjectileType::PROJECTILE_FIREBALL;
	mHitTorchwoodGridX = theGridX;
	mApp->PlayFoley(FoleyType::FOLEY_FIREPEA);

	float aOffsetX = -25.0f;
	float aOffsetY = -25.0f;
	Reanimation* aFirePeaReanim = mApp->AddReanimation(0.0f, 0.0f, BoardDrawPlacement::BeforeBackdrop(), ReanimationType::REANIM_FIRE_PEA, ownerNowNs, ReanimTimeDomain::Battle);
	if (mMotionType == ProjectileMotion::MOTION_BACKWARDS)
	{
		aFirePeaReanim->mOverlayMatrix.m00 = -1.0f;
		aFirePeaReanim->mOverlayMatrix.m11 = 1.0f;
		aOffsetX += 80.0f;
	}

	aFirePeaReanim->mOverlayMatrix.m02 = mPosX + aOffsetX;
	aFirePeaReanim->mOverlayMatrix.m12 = mPosY + aOffsetY;
	aFirePeaReanim->ChangeLoopType(ReanimLoopType::REANIM_LOOP);
	aFirePeaReanim->ApplyRate(RandRangeFloat(50.0f, 80.0f));
	AttachReanim(mAttachmentID, aFirePeaReanim, aOffsetX, aOffsetY);
}

//0x46EE00
void Projectile::ConvertToSnowPea(int theGridX)
{
	if (mHitTorchwoodGridX == theGridX)
		return;

	AttachmentDie(mAttachmentID);
	mProjectileType = ProjectileType::PROJECTILE_SNOWPEA;
	mHitTorchwoodGridX = theGridX;
	mApp->PlayFoley(FoleyType::FOLEY_THROW);
}

ProjectileDefinition& Projectile::GetProjectileDef()
{
	ProjectileDefinition& aProjectileDef = gProjectileDefinition[(int)mProjectileType];
	TOD_ASSERT(aProjectileDef.mProjectileType == mProjectileType);

	return aProjectileDef;
}
